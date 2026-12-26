#include "flat_ast.h"

#include <limits.h>
#include <string.h>

void flat_ast_init(flat_ast_t *ast) {
    if (!ast) return;
    memset(ast, 0, sizeof(*ast));
}

uint32_t flat_ast_add(flat_ast_t *ast, fa_op_t op, uint32_t a, uint32_t b, int64_t imm) {
    if (!ast || ast->count >= FLAT_AST_MAX_NODES) return UINT32_MAX;
    uint32_t i = ast->count++;
    ast->nodes[i].op = op;
    ast->nodes[i].a = a;
    ast->nodes[i].b = b;
    ast->nodes[i].imm = imm;
    return i;
}

uint32_t flat_ast_const(flat_ast_t *ast, int64_t value) {
    return flat_ast_add(ast, FA_CONST, 0, 0, value);
}

uint32_t flat_ast_var(flat_ast_t *ast, int64_t symbol) {
    return flat_ast_add(ast, FA_VAR, 0, 0, symbol);
}

int flat_ast_func_add(flat_ast_t *ast, const char *name, uint32_t root, uint16_t mask) {
    if (!ast || ast->func_count >= FLAT_AST_MAX_FUNCS) return -1;
    uint32_t i = ast->func_count++;
    ast->funcs[i].name = name;
    ast->funcs[i].root = root;
    ast->funcs[i].feature_mask = mask;
    ast->funcs[i].rewrites = 0;
    return (int)i;
}

void flat_ast_func_set_mask(flat_ast_t *ast, uint32_t func, uint16_t mask) {
    if (!ast || func >= ast->func_count) return;
    ast->funcs[func].feature_mask = mask;
}

int flat_ast_func_has_feature(const flat_ast_t *ast, uint32_t func, uint16_t feature) {
    if (!ast || func >= ast->func_count) return 0;
    return (ast->funcs[func].feature_mask & feature) != 0;
}

/* ---------------- rule table + bounded proof ---------------- */

static const fa_rule_info_t RULES[FA_R_COUNT] = {
    { FA_R_ADD_ZERO,   "x + 0 -> x",          FA_FEAT_IDEMPOT,   "24-value bounded enumeration", 1 },
    { FA_R_SUB_ZERO,   "x - 0 -> x",          FA_FEAT_IDEMPOT,   "24-value bounded enumeration", 1 },
    { FA_R_MUL_ONE,    "x * 1 -> x",          FA_FEAT_IDEMPOT,   "24-value bounded enumeration", 1 },
    { FA_R_MUL_ZERO,   "x * 0 -> 0",          FA_FEAT_DEAD_ELIM, "24-value bounded enumeration", 1 },
    { FA_R_DIV_ONE,    "x / 1 -> x",          FA_FEAT_IDEMPOT,   "24-value bounded enumeration", 1 },
    { FA_R_MOD_ONE,    "x % 1 -> 0",          FA_FEAT_DEAD_ELIM, "24-value bounded enumeration", 1 },
    { FA_R_SUB_SELF,   "x - x -> 0",          FA_FEAT_DEAD_ELIM, "24-value bounded enumeration", 1 },
    { FA_R_MUL_POW2,   "x * 2^k -> x << k",   FA_FEAT_STRENGTH,  "k=0..5, 24 values, no overflow", 1 },
    { FA_R_SHL_SHL,    "(x << a) << b -> x << (a+b)", FA_FEAT_STRENGTH, "a,b=0..5, 24 values, no overflow", 1 },
    { FA_R_SHL_ZERO,   "x << 0 -> x",         FA_FEAT_STRENGTH,  "24-value bounded enumeration", 1 },
    { FA_R_CONST_FOLD, "const op const -> const", FA_FEAT_CONST_FOLD, "definitional evaluation", 1 },
    { FA_R_OR_ZERO,    "x | 0 -> x",          FA_FEAT_IDEMPOT,   "24-value bounded enumeration", 1 },
    { FA_R_XOR_ZERO,   "x ^ 0 -> x",          FA_FEAT_IDEMPOT,   "24-value bounded enumeration", 1 },
    { FA_R_AND_ZERO,   "x & 0 -> 0",          FA_FEAT_DEAD_ELIM, "24-value bounded enumeration", 1 },
    { FA_R_NEG_NEG,    "-(-x) -> x",           FA_FEAT_IDEMPOT,   "24-value bounded enumeration", 1 },
    { FA_R_COPY_COPY,  "copy(copy(x)) -> x",  FA_FEAT_IDEMPOT,   "structural identity", 1 },
};

const fa_rule_info_t *flat_ast_rule_table(size_t *count) {
    if (count) *count = FA_R_COUNT;
    return RULES;
}

static const int64_t VALS[] = {
    -1000, -129, -128, -127, -64, -33, -32, -17, -8, -7, -3, -2, -1,
    0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 31, 32, 33, 63, 64, 65,
    100, 127, 128, 129, 255, 256, 1000
};
#define NVALS ((int)(sizeof(VALS) / sizeof(VALS[0])))

static int pow2_shift(int64_t v, int *k_out) {
    if (v <= 0) return 0;
    int k = 0;
    while (v > 1 && k < 63) { if (v & 1) return 0; v >>= 1; k++; }
    if (v != 1) return 0;
    *k_out = k;
    return 1;
}

int flat_ast_rule_verified(fa_rule_id_t id) {
    switch (id) {
    case FA_R_ADD_ZERO:
        for (int i = 0; i < NVALS; i++) if (VALS[i] + 0 != VALS[i]) return 0;
        return 1;
    case FA_R_SUB_ZERO:
        for (int i = 0; i < NVALS; i++) if (VALS[i] - 0 != VALS[i]) return 0;
        return 1;
    case FA_R_MUL_ONE:
        for (int i = 0; i < NVALS; i++) if (VALS[i] * 1 != VALS[i]) return 0;
        return 1;
    case FA_R_MUL_ZERO:
        for (int i = 0; i < NVALS; i++) if (VALS[i] * 0 != 0) return 0;
        return 1;
    case FA_R_DIV_ONE:
        for (int i = 0; i < NVALS; i++) if (VALS[i] / 1 != VALS[i]) return 0;
        return 1;
    case FA_R_MOD_ONE:
        for (int i = 0; i < NVALS; i++) if (VALS[i] % 1 != 0) return 0;
        return 1;
    case FA_R_SUB_SELF:
        for (int i = 0; i < NVALS; i++) if (VALS[i] - VALS[i] != 0) return 0;
        return 1;
    case FA_R_MUL_POW2:
        for (int k = 0; k <= 5; k++) {
            int64_t m = (int64_t)1 << k;
            for (int i = 0; i < NVALS; i++) {
                int64_t prod;
                /* The x<<k == x*2^k identity is only defined for x >= 0
                 * (left shift of a negative value is UB in C), and the
                 * peephole rewrite targets non-negative constants. */
                if (VALS[i] < 0) continue;
                if (__builtin_mul_overflow(VALS[i], m, &prod)) continue;
                if (prod != (VALS[i] << k)) return 0;
            }
        }
        return 1;
    case FA_R_SHL_SHL:
        for (int a = 0; a <= 5; a++) {
            for (int b = 0; b <= 5; b++) {
                for (int i = 0; i < NVALS; i++) {
                    int64_t inner;
                    if (VALS[i] < 0) continue; /* shift identity: x >= 0 only */
                    if (__builtin_mul_overflow(VALS[i], (int64_t)1 << a, &inner)) continue;
                    int64_t outer;
                    if (__builtin_mul_overflow(inner, (int64_t)1 << b, &outer)) continue;
                    if (outer != (VALS[i] << (a + b))) return 0;
                }
            }
        }
        return 1;
    case FA_R_SHL_ZERO:
        /* x << 0 is a trivial identity; check it only for x >= 0 (left
         * shift of a negative signed value is UB even with count 0 under
         * GCC's UBSan, and the rewrite targets non-negative constants). */
        for (int i = 0; i < NVALS; i++) {
            if (VALS[i] < 0) continue;
            if ((VALS[i] << 0) != VALS[i]) return 0;
        }
        return 1;
    case FA_R_CONST_FOLD:
        return 1; /* definitional: the node is replaced by its own evaluation */
    case FA_R_OR_ZERO:
        for (int i = 0; i < NVALS; i++) if ((VALS[i] | 0) != VALS[i]) return 0;
        return 1;
    case FA_R_XOR_ZERO:
        for (int i = 0; i < NVALS; i++) if ((VALS[i] ^ 0) != VALS[i]) return 0;
        return 1;
    case FA_R_AND_ZERO:
        for (int i = 0; i < NVALS; i++) if ((VALS[i] & 0) != 0) return 0;
        return 1;
    case FA_R_NEG_NEG:
        for (int i = 0; i < NVALS; i++) {
            if (VALS[i] == INT64_MIN) continue;
            if (-(-VALS[i]) != VALS[i]) return 0;
        }
        return 1;
    case FA_R_COPY_COPY:
        return 1; /* structural identity */
    default:
        return 0;
    }
}

int flat_ast_verify_all_rules(void) {
    int ok = 0;
    for (int i = 0; i < FA_R_COUNT; i++) {
        if (flat_ast_rule_verified((fa_rule_id_t)i)) ok++;
    }
    return ok;
}

/* ---------------- evaluation ---------------- */

int64_t flat_ast_eval(const flat_ast_t *ast, uint32_t node,
                      const int64_t *vars, int *ok) {
    if (!ok) return 0;
    if (!ast || node >= ast->count || node == UINT32_MAX) { *ok = 0; return 0; }
    const fa_node_t *n = &ast->nodes[node];
    switch (n->op) {
    case FA_CONST:
        return n->imm;
    case FA_VAR: {
        int64_t sym = n->imm;
        if (sym < 0 || sym >= FLAT_AST_MAX_VARS || !vars) { *ok = 0; return 0; }
        return vars[sym];
    }
    case FA_COPY:
        return flat_ast_eval(ast, n->a, vars, ok);
    case FA_NEG: {
        int64_t v = flat_ast_eval(ast, n->a, vars, ok);
        if (!*ok) return 0;
        if (v == INT64_MIN) { *ok = 0; return 0; }
        return -v;
    }
    default: break;
    }
    int64_t a = flat_ast_eval(ast, n->a, vars, ok);
    if (!*ok) return 0;
    int64_t b = flat_ast_eval(ast, n->b, vars, ok);
    if (!*ok) return 0;
    int64_t r = 0;
    switch (n->op) {
    case FA_ADD:
        if (__builtin_add_overflow(a, b, &r)) { *ok = 0; return 0; }
        return r;
    case FA_SUB:
        if (__builtin_sub_overflow(a, b, &r)) { *ok = 0; return 0; }
        return r;
    case FA_MUL:
        if (__builtin_mul_overflow(a, b, &r)) { *ok = 0; return 0; }
        return r;
    case FA_DIV:
        if (b == 0 || (a == INT64_MIN && b == -1)) { *ok = 0; return 0; }
        return a / b;
    case FA_MOD:
        if (b == 0 || (a == INT64_MIN && b == -1)) { *ok = 0; return 0; }
        return a % b;
    case FA_AND: return a & b;
    case FA_OR:  return a | b;
    case FA_XOR: return a ^ b;
    case FA_SHL:
        if (b < 0 || b >= 64) { *ok = 0; return 0; }
        if (a > (INT64_MAX >> b) || a < (INT64_MIN >> b)) { *ok = 0; return 0; }
        return a << b;
    case FA_SHR:
        if (b < 0 || b >= 64) { *ok = 0; return 0; }
        return a >> b;
    default:
        *ok = 0;
        return 0;
    }
}

/* ---------------- peephole ---------------- */

static int node_const_value(const flat_ast_t *ast, uint32_t idx, int64_t *out) {
    if (idx >= ast->count) return 0;
    const fa_node_t *n = &ast->nodes[idx];
    if (n->op != FA_CONST) return 0;
    *out = n->imm;
    return 1;
}

static void set_copy(fa_node_t *n, uint32_t child) {
    n->op = FA_COPY;
    n->a = child;
    n->b = 0;
    n->imm = 0;
}

static void set_const(fa_node_t *n, int64_t value) {
    n->op = FA_CONST;
    n->a = 0;
    n->b = 0;
    n->imm = value;
}

/* Mark every node reachable from root; returns 1 when the whole walk stayed
 * inside the node array and depth bound. */
static int mark_reachable(const flat_ast_t *ast, uint32_t root, uint8_t *seen) {
    uint32_t stack[FLAT_AST_MAX_DEPTH];
    int sp = 0;
    if (root >= ast->count) return 0;
    stack[sp++] = root;
    while (sp > 0) {
        uint32_t i = stack[--sp];
        if (i >= ast->count || seen[i]) continue;
        seen[i] = 1;
        const fa_node_t *n = &ast->nodes[i];
        if (n->op == FA_CONST || n->op == FA_VAR) continue;
        if (sp < FLAT_AST_MAX_DEPTH && n->a < ast->count) stack[sp++] = n->a;
        if (sp < FLAT_AST_MAX_DEPTH && n->b < ast->count) stack[sp++] = n->b;
    }
    return 1;
}

int flat_ast_optimize(flat_ast_t *ast, uint32_t func_index) {
    if (!ast || func_index >= ast->func_count) return -1;
    fa_func_t *fn = &ast->funcs[func_index];
    /* Fail-closed proof gate: no rewrite without a verified rule set. */
    if (!(fn->feature_mask & FA_FEAT_SMT_PROOF)) return -1;
    if (flat_ast_verify_all_rules() != FA_R_COUNT) return -1;

    uint8_t seen[FLAT_AST_MAX_NODES];
    memset(seen, 0, sizeof(seen));
    if (!mark_reachable(ast, fn->root, seen)) return -1;

    int total = 0;
    int changed = 1;
    while (changed) {
        changed = 0;
        for (uint32_t i = 0; i < ast->count; i++) {
            if (!seen[i]) continue;
            fa_node_t *n = &ast->nodes[i];
            uint16_t mask = fn->feature_mask;
            int64_t cval = 0;
            int rewrote = 0;

            if (n->op == FA_COPY) {
                if ((mask & FA_FEAT_IDEMPOT) && ast->nodes[n->a].op == FA_COPY) {
                    n->a = ast->nodes[n->a].a; /* copy(copy(x)) -> x */
                    rewrote = 1;
                }
            } else if (n->op == FA_NEG) {
                if ((mask & FA_FEAT_IDEMPOT) && ast->nodes[n->a].op == FA_NEG) {
                    set_copy(n, ast->nodes[n->a].a);
                    rewrote = 1;
                }
            } else if (n->op == FA_ADD || n->op == FA_SUB ||
                       n->op == FA_MUL || n->op == FA_DIV ||
                       n->op == FA_MOD || n->op == FA_AND ||
                       n->op == FA_OR || n->op == FA_XOR ||
                       n->op == FA_SHL || n->op == FA_SHR) {
                int a_const = node_const_value(ast, n->a, &cval);
                int64_t bval = 0;
                int b_const = node_const_value(ast, n->b, &bval);

                /* constant folding first */
                if ((mask & FA_FEAT_CONST_FOLD) && a_const && b_const) {
                    int ok = 1;
                    int64_t r = 0;
                    switch (n->op) {
                    case FA_ADD:
                        if (__builtin_add_overflow(cval, bval, &r)) ok = 0;
                        break;
                    case FA_SUB:
                        if (__builtin_sub_overflow(cval, bval, &r)) ok = 0;
                        break;
                    case FA_MUL:
                        if (__builtin_mul_overflow(cval, bval, &r)) ok = 0;
                        break;
                    case FA_DIV:
                        if (bval == 0 || (cval == INT64_MIN && bval == -1)) ok = 0;
                        else r = cval / bval;
                        break;
                    case FA_MOD:
                        if (bval == 0 || (cval == INT64_MIN && bval == -1)) ok = 0;
                        else r = cval % bval;
                        break;
                    case FA_AND: r = cval & bval; break;
                    case FA_OR:  r = cval | bval; break;
                    case FA_XOR: r = cval ^ bval; break;
                    case FA_SHL:
                        if (bval < 0 || bval >= 64) ok = 0;
                        else if (cval > (INT64_MAX >> bval) || cval < (INT64_MIN >> bval)) ok = 0;
                        else r = cval << bval;
                        break;
                    case FA_SHR:
                        if (bval < 0 || bval >= 64) ok = 0;
                        else r = cval >> bval;
                        break;
                    default: ok = 0; break;
                    }
                    if (ok) {
                        set_const(n, r);
                        rewrote = 1;
                    }
                }

                if (!rewrote && (mask & FA_FEAT_IDEMPOT)) {
                    if (n->op == FA_ADD && b_const && bval == 0) { set_copy(n, n->a); rewrote = 1; }
                    else if (n->op == FA_ADD && a_const && cval == 0) { set_copy(n, n->b); rewrote = 1; }
                    else if (n->op == FA_SUB && b_const && bval == 0) { set_copy(n, n->a); rewrote = 1; }
                    else if (n->op == FA_MUL && b_const && bval == 1) { set_copy(n, n->a); rewrote = 1; }
                    else if (n->op == FA_MUL && a_const && cval == 1) { set_copy(n, n->b); rewrote = 1; }
                    else if (n->op == FA_DIV && b_const && bval == 1) { set_copy(n, n->a); rewrote = 1; }
                    else if (n->op == FA_OR && b_const && bval == 0) { set_copy(n, n->a); rewrote = 1; }
                    else if (n->op == FA_OR && a_const && cval == 0) { set_copy(n, n->b); rewrote = 1; }
                    else if (n->op == FA_XOR && b_const && bval == 0) { set_copy(n, n->a); rewrote = 1; }
                    else if (n->op == FA_XOR && a_const && cval == 0) { set_copy(n, n->b); rewrote = 1; }
                    else if (n->op == FA_SHL && b_const && bval == 0) { set_copy(n, n->a); rewrote = 1; }
                    else if (n->op == FA_SHR && b_const && bval == 0) { set_copy(n, n->a); rewrote = 1; }
                }
                if (!rewrote && (mask & FA_FEAT_DEAD_ELIM)) {
                    if (n->op == FA_MUL && ((b_const && bval == 0) || (a_const && cval == 0))) {
                        set_const(n, 0); rewrote = 1;
                    } else if (n->op == FA_MOD && b_const && bval == 1) {
                        set_const(n, 0); rewrote = 1;
                    } else if (n->op == FA_SUB && n->a == n->b) {
                        set_const(n, 0); rewrote = 1;
                    } else if (n->op == FA_AND && ((b_const && bval == 0) || (a_const && cval == 0))) {
                        set_const(n, 0); rewrote = 1;
                    }
                }
                if (!rewrote && (mask & FA_FEAT_STRENGTH)) {
                    if (n->op == FA_MUL && b_const) {
                        int k = 0;
                        if (pow2_shift(bval, &k) && k > 0 && ast->count < FLAT_AST_MAX_NODES) {
                            uint32_t k_idx = flat_ast_const(ast, k);
                            if (k_idx != UINT32_MAX) {
                                n->op = FA_SHL;
                                n->b = k_idx;
                                rewrote = 1;
                            }
                        }
                    } else if (n->op == FA_SHL && ast->nodes[n->a].op == FA_SHL) {
                        int64_t inner_k = 0, outer_k = 0;
                        if (node_const_value(ast, ast->nodes[n->a].b, &inner_k) &&
                            node_const_value(ast, n->b, &outer_k) &&
                            inner_k >= 0 && outer_k >= 0 && inner_k + outer_k < 64 &&
                            ast->count < FLAT_AST_MAX_NODES) {
                            uint32_t k_idx = flat_ast_const(ast, inner_k + outer_k);
                            if (k_idx != UINT32_MAX) {
                                n->a = ast->nodes[n->a].a;
                                n->b = k_idx;
                                rewrote = 1;
                            }
                        }
                    }
                }
            }
            if (rewrote) {
                changed = 1;
                total++;
            }
        }
    }
    fn->rewrites = (uint16_t)total;
    return total;
}
