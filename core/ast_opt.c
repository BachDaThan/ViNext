#define _POSIX_C_SOURCE 200809L
#include "ast_opt.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "egraph.h"

/* ------------------------------------------------------------------ */
/* rule registry                                                       */

static ao_rule_stat_t g_rules[AO_RULES] = {
    { "R1", "X 0 +  -> X",      0, 0, 0, 0 },
    { "R2", "0 X +  -> X",      0, 0, 0, 0 },
    { "R3", "X 0 -  -> X",      0, 0, 0, 0 },
    { "R4", "X 1 *  -> X",      0, 0, 0, 0 },
    { "R5", "1 X *  -> X",      0, 0, 0, 0 },
    { "R6", "X 0 *  -> 0",      0, 0, 0, 0 },
    { "R7", "0 X *  -> 0",      0, 0, 0, 0 },
    { "R8", "X X -  -> 0",      0, 0, 0, 0 },
    { "R9", "k1 k2 op -> k",    0, 0, 0, 0 },
};

static ao_run_stats_t g_stats;

const ao_rule_stat_t *ao_rules(int *count) {
    if (count) *count = AO_RULES;
    return g_rules;
}

void ao_reset_stats(void) {
    memset(&g_stats, 0, sizeof g_stats);
    for (int i = 0; i < AO_RULES; i++) g_rules[i].fired = g_rules[i].proved_num =
        g_rules[i].proved_eg = g_rules[i].rejected = 0;
}

void ao_get_stats(ao_run_stats_t *out) {
    if (out) *out = g_stats;
}

/* ------------------------------------------------------------------ */
/* parse / format                                                      */

static int parse_num(const char *s, int64_t *v) {
    char *end = NULL;
    long long x = strtoll(s, &end, 10);
    if (end == s || *end != '\0') return 0;
    *v = (int64_t)x;
    return 1;
}

int ao_parse(const char *rpn, ao_expr_t *out) {
    if (!rpn || !out) return 0;
    out->n = 0;
    const char *p = rpn;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n') p++;
        if (!*p) break;
        char buf[AO_TOK_LEN];
        int i = 0;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') {
            if (i >= AO_TOK_LEN - 1) return 0;
            buf[i++] = *p++;
        }
        buf[i] = '\0';
        if (out->n >= AO_MAX_TOKS) return 0;
        ao_tok_t *t = &out->t[out->n];
        memset(t, 0, sizeof *t);
        memcpy(t->text, buf, (size_t)i + 1);
        int64_t v;
        if (parse_num(buf, &v)) { t->is_num = 1; t->val = v; }
        out->n++;
    }
    return out->n > 0;
}

int ao_format(const ao_expr_t *e, char *buf, size_t cap) {
    if (!e || !buf || cap == 0) return 0;
    size_t used = 0;
    buf[0] = '\0';
    for (int i = 0; i < e->n; i++) {
        int w = snprintf(buf + used, cap - used, "%s%s",
                         i ? " " : "", e->t[i].text);
        if (w < 0 || (size_t)w >= cap - used) { buf[used] = '\0'; return (int)used; }
        used += (size_t)w;
    }
    return (int)used;
}

/* shunting-yard for simple infix: + - * /, parens, literals/vars */
int ao_parse_infix(const char *s, ao_expr_t *out) {
    if (!s || !out) return 0;
    out->n = 0;
    ao_tok_t ops[AO_MAX_TOKS];
    int nops = 0;
    const char *p = s;
    int expect_operand = 1;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (*p == '(') {
            if (nops >= AO_MAX_TOKS) return 0;
            memset(&ops[nops], 0, sizeof ops[nops]);
            strcpy(ops[nops++].text, "(");
            p++; expect_operand = 1;
        } else if (*p == ')') {
            int found = 0;
            while (nops > 0) {
                ao_tok_t t = ops[--nops];
                if (strcmp(t.text, "(") == 0) { found = 1; break; }
                if (out->n >= AO_MAX_TOKS) return 0;
                out->t[out->n++] = t;
            }
            if (!found) return 0;
            p++;
            expect_operand = 0;
        } else if (strchr("+-*/", *p)) {
            /* unary minus on a literal: fold into the number itself */
            if (*p == '-' && expect_operand && isdigit((unsigned char)p[1])) {
                const char *q = p + 1;
                char num[AO_TOK_LEN];
                int i = 0;
                num[i++] = '-';
                while (isdigit((unsigned char)*q) && i < AO_TOK_LEN - 1) num[i++] = *q++;
                num[i] = '\0';
                if (out->n >= AO_MAX_TOKS) return 0;
                ao_tok_t *t = &out->t[out->n++];
                memset(t, 0, sizeof *t);
                memcpy(t->text, num, (size_t)i + 1);
                t->is_num = 1;
                t->val = strtoll(num, NULL, 10);
                p = q;
                expect_operand = 0;
                continue;
            }
            int prec = (*p == '+' || *p == '-') ? 1 : 2;
            while (nops > 0 && strcmp(ops[nops - 1].text, "(") != 0) {
                const char *top = ops[nops - 1].text;
                int tp = (top[1] == '\0' && strchr("+-", top[0])) ? 1 :
                         (top[1] == '\0' && strchr("*/", top[0])) ? 2 : -1;
                if (tp < prec || (tp == prec && 0)) break;
                if (out->n >= AO_MAX_TOKS) return 0;
                out->t[out->n++] = ops[--nops];
            }
            if (nops >= AO_MAX_TOKS) return 0;
            memset(&ops[nops], 0, sizeof ops[nops]);
            ops[nops].text[0] = *p;
            ops[nops].text[1] = '\0';
            nops++;
            p++;
            expect_operand = 1;
        } else {
            char buf[AO_TOK_LEN];
            int i = 0;
            if (*p == '-' ) { /* handled above; defensive */ }
            while (*p && *p != ' ' && *p != '(' && *p != ')' &&
                   !strchr("+-*/", *p)) {
                if (i >= AO_TOK_LEN - 1) return 0;
                buf[i++] = *p++;
            }
            if (i == 0) return 0;
            buf[i] = '\0';
            if (out->n >= AO_MAX_TOKS) return 0;
            ao_tok_t *t = &out->t[out->n++];
            memset(t, 0, sizeof *t);
            memcpy(t->text, buf, (size_t)i + 1);
            int64_t v;
            if (parse_num(buf, &v)) { t->is_num = 1; t->val = v; }
            expect_operand = 0;
        }
    }
    while (nops > 0) {
        ao_tok_t t = ops[--nops];
        if (strcmp(t.text, "(") == 0) return 0;
        if (out->n >= AO_MAX_TOKS) return 0;
        out->t[out->n++] = t;
    }
    return out->n > 0;
}

/* ------------------------------------------------------------------ */
/* numerical evaluation (int64, C truncating division)                 */

typedef struct { int ok; int64_t v; } ev_t;

static ev_t ev_pop(ev_t *st, int *sp) {
    if (*sp <= 0) return (ev_t){ 0, 0 };
    return st[--(*sp)];
}

static int ev_push(ev_t *st, int *sp, ev_t v) {
    if (*sp >= AO_MAX_TOKS + 4) return 0;
    st[(*sp)++] = v;
    return 1;
}

/* vars: single letter a..z read from env[26]; ok=0 means undefined (div0) */
static ev_t eval_expr(const ao_expr_t *e, const int64_t env[26]) {
    ev_t st[AO_MAX_TOKS + 4];
    int sp = 0;
    for (int i = 0; i < e->n; i++) {
        const ao_tok_t *t = &e->t[i];
        if (t->is_num) {
            if (!ev_push(st, &sp, (ev_t){ 1, t->val })) return (ev_t){ 0, 0 };
            continue;
        }
        if (t->text[0] >= 'a' && t->text[0] <= 'z' && t->text[1] == '\0') {
            if (!ev_push(st, &sp, (ev_t){ 1, env[t->text[0] - 'a'] })) return (ev_t){ 0, 0 };
            continue;
        }
        if (t->text[1] != '\0' || !strchr("+-*/", t->text[0])) return (ev_t){ 0, 0 };
        ev_t b = ev_pop(st, &sp), a = ev_pop(st, &sp);
        if (!a.ok || !b.ok) return (ev_t){ 0, 0 };
        int64_t r = 0;
        switch (t->text[0]) {
        case '+': r = (int64_t)((uint64_t)a.v + (uint64_t)b.v); break;
        case '-': r = (int64_t)((uint64_t)a.v - (uint64_t)b.v); break;
        case '*': r = (int64_t)((uint64_t)a.v * (uint64_t)b.v); break;
        case '/':
            if (b.v == 0) return (ev_t){ 0, 0 };          /* undefined    */
            if (a.v == INT64_MIN && b.v == -1) return (ev_t){ 0, 0 };
            r = a.v / b.v; break;
        default: return (ev_t){ 0, 0 };
        }
        if (!ev_push(st, &sp, (ev_t){ 1, r })) return (ev_t){ 0, 0 };
    }
    if (sp != 1) return (ev_t){ 0, 0 };
    return st[0];
}

/* fixed sample grid: 64 points over a,b,c (8x8x1) + fallback single var */
static const int64_t k_grid[8] = {
    0, 1, -1, 2, -2, 7, INT64_MIN, INT64_MAX
};

static int num_equiv(const ao_expr_t *orig, const ao_expr_t *cand) {
    int defined_pts = 0;
    for (int i = 0; i < 8; i++) {
        for (int j = 0; j < 8; j++) {
            int64_t env[26];
            memset(env, 0, sizeof env);
            env['a' - 'a'] = k_grid[i];
            env['b' - 'a'] = k_grid[j];
            env['c' - 'a'] = k_grid[(i + j) & 7];
            ev_t x = eval_expr(orig, env);
            if (!x.ok) continue;                 /* orig undefined here */
            ev_t y = eval_expr(cand, env);
            if (!y.ok) return 0;                 /* cand introduced div0 */
            if (x.v != y.v) return 0;
            defined_pts++;
        }
    }
    return defined_pts > 0;
}

/* ------------------------------------------------------------------ */
/* egraph proof                                                        */

static eop_t tok_op(const ao_tok_t *t) {
    switch (t->text[0]) {
    case '+': return EN_ADD;
    case '-': return EN_SUB;
    case '*': return EN_MUL;
    default:  return EN_DIV;
    }
}

static int build_tree(egraph_t *eg, const ao_expr_t *e, int *root_out) {
    int st[AO_MAX_TOKS + 4];
    int sp = 0;
    for (int i = 0; i < e->n; i++) {
        const ao_tok_t *t = &e->t[i];
        if (t->is_num) {
            if (sp >= AO_MAX_TOKS + 4) return 0;
            st[sp++] = eg_add_const(eg, t->val);
        } else if (t->text[0] >= 'a' && t->text[0] <= 'z' && t->text[1] == '\0') {
            if (sp >= AO_MAX_TOKS + 4) return 0;
            st[sp++] = eg_add_var(eg, t->text[0] - 'a');
        } else {
            if (sp < 2) return 0;
            int b = st[--sp], a = st[--sp];
            if (sp >= AO_MAX_TOKS + 4) return 0;
            st[sp++] = eg_add(eg, tok_op(t), 0, a, b);
        }
    }
    if (sp != 1) return 0;
    *root_out = st[0];
    return 1;
}

static int egraph_equiv(const ao_expr_t *orig, const ao_expr_t *cand) {
    egraph_t eg;
    eg_init(&eg);
    eg.strict_modular = 1;   /* integer-exact rules only */
    int ro = -1, rc = -1;
    if (!build_tree(&eg, orig, &ro)) return 0;
    if (!build_tree(&eg, cand, &rc)) return 0;
    eg_rebuild(&eg);
    eg_saturate(&eg, 16);
    return eg_equiv(&eg, ro, rc);
}

/* dual proof: BOTH methods must confirm the rewrite                */
static int prove_rewrite(const ao_expr_t *orig, const ao_expr_t *cand,
                         int rule_idx) {
    if (!num_equiv(orig, cand)) {
        g_rules[rule_idx].rejected++;
        g_stats.rejects_total++;
        return 0;
    }
    g_stats.proofs_num++;
    g_rules[rule_idx].proved_num++;
    if (!egraph_equiv(orig, cand)) {
        g_rules[rule_idx].rejected++;
        g_stats.rejects_total++;
        return 0;
    }
    g_stats.proofs_eg++;
    g_rules[rule_idx].proved_eg++;
    return 1;
}

/* ------------------------------------------------------------------ */
/* rewrite engine                                                      */

static int tok_eq(const ao_tok_t *x, const ao_tok_t *y) {
    if (x->is_num != y->is_num) return 0;
    if (x->is_num) return x->val == y->val;
    return strcmp(x->text, y->text) == 0;
}

static int tok_is(const ao_tok_t *t, const char *s) {
    return strcmp(t->text, s) == 0;
}

/* collapse the window at i: 3 source tokens -> nrepl replacement tokens.
 * Replacement tokens are snapshotted first — they may alias the window. */
static void splice(ao_expr_t *e, int i, int nrepl, const ao_tok_t *repl[]) {
    ao_tok_t rbuf[3];
    for (int k = 0; k < nrepl; k++) rbuf[k] = *repl[k];
    int rest = e->n - (i + 3);                       /* tokens after window */
    if (rest < 0) rest = 0;
    memmove(&e->t[i + nrepl], &e->t[i + 3], (size_t)rest * sizeof(ao_tok_t));
    for (int k = 0; k < nrepl; k++) e->t[i + k] = rbuf[k];
    e->n = i + nrepl + rest;
}

static ao_tok_t mk_num(int64_t v) {
    ao_tok_t t;
    memset(&t, 0, sizeof t);
    snprintf(t.text, sizeof t.text, "%lld", (long long)v);
    t.is_num = 1;
    t.val = v;
    return t;
}

/* Try to match and PROVE one rewrite at position i.
 * Returns 1 if a rewrite fired (e modified), 0 otherwise. */
static int try_at(ao_expr_t *e, int i, int rule) {
    if (i + 2 >= e->n) return 0;
    ao_tok_t *a = &e->t[i], *b = &e->t[i + 1], *c = &e->t[i + 2];
    if (c->text[1] != '\0' || !strchr("+-*/", c->text[0])) return 0;

    ao_expr_t orig, cand;
    ao_tok_t repl_storage[3];
    const ao_tok_t *repl[3];
    int nrepl = 0;
    int match = 0;

    switch (rule) {
    case 0: /* R1  X 0 + -> X */
        if (tok_is(b, "0") && tok_is(c, "+") && !tok_is(a, "(")) {
            repl[0] = a; nrepl = 1; match = 1;
        }
        break;
    case 1: /* R2  0 X + -> X */
        if (tok_is(a, "0") && tok_is(c, "+")) { repl[0] = b; nrepl = 1; match = 1; }
        break;
    case 2: /* R3  X 0 - -> X */
        if (tok_is(b, "0") && tok_is(c, "-")) { repl[0] = a; nrepl = 1; match = 1; }
        break;
    case 3: /* R4  X 1 * -> X */
        if (tok_is(b, "1") && tok_is(c, "*")) { repl[0] = a; nrepl = 1; match = 1; }
        break;
    case 4: /* R5  1 X * -> X */
        if (tok_is(a, "1") && tok_is(c, "*")) { repl[0] = b; nrepl = 1; match = 1; }
        break;
    case 5: /* R6  X 0 * -> 0 */
        if (tok_is(b, "0") && tok_is(c, "*")) {
            repl_storage[0] = mk_num(0); repl[0] = &repl_storage[0]; nrepl = 1; match = 1;
        }
        break;
    case 6: /* R7  0 X * -> 0 */
        if (tok_is(a, "0") && tok_is(c, "*")) {
            repl_storage[0] = mk_num(0); repl[0] = &repl_storage[0]; nrepl = 1; match = 1;
        }
        break;
    case 7: /* R8  X X - -> 0 */
        if (tok_eq(a, b) && tok_is(c, "-") && !a->is_num) {
            repl_storage[0] = mk_num(0); repl[0] = &repl_storage[0]; nrepl = 1; match = 1;
        }
        break;
    case 8: /* R9  k1 k2 op -> k */
        if (a->is_num && b->is_num && !tok_is(a, "(")) {
            if (c->text[0] == '/' && b->val == 0) break;          /* div0 guard */
            if (c->text[0] == '/' && a->val == INT64_MIN && b->val == -1) break;
            int64_t v = 0;
            switch (c->text[0]) {
            case '+': v = (int64_t)((uint64_t)a->val + (uint64_t)b->val); break;
            case '-': v = (int64_t)((uint64_t)a->val - (uint64_t)b->val); break;
            case '*': v = (int64_t)((uint64_t)a->val * (uint64_t)b->val); break;
            default:  v = a->val / b->val; break;
            }
            repl_storage[0] = mk_num(v); repl[0] = &repl_storage[0]; nrepl = 1; match = 1;
        }
        break;
    default: return 0;
    }
    if (!match || nrepl == 0) return 0;

    /* build the3-token original window as a standalone expression.
     * For safety the proof runs on the WHOLE expression pre/post —
     * window-level rewriting is context-free for these rules, but the
     * full-expression check also proves the rule never breaks a larger
     * term (division context: replacing a window that is the divisor). */
    orig = *e;
    cand = *e;
    splice(&cand, i, nrepl, repl);

    if (!prove_rewrite(&orig, &cand, rule)) return 0;

    *e = cand;
    g_rules[rule].fired++;
    g_stats.apps_total++;
    return 1;
}

int ao_optimize(ao_expr_t *e, uint32_t rule_hits[AO_RULES]) {
    if (!e || e->n <= 0) return 0;
    if (rule_hits) memset(rule_hits, 0, sizeof(uint32_t) * AO_RULES);
    g_stats.exprs_in++;
    g_stats.toks_in += (uint32_t)e->n;
    int before = e->n;
    int fired_total = 0;
    /* Every rule strictly shrinks the token count (3 -> 1), so the fixpoint
     * terminates within (n-1)/2 applications; the pass cap is a belt. */
    for (int pass = 0; pass < AO_MAX_TOKS * 4; pass++) {
        int changed = 0;
        for (int i = 0; i + 2 < e->n; ) {
            int fired = 0;
            for (int r = 0; r < AO_RULES && !fired; r++) {
                if (try_at(e, i, r)) {
                    fired = 1;
                    changed = 1;
                    fired_total++;
                    if (rule_hits) rule_hits[r]++;
                }
            }
            if (fired) {
                if (i > 0) i--;   /* re-examine the left boundary join */
            } else {
                i++;
            }
        }
        if (!changed) break;
    }
    g_stats.toks_out += (uint32_t)e->n;
    if (e->n < before) g_stats.exprs_shrunk++;
    return fired_total;
}
