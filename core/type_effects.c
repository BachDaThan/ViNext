#include "type_effects.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

int type_consistent(vtype_t a, vtype_t b, int strict_mode) {
    if (a == b) return 1;
    if (!strict_mode && (a == TY_DYN || b == TY_DYN)) return 1;
    return 0;
}

uint32_t effect_discharge(uint32_t performed, uint32_t handler_mask) {
    return performed & ~handler_mask;
}

int effect_allowed(uint32_t performed, uint32_t allowed, uint32_t handled) {
    uint32_t residual = effect_discharge(performed, handled);
    return (residual & ~allowed) == 0u;
}

void pe_init(pe_pool_t *p) { p->len = 0; }

int pe_add(pe_pool_t *p, pe_op_t op, int64_t imm, int a, int b, int c) {
    if (p->len >= PE_MAX_NODES) return -1;
    p->nodes[p->len] = (pe_expr_t){ op, imm, a, b, c };
    return p->len++;
}

int pe_specialize(pe_pool_t *p, int root, const pe_env_t *env) {
    if (root < 0) return -1;
    pe_expr_t e = p->nodes[root];
    if (e.op == PE_CONST) return root;
    if (e.op == PE_VAR) {
        if (e.imm >= 0 && e.imm < PE_MAX_VARS && env->known[e.imm]) {
            return pe_add(p, PE_CONST, env->val[e.imm], -1, -1, -1);
        }
        return root;
    }
    if (e.op == PE_IFZ) {
        int sc = pe_specialize(p, e.a, env);
        if (p->nodes[sc].op == PE_CONST) {
            return pe_specialize(p, p->nodes[sc].imm == 0 ? e.b : e.c, env);
        }
        int st = pe_specialize(p, e.b, env);
        int sf = pe_specialize(p, e.c, env);
        return pe_add(p, PE_IFZ, 0, sc, st, sf);
    }
    int sa = pe_specialize(p, e.a, env);
    int sb = pe_specialize(p, e.b, env);
    int ka = (p->nodes[sa].op == PE_CONST), kb = (p->nodes[sb].op == PE_CONST);
    int64_t va = p->nodes[sa].imm, vb = p->nodes[sb].imm;
    if (ka && kb) {
        uint64_t ua = (uint64_t)va, ub = (uint64_t)vb;
        if (e.op == PE_ADD) return pe_add(p, PE_CONST, (int64_t)(ua + ub), -1, -1, -1);
        if (e.op == PE_SUB) return pe_add(p, PE_CONST, (int64_t)(ua - ub), -1, -1, -1);
        if (e.op == PE_MUL) return pe_add(p, PE_CONST, (int64_t)(ua * ub), -1, -1, -1);
    }
    if (e.op == PE_ADD) {
        if (ka && va == 0) return sb;
        if (kb && vb == 0) return sa;
    }
    if (e.op == PE_SUB && kb && vb == 0) return sa;
    if (e.op == PE_MUL) {
        if ((ka && va == 0) || (kb && vb == 0)) return pe_add(p, PE_CONST, 0, -1, -1, -1);
        if (ka && va == 1) return sb;
        if (kb && vb == 1) return sa;
    }
    return pe_add(p, e.op, 0, sa, sb, -1);
}

int64_t pe_eval(const pe_pool_t *p, int root, const int64_t *vars) {
    pe_expr_t e = p->nodes[root];
    switch (e.op) {
    case PE_CONST: return e.imm;
    case PE_VAR:   return vars[e.imm];
    case PE_ADD:   return (int64_t)((uint64_t)pe_eval(p, e.a, vars) + (uint64_t)pe_eval(p, e.b, vars));
    case PE_SUB:   return (int64_t)((uint64_t)pe_eval(p, e.a, vars) - (uint64_t)pe_eval(p, e.b, vars));
    case PE_MUL:   return (int64_t)((uint64_t)pe_eval(p, e.a, vars) * (uint64_t)pe_eval(p, e.b, vars));
    case PE_IFZ:   return pe_eval(p, e.a, vars) == 0 ? pe_eval(p, e.b, vars) : pe_eval(p, e.c, vars);
    default:       return 0;
    }
}

int pe_count_nodes(const pe_pool_t *p, int root) {
    if (root < 0) return 0;
    pe_expr_t e = p->nodes[root];
    if (e.op == PE_CONST || e.op == PE_VAR) return 1;
    if (e.op == PE_IFZ) return 1 + pe_count_nodes(p, e.a) + pe_count_nodes(p, e.b) + pe_count_nodes(p, e.c);
    return 1 + pe_count_nodes(p, e.a) + pe_count_nodes(p, e.b);
}

static const char *map_c_type(const char *t) {
    if (strstr(t, "void") && !strchr(t, '*')) return "void";
    if (strstr(t, "char") && strchr(t, '*')) return "str";
    if (strstr(t, "bool")) return "bool";
    return "i64";
}

int polyglot_import_c_proto(const char *c_proto, char *out_vn, size_t cap) {
    const char *lp = strchr(c_proto, '(');
    const char *rp = lp ? strchr(lp, ')') : NULL;
    if (!lp || !rp || lp == c_proto) return -1;
    /* Find function name right before '(' */
    const char *end = lp;
    while (end > c_proto && isspace((unsigned char)end[-1])) end--;
    const char *start = end;
    while (start > c_proto && (isalnum((unsigned char)start[-1]) || start[-1] == '_')) start--;
    if (start == end) return -1;
    char fname[64], rtype[64];
    size_t flen = (size_t)(end - start);
    if (flen >= sizeof(fname)) flen = sizeof(fname) - 1;
    memcpy(fname, start, flen); fname[flen] = '\0';
    size_t rlen = (size_t)(start - c_proto);
    if (rlen >= sizeof(rtype)) rlen = sizeof(rtype) - 1;
    memcpy(rtype, c_proto, rlen); rtype[rlen] = '\0';

    int n = snprintf(out_vn, cap, "extern \"C\" fn %s(", fname);
    if (n < 0 || (size_t)n >= cap) return -1;
    size_t pos = (size_t)n;
    const char *p = lp + 1;
    int pidx = 0;
    while (p < rp) {
        while (p < rp && isspace((unsigned char)*p)) p++;
        if (p >= rp) break;
        const char *comma = p;
        while (comma < rp && *comma != ',') comma++;
        char seg[64];
        size_t slen = (size_t)(comma - p);
        while (slen > 0 && isspace((unsigned char)p[slen - 1])) slen--;
        if (slen >= sizeof(seg)) slen = sizeof(seg) - 1;
        memcpy(seg, p, slen); seg[slen] = '\0';
        if (strcmp(seg, "void") != 0 && slen > 0) {
            if (pidx > 0) pos += (size_t)snprintf(out_vn + pos, cap - pos, ", ");
            pos += (size_t)snprintf(out_vn + pos, cap - pos, "p%d: %s", pidx, map_c_type(seg));
            pidx++;
        }
        p = (comma < rp) ? comma + 1 : rp;
    }
    snprintf(out_vn + pos, cap - pos, ") -> %s;", map_c_type(rtype));
    return 0;
}
