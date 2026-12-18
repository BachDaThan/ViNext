#ifndef GENESIS_SMT_H
#define GENESIS_SMT_H

#include <stdint.h>

/* Compact SAT (DPLL with unit propagation) + Difference Logic (Bellman-Ford) */
#define SAT_MAX_VARS    64
#define SAT_MAX_CLAUSES 256
#define SAT_MAX_LITS    16

typedef struct {
    int lits[SAT_MAX_LITS];
    int len;
} sat_clause_t;

typedef struct {
    int          num_vars;
    int          num_clauses;
    sat_clause_t clauses[SAT_MAX_CLAUSES];
    int8_t       model[SAT_MAX_VARS + 1]; /* -1 unset, 0 false, 1 true */
    uint64_t     decisions;
    uint64_t     propagations;
} sat_solver_t;

void sat_init(sat_solver_t *s, int num_vars);
int  sat_add_clause(sat_solver_t *s, const int *lits, int len);
int  sat_solve(sat_solver_t *s); /* 1 = SAT, 0 = UNSAT */

/* Difference logic: constraints of the form x_u - x_v <= c */
#define DL_MAX_VARS  64
#define DL_MAX_EDGES 256

typedef struct {
    int     u, v;
    int64_t c;
} dl_edge_t;

typedef struct {
    int       num_vars; /* var 0 is virtual zero anchor for x <= c / x >= -c */
    int       num_edges;
    dl_edge_t edges[DL_MAX_EDGES];
    int64_t   model[DL_MAX_VARS];
} dl_solver_t;

void dl_init(dl_solver_t *d, int num_vars);
int  dl_add_diff(dl_solver_t *d, int u, int v, int64_t c); /* x_u - x_v <= c */
int  dl_add_le(dl_solver_t *d, int x, int64_t c);          /* x <= c */
int  dl_add_ge(dl_solver_t *d, int x, int64_t c);          /* x >= c */
int  dl_check_sat(dl_solver_t *d);                         /* 1 = SAT, 0 = UNSAT */
/* Prove that existing constraints entail (x_u - x_v <= c) by refutation */
int  dl_prove_diff(const dl_solver_t *d, int u, int v, int64_t c);
/* Prove 0 <= idx + offset and idx + offset < len (len_var > 0 or fixed known_len >= 0) */
int  dl_prove_bounds(const dl_solver_t *d, int idx_var, int len_var, int64_t offset, int64_t known_len);
/* Prove loop induction variable stays inside [0, len) */
int  dl_prove_loop_bounds(int64_t init, int64_t step, int64_t limit, int strict_lt, int64_t arr_len);

#endif
