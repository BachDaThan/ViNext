#ifndef GENESIS_TYPE_EFFECTS_H
#define GENESIS_TYPE_EFFECTS_H

#include <stddef.h>
#include <stdint.h>

/* Pillar 6: Gradual Typing + Algebraic Effect Rows */
typedef enum {
    TY_DYN = 0,
    TY_I64,
    TY_BOOL,
    TY_STR,
    TY_VOID
} vtype_t;

enum {
    EFF_PURE       = 0u,
    EFF_IO         = 1u << 0,
    EFF_STATE      = 1u << 1,
    EFF_NET        = 1u << 2,
    EFF_ALLOC      = 1u << 3,
    EFF_PAR_MAP    = 1u << 4,
    EFF_PAR_REDUCE = 1u << 5,
    EFF_MATMUL     = 1u << 6,
    EFF_SDF_BATCH  = 1u << 7,
    EFF_HEAL       = 1u << 8
};

int      type_consistent(vtype_t a, vtype_t b, int strict_mode);
int      effect_allowed(uint32_t performed, uint32_t allowed, uint32_t handled);
uint32_t effect_discharge(uint32_t performed, uint32_t handler_mask);

/* Pillar 5: Online Partial Evaluator (First Futamura Projection demo) */
typedef enum {
    PE_CONST = 0, PE_VAR, PE_ADD, PE_SUB, PE_MUL, PE_IFZ
} pe_op_t;

typedef struct pe_expr {
    pe_op_t op;
    int64_t imm;
    int     a, b, c; /* indices into pool */
} pe_expr_t;

#define PE_MAX_NODES 256
#define PE_MAX_VARS  16

typedef struct {
    pe_expr_t nodes[PE_MAX_NODES];
    int       len;
} pe_pool_t;

typedef struct {
    int     known[PE_MAX_VARS];
    int64_t val[PE_MAX_VARS];
} pe_env_t;

void    pe_init(pe_pool_t *p);
int     pe_add(pe_pool_t *p, pe_op_t op, int64_t imm, int a, int b, int c);
int     pe_specialize(pe_pool_t *p, int root, const pe_env_t *env);
int64_t pe_eval(const pe_pool_t *p, int root, const int64_t *vars);
int     pe_count_nodes(const pe_pool_t *p, int root);

/* Polyglot C-prototype mini-importer -> ViNext extern declaration */
int polyglot_import_c_proto(const char *c_proto, char *out_vn, size_t cap);

/* Second & Third Futamura Projections (Compiler & Compiler-Generator / cogen) */
typedef struct {
    char name[48];
    int  static_mask;   /* bitmask of PE_VAR indices bound at compile time (BT_STATIC) */
    int  nodes_before;
    int  nodes_after;
    int  folded_branches;
    int  emitted_ops;
} pe_cogen_report_t;

int pe_emit_residual_vn(const pe_pool_t *p, int root, const char *fn_name, char *out, size_t cap);
int pe_futamura_third_cogen(const char *lang_name, pe_pool_t *p, int interp_root,
                            const pe_env_t *static_env, char *out_c_or_vn, size_t cap,
                            pe_cogen_report_t *rep_out);

#endif
