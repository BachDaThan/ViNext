#include "smt.h"
#include <string.h>

void sat_init(sat_solver_t *s, int num_vars) {
    memset(s, 0, sizeof(*s));
    s->num_vars = num_vars > SAT_MAX_VARS ? SAT_MAX_VARS : num_vars;
    for (int i = 0; i <= s->num_vars; i++) s->model[i] = -1;
}

int sat_add_clause(sat_solver_t *s, const int *lits, int len) {
    if (s->num_clauses >= SAT_MAX_CLAUSES || len > SAT_MAX_LITS) return -1;
    sat_clause_t *cl = &s->clauses[s->num_clauses++];
    cl->len = len;
    for (int i = 0; i < len; i++) cl->lits[i] = lits[i];
    return 0;
}

static int lit_val(const int8_t *a, int lit) {
    int v = lit > 0 ? lit : -lit;
    if (a[v] < 0) return -1;
    return lit > 0 ? a[v] : (1 - a[v]);
}

static int dpll(sat_solver_t *s, int8_t assign[SAT_MAX_VARS + 1]) {
    /* Unit propagation */
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int i = 0; i < s->num_clauses; i++) {
            const sat_clause_t *cl = &s->clauses[i];
            int sat = 0, unset = 0, last_unset = 0;
            for (int j = 0; j < cl->len; j++) {
                int lv = lit_val(assign, cl->lits[j]);
                if (lv == 1) { sat = 1; break; }
                if (lv < 0) { unset++; last_unset = cl->lits[j]; }
            }
            if (!sat) {
                if (unset == 0) return 0; /* conflict */
                if (unset == 1) {
                    int v = last_unset > 0 ? last_unset : -last_unset;
                    assign[v] = last_unset > 0 ? 1 : 0;
                    s->propagations++;
                    changed = 1;
                }
            }
        }
    }
    /* Pick first unassigned variable */
    int pick = 0;
    for (int v = 1; v <= s->num_vars; v++) {
        if (assign[v] < 0) { pick = v; break; }
    }
    if (pick == 0) {
        memcpy(s->model, assign, sizeof(s->model));
        return 1;
    }
    s->decisions++;
    int8_t branch[SAT_MAX_VARS + 1];
    memcpy(branch, assign, sizeof(branch));
    branch[pick] = 1;
    if (dpll(s, branch)) return 1;
    memcpy(branch, assign, sizeof(branch));
    branch[pick] = 0;
    return dpll(s, branch);
}

int sat_solve(sat_solver_t *s) {
    int8_t assign[SAT_MAX_VARS + 1];
    for (int i = 0; i <= SAT_MAX_VARS; i++) assign[i] = -1;
    return dpll(s, assign);
}

/* Difference logic via Bellman-Ford */
void dl_init(dl_solver_t *d, int num_vars) {
    memset(d, 0, sizeof(*d));
    d->num_vars = num_vars >= DL_MAX_VARS ? DL_MAX_VARS - 1 : num_vars;
}

int dl_add_diff(dl_solver_t *d, int u, int v, int64_t c) {
    if (d->num_edges >= DL_MAX_EDGES || u < 0 || v < 0 || u > d->num_vars || v > d->num_vars) return -1;
    /* x_u - x_v <= c  <=>  edge v -> u of weight c */
    d->edges[d->num_edges++] = (dl_edge_t){ v, u, c };
    return 0;
}

int dl_add_le(dl_solver_t *d, int x, int64_t c) { return dl_add_diff(d, x, 0, c); }
int dl_add_ge(dl_solver_t *d, int x, int64_t c) { return dl_add_diff(d, 0, x, -c); }

int dl_check_sat(dl_solver_t *d) {
    int n = d->num_vars + 1;
    for (int i = 0; i < n; i++) d->model[i] = 0;
    for (int it = 0; it < n - 1; it++) {
        int changed = 0;
        for (int e = 0; e < d->num_edges; e++) {
            int from = d->edges[e].u, to = d->edges[e].v;
            int64_t cand = d->model[from] + d->edges[e].c;
            if (cand < d->model[to]) { d->model[to] = cand; changed = 1; }
        }
        if (!changed) break;
    }
    for (int e = 0; e < d->num_edges; e++) {
        if (d->model[d->edges[e].u] + d->edges[e].c < d->model[d->edges[e].v]) return 0; /* negative cycle */
    }
    /* Normalize so x_0 == 0 */
    int64_t z = d->model[0];
    for (int i = 0; i < n; i++) d->model[i] -= z;
    return 1;
}

int dl_prove_diff(const dl_solver_t *d, int u, int v, int64_t c) {
    /* Negation of (x_u - x_v <= c) over integers is (x_u - x_v >= c + 1) <=> (x_v - x_u <= -c - 1) */
    dl_solver_t copy = *d;
    if (dl_add_diff(&copy, v, u, -c - 1) != 0) return 0;
    return dl_check_sat(&copy) == 0 ? 1 : 0;
}
