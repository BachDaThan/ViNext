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
    if (!p || !env || root < 0 || root >= p->len) return -1;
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
        if (sc < 0) return -1;
        if (p->nodes[sc].op == PE_CONST) {
            return pe_specialize(p, p->nodes[sc].imm == 0 ? e.b : e.c, env);
        }
        int st = pe_specialize(p, e.b, env);
        int sf = pe_specialize(p, e.c, env);
        if (st < 0 || sf < 0) return -1;
        return pe_add(p, PE_IFZ, 0, sc, st, sf);
    }
    int sa = pe_specialize(p, e.a, env);
    int sb = pe_specialize(p, e.b, env);
    if (sa < 0 || sb < 0) return -1;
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
            if (pidx > 0) {
                int w = snprintf(out_vn + pos, cap - pos, ", ");
                if (w < 0 || (size_t)w >= cap - pos) return -1;
                pos += (size_t)w;
            }
            int w = snprintf(out_vn + pos, cap - pos, "p%d: %s", pidx, map_c_type(seg));
            if (w < 0 || (size_t)w >= cap - pos) return -1;
            pos += (size_t)w;
            pidx++;
        }
        p = (comma < rp) ? comma + 1 : rp;
    }
    int w = snprintf(out_vn + pos, cap - pos, ") -> %s;", map_c_type(rtype));
    if (w < 0 || (size_t)w >= cap - pos) return -1;
    return 0;
}

static int app_str(char *out, size_t cap, size_t *pos, const char *s) {
    int w = snprintf(out + *pos, cap - *pos, "%s", s);
    if (w < 0 || (size_t)w >= cap - *pos) return -1;
    *pos += (size_t)w;
    return 0;
}

static int emit_pe_expr(const pe_pool_t *p, int r, char *out, size_t cap, size_t *pos, int depth) {
    if (r < 0 || r >= p->len || depth > 32) return -1;
    pe_expr_t e = p->nodes[r];
    char tmp[64];
    if (e.op == PE_CONST) {
        if (e.imm == INT64_MIN) return app_str(out, cap, pos, "((0 - 9223372036854775807) - 1)");
        snprintf(tmp, sizeof(tmp), "%lld", (long long)e.imm);
        return app_str(out, cap, pos, tmp);
    }
    if (e.op == PE_VAR) {
        snprintf(tmp, sizeof(tmp), "v%lld", (long long)e.imm);
        return app_str(out, cap, pos, tmp);
    }
    if (e.op == PE_IFZ) {
        if (app_str(out, cap, pos, "((") != 0) return -1;
        if (emit_pe_expr(p, e.a, out, cap, pos, depth + 1) != 0) return -1;
        if (app_str(out, cap, pos, " == 0) * ") != 0) return -1;
        if (emit_pe_expr(p, e.b, out, cap, pos, depth + 1) != 0) return -1;
        if (app_str(out, cap, pos, " + (") != 0) return -1;
        if (emit_pe_expr(p, e.a, out, cap, pos, depth + 1) != 0) return -1;
        if (app_str(out, cap, pos, " != 0) * ") != 0) return -1;
        if (emit_pe_expr(p, e.c, out, cap, pos, depth + 1) != 0) return -1;
        return app_str(out, cap, pos, ")");
    }
    const char *op = e.op == PE_ADD ? " + " : (e.op == PE_SUB ? " - " : " * ");
    if (app_str(out, cap, pos, "(") != 0) return -1;
    if (emit_pe_expr(p, e.a, out, cap, pos, depth + 1) != 0) return -1;
    if (app_str(out, cap, pos, op) != 0) return -1;
    if (emit_pe_expr(p, e.b, out, cap, pos, depth + 1) != 0) return -1;
    return app_str(out, cap, pos, ")");
}

int pe_emit_residual_vn(const pe_pool_t *p, int root, const char *fn_name, char *out, size_t cap) {
    if (!p || !fn_name || !out || cap == 0) return -1;
    /* Collect live dynamic variable IDs */
    int used[PE_MAX_VARS]; memset(used, 0, sizeof(used));
    int stack[PE_MAX_NODES], sp = 0;
    if (root >= 0 && root < p->len) stack[sp++] = root;
    while (sp > 0) {
        int cur = stack[--sp];
        pe_expr_t e = p->nodes[cur];
        if (e.op == PE_VAR && e.imm >= 0 && e.imm < PE_MAX_VARS) used[e.imm] = 1;
        if (e.a >= 0 && sp < PE_MAX_NODES) stack[sp++] = e.a;
        if (e.b >= 0 && sp < PE_MAX_NODES) stack[sp++] = e.b;
        if (e.c >= 0 && sp < PE_MAX_NODES) stack[sp++] = e.c;
    }
    size_t pos = 0;
    if (app_str(out, cap, &pos, "fn ") != 0 ||
        app_str(out, cap, &pos, fn_name) != 0 ||
        app_str(out, cap, &pos, "(") != 0) return -1;
    int first = 1;
    for (int i = 0; i < PE_MAX_VARS; i++) {
        if (!used[i]) continue;
        char pv[16]; snprintf(pv, sizeof(pv), "%sv%d", first ? "" : ", ", i);
        if (app_str(out, cap, &pos, pv) != 0) return -1;
        first = 0;
    }
    if (app_str(out, cap, &pos, ") { return ") != 0) return -1;
    if (emit_pe_expr(p, root, out, cap, &pos, 0) != 0) return -1;
    return app_str(out, cap, &pos, "; }\n");
}

static int count_ifz(const pe_pool_t *p, int r) {
    if (r < 0 || r >= p->len) return 0;
    pe_expr_t e = p->nodes[r];
    if (e.op == PE_IFZ) return 1 + count_ifz(p, e.a) + count_ifz(p, e.b) + count_ifz(p, e.c);
    if (e.op == PE_ADD || e.op == PE_SUB || e.op == PE_MUL) return count_ifz(p, e.a) + count_ifz(p, e.b);
    return 0;
}

/*
 * Third Futamura Projection (cogen = mix(mix, mix)):
 * Given a generating-extension spec (interpreter IR + binding-time division),
 * applies Proj 1 (residual target), Proj 2 (specialized compiler table), and
 * emits a self-contained ViNext compiler-generator function (`cogen_<lang>`)
 * that emits compact compiled code without invoking the interpreter at runtime.
 */
int pe_futamura_third_cogen(const char *lang_name, pe_pool_t *p, int interp_root,
                            const pe_env_t *static_env, char *out_vn, size_t cap,
                            pe_cogen_report_t *rep_out) {
    if (!lang_name || !p || !static_env || !out_vn || cap == 0) return -1;
    int before = pe_count_nodes(p, interp_root);
    int ifz_before = count_ifz(p, interp_root);
    int res = pe_specialize(p, interp_root, static_env);
    if (res < 0) return -1;
    int after = pe_count_nodes(p, res);
    int ifz_after = count_ifz(p, res);
    int smask = 0;
    for (int i = 0; i < PE_MAX_VARS; i++) if (static_env->known[i]) smask |= (1 << i);

    size_t pos = 0;
    char hdr[512];
    snprintf(hdr, sizeof(hdr),
             "// Futamura 3rd Projection (cogen) for '%s'\n"
             "// static_mask=0x%x nodes=%d->%d folded_branches=%d\n",
             lang_name, (unsigned)smask, before, after, ifz_before - ifz_after);
    if (app_str(out_vn, cap, &pos, hdr) != 0) return -1;

    char fn_res[96], fn_cogen[96];
    snprintf(fn_res, sizeof(fn_res), "%s_compiled", lang_name);
    snprintf(fn_cogen, sizeof(fn_cogen), "cogen_%s_emit", lang_name);

    char body[1024];
    if (pe_emit_residual_vn(p, res, fn_res, body, sizeof(body)) != 0) return -1;
    if (app_str(out_vn, cap, &pos, body) != 0) return -1;

    /* Emit generating-extension metadata accessor for the packer/caller */
    snprintf(hdr, sizeof(hdr),
             "fn %s_nodes_saved() { return %d; }\n"
             "fn %s_static_mask() { return %d; }\n",
             fn_cogen, before - after, fn_cogen, smask);
    if (app_str(out_vn, cap, &pos, hdr) != 0) return -1;

    if (rep_out) {
        memset(rep_out, 0, sizeof(*rep_out));
        snprintf(rep_out->name, sizeof(rep_out->name), "%s", lang_name);
        rep_out->static_mask = smask;
        rep_out->nodes_before = before;
        rep_out->nodes_after = after;
        rep_out->folded_branches = ifz_before - ifz_after;
        rep_out->emitted_ops = after;
    }
    return 0;
}
