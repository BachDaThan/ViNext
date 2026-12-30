/*
 * ViNext v14.0 — Secret Shield implementation (see .h for the design
 * contract, the DGM comparison and the two choke points).
 *
 * Implementation shape (0 malloc / 0 float / fixed state):
 *   - one streaming pass over the input;
 *   - bounded lookahead for wire shapes, IPv4 and token runs — all
 *     decision tables static const, all mutable state in locals;
 *   - ss_emit is the single bounds-checked output choke point;
 *     overflow => fail-closed truncation flag (caller rejects).
 *   - SHA3-256 digests over raw input / redacted output give the
 *     audit chain a tamper-evident pair.
 *
 * Truncated-key policy (Black-Swan "cut key" test): a scheme prefix
 * (sk-, github_pat_) redacts even a HALF-CUT token tail — the prefix
 * itself is the tell. Distinctive-alphabet prefixes (ghp_, hf_, AIza)
 * require >=4 tail chars; Bearer tokens >=8. Word boundaries stop
 * prose like `task-456` from matching `sk-`.
 */
#include "secret_shield.h"

#include <string.h>
#include "security.h"     /* sha3_256 (FIPS 202) */

_Static_assert(SS_T_COUNT == 10, "secret/PII class table size");
_Static_assert(SS_KW_WINDOW <= 64, "keyword window must stay tiny");

/* ------------------------------------------------------------- types -- */
enum {
    SS_T_OPENAI = 0, SS_T_GITHUB, SS_T_GH_PAT, SS_T_HF, SS_T_GOOGLE,
    SS_T_BEARER, SS_T_KEYVAL, SS_T_IPV4, SS_T_UNIX_PATH, SS_T_WIN_PATH
};

static const char *const SS_TYPE_NAME[SS_T_COUNT] = {
    "OPENAI", "GITHUB", "GITHUB_PAT", "HF", "GOOGLE",
    "BEARER", "KEYVAL", "IPV4_INTERNAL", "UNIX_PATH", "WIN_PATH"
};

/* per-scheme minimum tail length after the prefix */
static const uint32_t SS_MIN_TAIL[SS_T_COUNT] = {
    1, 4, 1, 4, 4, 8, 8, 0, 0, 0
};

typedef struct {
    char    *out;
    size_t   cap;
    size_t   len;
    int      truncated;
    ss_report_t *rep;
} ss_sink_t;

static void ss_report_reset(ss_report_t *r) {
    memset(r, 0, sizeof *r);
}

/* Single bounded emit: appends n bytes, fail-closed on overflow.
 * Count-only mode (out == NULL, cap == 0) measures the redacted size
 * without writing anything — callers use it to size a staging buffer
 * before committing to the real scan. */
static int ss_emit(ss_sink_t *s, const char *bytes, size_t n) {
    if (s->truncated) return SS_E_TRUNC;
    if (s->out == NULL) {
        s->len += n;
        return SS_OK;
    }
    if (s->len + n + 1u > s->cap) {   /* +1 keeps room for the NUL */
        s->truncated = 1;
        s->rep->truncated = 1;
        return SS_E_TRUNC;
    }
    memcpy(s->out + s->len, bytes, n);
    s->len += n;
    return SS_OK;
}

static int ss_emit_marker(ss_sink_t *s, int type) {
    static const char pre[] = "[REDACTED:";
    static const char post[] = "]";
    const char *name = SS_TYPE_NAME[type];
    size_t nl = strlen(name);
    if (ss_emit(s, pre, sizeof pre - 1) != SS_OK) return SS_E_TRUNC;
    if (ss_emit(s, name, nl) != SS_OK) return SS_E_TRUNC;
    if (ss_emit(s, post, 1) != SS_OK) return SS_E_TRUNC;
    s->rep->redactions++;
    s->rep->by_type[type]++;
    return SS_OK;
}

/* ------------------------------------------------------------ probes -- */

static int is_secret_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static int is_ent_char(char c) {          /* high-entropy run alphabet */
    return is_secret_char(c) || c == '+' || c == '/' || c == '=';
}

static int is_word_char(char c) {         /* keyword token alphabet    */
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static int ci_eq(const char *in, size_t n, size_t i, const char *lit) {
    for (size_t k = 0; lit[k]; k++) {
        if (i + k >= n) return 0;
        char a = in[i + k], b = lit[k];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

static int cs_eq(const char *in, size_t n, size_t i, const char *lit) {
    for (size_t k = 0; lit[k]; k++) {
        if (i + k >= n || in[i + k] != lit[k]) return 0;
    }
    return 1;
}

/* Token boundary: position i starts a token when in[i-1] is not a
 * token character (prevents `task-...` matching `sk-...`). */
static int at_token_start(const char *in, size_t i) {
    if (i == 0) return 1;
    return !is_secret_char(in[i - 1]) && in[i - 1] != '.';
}

static size_t run_len(const char *in, size_t n, size_t i,
                      int (*pred)(char)) {
    size_t k = 0;
    while (i + k < n && pred(in[i + k])) k++;
    return k;
}

/* Wire shapes (integrity contract). NUM-3: D.CCC.SSS.PPP.KK with
 * domain 1..3 digits; SOMA-PULSE: S.TTT.EEE.HHH.PPP.FFF.BBB.D.
 * A 5th ".digit" continuation disqualifies both (version strings and
 * dotted runs must never be eaten). */
static int wire_soma_len(const char *in, size_t n, size_t i) {
    size_t k = i;
    if (k >= n || in[k] < '0' || in[k] > '9') return 0;
    k++;
    for (int f = 0; f < 6; f++) {
        if (k + 4 > n || in[k] != '.') return 0;
        k++;
        for (int d = 0; d < 3; d++, k++)
            if (k >= n || in[k] < '0' || in[k] > '9') return 0;
    }
    if (k + 2 > n || in[k] != '.') return 0;
    k++;
    if (k >= n || in[k] < '0' || in[k] > '9') return 0;
    k++;
    if (k < n && in[k] >= '0' && in[k] <= '9') return 0; /* exactly 1 */
    return (int)(k - i);                  /* 27 */
}

static int wire_num3_len(const char *in, size_t n, size_t i) {
    size_t k = i;
    int lead = 0;
    while (k < n && in[k] >= '0' && in[k] <= '9' && lead < 3) {
        k++;
        lead++;
    }
    if (lead == 0) return 0;
    for (int f = 0; f < 3; f++) {
        if (k + 4 > n || in[k] != '.') return 0;
        k++;
        for (int d = 0; d < 3; d++, k++)
            if (k >= n || in[k] < '0' || in[k] > '9') return 0;
    }
    if (k + 3 > n || in[k] != '.') return 0;
    k++;
    for (int d = 0; d < 2; d++, k++)
        if (k >= n || in[k] < '0' || in[k] > '9') return 0;
    if (k < n && (in[k] == '.' || (in[k] >= '0' && in[k] <= '9'))) return 0;
    return (int)(k - i);                  /* 11..13 */
}

/* Strict dotted quad; returns length when valid canonical IPv4, else 0.
 * Leading zeros and a 5th dotted group disqualify. */
static int ipv4_len(const char *in, size_t n, size_t i) {
    size_t k = i;
    for (int g = 0; g < 4; g++) {
        int digits = 0, v = 0;
        if (k >= n || in[k] < '0' || in[k] > '9') return 0;
        while (k + digits < n && digits < 3 &&
               in[k + digits] >= '0' && in[k + digits] <= '9') {
            v = v * 10 + (in[k + digits] - '0');
            digits++;
        }
        if (digits == 3 && v > 255) return 0;
        if (digits > 1 && in[k] == '0') return 0;   /* canonical text */
        k += (size_t)digits;
        if (g < 3) {
            if (k >= n || in[k] != '.') return 0;
            k++;
        }
    }
    if (k < n && (in[k] == '.' || (in[k] >= '0' && in[k] <= '9'))) return 0;
    return (int)(k - i);
}

static int ipv4_is_internal(const char *in, size_t i, int len) {
    int v[4], oi = 0, val = 0;
    for (int k = 0; k < len; k++) {
        char c = in[i + k];
        if (c == '.') { v[oi++] = val; val = 0; }
        else val = val * 10 + (c - '0');
    }
    v[oi++] = val;
    if (oi != 4) return 0;
    if (v[0] == 10 || v[0] == 127) return 1;
    if (v[0] == 192 && v[1] == 168) return 1;
    if (v[0] == 169 && v[1] == 254) return 1;
    if (v[0] == 172 && v[1] >= 16 && v[1] <= 31) return 1;
    return 0;
}

/* Keyword table for KEYVAL (lower-case literals; ci_eq handles case).
 * Longest forms first so `client_secret` wins over `secret`. */
static const char *const SS_KEYWORDS[] = {
    "client_secret", "access_token", "refresh_token", "authorization",
    "api_key", "apikey", "credential", "secret", "token", "passwd",
    "password", "pass", "key", "auth"
};
#define SS_KEYWORD_N (sizeof(SS_KEYWORDS) / sizeof(SS_KEYWORDS[0]))

static int keyword_here(const char *in, size_t n, size_t i, size_t *wlen) {
    if (!at_token_start(in, i)) return 0;
    /* token = maximal word run at i; `assign` = an '=' / ':' follows it */
    size_t tlen = run_len(in, n, i, is_word_char);
    char next = (i + tlen < n) ? in[i + tlen] : '\0';
    int assign = (next == '=' || next == ':');
    for (size_t k = 0; k < SS_KEYWORD_N; k++) {
        const char *lit = SS_KEYWORDS[k];
        size_t l = strlen(lit);
        if (i + l > n || !ci_eq(in, n, i, lit)) continue;
        if (l == tlen) {                    /* exact token: key= / key: */
            *wlen = l;
            return 1;
        }
        if (l < tlen && assign) {           /* keyword-prefixed id: key34=,
                                             * api_key_v2= (identifier stays
                                             * visible, value gets shielded) */
            *wlen = tlen;
            return 1;
        }
        if (i + l >= n || !is_word_char(in[i + l])) {
            /* keyword + boundary: `key: `, `token =` */
            *wlen = l;
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------ scanner -- */

int ss_probe(const char *in, size_t n, size_t i) {
    if (!in || i >= n) return SS_T_COUNT;
    if (cs_eq(in, n, i, "github_pat_")) return SS_T_GH_PAT;
    if (cs_eq(in, n, i, "ghp_"))        return SS_T_GITHUB;
    if (cs_eq(in, n, i, "hf_"))         return SS_T_HF;
    if (cs_eq(in, n, i, "AIza"))        return SS_T_GOOGLE;
    if (cs_eq(in, n, i, "sk-"))         return SS_T_OPENAI;
    if (ci_eq(in, n, i, "bearer"))      return SS_T_BEARER;
    if (cs_eq(in, n, i, "/home/"))      return SS_T_UNIX_PATH;
    if (ci_eq(in, n, i, "c:") && i + 2 < n &&
        (in[i + 2] == '\\' || in[i + 2] == '/') &&
        ci_eq(in, n, i + 3, "users"))   return SS_T_WIN_PATH;
    return SS_T_COUNT;
}

int ss_scan(const char *in, size_t n, char *out, size_t cap,
            ss_report_t *rep) {
    if (!in || !rep) return SS_E_ARG;
    if (out == NULL && cap != 0) return SS_E_ARG;
    if (out != NULL && cap == 0) return SS_E_ARG;
    if (n > SS_MAX_INPUT) return SS_E_ARG;
    ss_report_reset(rep);
    ss_sink_t s;
    s.out = out;
    s.cap = cap;
    s.len = 0;
    s.truncated = 0;
    s.rep = rep;

    sha3_256((const uint8_t *)in, n, rep->in_digest);

    uint32_t kw_left = 0;      /* chars remaining in the keyword window */
    size_t i = 0;
    while (i < n) {
        char c = in[i];

        /* ---- wire passthrough (integrity contract) --------------- */
        if (at_token_start(in, i) && cs_eq(in, n, i, "GWP1|")) {
            /* copy the whole frame line verbatim; report-only scan:
             * any secret/PII class or internal IPv4 inside the signed
             * frame bumps frame_secret_hits but the bytes stay intact */
            size_t j = i;
            while (j < n && in[j] != '\n') j++;
            /* primary: nested count-only pass over the frame BODY (between
             * the seq separator and the trailing "|S:...") — counts every
             * span the shield WOULD redact (schemes, KEYVAL, internal
             * IPv4, paths); depth-guarded against pathological nesting */
            static int ss_frame_depth = 0;
            size_t p1 = (i + 5 < j) ? i + 5 : j;
            while (p1 < j && in[p1] != '|') p1++;      /* after KIND       */
            size_t p2 = p1 + 1;
            while (p2 < j && in[p2] != '|') p2++;      /* after seq        */
            size_t p3 = p2 + 1;
            while (p3 < j && in[p3] != '|') p3++;      /* before "|S:..."  */
            if (ss_frame_depth < 4 && p2 + 1 < p3) {
                ss_frame_depth++;
                ss_report_t inner;
                if (ss_scan(in + p2 + 1, p3 - (p2 + 1), NULL, 0,
                            &inner) == SS_OK)
                    rep->frame_secret_hits += inner.redactions;
                ss_frame_depth--;
            } else if (ss_frame_depth >= 4) {
                /* fallback: probe + internal-IPv4 sweep only */
                for (size_t k = i; k < j; k++) {
                    int pr = SS_T_COUNT;
                    if (at_token_start(in, k)) pr = ss_probe(in, n, k);
                    int il = ipv4_len(in, n, k);
                    if (pr != SS_T_COUNT ||
                        (il > 0 && ipv4_is_internal(in, k, il)))
                        rep->frame_secret_hits++;
                }
            }
            if (ss_emit(&s, in + i, j - i) != SS_OK) goto fail;
            rep->wires_passed++;
            i = j;
            continue;
        }
        if (c >= '0' && c <= '9') {
            int wl = wire_soma_len(in, n, i);
            if (wl == 0) wl = wire_num3_len(in, n, i);
            if (wl > 0) {
                if (ss_emit(&s, in + i, (size_t)wl) != SS_OK) goto fail;
                rep->wires_passed++;
                i += (size_t)wl;
                continue;
            }
            {
                int il = ipv4_len(in, n, i);
                if (il > 0 && ipv4_is_internal(in, i, il)) {
                    if (ss_emit_marker(&s, SS_T_IPV4) != SS_OK) goto fail;
                    i += (size_t)il;
                    continue;
                }
            }
        }

        /* ---- scheme-prefixed secrets ----------------------------- */
        if (at_token_start(in, i)) {
            int probe = ss_probe(in, n, i);
            size_t skip = 0, tail = 0, mark = SS_T_COUNT;
            if (probe == SS_T_GH_PAT) {
                tail = run_len(in, n, i + 11, is_secret_char);
                skip = 11 + tail;
                mark = SS_T_GH_PAT;
            } else if (probe == SS_T_GITHUB) {
                tail = run_len(in, n, i + 4, is_secret_char);
                skip = 4 + tail;
                mark = SS_T_GITHUB;
            } else if (probe == SS_T_HF) {
                tail = run_len(in, n, i + 3, is_secret_char);
                skip = 3 + tail;
                mark = SS_T_HF;
            } else if (probe == SS_T_GOOGLE) {
                tail = run_len(in, n, i + 4, is_secret_char);
                skip = 4 + tail;
                mark = SS_T_GOOGLE;
            } else if (probe == SS_T_OPENAI) {
                tail = run_len(in, n, i + 3, is_secret_char);
                skip = 3 + tail;
                mark = SS_T_OPENAI;
            } else if (probe == SS_T_BEARER) {
                size_t j = i + 6;
                while (j < n && (in[j] == ' ' || in[j] == '\t')) j++;
                tail = run_len(in, n, j, is_ent_char);
                skip = (j - i) + tail;
                mark = SS_T_BEARER;
            }
            if (mark != SS_T_COUNT && tail >= SS_MIN_TAIL[mark]) {
                if (ss_emit_marker(&s, (int)mark) != SS_OK) goto fail;
                i += skip;
                kw_left = 0;
                continue;
            }
            if (probe == SS_T_UNIX_PATH) {
                size_t j = i + 6;
                while (j < n && in[j] != ' ' && in[j] != '\t' &&
                       in[j] != '\n' && in[j] != '"' && in[j] != '\'' &&
                       in[j] != '>' && in[j] != ')') j++;
                if (ss_emit_marker(&s, SS_T_UNIX_PATH) != SS_OK) goto fail;
                i = j;
                kw_left = 0;
                continue;
            }
            if (probe == SS_T_WIN_PATH) {
                size_t j = i + 9;                     /* C:\Users\ */
                while (j < n && in[j] != ' ' && in[j] != '\t' &&
                       in[j] != '\n' && in[j] != '"' && in[j] != '\'' &&
                       in[j] != '>' && in[j] != ')') j++;
                if (ss_emit_marker(&s, SS_T_WIN_PATH) != SS_OK) goto fail;
                i = j;
                kw_left = 0;
                continue;
            }
        }

        /* ---- keyword -> high-entropy value ----------------------- */
        {
            size_t wl = 0;
            if (keyword_here(in, n, i, &wl)) {
                if (ss_emit(&s, in + i, wl) != SS_OK) goto fail;
                i += wl;
                kw_left = SS_KW_WINDOW;       /* separator chars allowed */
                continue;
            }
        }
        if (is_ent_char(c)) {
            size_t rl = run_len(in, n, i, is_ent_char);
            if (rl > 0 && kw_left > 0) {
                uint32_t used = SS_KW_WINDOW - kw_left;
                int tight = used <= 4u;
                int lo = 0, up = 0, di = 0;
                for (size_t k = 0; k < rl; k++) {
                    char e = in[i + k];
                    if (e >= 'a' && e <= 'z') lo = 1;
                    else if (e >= 'A' && e <= 'Z') up = 1;
                    else if (e >= '0' && e <= '9') di = 1;
                }
                if ((tight && rl >= 8 && lo + up + di >= 2) ||
                    (!tight && rl >= SS_MIN_ENTROPY_RUN && lo + up + di >= 2)) {
                    if (ss_emit_marker(&s, SS_T_KEYVAL) != SS_OK) goto fail;
                    i += rl;
                    kw_left = 0;
                    continue;
                }
            }
            if (ss_emit(&s, in + i, rl) != SS_OK) goto fail;
            if (kw_left > (uint32_t)rl) kw_left -= (uint32_t)rl;
            else if (kw_left > 0) kw_left = 0;
            i += rl;
            continue;
        }

        /* ---- default byte ---------------------------------------- */
        if (ss_emit(&s, &c, 1) != SS_OK) goto fail;
        if (kw_left > 0) kw_left--;
        i++;
    }

    if (out != NULL) out[s.len] = '\0';
    rep->in_bytes = (uint64_t)n;
    rep->out_bytes = (uint64_t)s.len;
    if (out != NULL) sha3_256((const uint8_t *)out, s.len, rep->out_digest);
    return s.truncated ? SS_E_TRUNC : SS_OK;

fail:
    if (out != NULL) out[s.len] = '\0';
    rep->in_bytes = (uint64_t)n;
    rep->out_bytes = (uint64_t)s.len;
    return SS_E_TRUNC;
}
