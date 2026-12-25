#ifndef VINEXT_FLAT_AST_H
#define VINEXT_FLAT_AST_H

/*
 * ViNext v11.0 — Flat AST (u32-indexed) + Proof-Gated Peephole (ægraph core)
 *
 * The tree is a contiguous array of nodes; every child is a u32 index instead
 * of a 64-bit pointer, so a whole function fits in a few hundred bytes and is
 * cache-resident.  Each function carries a u16 feature_mask so a phase can be
 * skipped in O(1) when the function does not need it.
 *
 * Peephole rewrites are only applied when the function mask has the matching
 * feature bit AND the global FA_FEAT_SMT_PROOF gate is set.  Every rule is
 * checked by flat_ast_verify_all_rules() against an explicit bounded domain;
 * the verify call must pass before any rewrite is allowed (fail-closed).
 * The verified rule table is the "proof-synthesized peephole rules" record.
 *
 * DGM >=3 approaches compared:
 *   1. flat u32 node array + explicit rule table (CHOSEN): cache-dense,
 *      rewrite is a single pass, rules are auditable and proof-gated,
 *   2. pointer AST with hash-consing: 24-byte nodes, pointer chasing,
 *   3. full e-graph saturation: best rewrite quality but O(nodes*iterations)
 *      with union-find traffic; rejected for the <=150 KB compiler budget.
 */

#include <stddef.h>
#include <stdint.h>

#define FLAT_AST_MAX_NODES 256
#define FLAT_AST_MAX_FUNCS 32
#define FLAT_AST_MAX_RULES 24
#define FLAT_AST_MAX_VARS  16
#define FLAT_AST_MAX_DEPTH 64

typedef enum {
    FA_CONST = 0,
    FA_VAR,
    FA_ADD,
    FA_SUB,
    FA_MUL,
    FA_DIV,
    FA_MOD,
    FA_AND,
    FA_OR,
    FA_XOR,
    FA_SHL,
    FA_SHR,
    FA_NEG,
    FA_COPY
} fa_op_t;

typedef struct {
    fa_op_t  op;
    uint32_t a;   /* left child / operand (FA_CONST: unused) */
    uint32_t b;   /* right child / shift amount node (FA_CONST: unused) */
    int64_t  imm; /* FA_CONST value or FA_VAR symbol id */
} fa_node_t;

enum {
    FA_FEAT_CONST_FOLD = 1u << 0,
    FA_FEAT_STRENGTH   = 1u << 1,
    FA_FEAT_DEAD_ELIM  = 1u << 2,
    FA_FEAT_IDEMPOT    = 1u << 3,
    FA_FEAT_SMT_PROOF  = 1u << 4, /* master gate: rules carry a proof record */
    FA_FEAT_AUTO       = 0x1fu
};

typedef struct {
    const char *name;
    uint32_t    root;
    uint16_t    feature_mask;
    uint16_t    rewrites;
} fa_func_t;

typedef struct {
    fa_node_t nodes[FLAT_AST_MAX_NODES];
    uint32_t  count;
    fa_func_t funcs[FLAT_AST_MAX_FUNCS];
    uint32_t  func_count;
} flat_ast_t;

void       flat_ast_init(flat_ast_t *ast);
/* Append a node; returns its u32 index or UINT32_MAX when full. */
uint32_t   flat_ast_add(flat_ast_t *ast, fa_op_t op, uint32_t a, uint32_t b, int64_t imm);
uint32_t   flat_ast_const(flat_ast_t *ast, int64_t value);
uint32_t   flat_ast_var(flat_ast_t *ast, int64_t symbol);
int        flat_ast_func_add(flat_ast_t *ast, const char *name, uint32_t root, uint16_t mask);
void       flat_ast_func_set_mask(flat_ast_t *ast, uint32_t func, uint16_t mask);
int        flat_ast_func_has_feature(const flat_ast_t *ast, uint32_t func, uint16_t feature);

/* Rule table (proof-synthesized, verified by exhaustive bounded checks). */
typedef enum {
    FA_R_ADD_ZERO = 0,
    FA_R_SUB_ZERO,
    FA_R_MUL_ONE,
    FA_R_MUL_ZERO,
    FA_R_DIV_ONE,
    FA_R_MOD_ONE,
    FA_R_SUB_SELF,
    FA_R_MUL_POW2,
    FA_R_SHL_SHL,
    FA_R_SHL_ZERO,
    FA_R_CONST_FOLD,
    FA_R_OR_ZERO,
    FA_R_XOR_ZERO,
    FA_R_AND_ZERO,
    FA_R_NEG_NEG,
    FA_R_COPY_COPY,
    FA_R_COUNT
} fa_rule_id_t;

typedef struct {
    fa_rule_id_t id;
    const char  *name;
    uint16_t     feature;
    const char  *proof; /* bounded-domain proof description */
    uint8_t      verified;
} fa_rule_info_t;

const fa_rule_info_t *flat_ast_rule_table(size_t *count);
/* 1 = rule holds over its declared bounded domain, 0 = counterexample. */
int  flat_ast_rule_verified(fa_rule_id_t id);
/* Verify every rule; returns the number of verified rules ( == FA_R_COUNT ). */
int  flat_ast_verify_all_rules(void);

/* Apply every enabled, verified rule to one function to a fixpoint.
 * Returns rewrite count, or -1 when the proof gate is closed / func invalid. */
int  flat_ast_optimize(flat_ast_t *ast, uint32_t func_index);
/* Evaluate a node over a variable assignment.  *ok is 0 on unsupported op,
 * division by zero, shift out of range or int64 overflow. */
int64_t flat_ast_eval(const flat_ast_t *ast, uint32_t node,
                      const int64_t *vars, int *ok);

#endif /* VINEXT_FLAT_AST_H */
