#include "cache_blake3.h"
#include "egraph.h"
#include "smt.h"
#include "diff_dataflow.h"
#include "type_effects.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_blake3_and_zcache(void) {
    uint8_t out[32];
    char hex[65];
    b3_hash("", 0, out);
    b3_to_hex(out, hex);
    assert(strcmp(hex, "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262") == 0);

    b3_hash("abc", 3, out);
    b3_to_hex(out, hex);
    assert(strcmp(hex, "6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85") == 0);

    /* Multi-chunk streaming == one-shot */
    uint8_t buf[2500];
    for (int i = 0; i < 2500; i++) buf[i] = (uint8_t)(i % 251);
    uint8_t h1[32], h2[32];
    b3_hash(buf, sizeof(buf), h1);
    b3_hasher st;
    b3_init(&st);
    b3_update(&st, buf, 7);
    b3_update(&st, buf + 7, 1020);
    b3_update(&st, buf + 1027, 2500 - 1027);
    b3_finalize(&st, h2);
    assert(memcmp(h1, h2, 32) == 0);

    /* Zero-allocation cache */
    static zcache zc;
    zcache_init(&zc);
    const char *v = "compiled_ir_42";
    assert(zcache_put(&zc, "fib.vn", 6, v, (uint32_t)strlen(v)) == 0);
    char got[64] = {0}; uint32_t gl = 0;
    assert(zcache_get(&zc, "fib.vn", 6, got, &gl) == 1);
    assert(gl == strlen(v) && memcmp(got, v, gl) == 0);
    assert(zcache_get(&zc, "missing", 7, got, &gl) == 0);
    assert(zc.hits == 1 && zc.misses == 1);
    printf("[core] BLAKE3 + zcache PASS\n");
}

static void test_egraph(void) {
    egraph_t eg;
    eg_init(&eg);
    int x = eg_add_var(&eg, 0);
    int e = eg_add(&eg, EN_MUL, 0, x, eg_add_const(&eg, 4));
    int snap = eg_snapshot(&eg);
    int c_before = eg_extract_cost(&eg, e, NULL);
    eg_saturate(&eg, 8);
    int c_after = eg_extract_cost(&eg, e, NULL);
    assert(c_after < c_before);
    char fmt[64];
    eg_format_best(&eg, e, fmt, sizeof(fmt));
    assert(strcmp(fmt, "(v0 << 2)") == 0);
    /* Versioned rollback restores pre-saturation cost */
    assert(eg_rollback(&eg, snap) == 0);
    assert(eg_extract_cost(&eg, e, NULL) == c_before);
    printf("[core] Versioned E-Graph PASS (%d -> %d, %s)\n", c_before, c_after, fmt);
}

static void test_smt(void) {
    /* SAT: (x1 v x2) & (~x1 v x3) & (~x2 v ~x3) & (x1) -> x1=1, x3=1, x2=0 */
    sat_solver_t s;
    sat_init(&s, 3);
    int c1[] = {1, 2}, c2[] = {-1, 3}, c3[] = {-2, -3}, c4[] = {1};
    sat_add_clause(&s, c1, 2); sat_add_clause(&s, c2, 2);
    sat_add_clause(&s, c3, 2); sat_add_clause(&s, c4, 1);
    assert(sat_solve(&s) == 1);
    assert(s.model[1] == 1 && s.model[2] == 0 && s.model[3] == 1);

    /* UNSAT: (x1) & (~x1 v x2) & (~x2) */
    sat_init(&s, 2);
    int u1[] = {1}, u2[] = {-1, 2}, u3[] = {-2};
    sat_add_clause(&s, u1, 1); sat_add_clause(&s, u2, 2); sat_add_clause(&s, u3, 1);
    assert(sat_solve(&s) == 0);

    /* Difference Logic: 0 <= i < n, n <= 10 => prove i <= 9, disprove i <= 8 */
    dl_solver_t d;
    dl_init(&d, 2); /* 1=i, 2=n */
    dl_add_ge(&d, 1, 0);        /* i >= 0 */
    dl_add_diff(&d, 1, 2, -1);  /* i - n <= -1  (i < n) */
    dl_add_le(&d, 2, 10);       /* n <= 10 */
    assert(dl_check_sat(&d) == 1);
    assert(dl_prove_diff(&d, 1, 0, 9) == 1);
    assert(dl_prove_diff(&d, 1, 0, 8) == 0);
    printf("[core] SMT (SAT + Difference Logic) PASS\n");
}

static void test_diff_dataflow_and_lenses(void) {
    dd_batch_t b;
    dd_batch_init(&b);
    for (int i = 0; i < 100; i++) dd_batch_push(&b, i % 10, 100 + i, 0, +1);
    dd_batch_push(&b, 0, 50, 0, +1); /* filtered out (< 100) */
    dd_batch_push(&b, 1, 200, 0, +1);
    dd_batch_push(&b, 1, 200, 0, -1); /* cancels in consolidate */
    dd_consolidate(&b);
    assert(b.len == 101);

    dd_index_t idx;
    dd_index_init(&idx, 100);
    dd_apply_deltas(&idx, &b);
    int64_t sum0 = idx.sums[0];
    uint64_t ops0 = idx.delta_ops;

    /* Incremental update: modify just 1 record (2 deltas instead of 100) */
    dd_batch_init(&b);
    dd_batch_push(&b, 0, 100, 1, -1);
    dd_batch_push(&b, 0, 250, 1, +1);
    dd_apply_deltas(&idx, &b);
    assert(idx.sums[0] == sum0 + 150);
    assert(idx.delta_ops - ops0 == 2);

    dd_index_t unscoped;
    dd_index_init(&unscoped, 100);
    dd_batch_init(&b);
    dd_batch_push(&b, 3, 400, 0, +1);
    dd_apply_deltas(&unscoped, &b);
    dd_batch_init(&b);
    dd_batch_push(&b, 4, 250, 0, +1);
    dd_apply_session_deltas(&unscoped, &b, 0u);
    assert(unscoped.session_active && unscoped.session_hash == 0u);
    assert(unscoped.sums[3] == 0 && unscoped.sums[4] == 250);

    uint64_t generation = idx.session_generation;
    dd_index_reset_session(&idx, 0xabcULL);
    assert(idx.session_hash == 0xabcULL && idx.session_generation == generation + 1u);
    assert(idx.sums[0] == 0 && idx.counts[0] == 0 && idx.delta_ops == 0 && idx.min_filter == 100);
    dd_batch_init(&b);
    dd_batch_push(&b, 4, 250, 0, +1);
    dd_apply_session_deltas(&idx, &b, 0xabcULL);
    assert(idx.sums[4] == 250 && idx.counts[4] == 1);
    dd_apply_session_deltas(&idx, &b, 0xdefULL);
    assert(idx.session_hash == 0xdefULL && idx.sums[4] == 250 && idx.counts[4] == 1);
    assert(idx.session_generation == generation + 2u);

    /* Lens laws: GetPut, PutGet, PutPut */
    user_v2_t s = { 7, 500, 2, 0x13 };
    user_v2_t s_gp = lens_v2_to_v1_put(s, lens_v2_to_v1_get(s));
    assert(memcmp(&s, &s_gp, sizeof(s)) == 0);
    user_v1_t nv = { 7, 999 };
    user_v2_t s_pg = lens_v2_to_v1_put(s, nv);
    assert(lens_v2_to_v1_get(s_pg).score == 999 && s_pg.version == 2 && s_pg.flags == 0x13);
    user_v2_t s_pp1 = lens_v2_score_put(lens_v2_score_put(s, 111), 222);
    user_v2_t s_pp2 = lens_v2_score_put(s, 222);
    assert(memcmp(&s_pp1, &s_pp2, sizeof(s)) == 0);
    printf("[core] Differential Dataflow + Algebraic Lenses PASS\n");
}

static void test_types_effects_and_pe(void) {
    assert(type_consistent(TY_I64, TY_DYN, 0) == 1);
    assert(type_consistent(TY_I64, TY_DYN, 1) == 0);
    assert(type_consistent(TY_I64, TY_BOOL, 0) == 0);

    assert(effect_allowed(EFF_IO, EFF_PURE, 0) == 0);
    assert(effect_allowed(EFF_IO, EFF_PURE, EFF_IO) == 1);
    assert(effect_allowed(EFF_IO | EFF_NET, EFF_NET, EFF_IO) == 1);

    /* Partial evaluation of interp-like dispatch: if mode==0 then (x*k + 0) else (x - k) */
    pe_pool_t p; pe_init(&p);
    int mode = pe_add(&p, PE_VAR, 0, -1, -1, -1);
    int x    = pe_add(&p, PE_VAR, 1, -1, -1, -1);
    int k    = pe_add(&p, PE_VAR, 2, -1, -1, -1);
    int br_t = pe_add(&p, PE_ADD, 0, pe_add(&p, PE_MUL, 0, x, k, -1), pe_add(&p, PE_CONST, 0, -1, -1, -1), -1);
    int br_f = pe_add(&p, PE_SUB, 0, x, k, -1);
    int root = pe_add(&p, PE_IFZ, 0, mode, br_t, br_f);

    pe_env_t env = {{1, 0, 1}, {0, 0, 1}}; /* mode=0, k=1 -> collapses to just x! */
    int res = pe_specialize(&p, root, &env);
    assert(pe_count_nodes(&p, res) == 1 && p.nodes[res].op == PE_VAR && p.nodes[res].imm == 1);
    int64_t vars[3] = {0, 42, 1};
    assert(pe_eval(&p, root, vars) == pe_eval(&p, res, vars));

    char vn[128];
    assert(polyglot_import_c_proto("int puts(const char *s);", vn, sizeof(vn)) == 0);
    assert(strstr(vn, "extern \"C\" fn puts(p0: str) -> i64;") != NULL);
    printf("[core] Gradual Typing + Effects + Partial Eval + Polyglot PASS\n");
}

int main(void) {
    test_blake3_and_zcache();
    test_egraph();
    test_smt();
    test_diff_dataflow_and_lenses();
    test_types_effects_and_pe();
    return 0;
}
