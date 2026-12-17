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
    EN_NEG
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
} egraph_t;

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

#endif
