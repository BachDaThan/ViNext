/* ViNext v10.0 — Pillar 3: GENESIS-HERMES implementation. */
#define _POSIX_C_SOURCE 200809L
#include "genesis_hermes.h"
#include "../core/egraph.h"
#include "../core/omni_num.h"
#include "../core/smt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------- init ----- */
void gh_init(genesis_hermes_t *gh) {
    memset(gh, 0, sizeof(*gh));
    mfotl_init(&gh->mon);
}

/* --------------------------------------------------- dialectic memory ---- */
static int pref_find(const genesis_hermes_t *gh, uint8_t domain,
                     uint16_t con, uint16_t stru, uint16_t par) {
    for (size_t i = 0; i < gh->n_prefs; i++) {
        const gh_pref_t *p = &gh->prefs[i];
        if (p->domain == domain && p->concept == con &&
            p->structure == stru && p->param == par)
            return (int)i;
    }
    return -1;
}

int gh_observe_use(genesis_hermes_t *gh, const omni_lexicon_t *lx,
                   uint8_t domain, uint16_t con, uint16_t stru, uint16_t par) {
    if (!gh || !lx) return -1;
    size_t idx;
    if (ol_lookup_code(lx, domain, con, stru, par, &idx) != 0) return -2;
    const ol_entry_t *e = &lx->entries[idx];

    /* fold vector into the dialectic identity ring */
    if (gh->n_recent < 16u) {
        gh->recent[gh->n_recent++] = e->hdc;
    } else {
        memmove(&gh->recent[0], &gh->recent[1], 15u * sizeof(hdc_vec_t));
        gh->recent[15] = e->hdc;
    }

    int pi = pref_find(gh, domain, con, stru, par);
    if (pi < 0) {
        if (gh->n_prefs >= GH_MAX_PREFS) {
            /* evict the weakest dialectic thread (score floor) */
            size_t worst = 0;
            for (size_t i = 1; i < gh->n_prefs; i++)
                if (gh->prefs[i].score < gh->prefs[worst].score) worst = i;
            if (gh->prefs[worst].score >= GH_PREF_SAT) return -3; /* saturated */
            pi = (int)worst;
        } else {
            pi = (int)gh->n_prefs++;
        }
        gh->prefs[pi].domain = domain;
        gh->prefs[pi].concept = con;
        gh->prefs[pi].structure = stru;
        gh->prefs[pi].param = par;
        gh->prefs[pi].score = 0;
    }
    if (gh->prefs[pi].score < GH_PREF_SAT) gh->prefs[pi].score++;
    gh->observations++;
    return 0;
}

static int pref_cmp(const void *a, const void *b) {
    const gh_pref_t *x = (const gh_pref_t *)a, *y = (const gh_pref_t *)b;
    if (x->score != y->score) return (int)y->score - (int)x->score;
    /* deterministic tie-break: wire order */
    if (x->domain != y->domain) return (int)x->domain - (int)y->domain;
    if (x->concept != y->concept) return (int)x->concept - (int)y->concept;
    if (x->structure != y->structure) return (int)x->structure - (int)y->structure;
    return (int)x->param - (int)y->param;
}

size_t gh_context(const genesis_hermes_t *gh, const omni_lexicon_t *lx,
                  char *out, size_t cap) {
    (void)lx; /* dialectic state is self-contained; lx kept for ABI symmetry */
    if (!gh || !out || cap < 32u) return 0;
    if (gh->n_prefs == 0 && gh->n_recent == 0) { out[0] = '\0'; return 0; }

    gh_pref_t sorted[GH_MAX_PREFS];
    size_t n = gh->n_prefs;
    memcpy(sorted, gh->prefs, n * sizeof(gh_pref_t));
    /* insertion sort (k <= 48, no libc qsort dependency surprises) */
    for (size_t i = 1; i < n; i++) {
        gh_pref_t key = sorted[i];
        size_t j = i;
        while (j > 0 && pref_cmp(&sorted[j - 1], &key) > 0) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = key;
    }

    char body[GH_CTX_BUDGET_TOK * 4u + 64u];
    size_t bl = 0;
    body[0] = '\0';
    int placed = 0;
    for (size_t i = 0; i < n && placed < 8; i++) {
        if (sorted[i].score <= 0) break;
        char wire[ON_WIRE_MAX];
        on_code_t c = { .domain = sorted[i].domain,
                        .concept = sorted[i].concept,
                        .structure = sorted[i].structure,
                        .param = sorted[i].param,
                        .payload_len = 0 };
        if (on_encode(&c, wire, sizeof(wire)) != 0) continue;
        char piece[96];
        int w = snprintf(piece, sizeof(piece), "%s%s+%d",
                         placed ? "," : "", wire, sorted[i].score);
        if (w <= 0 || (size_t)w >= sizeof(piece)) continue;
        /* hard token budget (on_est_tokens: ASCII ~4 chars/token) */
        if (on_est_tokens(bl + (size_t)w) > GH_CTX_BUDGET_TOK - 6u) break;
        memcpy(body + bl, piece, (size_t)w);
        bl += (size_t)w;
        body[bl] = '\0';
        placed++;
    }

    /* HDC identity tag: XOR-fold the recent ring into 8 hex chars */
    hdc_vec_t id;
    memset(&id, 0, sizeof(id));
    if (gh->n_recent > 0)
        hdc_bundle(gh->recent, (int)gh->n_recent, &id);
    uint64_t tag = 0;
    for (int i = 0; i < 4; i++) tag ^= id.w[i];

    int w = snprintf(out, cap, "gh1|p:%s|u:%08llx|n:%llu",
                     placed ? body : "-",
                     (unsigned long long)(tag & 0xFFFFFFFFu),
                     (unsigned long long)gh->observations);
    if (w <= 0 || (size_t)w >= cap) { out[0] = '\0'; return 0; }
    if (on_est_tokens((size_t)w) > GH_CTX_BUDGET_TOK) {
        /* belt: trim to budget fail-closed */
        while (w > 0 && on_est_tokens((size_t)w) > GH_CTX_BUDGET_TOK) w--;
        out[w] = '\0';
    }
    return strlen(out);
}

/* ------------------------------------------------------- RPN oracle ----- */
static int rpn_eval_toks(char *buf, const int64_t vars[3], int64_t *out) {
    int64_t st[64];
    int sp = 0;
    char *save = NULL;
    for (char *tok = strtok_r(buf, " \t", &save); tok;
         tok = strtok_r(NULL, " \t", &save)) {
        if (strcmp(tok, "+") == 0 || strcmp(tok, "-") == 0 ||
            strcmp(tok, "*") == 0 || strcmp(tok, "/") == 0 ||
            strcmp(tok, "&") == 0 || strcmp(tok, "|") == 0 ||
            strcmp(tok, "^") == 0 || strcmp(tok, "<<") == 0 ||
            strcmp(tok, ">>") == 0) {
            if (sp < 2) return -1;
            int64_t b = st[--sp], a = st[--sp];
            int64_t r;
            if (strcmp(tok, "+") == 0) {
                if ((b > 0 && a > INT64_MAX - b) ||
                    (b < 0 && a < INT64_MIN - b)) return -2;
                r = a + b;
            } else if (strcmp(tok, "-") == 0) {
                if ((b < 0 && a > INT64_MAX + b) ||
                    (b > 0 && a < INT64_MIN + b)) return -2;
                r = a - b;
            } else if (strcmp(tok, "*") == 0) {
                if (a != 0 && (b > INT64_MAX / a || b < INT64_MIN / a)) return -2;
                r = a * b;
            } else if (strcmp(tok, "/") == 0) {
                if (b == 0) return -3;
                if (a == INT64_MIN && b == -1) return -2;
                r = a / b;
            } else if (strcmp(tok, "&") == 0) r = a & b;
            else if (strcmp(tok, "|") == 0) r = a | b;
            else if (strcmp(tok, "^") == 0) r = a ^ b;
            else if (strcmp(tok, "<<") == 0) {
                if (b < 0 || b > 63) return -4;
                r = (int64_t)((uint64_t)a << (unsigned)b);
            } else {
                if (b < 0 || b > 63) return -4;
                r = (int64_t)((uint64_t)a >> (unsigned)b);
            }
            st[sp++] = r;
        } else if (tok[0] == 'v' && tok[1] != '\0') {
            int vi = atoi(tok + 1);
            if (vi < 0 || vi > 2) return -5;
            st[sp++] = vars[vi];
        } else {
            char *end = NULL;
            long long cv = strtoll(tok, &end, 10);
            if (end == tok || *end != '\0') return -6;
            st[sp++] = cv;
        }
        if (sp > 63) return -7;
    }
    if (sp != 1) return -1;
    *out = st[0];
    return 0;
}

int gh_rpn_eval(const char *rpn, const int64_t vars[3], int64_t *out) {
    if (!rpn || !vars || !out) return -1;
    char buf[OL_MAX_CANON];
    snprintf(buf, sizeof(buf), "%s", rpn);
    return rpn_eval_toks(buf, vars, out);
}

/* --------------------------------------------------- E-Graph canon ------ */
static egraph_t g_gh_eg;

static int gh_rpn_build(const char *rpn, int *root_out) {
    char buf[OL_MAX_CANON];
    snprintf(buf, sizeof(buf), "%s", rpn);
    eg_init(&g_gh_eg);
    int st[64], sp = 0;
    char *save = NULL;
    for (char *tok = strtok_r(buf, " \t", &save); tok;
         tok = strtok_r(NULL, " \t", &save)) {
        int op = -1;
        if (strcmp(tok, "+") == 0) op = EN_ADD;
        else if (strcmp(tok, "-") == 0) op = EN_SUB;
        else if (strcmp(tok, "*") == 0) op = EN_MUL;
        else if (strcmp(tok, "/") == 0) op = EN_DIV;
        else if (strcmp(tok, "&") == 0) op = EN_AND;
        else if (strcmp(tok, "|") == 0) op = EN_OR;
        else if (strcmp(tok, "^") == 0) op = EN_XOR;
        else if (strcmp(tok, "<<") == 0) op = EN_SHL;
        else if (strcmp(tok, ">>") == 0) op = EN_SHR;
        if (op >= 0) {
            if (sp < 2) return -1;
            int b = st[--sp], a = st[--sp];
            int cid = eg_add(&g_gh_eg, (eop_t)op, 0, a, b);
            if (cid < 0) return -1;
            st[sp++] = cid;
        } else if (tok[0] == 'v' && tok[1] != '\0') {
            int cid = eg_add_var(&g_gh_eg, atoi(tok + 1));
            if (cid < 0) return -1;
            st[sp++] = cid;
        } else {
            char *end = NULL;
            long long cv = strtoll(tok, &end, 10);
            if (end == tok || *end != '\0') return -1;
            int cid = eg_add_const(&g_gh_eg, cv);
            if (cid < 0) return -1;
            st[sp++] = cid;
        }
        if (sp > 63) return -1;
    }
    if (sp != 1) return -1;
    *root_out = st[0];
    return 0;
}

/* Affine normal form: c0 + c1*v0 + c2*v1 + c3*v2. 0 = affine, -1 = not. */
static int rpn_affine(const char *rpn, int64_t c[4]) {
    char buf[OL_MAX_CANON];
    snprintf(buf, sizeof(buf), "%s", rpn);
    /* stack of affine tuples */
    int64_t st[64][4];
    int sp = 0;
    char *save = NULL;
    for (char *tok = strtok_r(buf, " \t", &save); tok;
         tok = strtok_r(NULL, " \t", &save)) {
        if (strcmp(tok, "+") == 0 || strcmp(tok, "-") == 0) {
            if (sp < 2) return -1;
            int64_t *b = st[--sp], *a = st[--sp];
            int sgn = (tok[0] == '-') ? -1 : 1;
            for (int k = 0; k < 4; k++)
                st[sp][k] = a[k] + sgn * b[k];
            sp++;
        } else if (strcmp(tok, "*") == 0) {
            if (sp < 2) return -1;
            int64_t *b = st[--sp], *a = st[--sp];
            /* one side must be a pure constant */
            int a_const = (a[1] == 0 && a[2] == 0 && a[3] == 0);
            int b_const = (b[1] == 0 && b[2] == 0 && b[3] == 0);
            if (!a_const && !b_const) return -1;
            int64_t *k = a_const ? a : b;
            int64_t *x = a_const ? b : a;
            for (int j = 0; j < 4; j++) {
                if (k[0] != 0 && x[j] != 0 &&
                    (k[0] > INT64_MAX / (x[j] > 0 ? x[j] : -x[j]) ||
                     k[0] < INT64_MIN / (x[j] > 0 ? x[j] : -x[j]))) return -1;
                st[sp][j] = k[0] * x[j];
            }
            sp++;
        } else if (strcmp(tok, "&") == 0 || strcmp(tok, "|") == 0 ||
                   strcmp(tok, "^") == 0 || strcmp(tok, "/") == 0 ||
                   strcmp(tok, "<<") == 0 || strcmp(tok, ">>") == 0) {
            return -1; /* not affine */
        } else if (tok[0] == 'v' && tok[1] != '\0') {
            int vi = atoi(tok + 1);
            if (vi < 0 || vi > 2) return -1;
            memset(st[sp], 0, sizeof(st[sp]));
            st[sp][vi + 1] = 1;
            sp++;
        } else {
            char *end = NULL;
            long long cv = strtoll(tok, &end, 10);
            if (end == tok || *end != '\0') return -1;
            memset(st[sp], 0, sizeof(st[sp]));
            st[sp][0] = cv;
            sp++;
        }
        if (sp > 63) return -1;
    }
    if (sp != 1) return -1;
    memcpy(c, st[0], 4 * sizeof(int64_t));
    return 0;
}

/* ------------------------------------------- infix canon evaluator ------- */
/* eg_format_best() emits fully-parenthesized INFIX: "(a + b)", "(-v0)",
 * bare numbers (negatives as "-5"), vars as "vN". One recursive-descent
 * pass computes BOTH the concrete value (bounded oracle) and the affine
 * normal form (symbolic proof) so the two never disagree on parsing. */
typedef struct {
    int64_t val;
    int64_t c[4];        /* c0 + c1*v0 + c2*v1 + c3*v2 */
    int     affine;
    int     val_ok;      /* value defined (no div0 / overflow) */
} ifx_node_t;

static void ifx_neg(ifx_node_t *n) {
    n->val = -n->val;
    for (int k = 0; k < 4; k++) n->c[k] = -n->c[k];
}

static int ifx_parse(const char **pp, const int64_t vars[3],
                     ifx_node_t *out, int depth) {
    if (!pp || !*pp || depth > 40) return -1;
    const char *p = *pp;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') return -1;

    ifx_node_t node;
    memset(&node, 0, sizeof(node));
    node.affine = 1;
    node.val_ok = 1;

    if (*p == '(') {
        p++;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '-' && !(p[1] >= '0' && p[1] <= '9')) {
            /* unary negation: (-expr) */
            p++;
            ifx_node_t child;
            if (ifx_parse(&p, vars, &child, depth + 1) != 0) return -1;
            node = child;
            ifx_neg(&node);
        } else {
            ifx_node_t lhs;
            if (ifx_parse(&p, vars, &lhs, depth + 1) != 0) return -1;
            while (*p == ' ' || *p == '\t') p++;
            /* operator token */
            char op[3] = {0, 0, 0};
            int oplen = 1;
            if (p[0] == '<' && p[1] == '<') { op[0] = '<'; op[1] = '<'; oplen = 2; }
            else if (p[0] == '>' && p[1] == '>') { op[0] = '>'; op[1] = '>'; oplen = 2; }
            else op[0] = p[0];
            if (oplen == 1 && !strchr("+-*/&|^", op[0])) return -1;
            p += oplen;
            ifx_node_t rhs;
            if (ifx_parse(&p, vars, &rhs, depth + 1) != 0) return -1;
            while (*p == ' ' || *p == '\t') p++;
            if (*p != ')') return -1;
            p++;

            /* concrete value */
            int64_t a = lhs.val, b = rhs.val, r = 0;
            int ok = lhs.val_ok && rhs.val_ok;
            if (ok) {
                if (op[0] == '+' && oplen == 1) {
                    if ((b > 0 && a > INT64_MAX - b) ||
                        (b < 0 && a < INT64_MIN - b)) ok = 0;
                    else r = a + b;
                } else if (op[0] == '-' && oplen == 1) {
                    if ((b < 0 && a > INT64_MAX + b) ||
                        (b > 0 && a < INT64_MIN + b)) ok = 0;
                    else r = a - b;
                } else if (op[0] == '*' && oplen == 1) {
                    if (a != 0 && (b > INT64_MAX / a || b < INT64_MIN / a)) ok = 0;
                    else r = a * b;
                } else if (op[0] == '/' && oplen == 1) {
                    if (b == 0) ok = 0;
                    else if (a == INT64_MIN && b == -1) ok = 0;
                    else r = a / b;
                } else if (op[0] == '<' && op[1] == '<') {
                    if (b < 0 || b > 63) ok = 0;
                    else r = (int64_t)((uint64_t)a << (unsigned)b);
                } else if (op[0] == '>' && op[1] == '>') {
                    if (b < 0 || b > 63) ok = 0;
                    else r = (int64_t)((uint64_t)a >> (unsigned)b);
                } else if (op[0] == '&') r = a & b;
                else if (op[0] == '|') r = a | b;
                else if (op[0] == '^') r = a ^ b;
                else ok = 0;
            }
            node.val_ok = ok;
            node.val = r;

            /* affine combination (only for + - and * by pure const) */
            if (!lhs.affine || !rhs.affine) {
                node.affine = 0;
            } else if (op[0] == '+' && oplen == 1) {
                for (int k = 0; k < 4; k++) node.c[k] = lhs.c[k] + rhs.c[k];
            } else if (op[0] == '-' && oplen == 1) {
                for (int k = 0; k < 4; k++) node.c[k] = lhs.c[k] - rhs.c[k];
            } else if (op[0] == '*' && oplen == 1) {
                int lc = (lhs.c[1] == 0 && lhs.c[2] == 0 && lhs.c[3] == 0);
                int rcon = (rhs.c[1] == 0 && rhs.c[2] == 0 && rhs.c[3] == 0);
                if (lc && rcon) {
                    for (int k = 0; k < 4; k++) node.c[k] = lhs.c[k] * rhs.c[k];
                } else if (lc || rcon) {
                    int64_t *kvec = lc ? lhs.c : rhs.c;
                    int64_t *xvec = lc ? rhs.c : lhs.c;
                    int bad = 0;
                    for (int k = 0; k < 4; k++) {
                        int64_t xv = xvec[k];
                        if (kvec[0] != 0 && xv != 0 &&
                            (kvec[0] > INT64_MAX / (xv > 0 ? xv : -xv) ||
                             kvec[0] < INT64_MIN / (xv > 0 ? xv : -xv))) {
                            bad = 1; break;
                        }
                        node.c[k] = kvec[0] * xv;
                    }
                    if (bad) node.affine = 0;
                } else node.affine = 0;
            } else {
                node.affine = 0;   /* / & | ^ << >> kill affineness */
            }
        }
        *pp = p;
        *out = node;
        return 0;
    }

    /* leaf: var */
    if (p[0] == 'v' && p[1] != '\0') {
        char *end = NULL;
        long vi = strtol(p + 1, &end, 10);
        if (end == p + 1 || vi < 0 || vi > 2) return -1;
        node.val = vars[vi];
        node.c[vi + 1] = 1;
        *pp = end;
        *out = node;
        return 0;
    }
    /* leaf: number (may be negative) */
    {
        char *end = NULL;
        long long cv = strtoll(p, &end, 10);
        if (end == p) return -1;
        node.val = cv;
        node.c[0] = cv;
        *pp = end;
        *out = node;
        return 0;
    }
}

static int ifx_eval(const char *infix, const int64_t vars[3], int64_t *out,
                    int *defined) {
    const char *p = infix;
    ifx_node_t n;
    if (ifx_parse(&p, vars, &n, 0) != 0) return -1;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '\0') return -1;
    *defined = n.val_ok;
    *out = n.val;
    return 0;
}

static int ifx_affine(const char *infix, int64_t c[4]) {
    static const int64_t dummy[3] = {0, 0, 0};
    const char *p = infix;
    ifx_node_t n;
    if (ifx_parse(&p, dummy, &n, 0) != 0) return -1;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '\0' || !n.affine) return -1;
    memcpy(c, n.c, sizeof(n.c));
    return 0;
}

int gh_skill_verify(const char *rpn, char *canon_out, size_t cap,
                    uint32_t *crc_out, uint8_t *proved) {
    if (!rpn || !rpn[0] || !canon_out || cap < 8u || !crc_out || !proved)
        return -1;

    /* (a) E-Graph congruence: derive canonical from the same e-graph */
    int root;
    if (gh_rpn_build(rpn, &root) != 0) return -2;
    eg_saturate(&g_gh_eg, 8);
    eg_format_best(&g_gh_eg, root, canon_out, cap);
    if (!canon_out[0]) return -2;

    /* (b1) symbolic affine coefficient proof (strongest): equal normal
     * forms over Z prove equivalence for ALL inputs, not just the box. */
    int64_t ca[4], cb[4];
    int aff_o = rpn_affine(rpn, ca);
    int aff_c = ifx_affine(canon_out, cb);   /* canon is INFIX */
    uint8_t mode;
    if (aff_o == 0 && aff_c == 0) {
        if (memcmp(ca, cb, sizeof(ca)) != 0) return -3; /* divergence! */
        mode = 2;
    } else {
        /* (b2) independent bounded oracle: exhaustive v0..v2 in [-4,4] */
        mode = 1;
        size_t checked = 0;
        for (int v0 = GH_EVAL_LO; v0 <= GH_EVAL_HI; v0++)
        for (int v1 = GH_EVAL_LO; v1 <= GH_EVAL_HI; v1++)
        for (int v2 = GH_EVAL_LO; v2 <= GH_EVAL_HI; v2++) {
            int64_t vars[3] = { v0, v1, v2 };
            int64_t a, b;
            char t1[OL_MAX_CANON];
            snprintf(t1, sizeof(t1), "%s", rpn);
            int ra = rpn_eval_toks(t1, vars, &a);
            int defb = 0;
            int rb = ifx_eval(canon_out, vars, &b, &defb);
            if (ra != 0 || rb != 0 || !defb) continue; /* undefined skipped */
            checked++;
            if (a != b) return -4;             /* NOT equivalent: reject */
        }
        if (checked == 0) return -8; /* nowhere-defined skill (e.g. x/0) */
    }

    /* (c) SMT difference logic: the declared precondition box must be
     * satisfiable (rejects contradictory preconditions), and for unit
     * single-variable affine skills the result bound is PROVEN by
     * refutation via dl_prove_diff (Bellman-Ford over the box). */
    dl_solver_t d;
    dl_init(&d, 4);                       /* vars 1..3 = v0..v2 (0 = anchor) */
    for (int v = 1; v <= 3; v++) {
        if (dl_add_ge(&d, v, GH_EVAL_LO) != 0) return -5;
        if (dl_add_le(&d, v, GH_EVAL_HI) != 0) return -5;
    }
    if (dl_check_sat(&d) != 1) return -5; /* contradictory precondition */
    if (mode == 2) {
        int var = -1;
        for (int k = 1; k <= 3; k++) {
            if (ca[k] == 0) continue;
            if (var >= 0 || ca[k] != 1) { var = -2; break; } /* only unit +1 */
            var = k;
        }
        if (var >= 1) {
            /* r = c0 + v_var  (exact encoding):
             *   r - v <= c0  and  v - r <= -c0   */
            dl_init(&d, 5);
            for (int v = 1; v <= 3; v++) {
                dl_add_ge(&d, v, GH_EVAL_LO);
                dl_add_le(&d, v, GH_EVAL_HI);
            }
            if (dl_add_diff(&d, 4, var, ca[0]) != 0) return -6;
            if (dl_add_diff(&d, var, 4, -ca[0]) != 0) return -6;
            if (dl_check_sat(&d) != 1) return -6;
            int64_t rmax = ca[0] + GH_EVAL_HI;
            int64_t rmin = ca[0] + GH_EVAL_LO;
            /* entailment: r <= rmax  and  r >= rmin by refutation */
            if (dl_prove_diff(&d, 4, 0, rmax) != 1) return -7;
            if (dl_prove_diff(&d, 0, 4, -rmin) != 1) return -7;
        }
        /* multi-var / negative-coeff affine: equivalence already proven by
         * coefficient identity; box SAT proven above (documented limit). */
    }

    /* audit tag: CRC32(canonical || mode) — recorded on every accepted skill */
    char mix[OL_MAX_CANON + 4];
    int w = snprintf(mix, sizeof(mix), "%s|%u", canon_out, (unsigned)mode);
    *crc_out = crc32_ieee(mix, (size_t)(w > 0 ? w : 0));
    *proved = mode;
    return 0;
}

int gh_skill_mint(genesis_hermes_t *gh, omni_lexicon_t *lx,
                  const char *term, const char *gloss, const char *rpn,
                  char *wire_out, size_t wire_cap) {
    if (!gh || !lx || !term || !gloss || !rpn) return -1;
    if (gh->n_skills >= GH_MAX_SKILLS) return -2;

    char canon[OL_MAX_CANON];
    uint32_t crc;
    uint8_t mode;
    if (gh_skill_verify(rpn, canon, sizeof(canon), &crc, &mode) != 0) {
        gh->skills_rejected++;
        return -3;                       /* fail-closed: mint NOTHING */
    }

    /* dedup: same canonical form already minted? */
    for (size_t i = 0; i < gh->n_skills; i++)
        if (strcmp(gh->skills[i].term, term) == 0) return -4;

    /* v10 skills band: domain 0 (Logic/Code), concept 950..999 */
    uint16_t idx;
    if (ol_mint(lx, 0, 950, OL_LAYER_DRQ, term, gloss, rpn, &idx) != 0)
        return -5;

    gh_skill_t *s = &gh->skills[gh->n_skills++];
    s->idx = idx;
    s->crc = crc;
    s->proved = mode;
    snprintf(s->term, sizeof(s->term), "%s", term);

    if (wire_out && wire_cap) {
        const ol_entry_t *e = &lx->entries[idx];
        on_code_t c = { .domain = e->domain, .concept = e->concept,
                        .structure = e->structure, .param = e->param,
                        .payload_len = 0 };
        if (on_encode(&c, wire_out, wire_cap) != 0) wire_out[0] = '\0';
    }
    return 0;
}

/* ---------------------------------------------------- GENESIS-AMBIENT --- */
int gh_habit_add(genesis_hermes_t *gh, const char *event,
                 const char *wire, const char *action, int sensitive) {
    if (!gh || !event || !wire) return -1;
    if (strlen(event) >= GH_EVT_MAX || strlen(wire) >= GH_WIRE_MAX) return -2;
    if (gh->n_habits >= GH_MAX_HABITS) return -3;
    /* validate the wire up-front (fail-closed on garbage) */
    if (on_verify(wire) != 1) return -4;
    gh_habit_t *h = &gh->habits[gh->n_habits++];
    snprintf(h->event, sizeof(h->event), "%s", event);
    snprintf(h->wire, sizeof(h->wire), "%s", wire);
    h->sensitive = sensitive ? 1u : 0u;
    snprintf(h->action, sizeof(h->action), "%s",
             (action && action[0]) ? action : "write_file");
    return 0;
}

gh_status_t gh_ambient_dispatch(genesis_hermes_t *gh, const char *event,
                                uint64_t now_ms, char *wire_out, size_t cap) {
    if (!gh || !event || !wire_out || cap < 8u) return GH_INVALID;
    const gh_habit_t *hit = NULL;
    for (size_t i = 0; i < gh->n_habits; i++) {
        size_t el = strlen(gh->habits[i].event);
        if (strncmp(event, gh->habits[i].event, el) == 0) {
            hit = &gh->habits[i];
            break;                        /* first-match wins (stable) */
        }
    }
    if (!hit) return GH_NOMATCH;
    if (hit->sensitive) {
        /* MFOTL hard lock: sensitive action needs a fresh approval window */
        if (mfotl_check_agent_policy(&gh->mon, now_ms, hit->action, event) != 1) {
            gh->ambient_denied++;
            wire_out[0] = '\0';
            return GH_DENY;
        }
    }
    if (strlen(hit->wire) >= cap) return GH_INVALID;
    memcpy(wire_out, hit->wire, strlen(hit->wire) + 1u);
    gh->ambient_dispatched++;
    return GH_OK;
}

void gh_ambient_confirm(genesis_hermes_t *gh, uint64_t now_ms,
                        const char *target) {
    if (!gh) return;
    mfotl_record(&gh->mon, now_ms, "approved", target ? target : "*");
}

size_t gh_idle_autophagy(genesis_hermes_t *gh, omni_lexicon_t *lx,
                         size_t *pairs_checked) {
    if (!gh || !lx) return 0;
    return ol_autophagy(lx, pairs_checked);
}
