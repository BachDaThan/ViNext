#include "egraph.h"
#include "smt.h"
#include <stdio.h>
#include <string.h>

void eg_init(egraph_t *eg) { memset(eg, 0, sizeof(*eg)); }

int eg_find(egraph_t *eg, int id) {
    if (id < 0 || id >= eg->cur.num_classes) return -1;
    while (eg->cur.parent[id] != id) {
        eg->cur.parent[id] = eg->cur.parent[eg->cur.parent[id]];
        id = eg->cur.parent[id];
    }
    return id;
}

static enode_t canonicalize(egraph_t *eg, enode_t n) {
    if (n.c0 >= 0) n.c0 = eg_find(eg, n.c0);
    if (n.c1 >= 0) n.c1 = eg_find(eg, n.c1);
    return n;
}

static int node_same(const enode_t *a, const enode_t *b) {
    return a->op == b->op && a->imm == b->imm && a->c0 == b->c0 && a->c1 == b->c1;
}

int eg_add(egraph_t *eg, eop_t op, int64_t imm, int c0, int c1) {
    enode_t n = { op, imm, c0, c1, -1, 1 };
    n = canonicalize(eg, n);
    for (int i = 0; i < eg->cur.num_nodes; i++) {
        if (eg->cur.nodes[i].alive && node_same(&eg->cur.nodes[i], &n)) {
            return eg_find(eg, eg->cur.nodes[i].eclass);
        }
    }
    if (eg->cur.num_nodes >= EG_MAX_NODES || eg->cur.num_classes >= EG_MAX_CLASSES) return -1;
    int cid = eg->cur.num_classes++;
    eg->cur.parent[cid] = cid;
    n.eclass = cid;
    eg->cur.nodes[eg->cur.num_nodes++] = n;
    return cid;
}

int eg_add_const(egraph_t *eg, int64_t v) { return eg_add(eg, EN_CONST, v, -1, -1); }
int eg_add_var(egraph_t *eg, int var_id)  { return eg_add(eg, EN_VAR, var_id, -1, -1); }

int eg_union(egraph_t *eg, int a, int b) {
    if (a < 0 || b < 0) return -1;
    a = eg_find(eg, a);
    b = eg_find(eg, b);
    if (a == b) return a;
    if (a > b) { int t = a; a = b; b = t; }
    eg->cur.parent[b] = a;
    return a;
}

int eg_equiv(egraph_t *eg, int a, int b) { return eg_find(eg, a) == eg_find(eg, b); }

void eg_rebuild(egraph_t *eg) {
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int i = 0; i < eg->cur.num_nodes; i++) {
            if (!eg->cur.nodes[i].alive) continue;
            eg->cur.nodes[i] = canonicalize(eg, eg->cur.nodes[i]);
            eg->cur.nodes[i].eclass = eg_find(eg, eg->cur.nodes[i].eclass);
        }
        for (int i = 0; i < eg->cur.num_nodes; i++) {
            if (!eg->cur.nodes[i].alive) continue;
            for (int j = i + 1; j < eg->cur.num_nodes; j++) {
                if (!eg->cur.nodes[j].alive) continue;
                if (node_same(&eg->cur.nodes[i], &eg->cur.nodes[j])) {
                    int ca = eg_find(eg, eg->cur.nodes[i].eclass);
                    int cb = eg_find(eg, eg->cur.nodes[j].eclass);
                    if (ca != cb) { eg_union(eg, ca, cb); changed = 1; }
                    eg->cur.nodes[j].alive = 0;
                }
            }
        }
    }
}

static int class_const(egraph_t *eg, int cid, int64_t *val) {
    cid = eg_find(eg, cid);
    for (int i = 0; i < eg->cur.num_nodes; i++) {
        enode_t *n = &eg->cur.nodes[i];
        if (n->alive && eg_find(eg, n->eclass) == cid && n->op == EN_CONST) {
            *val = n->imm;
            return 1;
        }
    }
    return 0;
}

typedef struct { int a; int b; } pending_t;

static void push_u(pending_t *p, int *np, int maxp, int a, int b) {
    if (a >= 0 && b >= 0 && a != b && *np < maxp) {
        p[*np].a = a; p[*np].b = b; (*np)++;
    }
}

int eg_saturate(egraph_t *eg, int max_iters) {
    pending_t pend[512];
    int total_merges = 0;
    for (int it = 0; it < max_iters; it++) {
        int np = 0;
        int snap_n = eg->cur.num_nodes;
        for (int i = 0; i < snap_n && np < 500; i++) {
            enode_t n = eg->cur.nodes[i];
            if (!n.alive) continue;
            int cid = eg_find(eg, n.eclass);
            int64_t v0 = 0, v1 = 0;
            int h0 = (n.c0 >= 0) && class_const(eg, n.c0, &v0);
            int h1 = (n.c1 >= 0) && class_const(eg, n.c1, &v1);

            /* Constant folding */
            if (n.op == EN_NEG && h0) {
                push_u(pend, &np, 512, cid, eg_add_const(eg, (int64_t)(0ULL - (uint64_t)v0)));
            }
            if (h0 && h1) {
                uint64_t u0 = (uint64_t)v0, u1 = (uint64_t)v1;
                if (n.op == EN_ADD) push_u(pend, &np, 512, cid, eg_add_const(eg, (int64_t)(u0 + u1)));
                if (n.op == EN_SUB) push_u(pend, &np, 512, cid, eg_add_const(eg, (int64_t)(u0 - u1)));
                if (n.op == EN_MUL) push_u(pend, &np, 512, cid, eg_add_const(eg, (int64_t)(u0 * u1)));
                if (n.op == EN_DIV && v1 != 0 && !(v0 == INT64_MIN && v1 == -1))
                    push_u(pend, &np, 512, cid, eg_add_const(eg, v0 / v1));
                if (n.op == EN_SHL && v1 >= 0 && v1 < 64)
                    push_u(pend, &np, 512, cid, eg_add_const(eg, (int64_t)(u0 << v1)));
                if (n.op == EN_SHR && v1 >= 0 && v1 < 64) {
                    int64_t sr = (v0 < 0) ? (int64_t)(~((~u0) >> v1)) : (int64_t)(u0 >> v1);
                    push_u(pend, &np, 512, cid, eg_add_const(eg, sr));
                }
                if (n.op == EN_AND) push_u(pend, &np, 512, cid, eg_add_const(eg, v0 & v1));
                if (n.op == EN_OR)  push_u(pend, &np, 512, cid, eg_add_const(eg, v0 | v1));
                if (n.op == EN_XOR) push_u(pend, &np, 512, cid, eg_add_const(eg, v0 ^ v1));
            }
            /* Algebraic identities */
            if (n.op == EN_ADD) {
                if (h1 && v1 == 0) push_u(pend, &np, 512, cid, n.c0);
                if (h0 && v0 == 0) push_u(pend, &np, 512, cid, n.c1);
                if (eg_equiv(eg, n.c0, n.c1))
                    push_u(pend, &np, 512, cid, eg_add(eg, EN_SHL, 0, n.c0, eg_add_const(eg, 1)));
                push_u(pend, &np, 512, cid, eg_add(eg, EN_ADD, 0, n.c1, n.c0));
            }
            if (n.op == EN_SUB) {
                if (h1 && v1 == 0) push_u(pend, &np, 512, cid, n.c0);
                if (eg_equiv(eg, n.c0, n.c1)) push_u(pend, &np, 512, cid, eg_add_const(eg, 0));
                /* (x + y) - y -> x */
                int lc = eg_find(eg, n.c0);
                for (int j = 0; j < snap_n; j++) {
                    enode_t m = eg->cur.nodes[j];
                    if (m.alive && eg_find(eg, m.eclass) == lc && m.op == EN_ADD) {
                        if (eg_equiv(eg, m.c1, n.c1)) push_u(pend, &np, 512, cid, m.c0);
                    }
                }
            }
            if (n.op == EN_MUL) {
                if ((h1 && v1 == 0) || (h0 && v0 == 0)) push_u(pend, &np, 512, cid, eg_add_const(eg, 0));
                if (h1 && v1 == 1) push_u(pend, &np, 512, cid, n.c0);
                if (h0 && v0 == 1) push_u(pend, &np, 512, cid, n.c1);
                /* Strength reduction: x * 2^k -> x << k */
                if (h1 && v1 > 1 && (v1 & (v1 - 1)) == 0) {
                    int k = 0; int64_t t = v1; while (t > 1) { t >>= 1; k++; }
                    push_u(pend, &np, 512, cid, eg_add(eg, EN_SHL, 0, n.c0, eg_add_const(eg, k)));
                }
                push_u(pend, &np, 512, cid, eg_add(eg, EN_MUL, 0, n.c1, n.c0));
            }
            if (n.op == EN_DIV) {
                if (h1 && v1 == 1) push_u(pend, &np, 512, cid, n.c0);
                if (h1 && v1 != 0 && eg_equiv(eg, n.c0, n.c1)) push_u(pend, &np, 512, cid, eg_add_const(eg, 1));
                /* (a * c) / c -> a (exact integer arithmetic; disabled in strict_modular mode) */
                if (!eg->strict_modular && h1 && v1 != 0) {
                    int lc = eg_find(eg, n.c0);
                    for (int j = 0; j < snap_n; j++) {
                        enode_t m = eg->cur.nodes[j];
                        if (m.alive && eg_find(eg, m.eclass) == lc && m.op == EN_MUL) {
                            if (eg_equiv(eg, m.c1, n.c1)) push_u(pend, &np, 512, cid, m.c0);
                        }
                    }
                }
            }
            if (n.op == EN_XOR) {
                if (eg_equiv(eg, n.c0, n.c1)) push_u(pend, &np, 512, cid, eg_add_const(eg, 0));
                if (h1 && v1 == 0) push_u(pend, &np, 512, cid, n.c0);
                if (h0 && v0 == 0) push_u(pend, &np, 512, cid, n.c1);
            }
            if (n.op == EN_AND) {
                if ((h1 && v1 == 0) || (h0 && v0 == 0))
                    push_u(pend, &np, 512, cid, eg_add_const(eg, 0));
                if (h1 && v1 == -1) push_u(pend, &np, 512, cid, n.c0);
                if (h0 && v0 == -1) push_u(pend, &np, 512, cid, n.c1);
                if (eg_equiv(eg, n.c0, n.c1)) push_u(pend, &np, 512, cid, n.c0);
            }
            if (n.op == EN_OR) {
                if (h1 && v1 == 0) push_u(pend, &np, 512, cid, n.c0);
                if (h0 && v0 == 0) push_u(pend, &np, 512, cid, n.c1);
                if (eg_equiv(eg, n.c0, n.c1)) push_u(pend, &np, 512, cid, n.c0);
            }
            if (n.op == EN_SHL) {
                if (h1 && v1 == 0) push_u(pend, &np, 512, cid, n.c0);
                if (h1 && v1 == 1) push_u(pend, &np, 512, cid, eg_add(eg, EN_ADD, 0, n.c0, n.c0));
            }
            if (n.op == EN_SHR && h1 && v1 == 0) push_u(pend, &np, 512, cid, n.c0);
        }
        int merges = 0;
        for (int i = 0; i < np; i++) {
            if (!eg_equiv(eg, pend[i].a, pend[i].b)) {
                eg_union(eg, pend[i].a, pend[i].b);
                merges++;
                eg->rewrites_applied++;
            }
        }
        eg_rebuild(eg);
        total_merges += merges;
        if (merges == 0) break;
    }
    return total_merges;
}

int eg_snapshot(egraph_t *eg) {
    if (eg->num_snapshots >= EG_MAX_HISTORY) return -1;
    int id = eg->num_snapshots++;
    eg->snapshots[id] = eg->cur;
    return id;
}

int eg_rollback(egraph_t *eg, int snap_id) {
    if (snap_id < 0 || snap_id >= eg->num_snapshots) return -1;
    eg->cur = eg->snapshots[snap_id];
    eg->num_snapshots = snap_id;
    return 0;
}

static int op_cost(eop_t op) {
    switch (op) {
    case EN_CONST: return 1;
    case EN_VAR:   return 1;
    case EN_ADD: case EN_SUB: case EN_AND: case EN_OR: case EN_XOR:
    case EN_SHL: case EN_SHR: case EN_NEG: return 2;
    case EN_MUL:   return 5;
    case EN_DIV:   return 12;
    case EN_BOUNDS_CHK: return 8;
    default:       return 4;
    }
}

static void compute_costs(egraph_t *eg, int cost[EG_MAX_CLASSES], int best[EG_MAX_CLASSES]) {
    const int INF = 100000000;
    for (int i = 0; i < eg->cur.num_classes; i++) { cost[i] = INF; best[i] = -1; }
    int changed = 1;
    for (int it = 0; it < eg->cur.num_classes + 2 && changed; it++) {
        changed = 0;
        for (int i = 0; i < eg->cur.num_nodes; i++) {
            enode_t *n = &eg->cur.nodes[i];
            if (!n->alive) continue;
            int cid = eg_find(eg, n->eclass);
            int c = op_cost(n->op);
            if (n->c0 >= 0) {
                int cc = cost[eg_find(eg, n->c0)];
                if (cc >= INF) continue;
                c += cc;
            }
            if (n->c1 >= 0) {
                int cc = cost[eg_find(eg, n->c1)];
                if (cc >= INF) continue;
                c += cc;
            }
            if (c < cost[cid]) { cost[cid] = c; best[cid] = i; changed = 1; }
        }
    }
}

int eg_extract_cost(egraph_t *eg, int root_id, int *best_node_out) {
    int cost[EG_MAX_CLASSES], best[EG_MAX_CLASSES];
    compute_costs(eg, cost, best);
    int r = eg_find(eg, root_id);
    if (best_node_out) *best_node_out = (r >= 0) ? best[r] : -1;
    return (r >= 0) ? cost[r] : -1;
}

static void fmt_rec(egraph_t *eg, int cid, const int best[EG_MAX_CLASSES], char *buf, size_t cap, int depth) {
    if (depth > 32) { strncat(buf, "...", cap - strlen(buf) - 1); return; }
    cid = eg_find(eg, cid);
    int ni = best[cid];
    if (ni < 0) { strncat(buf, "?", cap - strlen(buf) - 1); return; }
    enode_t *n = &eg->cur.nodes[ni];
    char tmp[64];
    if (n->op == EN_CONST) {
        snprintf(tmp, sizeof(tmp), "%lld", (long long)n->imm);
        strncat(buf, tmp, cap - strlen(buf) - 1);
        return;
    }
    if (n->op == EN_VAR) {
        snprintf(tmp, sizeof(tmp), "v%lld", (long long)n->imm);
        strncat(buf, tmp, cap - strlen(buf) - 1);
        return;
    }
    if (n->op == EN_NEG) {
        strncat(buf, "(-", cap - strlen(buf) - 1);
        fmt_rec(eg, n->c0, best, buf, cap, depth + 1);
        strncat(buf, ")", cap - strlen(buf) - 1);
        return;
    }
    const char *sym = "?";
    if (n->op == EN_ADD) sym = "+"; else if (n->op == EN_SUB) sym = "-";
    else if (n->op == EN_MUL) sym = "*"; else if (n->op == EN_DIV) sym = "/";
    else if (n->op == EN_SHL) sym = "<<"; else if (n->op == EN_SHR) sym = ">>";
    else if (n->op == EN_AND) sym = "&"; else if (n->op == EN_OR) sym = "|";
    else if (n->op == EN_XOR) sym = "^";
    else if (n->op == EN_BOUNDS_CHK) sym = "in_bounds";
    strncat(buf, "(", cap - strlen(buf) - 1);
    fmt_rec(eg, n->c0, best, buf, cap, depth + 1);
    strncat(buf, " ", cap - strlen(buf) - 1);
    strncat(buf, sym, cap - strlen(buf) - 1);
    strncat(buf, " ", cap - strlen(buf) - 1);
    fmt_rec(eg, n->c1, best, buf, cap, depth + 1);
    strncat(buf, ")", cap - strlen(buf) - 1);
}

void eg_format_best(egraph_t *eg, int root_id, char *buf, size_t cap) {
    if (cap == 0) return;
    buf[0] = '\0';
    int cost[EG_MAX_CLASSES], best[EG_MAX_CLASSES];
    compute_costs(eg, cost, best);
    fmt_rec(eg, root_id, best, buf, cap, 0);
}

static int inv_rec(egraph_t *eg, int cid, const eg_loop_ctx_t *ctx, int depth) {
    if (cid < 0 || depth > 24) return 0;
    cid = eg_find(eg, cid);
    /* An e-class is loop-invariant if ANY equivalent e-node avoids iv_var */
    for (int i = 0; i < eg->cur.num_nodes; i++) {
        enode_t *n = &eg->cur.nodes[i];
        if (!n->alive || eg_find(eg, n->eclass) != cid) continue;
        if (n->op == EN_CONST) return 1;
        if (n->op == EN_VAR) {
            if (!ctx || n->imm != ctx->iv_var) return 1;
            continue;
        }
        int ok0 = (n->c0 < 0) || inv_rec(eg, n->c0, ctx, depth + 1);
        int ok1 = (n->c1 < 0) || inv_rec(eg, n->c1, ctx, depth + 1);
        if (ok0 && ok1) return 1;
    }
    return 0;
}

int eg_is_loop_invariant(egraph_t *eg, int cid, const eg_loop_ctx_t *ctx) {
    if (!eg || !ctx) return 0;
    return inv_rec(eg, cid, ctx, 0);
}

/* Match affine expression `v_k + offset` inside an e-class */
static int match_affine(egraph_t *eg, int cid, int target_var, int64_t *off_out, int depth) {
    if (cid < 0 || depth > 8) return 0;
    cid = eg_find(eg, cid);
    for (int i = 0; i < eg->cur.num_nodes; i++) {
        enode_t *n = &eg->cur.nodes[i];
        if (!n->alive || eg_find(eg, n->eclass) != cid) continue;
        if (n->op == EN_VAR && n->imm == target_var) { *off_out = 0; return 1; }
        if (n->op == EN_ADD || n->op == EN_SUB) {
            int64_t c = 0, sub_off = 0;
            if (n->c1 >= 0 && class_const(eg, n->c1, &c) &&
                match_affine(eg, n->c0, target_var, &sub_off, depth + 1)) {
                if (n->op == EN_SUB) {
                    if (c == INT64_MIN) continue;
                    c = -c;
                }
                if ((c > 0 && sub_off > INT64_MAX - c) || (c < 0 && sub_off < INT64_MIN - c)) continue;
                *off_out = sub_off + c;
                return 1;
            }
            if (n->op == EN_ADD && n->c0 >= 0 && class_const(eg, n->c0, &c) &&
                match_affine(eg, n->c1, target_var, &sub_off, depth + 1)) {
                if ((c > 0 && sub_off > INT64_MAX - c) || (c < 0 && sub_off < INT64_MIN - c)) continue;
                *off_out = sub_off + c;
                return 1;
            }
        }
    }
    return 0;
}

int eg_elide_bounds_checks(egraph_t *eg, const eg_loop_ctx_t *ctx, int *checked_out) {
    if (checked_out) *checked_out = 0;
    if (!eg || !ctx) return 0;
    /* Optimistic equality saturation first (exposes canonical affine indices) */
    eg_saturate(eg, 6);

    /* Build difference-logic constraint system: var 1 = iv, var 2 = limit_var (if symbolic) */
    dl_solver_t dl;
    dl_init(&dl, 2);
    if (ctx->step > 0) {
        dl_add_ge(&dl, 1, ctx->init);
        if (ctx->limit_var >= 0) {
            dl_add_diff(&dl, 1, 2, ctx->strict_lt ? -1 : 0);
        } else {
            int64_t hi = ctx->strict_lt ? (ctx->limit_const > INT64_MIN ? ctx->limit_const - 1 : INT64_MIN)
                                        : ctx->limit_const;
            dl_add_le(&dl, 1, hi);
        }
    } else if (ctx->step < 0) {
        dl_add_le(&dl, 1, ctx->init);
        if (ctx->limit_var >= 0) {
            dl_add_diff(&dl, 2, 1, ctx->strict_lt ? -1 : 0);
        } else {
            int64_t lo = ctx->strict_lt ? (ctx->limit_const < INT64_MAX ? ctx->limit_const + 1 : INT64_MAX)
                                        : ctx->limit_const;
            dl_add_ge(&dl, 1, lo);
        }
    }
    int elided = 0, checked = 0;
    int snap_n = eg->cur.num_nodes;
    int one = eg_add_const(eg, 1);
    for (int i = 0; i < snap_n; i++) {
        enode_t n = eg->cur.nodes[i];
        if (!n.alive || n.op != EN_BOUNDS_CHK) continue;
        int cid = eg_find(eg, n.eclass);
        if (one >= 0 && eg_equiv(eg, cid, one)) continue;
        checked++;
        int64_t len_const = -1;
        int has_len_const = class_const(eg, n.c1, &len_const);
        int len_is_limit = 0;
        int64_t lim_off = 0;
        if (ctx->limit_var >= 0 && match_affine(eg, n.c1, ctx->limit_var, &lim_off, 0) && lim_off >= 0) {
            len_is_limit = 1;
        }
        int safe = 0;
        int64_t idx_const = 0;
        if (class_const(eg, n.c0, &idx_const)) {
            if (has_len_const && idx_const >= 0 && idx_const < len_const) safe = 1;
        } else {
            int64_t off = 0;
            if (match_affine(eg, n.c0, ctx->iv_var, &off, 0)) {
                if (len_is_limit) {
                    /* idx + off in [0, limit + lim_off) */
                    if (off != INT64_MIN && dl_prove_diff(&dl, 0, 1, off)) {
                        int64_t rhs = lim_off - 1; /* safe: lim_off >= 0 */
                        int ok_sub = !((off > 0 && rhs < INT64_MIN + off) ||
                                       (off < 0 && rhs > INT64_MAX + off));
                        if (ok_sub && dl_prove_diff(&dl, 1, 2, rhs - off)) {
                            safe = 1;
                        }
                    }
                } else if (has_len_const) {
                    safe = dl_prove_bounds(&dl, 1, 0, off, len_const);
                }
            }
        }
        if (safe && one >= 0) {
            eg_union(eg, cid, one);
            elided++;
            eg->bounds_elided++;
        }
    }
    if (elided > 0) eg_rebuild(eg);
    if (checked_out) *checked_out = checked;
    return elided;
}
