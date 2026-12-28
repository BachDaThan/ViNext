/*
 * ViNext v12.0 — multiverse_law implementation. See multiverse_law.h.
 * Reuses core/smt.c (dl + bv dual theory) and security/pq_sig.c
 * (SLH-DSA-SHAKE-128f). 0 malloc; parser works on a cursor, no copies
 * of the source text.
 */
#include "multiverse_law.h"
#include "smt.h"
#include "../security/ct.h"

#include <string.h>

/* --------------------------------------------------------------- parser - */

typedef struct {
    const char *p;
    const char *base;
} ml_cursor_t;

static void ml_skip_ws_comments(ml_cursor_t *c) {
    for (;;) {
        char ch = *c->p;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') { c->p++; continue; }
        if (ch == '/' && c->p[1] == '/') {
            while (*c->p && *c->p != '\n') c->p++;
            continue;
        }
        break;
    }
}

static int ml_is_alpha(char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
}
static int ml_is_digit(char ch) { return ch >= '0' && ch <= '9'; }

static int ml_parse_ident(ml_cursor_t *c, char *out, size_t cap) {
    ml_skip_ws_comments(c);
    size_t n = 0;
    if (!ml_is_alpha(*c->p)) return -1;
    while (ml_is_alpha(*c->p) || ml_is_digit(*c->p)) {
        if (n + 1u < cap) out[n] = *c->p;
        n++;
        c->p++;
    }
    if (n == 0 || n >= cap) return -1;
    out[n] = '\0';
    return 0;
}

static int ml_parse_int(ml_cursor_t *c, int64_t *out) {
    ml_skip_ws_comments(c);
    int neg = 0;
    if (*c->p == '-') { neg = 1; c->p++; }
    else if (*c->p == '+') { c->p++; }
    if (!ml_is_digit(*c->p)) return -1;
    int64_t v = 0;
    while (ml_is_digit(*c->p)) {
        v = v * 10 + (*c->p - '0');
        c->p++;
    }
    *out = neg ? -v : v;
    return 0;
}

static int ml_expect_char(ml_cursor_t *c, char ch) {
    ml_skip_ws_comments(c);
    if (*c->p != ch) return -1;
    c->p++;
    return 0;
}

static int ml_parse_op(ml_cursor_t *c, uint8_t *op) {
    ml_skip_ws_comments(c);
    char a = c->p[0], b = c->p[1];
    if (a == '<' && b == '=') { *op = ML_OP_LE; c->p += 2; return 0; }
    if (a == '>' && b == '=') { *op = ML_OP_GE; c->p += 2; return 0; }
    if (a == '=' && b == '=') { *op = ML_OP_EQ; c->p += 2; return 0; }
    if (a == '<') { *op = ML_OP_LT; c->p += 1; return 0; }
    if (a == '>') { *op = ML_OP_GT; c->p += 1; return 0; }
    return -1;
}

static int ml_find_var(const ml_world_t *w, const char *name) {
    for (uint32_t i = 0; i < w->n_vars; i++)
        if (strcmp(w->var_names[i], name) == 0) return (int)i;
    return -1;
}

int ml_parse_world(const char *text, ml_world_t *w, size_t *err_off) {
    if (!text || !w) return ML_PARSE_ARG;
    memset(w, 0, sizeof(*w));
    ml_cursor_t c;
    c.p = text;
    c.base = text;
    char ident[ML_NAME_LEN];
    int rc = ML_PARSE_SYNTAX;
#define ML_FAIL(code) do { if (err_off) *err_off = (size_t)(c.p - c.base); return (code); } while (0)
    if (ml_parse_ident(&c, ident, sizeof(ident)) != 0) ML_FAIL(rc);
    if (strcmp(ident, "world") != 0) ML_FAIL(rc);
    if (ml_parse_ident(&c, w->name, sizeof(w->name)) != 0) ML_FAIL(rc);
    if (ml_expect_char(&c, '{') != 0) ML_FAIL(rc);
    for (;;) {
        ml_skip_ws_comments(&c);
        if (*c.p == '\0') ML_FAIL(rc);
        if (*c.p == '}') { c.p++; break; }
        if (*c.p == '@') {
            c.p++;
            if (ml_parse_ident(&c, ident, sizeof(ident)) != 0) ML_FAIL(rc);
            int is_ensure = 0, is_once = 0;
            if (strcmp(ident, "require") == 0) { }
            else if (strcmp(ident, "require_once") == 0) { is_once = 1; }
            else if (strcmp(ident, "ensure") == 0) { is_ensure = 1; }
            else ML_FAIL(rc);
            if (w->n_rules >= ML_MAX_RULES) ML_FAIL(ML_PARSE_FULL);
            ml_rule_t *r = &w->rules[w->n_rules];
            memset(r, 0, sizeof(*r));
            r->is_ensure = (uint8_t)is_ensure;
            r->is_once = (uint8_t)is_once;
            if (ml_parse_ident(&c, ident, sizeof(ident)) != 0) ML_FAIL(rc);
            int va = ml_find_var(w, ident);
            if (va < 0) ML_FAIL(ML_PARSE_VAR);
            r->var_a = (int8_t)va;
            if (ml_parse_op(&c, &r->op) != 0) ML_FAIL(rc);
            ml_skip_ws_comments(&c);
            if (ml_is_alpha(*c.p)) {
                if (ml_parse_ident(&c, ident, sizeof(ident)) != 0) ML_FAIL(rc);
                int vb = ml_find_var(w, ident);
                if (vb < 0) ML_FAIL(ML_PARSE_VAR);
                r->var_b = (int8_t)vb;
                r->c = 0;
                ml_skip_ws_comments(&c);
                if (*c.p == '+' || *c.p == '-') {
                    int sgn = (*c.p == '-') ? -1 : 1;
                    c.p++;
                    int64_t k = 0;
                    if (ml_parse_int(&c, &k) != 0) ML_FAIL(rc);
                    r->c = sgn * k;
                }
            } else {
                int64_t k = 0;
                if (ml_parse_int(&c, &k) != 0) ML_FAIL(rc);
                r->var_b = -1;
                r->c = k;
            }
            w->n_rules++;
            continue;
        }
        /* var declaration: var <id> : [lo, hi] */
        if (ml_parse_ident(&c, ident, sizeof(ident)) != 0) ML_FAIL(rc);
        if (strcmp(ident, "var") != 0) ML_FAIL(rc);
        if (w->n_vars >= ML_MAX_VARS) ML_FAIL(ML_PARSE_FULL);
        char vname[ML_NAME_LEN];
        if (ml_parse_ident(&c, vname, sizeof(vname)) != 0) ML_FAIL(rc);
        if (ml_find_var(w, vname) >= 0) ML_FAIL(ML_PARSE_VAR);
        if (ml_expect_char(&c, ':') != 0) ML_FAIL(rc);
        if (ml_expect_char(&c, '[') != 0) ML_FAIL(rc);
        int64_t lo = 0, hi = 0;
        if (ml_parse_int(&c, &lo) != 0) ML_FAIL(rc);
        if (ml_expect_char(&c, ',') != 0) ML_FAIL(rc);
        if (ml_parse_int(&c, &hi) != 0) ML_FAIL(rc);
        if (ml_expect_char(&c, ']') != 0) ML_FAIL(rc);
        if (lo > hi) ML_FAIL(rc);
        uint32_t vi = w->n_vars++;
        memcpy(w->var_names[vi], vname, ML_NAME_LEN);
        w->lo[vi] = lo;
        w->hi[vi] = hi;
    }
    ml_skip_ws_comments(&c);
    if (*c.p != '\0') ML_FAIL(rc);
    ml_world_digest(w, w->law_digest);
    return ML_PARSE_OK;
#undef ML_FAIL
}

static void ml_put_le64(uint8_t *p, uint64_t v) {
    for (int b = 0; b < 8; b++) p[b] = (uint8_t)(v >> (8 * b));
}

void ml_world_digest(const ml_world_t *w, uint8_t out[32]) {
    if (!w || !out) return;
    /* Canonical fixed-layout encoding (no padding bytes are hashed). */
    uint8_t buf[64 + ML_MAX_VARS * (ML_NAME_LEN + 16)
              + ML_MAX_RULES * 24];
    size_t off = 0;
    memcpy(buf + off, "MLW1", 4); off += 4;
    size_t nl = strlen(w->name);
    if (nl > ML_NAME_LEN - 1u) nl = ML_NAME_LEN - 1u;
    memcpy(buf + off, w->name, nl); off += nl;
    buf[off++] = 0;
    buf[off++] = w->n_vars;
    for (uint32_t i = 0; i < w->n_vars; i++) {
        size_t vl = strlen(w->var_names[i]);
        if (vl > ML_NAME_LEN - 1u) vl = ML_NAME_LEN - 1u;
        memcpy(buf + off, w->var_names[i], vl); off += vl;
        buf[off++] = 0;
        ml_put_le64(buf + off, (uint64_t)w->lo[i]); off += 8;
        ml_put_le64(buf + off, (uint64_t)w->hi[i]); off += 8;
    }
    uint32_t nr = w->n_rules;
    buf[off++] = (uint8_t)(nr & 0xffu);
    buf[off++] = (uint8_t)((nr >> 8) & 0xffu);
    for (uint32_t i = 0; i < nr; i++) {
        const ml_rule_t *r = &w->rules[i];
        buf[off++] = r->is_ensure;
        buf[off++] = r->is_once;
        buf[off++] = r->op;
        buf[off++] = (uint8_t)(r->var_a + 1);
        buf[off++] = (uint8_t)(r->var_b + 1);
        ml_put_le64(buf + off, (uint64_t)r->c); off += 8;
    }
    sha3_256(buf, off, out);
    ct_memzero(buf, off);
}

/* ------------------------------------------------------------ checking -- */

/* Translate one rule into its <= carrier constraint(s): x_u - x_v <= c
 * with solver indices (var+1; anchor = 0). Constant form uses v = anchor
 * so x_a - 0 <= c (for <=) handled by callers via direction flags:
 * returns count of constraints written into (u,v,c) triples; eq gives 2. */
static int ml_rule_to_diffs(const ml_rule_t *r, int *uu, int *vv, int64_t *cc,
                            int cap) {
    int a = (int)r->var_a + 1;
    int b = (r->var_b >= 0) ? (int)r->var_b + 1 : 0;
    int64_t c = r->c;
    int n = 0;
    switch (r->op) {
    case ML_OP_LE:
        if (n < cap) { uu[n] = a; vv[n] = b; cc[n] = c; n++; }
        break;
    case ML_OP_LT:
        if (n < cap) { uu[n] = a; vv[n] = b; cc[n] = c - 1; n++; }
        break;
    case ML_OP_GE:   /* a >= b + c  ==  b - a <= -c */
        if (n < cap) { uu[n] = b; vv[n] = a; cc[n] = -c; n++; }
        break;
    case ML_OP_GT:
        if (n < cap) { uu[n] = b; vv[n] = a; cc[n] = -c - 1; n++; }
        break;
    case ML_OP_EQ:
        if (n < cap) { uu[n] = a; vv[n] = b; cc[n] = c; n++; }
        if (n < cap) { uu[n] = b; vv[n] = a; cc[n] = -c; n++; }
        break;
    default:
        break;
    }
    return n;
}

static void ml_build_require_solver(const ml_world_t *w, dl_solver_t *dl) {
    dl_init(dl, (int)w->n_vars + 1);
    for (uint32_t i = 0; i < w->n_vars; i++) {
        int xi = (int)i + 1;
        (void)dl_add_le(dl, xi, w->hi[i]);          /* x_i - 0 <= hi    */
        (void)dl_add_ge(dl, xi, w->lo[i]);          /* 0 - x_i <= -lo   */
    }
    for (uint32_t i = 0; i < w->n_rules; i++) {
        const ml_rule_t *r = &w->rules[i];
        if (r->is_ensure || r->is_once) continue;
        int uu[2], vv[2];
        int64_t cc[2];
        int n = ml_rule_to_diffs(r, uu, vv, cc, 2);
        for (int k = 0; k < n; k++) (void)dl_add_diff(dl, uu[k], vv[k], cc[k]);
    }
}

int ml_check_require(const ml_world_t *w) {
    if (!w) return 0;
    dl_solver_t dl;
    ml_build_require_solver(w, &dl);
    return dl_check_sat(&dl);
}

ml_verdict_t ml_verify_world(const ml_world_t *w) {
    ml_verdict_t v;
    v.require_sat = 0;
    v.ensure_ok = 0;
    v.n_ensure_failed = 0;
    if (!w) return v;
    dl_solver_t dl;
    ml_build_require_solver(w, &dl);
    v.require_sat = dl_check_sat(&dl);
    if (!v.require_sat) { v.ensure_ok = 0; return v; }
    int ok = 1;
    for (uint32_t i = 0; i < w->n_rules; i++) {
        const ml_rule_t *r = &w->rules[i];
        if (!r->is_ensure) continue;
        int uu[2], vv[2];
        int64_t cc[2];
        int n = ml_rule_to_diffs(r, uu, vv, cc, 2);
        for (int k = 0; k < n; k++) {
            dl_dual_t d = dl_dual_theory_check(&dl, uu[k], vv[k], cc[k]);
            if (d.verdict != 2) { ok = 0; v.n_ensure_failed++; break; }
        }
    }
    v.ensure_ok = ok;
    return v;
}

static int ml_eval_rule(const ml_rule_t *r, const int64_t *vals) {
    int64_t lhs = vals[r->var_a];
    int64_t rhs = (r->var_b >= 0) ? vals[r->var_b] + r->c : r->c;
    switch (r->op) {
    case ML_OP_LE: return lhs <= rhs;
    case ML_OP_LT: return lhs < rhs;
    case ML_OP_EQ: return lhs == rhs;
    case ML_OP_GE: return lhs >= rhs;
    case ML_OP_GT: return lhs > rhs;
    default: return 0;
    }
}

int32_t ml_risk_score(const ml_world_t *w, const int64_t *proposal,
                      uint32_t *violated) {
    if (!w || !proposal) return 32767;
    uint32_t bad = 0, total = 0;
    for (uint32_t i = 0; i < w->n_vars; i++) {
        total++;
        if (proposal[i] < w->lo[i] || proposal[i] > w->hi[i]) bad++;
    }
    for (uint32_t i = 0; i < w->n_rules; i++) {
        total++;
        if (!ml_eval_rule(&w->rules[i], proposal)) bad++;
    }
    if (violated) *violated = bad;
    if (total == 0) return 0;
    return (int32_t)(((uint64_t)bad * 32767u) / total);
}

int32_t ml_crc_calibrate(const int32_t *scores_q15, size_t n,
                         int32_t alpha_q15) {
    if (!scores_q15 || n == 0) return 32767;
    if (alpha_q15 < 0) alpha_q15 = 0;
    if (alpha_q15 > 32767) alpha_q15 = 32767;
    /* k = ceil((n+1)(1-alpha)); alpha as Q15 fraction. */
    uint64_t num = (uint64_t)(n + 1u) * (uint64_t)(32767 - alpha_q15);
    uint64_t k = (num + 32766u) / 32767u;
    if (k < 1u) k = 1u;
    if (k > n) k = n;
    /* Insertion-sorted copy: n is bounded by the caller's calibration set;
     * cap the stack copy at 1024 entries (documented bound). */
    int32_t buf[1024];
    size_t m = n < 1024u ? n : 1024u;
    if (k > m) k = m;
    memcpy(buf, scores_q15, m * sizeof(int32_t));
    for (size_t i = 1; i < m; i++) {
        int32_t key = buf[i];
        size_t j = i;
        while (j > 0 && buf[j - 1u] > key) { buf[j] = buf[j - 1u]; j--; }
        buf[j] = key;
    }
    return buf[k - 1u];
}

int ml_gate(const ml_world_t *w, const int64_t *proposal,
            int32_t threshold_q15, int32_t *score_out) {
    if (!w || !proposal) return ML_GATE_DENY_INCONSISTENT;
    ml_verdict_t v = ml_verify_world(w);
    int32_t score = ml_risk_score(w, proposal, NULL);
    if (score_out) *score_out = score;
    if (!v.require_sat || !v.ensure_ok) return ML_GATE_DENY_INCONSISTENT;
    if (score > threshold_q15) return ML_GATE_DENY_RISK;
    return ML_GATE_ALLOW;
}

int ml_check_trace(const ml_world_t *w, const int64_t *ticks,
                   uint32_t n_ticks) {
    if (!w || !ticks || n_ticks == 0) return 0;
    uint32_t nv = w->n_vars;
    for (uint32_t i = 0; i < w->n_rules; i++) {
        const ml_rule_t *r = &w->rules[i];
        if (r->is_ensure) continue;
        if (r->is_once) {
            int seen = 0;
            for (uint32_t t = 0; t < n_ticks; t++)
                if (ml_eval_rule(r, ticks + (size_t)t * nv)) { seen = 1; break; }
            if (!seen) return 0;
        } else {
            for (uint32_t t = 0; t < n_ticks; t++)
                if (!ml_eval_rule(r, ticks + (size_t)t * nv)) return 0;
        }
    }
    for (uint32_t t = 0; t < n_ticks; t++) {
        const int64_t *vals = ticks + (size_t)t * nv;
        for (uint32_t i = 0; i < nv; i++)
            if (vals[i] < w->lo[i] || vals[i] > w->hi[i]) return 0;
    }
    return 1;
}

/* ----------------------------------------------------------------- GWP -- */

size_t ml_gwp_encode(const ml_world_t *w, const uint8_t *payload,
                     size_t len, uint64_t seq, uint8_t *out, size_t cap) {
    if (!w || !out) return 0;
    if (len > 0 && !payload) return 0;
    size_t need = ML_GWP_HDR_BYTES + len;
    if (cap < need) return 0;
    memcpy(out, "GWP1", 4);
    out[4] = 1u;
    memcpy(out + 5, w->law_digest, 32);
    ml_put_le64(out + 37, seq);
    uint32_t L = (uint32_t)len;
    out[45] = (uint8_t)L;
    out[46] = (uint8_t)(L >> 8);
    out[47] = (uint8_t)(L >> 16);
    out[48] = (uint8_t)(L >> 24);
    if (len > 0) memcpy(out + ML_GWP_HDR_BYTES, payload, len);
    return need;
}

int ml_gwp_sign(const slh_sk_t *sk, const uint8_t *pkt, size_t len,
                slh_sig_t *sig) {
    if (!sk || !pkt || !sig) return -1;
    return slh_sign(sk, NULL, pkt, len, sig);
}

int ml_gwp_verify(const slh_pk_t *pk, const uint8_t *pkt, size_t len,
                  const slh_sig_t *sig) {
    if (!pk || !pkt || !sig) return -1;
    return slh_verify(pk, pkt, len, sig);
}

int ml_gwp_check_header(const ml_world_t *w, const uint8_t *pkt, size_t len) {
    if (!w || !pkt || len < ML_GWP_HDR_BYTES) return -1;
    if (memcmp(pkt, "GWP1", 4) != 0) return -1;
    if (pkt[4] != 1u) return -1;
    if (memcmp(pkt + 5, w->law_digest, 32) != 0) return -1;
    uint32_t L = (uint32_t)pkt[45] | ((uint32_t)pkt[46] << 8)
               | ((uint32_t)pkt[47] << 16) | ((uint32_t)pkt[48] << 24);
    if ((size_t)L + ML_GWP_HDR_BYTES != len) return -1;
    return 0;
}
