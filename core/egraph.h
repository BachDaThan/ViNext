#ifndef GENESIS_EGRAPH_H
#define GENESIS_EGRAPH_H

#include <stdint.h>
#include <stddef.h>

/* Versioned E-Graph (equality saturation with snapshot/rollback) */
#define EG_MAX_NODES   1024
#define EG_MAX_CLASSES 1024
#define EG_MAX_HISTORY 8

typedef enum {
    EN_CONST = 0,
    EN_VAR,
    EN_ADD,
    EN_SUB,
    EN_MUL,
    EN_DIV,
    EN_SHL,
    EN_SHR,
    EN_AND,
    EN_OR,
    EN_XOR,
    EN_NEG,
    EN_BOUNDS_CHK,
    EN_SELECT
} eop_t;

typedef struct {
    eop_t   op;
    int64_t imm;      /* value for EN_CONST, var id for EN_VAR */
    int     c0;       /* left e-class id or -1 */
    int     c1;       /* right e-class id or -1 */
    int     eclass;   /* owning e-class */
    int     alive;
} enode_t;

typedef struct {
    int     parent[EG_MAX_CLASSES];
    enode_t nodes[EG_MAX_NODES];
    int     num_classes;
    int     num_nodes;
} egraph_state_t;

typedef struct {
    egraph_state_t cur;
    egraph_state_t snapshots[EG_MAX_HISTORY];
    int            num_snapshots;
    int            rewrites_applied;
    int            strict_modular; /* 1 disables (a*c)/c -> a unless overflow-free */
    int            bounds_elided;
} egraph_t;

typedef struct {
    int     iv_var;      /* induction variable id (matches EN_VAR imm, >= 0) */
    int64_t init;        /* initial value of iv */
    int64_t step;        /* constant stride (e.g., +1) */
    int     limit_var;   /* >= 0 if bounded by symbolic var (e.g., n), else -1 */
    int64_t limit_const; /* used when limit_var < 0 */
    int     strict_lt;   /* 1 for iv < limit, 0 for iv <= limit */
} eg_loop_ctx_t;

void eg_init(egraph_t *eg);
int  eg_find(egraph_t *eg, int id);
int  eg_add(egraph_t *eg, eop_t op, int64_t imm, int c0, int c1);
int  eg_add_const(egraph_t *eg, int64_t v);
int  eg_add_var(egraph_t *eg, int var_id);
int  eg_union(egraph_t *eg, int a, int b);
int  eg_equiv(egraph_t *eg, int a, int b);
void eg_rebuild(egraph_t *eg);
int  eg_saturate(egraph_t *eg, int max_iters);

int  eg_snapshot(egraph_t *eg);
int  eg_rollback(egraph_t *eg, int snap_id);

int  eg_extract_cost(egraph_t *eg, int root_id, int *best_node_out);
void eg_format_best(egraph_t *eg, int root_id, char *buf, size_t cap);

/* Optimistic e-graph & proof-driven bounds-check elision (uses SMT difference logic) */
int  eg_is_loop_invariant(egraph_t *eg, int cid, const eg_loop_ctx_t *ctx);
int  eg_elide_bounds_checks(egraph_t *eg, const eg_loop_ctx_t *ctx, int *checked_out);

/* ViNext v5.0 — Plotkin Anti-Unification (LGG) & E-Graph Subtree Isomorphism */
#define EG_MAX_HOLES 16
typedef struct {
    int hole_id;
    int left_cid;
    int right_cid;
} eg_hole_t;

typedef struct {
    char      pattern[256]; /* S-expr / infix LGG with ?h0, ?h1, ... */
    int       shared_ops;   /* number of matched internal/constant nodes */
    int       num_holes;    /* number of distinct substitution metavariables */
    eg_hole_t holes[EG_MAX_HOLES];
    double    similarity;   /* shared_ops / (shared_ops + num_holes), in [0,1] */
} eg_anti_unify_t;

int  eg_anti_unify(egraph_t *eg, int c1, int c2, eg_anti_unify_t *out);
int  eg_subtree_isomorphic(egraph_t *eg, int c1, int c2);

#endif
