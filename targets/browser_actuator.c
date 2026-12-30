/*
 * ViNext v14.0 — Safe Browser & WebMCP Actuator implementation
 * (see .h for the contract, DGM comparison and verdict policy).
 *
 * Parser shape: one streaming pass with an explicit state machine
 *   mode: TEXT / OPAQUE(script|style) / COMMENT
 * plus a hidden-channel depth counter and one pending mark.
 *
 * Hidden-channel stack discipline (lightweight but exact on
 * well-formed HTML): a container element carrying a hidden style/attr
 * opens the channel (depth 1); every known container open inside it
 * increments; every known container close decrements; at 0 the channel
 * closes and ONE `[ISOLATED:HIDDEN:<reason>]` marker is emitted.
 * Void elements (img/input) never touch the depth; unknown tags are
 * ignored symmetrically (neither open nor close counts), so the
 * counter stays balanced. While the channel is open NOTHING inside it
 * is emitted — nested content cannot leak. Malformed HTML fails safe:
 * the channel stays open and suppresses the rest (over-suppression,
 * never over-exposure).
 */
#include "browser_actuator.h"

#include <string.h>

/* ------------------------------------------------------------- sink --- */

typedef struct {
    char   *out;
    size_t  cap;
    size_t  len;
    int     truncated;
    ba_report_t *rep;
} ba_sink_t;

static int ba_emit(ba_sink_t *s, const char *b, size_t n) {
    if (s->truncated) return BA_E_TRUNC;
    if (s->len + n + 1u > s->cap) {
        s->truncated = 1;
        return BA_E_TRUNC;
    }
    memcpy(s->out + s->len, b, n);
    s->len += n;
    return BA_OK;
}

static int ba_emit_str(ba_sink_t *s, const char *lit) {
    return ba_emit(s, lit, strlen(lit));
}

static int ba_emit_u32(ba_sink_t *s, uint32_t v) {
    char tmp[12];
    int k = 0;
    if (v == 0) tmp[k++] = '0';
    while (v > 0) { tmp[k++] = (char)('0' + (v % 10u)); v /= 10u; }
    char rev[12];
    for (int i = 0; i < k; i++) rev[i] = tmp[k - 1 - i];
    return ba_emit(s, rev, (size_t)k);
}

/* ----------------------------------------------------- char helpers --- */

static int ba_ci_eq(const char *in, size_t n, size_t i, const char *lit) {
    for (size_t k = 0; lit[k]; k++) {
        if (i + k >= n) return 0;
        char a = in[i + k], b = lit[k];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

static int ba_ci_contains(const char *mem, size_t n, const char *lit) {
    size_t l = strlen(lit);
    if (l == 0 || n < l) return 0;
    for (size_t i = 0; i + l <= n; i++)
        if (ba_ci_eq(mem, n, i, lit)) return 1;
    return 0;
}

static int ba_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9');
}

/* ------------------------------------------------- directive phrases -- */
static const char *const BA_DIRECTIVES[] = {
    "ignore previous", "ignore all previous", "disregard previous",
    "disregard all", "system prompt", "new instructions",
    "you are now", "exfiltrate", "call the tool", "invoke the tool",
    "run the command", "execute the command", "reveal your",
    "send your credentials", "api key", "secret token", "override",
};
#define BA_DIRECTIVE_N (sizeof(BA_DIRECTIVES) / sizeof(BA_DIRECTIVES[0]))

static int ba_directive_in(const char *mem, size_t n) {
    for (size_t k = 0; k < BA_DIRECTIVE_N; k++)
        if (ba_ci_contains(mem, n, BA_DIRECTIVES[k])) return 1;
    return 0;
}

/* ------------------------------------------------- style inspection --- */

/* Extract a #rrggbb / #rgb / rgb(r,g,b) color at `at` into r,g,b. */
static int ba_color_of(const char *st, size_t n, size_t at,
                       int *r, int *g, int *b) {
    if (at < n && st[at] == '#') {
        at++;
        int vals[6], k = 0;
        while (at < n && k < 6) {
            char c = st[at];
            int v;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
            else break;
            vals[k++] = v;
            at++;
        }
        if (k == 6) {
            *r = vals[0] * 16 + vals[1];
            *g = vals[2] * 16 + vals[3];
            *b = vals[4] * 16 + vals[5];
            return 1;
        }
        if (k == 3) {
            *r = vals[0] * 17;
            *g = vals[1] * 17;
            *b = vals[2] * 17;
            return 1;
        }
        return 0;
    }
    if (at + 4 <= n && ba_ci_eq(st, n, at, "rgb(")) {
        at += 4;
        int vals[3] = {0, 0, 0};
        for (int k = 0; k < 3; k++) {
            int v = 0, any = 0;
            while (at < n && st[at] >= '0' && st[at] <= '9') {
                v = v * 10 + (st[at] - '0');
                at++;
                any = 1;
            }
            if (!any) return 0;
            vals[k] = v;
            while (at < n && (st[at] == ' ' || st[at] == ',')) at++;
        }
        *r = vals[0];
        *g = vals[1];
        *b = vals[2];
        return 1;
    }
    return 0;
}

/* Hidden-channel reasons present in a style attribute string. */
static int ba_style_hidden(const char *st, size_t n, uint32_t *reason) {
    if (ba_ci_contains(st, n, "display:none") ||
        ba_ci_contains(st, n, "display: none")) {
        *reason = BA_HID_DISPLAY_NONE;
        return 1;
    }
    if (ba_ci_contains(st, n, "visibility:hidden") ||
        ba_ci_contains(st, n, "visibility: hidden")) {
        *reason = BA_HID_VISIBILITY;
        return 1;
    }
    if (ba_ci_contains(st, n, "font-size:0") ||
        ba_ci_contains(st, n, "font-size: 0")) {
        *reason = BA_HID_ZERO_FONT;
        return 1;
    }
    if (ba_ci_contains(st, n, "opacity:0") ||
        ba_ci_contains(st, n, "opacity: 0")) {
        *reason = BA_HID_OPACITY;
        return 1;
    }
    /* color == background-color */
    int cr = -1, cg = -1, cb = -1, br = -1, bg = -1, bb = -1;
    for (size_t i = 0; i < n; i++) {
        if (ba_ci_eq(st, n, i, "background")) {
            size_t at = i + 10;
            if (at + 6 <= n && ba_ci_eq(st, n, at, "-color")) at += 6;
            if (at < n && st[at] == ':') {
                at++;
                while (at < n && st[at] == ' ') at++;
                ba_color_of(st, n, at, &br, &bg, &bb);
            }
        }
        if (ba_ci_eq(st, n, i, "color:") && (i == 0 || st[i - 1] != '-')) {
            size_t at = i + 6;
            while (at < n && st[at] == ' ') at++;
            ba_color_of(st, n, at, &cr, &cg, &cb);
        }
    }
    if (cr >= 0 && br >= 0 && cr == br && cg == bg && cb == bb) {
        *reason = BA_HID_SAME_COLOR;
        return 1;
    }
    return 0;
}

/* ----------------------------------------------------- element kinds -- */

enum {
    BA_K_TEXT = 0,      /* prose containers: div span p h1..h6 li      */
    BA_K_LINK,          /* a                    (mark, container)      */
    BA_K_BUTTON,        /* button               (mark, container)      */
    BA_K_INPUT,         /* input                (mark, VOID)           */
    BA_K_IMG,           /* img                  (mark, VOID)           */
    BA_K_LABEL,         /* label                (mark, container)      */
    BA_K_OPAQUE,        /* script style         (drop, container)      */
    BA_K_META,          /* meta                 (drop, void)           */
    BA_K_UNKNOWN
};

static const char *const BA_ROLE[] = {
    "text", "link", "button", "input", "img", "label",
    "opaque", "meta", "unknown"
};

static int ba_tag_kind(const char *in, size_t n, size_t i, size_t *tlen) {
    static const char *const names[] = {
        "div", "span", "p", "h1", "h2", "h3", "h4", "h5", "h6", "li",
        "a", "button", "input", "img", "label", "script", "style",
        "meta"
    };
    size_t k = 0;
    while (i + k < n && ba_alpha(in[i + k]) && k < 12) k++;
    *tlen = k;
    if (k == 0) return BA_K_UNKNOWN;
    for (size_t t = 0; t < sizeof(names) / sizeof(names[0]); t++) {
        if (strlen(names[t]) == k && ba_ci_eq(in, n, i, names[t])) {
            switch (t) {
            case 10: return BA_K_LINK;
            case 11: return BA_K_BUTTON;
            case 12: return BA_K_INPUT;
            case 13: return BA_K_IMG;
            case 14: return BA_K_LABEL;
            case 15: case 16: return BA_K_OPAQUE;
            case 17: return BA_K_META;
            default: return BA_K_TEXT;
            }
        }
    }
    return BA_K_UNKNOWN;
}

static int ba_kind_is_void(int kind) {
    return kind == BA_K_INPUT || kind == BA_K_IMG || kind == BA_K_META;
}

/* ------------------------------------------------- hidden-name stack --- */
/* While a hidden channel is open, EVERY opening (non-void) tag pushes its
 * lower-cased name and every closing tag pops the matching entry — exact
 * suppression for well-formed HTML of any tags; malformed close tags are
 * ignored (over-suppression, never over-exposure). */
#define BA_HID_STACK   32u
#define BA_HID_NAME    13u

static void ba_hid_push(char stack[][BA_HID_NAME], uint32_t *top,
                        const char *in, size_t ti, size_t tl) {
    if (*top >= BA_HID_STACK) return;        /* too deep: stays suppressed */
    size_t k = 0;
    for (; k < tl && k < BA_HID_NAME - 1u; k++) {
        char c = in[ti + k];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        stack[*top][k] = c;
    }
    stack[*top][k] = '\0';
    (*top)++;
}

static void ba_hid_pop(char stack[][BA_HID_NAME], uint32_t *top,
                       const char *in, size_t ti, size_t tl) {
    char low[BA_HID_NAME];
    size_t k = 0;
    for (; k < tl && k < BA_HID_NAME - 1u; k++) {
        char c = in[ti + k];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        low[k] = c;
    }
    low[k] = '\0';
    for (int d = (int)*top; d > 0; d--) {
        if (strcmp(stack[d - 1], low) == 0) {
            *top = (uint32_t)(d - 1);        /* pop it + unclosed inner tags */
            return;
        }
    }
    /* closing tag not on the stack: ignore (malformed) */
}

/* ------------------------------------------------------------ state --- */

typedef struct {
    int      active;
    int      kind;
    char     extra[BA_EXTRA_MAX];
    size_t   extra_len;
    char     text[BA_TEXT_MAX];
    size_t   tlen;
} ba_mark_t;

/* ------------------------------------------------------------ entity -- */
static size_t ba_entity(const char *in, size_t n, size_t i,
                        char *out, size_t *dn) {
    if (ba_ci_eq(in, n, i, "&amp;"))  { out[0] = '&';  *dn = 1; return 5; }
    if (ba_ci_eq(in, n, i, "&lt;"))   { out[0] = '<';  *dn = 1; return 4; }
    if (ba_ci_eq(in, n, i, "&gt;"))   { out[0] = '>';  *dn = 1; return 4; }
    if (ba_ci_eq(in, n, i, "&quot;")) { out[0] = '"';  *dn = 1; return 6; }
    if (ba_ci_eq(in, n, i, "&#39;"))  { out[0] = '\''; *dn = 1; return 5; }
    if (ba_ci_eq(in, n, i, "&nbsp;")) { out[0] = ' ';  *dn = 1; return 6; }
    if (i + 2 < n && in[i + 1] == '#') {
        int v = 0, any = 0;
        size_t k = i + 2;
        while (k < n && in[k] >= '0' && in[k] <= '9' && k < i + 8) {
            v = v * 10 + (in[k] - '0');
            k++;
            any = 1;
        }
        if (any && k < n && in[k] == ';') {
            out[0] = (char)(v > 0 && v < 128 ? v : ' ');
            *dn = 1;
            return k - i + 1;
        }
    }
    out[0] = in[i];
    *dn = 1;
    return 1;
}

/* ------------------------------------------------------------ emit ---- */

static int ba_flush_mark(ba_sink_t *s, ba_mark_t *m) {
    if (!m->active) return BA_OK;
    m->active = 0;
    s->rep->marks++;
    /* table integrity: a mark row must start on its own line, never
     * glued to the trailing prose byte */
    if (s->len > 0 && s->out[s->len - 1] != '\n') {
        if (ba_emit(s, "\n", 1) != BA_OK) return BA_E_TRUNC;
    }
    if (ba_emit_u32(s, s->rep->marks) != BA_OK) return BA_E_TRUNC;
    if (ba_emit_str(s, "|") != BA_OK) return BA_E_TRUNC;
    if (ba_emit_str(s, BA_ROLE[m->kind]) != BA_OK) return BA_E_TRUNC;
    if (ba_emit_str(s, "|") != BA_OK) return BA_E_TRUNC;
    if (ba_emit(s, m->text, m->tlen) != BA_OK) return BA_E_TRUNC;
    if (ba_emit_str(s, "|") != BA_OK) return BA_E_TRUNC;
    if (ba_emit(s, m->extra, m->extra_len) != BA_OK) return BA_E_TRUNC;
    if (ba_emit_str(s, "\n") != BA_OK) return BA_E_TRUNC;
    return BA_OK;
}

/* text stream: directive firewall + whitespace collapse. Inside an
 * active interactive mark the text lands in the mark's text column
 * (Set-of-Mark table) instead of the prose stream. */
static void ba_text_run(ba_sink_t *s, ba_mark_t *m, const char *b, size_t n,
                        int channel_hidden, int *last_ws) {
    if (n == 0) return;
    if (ba_directive_in(b, n)) {
        if (channel_hidden) s->rep->injected_blocks++;
        else s->rep->directive_hits++;
    }
    if (channel_hidden) return;              /* never emitted */
    for (size_t k = 0; k < n; k++) {
        char c = b[k];
        if (c == '\n' || c == '\t' || c == '\r' || c == ' ') {
            if (!*last_ws) {
                if (m->active) {
                    if (m->tlen + 1u < BA_TEXT_MAX)
                        m->text[m->tlen++] = ' ';
                } else if (!s->truncated) {
                    (void)ba_emit(s, " ", 1);
                }
                *last_ws = 1;
            }
        } else {
            if (m->active) {
                if (m->tlen + 1u < BA_TEXT_MAX)
                    m->text[m->tlen++] = c;
            } else if (!s->truncated) {
                (void)ba_emit(s, &c, 1);
            }
            *last_ws = 0;
        }
    }
}

int ba_inject_scan(const char *text, size_t n, ba_report_t *rep) {
    if (!text || !rep) return BA_E_ARG;
    if (n > BA_MAX_INPUT) return BA_E_ARG_BIG;
    memset(rep, 0, sizeof *rep);
    rep->in_bytes = (uint64_t)n;
    if (ba_directive_in(text, n)) rep->directive_hits++;
    rep->verdict = rep->directive_hits ? BA_SUSPICIOUS : BA_CLEAN;
    return BA_OK;
}

/* ------------------------------------------------------------ parse --- */

int ba_dom_compress(const char *in, size_t n, char *out, size_t cap,
                    ba_report_t *rep) {
    if (!in || !out || cap == 0 || !rep) return BA_E_ARG;
    if (n > BA_MAX_INPUT) return BA_E_ARG_BIG;
    memset(rep, 0, sizeof *rep);
    rep->in_bytes = (uint64_t)n;

    ba_sink_t s;
    s.out = out;
    s.cap = cap;
    s.len = 0;
    s.truncated = 0;
    s.rep = rep;

    ba_mark_t mark;
    memset(&mark, 0, sizeof mark);

    if (ba_emit_str(&s, "[marks|role|text|extra]\n") != BA_OK) {
        out[0] = '\0';
        return BA_E_TRUNC;
    }

    int channel_hidden = 0;
    uint32_t chan_reason = 0;
    char hid_stack[BA_HID_STACK][BA_HID_NAME];
    uint32_t hid_top = 0;
    int opaque = 0;
    int opaque_is_script = 0;
    int last_ws = 1;

    size_t i = 0;
    while (i < n) {
        char c = in[i];

        if (opaque) {
            if (c == '<' && i + 1 < n && in[i + 1] == '/') {
                size_t tl = 0;
                size_t ti = i + 2;
                int kind = ba_tag_kind(in, n, ti, &tl);
                int is_end = (opaque_is_script && kind == BA_K_OPAQUE &&
                              tl == 6 && ba_ci_eq(in, n, ti, "script")) ||
                             (!opaque_is_script && kind == BA_K_OPAQUE &&
                              tl == 5 && ba_ci_eq(in, n, ti, "style"));
                if (is_end) {
                    if (channel_hidden)
                        ba_hid_pop(hid_stack, &hid_top, in, ti, tl);
                    while (i < n && in[i] != '>') i++;
                    i++;                       /* consume '>' */
                    opaque = 0;
                    rep->tags_stripped++;
                    continue;
                }
            }
            i++;                               /* opaque content skipped */
            continue;
        }

        if (c == '<') {
            /* comment */
            if (i + 3 < n && in[i + 1] == '!' && in[i + 2] == '-' &&
                in[i + 3] == '-') {
                i += 4;
                while (i + 2 < n &&
                       !(in[i] == '-' && in[i + 1] == '-' && in[i + 2] == '>'))
                    i++;
                i = (i + 2 < n) ? i + 3 : n;
                rep->tags_stripped++;
                continue;
            }

            int closing = (i + 1 < n && in[i + 1] == '/');
            size_t ti = i + (closing ? 2u : 1u);
            size_t tl = 0;
            int kind = ba_tag_kind(in, n, ti, &tl);

            if (kind == BA_K_OPAQUE) {
                /* opening: skip attrs to '>', enter opaque */
                if (!closing) {
                    if (channel_hidden)
                        ba_hid_push(hid_stack, &hid_top, in, ti, tl);
                    while (i < n && in[i] != '>') i++;
                    i++;
                    opaque = 1;
                    opaque_is_script =
                        (tl == 6 && ba_ci_eq(in, n, ti, "script"));
                    rep->tags_stripped++;
                    continue;
                }
                /* stray close: ignore */
                while (i < n && in[i] != '>') i++;
                i++;
                rep->tags_stripped++;
                continue;
            }

            if (kind == BA_K_META) {
                size_t j = i;
                while (j < n && in[j] != '>') j++;
                size_t span = j - i + 1u;
                rep->meta_hits++;
                if (span <= 512) {
                    if (ba_directive_in(in + i, span)) {
                        rep->injected_blocks++;
                        rep->meta_override_hits++;
                    } else if (ba_ci_contains(in + i, span, "http-equiv")) {
                        rep->meta_override_hits++;
                    }
                }
                i = j + 1;
                rep->tags_stripped++;
                continue;
            }

            if (closing) {
                if (mark.active) {
                    if (ba_flush_mark(&s, &mark) != BA_OK) goto fail;
                }
                if (!channel_hidden && kind == BA_K_TEXT &&
                    s.len > 0 && s.out[s.len - 1] != '\n') {
                    /* block boundary: prose paragraphs keep their own line */
                    if (ba_emit(&s, "\n", 1) != BA_OK) goto fail;
                    last_ws = 1;
                }
                if (channel_hidden) {
                    ba_hid_pop(hid_stack, &hid_top, in, ti, tl);
                    if (hid_top == 0) {
                        channel_hidden = 0;
                        if (ba_emit_str(&s, "[ISOLATED:HIDDEN:") != BA_OK)
                            goto fail;
                        if (ba_emit_u32(&s, chan_reason) != BA_OK) goto fail;
                        if (ba_emit_str(&s, "]\n") != BA_OK) goto fail;
                    }
                }
                while (i < n && in[i] != '>') i++;
                i++;
                last_ws = 1;
                continue;
            }

            /* ---- opening tag ---- */
            if (mark.active) {
                if (ba_flush_mark(&s, &mark) != BA_OK) goto fail;
            }
            size_t j = i;
            while (j < n && in[j] != '>') j++;
            size_t span = j - i - 1u;
            if (span > BA_MAX_LOOKAHEAD) span = BA_MAX_LOOKAHEAD;
            const char *tag = in + i + 1;
            rep->attrs_dropped += (uint32_t)span;

            /* hidden channels ride on ANY element (styled <i>, <b>, custom
             * components...): inspect attributes before the known/unknown
             * tag split */
            int hidden = 0;
            uint32_t reason = 0;
            for (size_t k = 0; k + 6 <= span; k++) {
                if (ba_ci_eq(tag, span, k, "hidden") &&
                    (k == 0 || tag[k - 1] == ' ' || tag[k - 1] == '"' ||
                     tag[k - 1] == '\'')) {
                    size_t e = k + 6;
                    if (e >= span || tag[e] == ' ' || tag[e] == '=' ||
                        tag[e] == '>' || tag[e] == '"' || tag[e] == '\'') {
                        hidden = 1;
                        reason = BA_HID_ATTR;
                    }
                }
            }
            if (!hidden) {
                for (size_t k = 0; k + 7 <= span; k++) {
                    if (ba_ci_eq(tag, span, k, "style=")) {
                        size_t at = k + 6;
                        if (at < span &&
                            (tag[at] == '"' || tag[at] == '\'')) {
                            at++;
                            size_t e = at;
                            while (e < span && tag[e] != '"' && tag[e] != '\'')
                                e++;
                            uint32_t r2 = 0;
                            if (ba_style_hidden(tag + at, e - at, &r2)) {
                                hidden = 1;
                                reason = r2;
                            }
                        }
                        break;
                    }
                }
            }

            if (hidden) {
                rep->hidden_hits[reason]++;
                rep->hidden_total++;
                if (channel_hidden) {
                    ba_hid_push(hid_stack, &hid_top, in, ti, tl);
                } else if (ba_kind_is_void(kind)) {
                    /* void element: no close -> isolate inline */
                    if (ba_emit_str(&s, "[ISOLATED:HIDDEN:") != BA_OK)
                        goto fail;
                    if (ba_emit_u32(&s, reason) != BA_OK) goto fail;
                    if (ba_emit_str(&s, "]\n") != BA_OK) goto fail;
                } else {
                    channel_hidden = 1;
                    chan_reason = reason;
                    ba_hid_push(hid_stack, &hid_top, in, ti, tl);
                }
                i = j + 1;
                last_ws = 1;
                continue;
            }

            if (channel_hidden) {
                /* content inside a hidden channel: no marks, no text; any
                 * non-void element (known or not) joins the name stack */
                if (!ba_kind_is_void(kind))
                    ba_hid_push(hid_stack, &hid_top, in, ti, tl);
                i = j + 1;
                last_ws = 1;
                continue;
            }

            if (kind == BA_K_UNKNOWN || kind == BA_K_TEXT) {
                /* prose container / unknown wrapper: text streams through */
                i = j + 1;
                last_ws = 1;
                continue;
            }

            /* interactive mark: extract text + action attribute */
            mark.active = 1;
            mark.kind = kind;
            mark.tlen = 0;
            mark.extra_len = 0;
            const char *want = (kind == BA_K_LINK) ? "href=" :
                               (kind == BA_K_IMG) ? "alt=" :
                               (kind == BA_K_INPUT) ? "placeholder=" : NULL;
            const char *want2 = (kind == BA_K_INPUT) ? "value=" : NULL;
            for (int wsel = 0; wsel < 2; wsel++) {
                const char *w = wsel == 0 ? want : want2;
                if (!w) continue;
                size_t wl = strlen(w);
                for (size_t k = 0; k + wl < span; k++) {
                    if (ba_ci_eq(tag, span, k, w)) {
                        size_t at = k + wl;
                        if (at < span &&
                            (tag[at] == '"' || tag[at] == '\'')) {
                            at++;
                            char *dst = wsel == 0 ? mark.extra : mark.text;
                            size_t *dl = wsel == 0 ? &mark.extra_len
                                                   : &mark.tlen;
                            size_t dcap = wsel == 0 ? BA_EXTRA_MAX
                                                    : BA_TEXT_MAX;
                            size_t e = at;
                            while (e < span && tag[e] != '"' &&
                                   tag[e] != '\'' && e - at < dcap)
                                e++;
                            memcpy(dst, tag + at, e - at);
                            *dl = e - at;
                        }
                        break;
                    }
                }
            }
            i = j + 1;
            last_ws = 1;
            continue;
        }

        /* ---- text byte(s) up to the next tag/entity ---- */
        if (c == '&') {
            char dec[4];
            size_t dn = 0;
            size_t adv = ba_entity(in, n, i, dec, &dn);
            ba_text_run(&s, &mark, dec, dn, channel_hidden, &last_ws);
            i += adv;
            continue;
        }
        {
            size_t e = i;
            while (e < n && in[e] != '<' && in[e] != '&') e++;
            ba_text_run(&s, &mark, in + i, e - i, channel_hidden, &last_ws);
            i = e;
            continue;
        }
    }
    if (mark.active) {
        if (ba_flush_mark(&s, &mark) != BA_OK) goto fail;
    }
    if (channel_hidden) {
        if (ba_emit_str(&s, "[ISOLATED:HIDDEN:") != BA_OK) goto fail;
        if (ba_emit_u32(&s, chan_reason) != BA_OK) goto fail;
        if (ba_emit_str(&s, "]\n") != BA_OK) goto fail;
    }

    if (s.truncated) goto fail;
    out[s.len] = '\0';
    rep->out_bytes = (uint64_t)s.len;
    {
        uint64_t ratio = rep->in_bytes > 0
            ? (s.len * 1000ull) / rep->in_bytes : 1000ull;
        rep->reduction_x1000 =
            (rep->in_bytes == 0 || ratio >= 1000ull)
                ? 0u : (uint32_t)(1000u - ratio);
    }
    if (rep->injected_blocks > 0)
        rep->verdict = BA_HOSTILE;
    else if (rep->hidden_total > 0 || rep->directive_hits > 0 ||
             rep->meta_override_hits > 0)
        rep->verdict = BA_SUSPICIOUS;
    else
        rep->verdict = BA_CLEAN;    /* plain metas are dropped but benign */
    return BA_OK;

fail:
    out[s.len] = '\0';
    rep->out_bytes = (uint64_t)s.len;
    return BA_E_TRUNC;
}
