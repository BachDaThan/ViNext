/*
 * ViNext v11.0 — core verification: GenSpan, epoch arenas, flat AST peephole,
 * SMT v11 (COI / dual-theory / UNSAT core), VeriCode v11 (signature contracts,
 * @pure/@zero_alloc, CondTerm) and proof-carrying certificates.
 *
 * Every check is a real execution; no check is reported as passed when a
 * toolchain is unavailable.
 */
#include "core/epoch_arena.h"
#include "core/flat_ast.h"
#include "core/genspan.h"
#include "core/smt.h"
#include "core/vericode.h"
#include "core/vericode_cert.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
static int failures;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

/* ---------------- GenSpan ---------------- */

static void test_genspan(void) {
    vn_genspan_t s = vn_genspan_pack(1000, 64, 7);
    CHECK(vn_genspan_base(s) == 1000);
    CHECK(vn_genspan_len(s) == 64);
    CHECK(vn_genspan_gen(s) == 7);
    CHECK(vn_genspan_valid(s));
    CHECK(!vn_genspan_valid(VN_GENSPAN_NULL));
    CHECK(VN_GENSPAN_LEN_MAX == 65535u);
    CHECK(VN_GENSPAN_BASE_MAX == ((uint64_t)1 << 40));

    uint8_t arena[2048];
    memset(arena, 0, sizeof(arena));
    CHECK(vn_genspan_check(s, 7, 0) == 0);
    CHECK(vn_genspan_check(s, 7, 63) == 0);
    CHECK(vn_genspan_check(s, 7, 64) == -2);
    CHECK(vn_genspan_check(s, 8, 0) == -1); /* stale generation */

    uint8_t b = 0;
    CHECK(vn_genspan_load_u8(arena, s, 7, 5, &b) == 0 && b == 0);
    CHECK(vn_genspan_store_u8(arena, s, 7, 5, 0xA5) == 0);
    CHECK(vn_genspan_load_u8(arena, s, 7, 5, &b) == 0 && b == 0xA5);
    CHECK(vn_genspan_store_u8(arena, s, 6, 5, 0) == -1);

    uint16_t h = 0;
    CHECK(vn_genspan_store_u16(arena, s, 7, 8, 0xBEEF) == 0);
    CHECK(vn_genspan_load_u16(arena, s, 7, 8, &h) == 0 && h == 0xBEEF);
    CHECK(vn_genspan_store_u16(arena, s, 7, 63, 1) == -2);

    uint32_t w = 0;
    CHECK(vn_genspan_store_u32(arena, s, 7, 12, 0xDEADBEEF) == 0);
    CHECK(vn_genspan_load_u32(arena, s, 7, 12, &w) == 0 && w == 0xDEADBEEF);

    uint64_t q = 0;
    CHECK(vn_genspan_store_u64(arena, s, 7, 16, 0x0123456789ABCDEFULL) == 0);
    CHECK(vn_genspan_load_u64(arena, s, 7, 16, &q) == 0 && q == 0x0123456789ABCDEFULL);
    CHECK(vn_genspan_store_u64(arena, s, 7, 60, 1) == -2);

    vn_genspan_t sub = vn_genspan_slice(s, 7, 4, 8);
    CHECK(vn_genspan_valid(sub) && vn_genspan_base(sub) == 1004 && vn_genspan_len(sub) == 8);
    CHECK(vn_genspan_slice(s, 7, 61, 8) == VN_GENSPAN_NULL);
    CHECK(vn_genspan_slice(s, 8, 0, 8) == VN_GENSPAN_NULL);
    CHECK(vn_genspan_fill_u8(arena, sub, 7, 0x5A) == 0);
    CHECK(arena[1004] == 0x5A && arena[1011] == 0x5A);
}

/* ---------------- Epoch arena ---------------- */

static void test_epoch_arena(void) {
    static uint8_t storage[VN_EPOCH_ARENA_MAX_BYTES];
    vn_epoch_arena_t a;
    vn_epoch_arena_init(&a, storage, sizeof(storage));
    CHECK(vn_epoch_arena_epoch(&a) == 0);
    CHECK(vn_epoch_arena_gen(&a) == 0);

    vn_genspan_t s1 = vn_epoch_arena_alloc(&a, 100, 8);
    vn_genspan_t s2 = vn_epoch_arena_alloc(&a, 64, 16);
    CHECK(vn_genspan_valid(s1) && vn_genspan_valid(s2));
    CHECK(vn_genspan_base(s2) == 112); /* 100 rounded up to 16 */
    CHECK(vn_epoch_arena_live(&a, s1));
    CHECK(vn_epoch_arena_live(&a, s2));
    CHECK(vn_epoch_arena_used(&a) == 176);
    CHECK(vn_epoch_arena_available(&a) == VN_EPOCH_ARENA_MAX_BYTES - 176);
    CHECK(vn_epoch_arena_ptr(&a, s1) == storage + vn_genspan_base(s1));
    CHECK(vn_epoch_arena_allocs(&a) == 2);

    vn_genspan_t z = vn_epoch_arena_alloc_zeroed(&a, 32, 8);
    CHECK(vn_genspan_valid(z));
    uint8_t *zp = (uint8_t *)vn_epoch_arena_ptr(&a, z);
    CHECK(zp != NULL);
    int zeroed = 1;
    for (uint32_t i = 0; i < vn_genspan_len(z); i++) if (zp[i] != 0) zeroed = 0;
    CHECK(zeroed);

    uint32_t mark = vn_epoch_arena_mark(&a);
    vn_genspan_t s3 = vn_epoch_arena_alloc(&a, 200, 8);
    CHECK(vn_genspan_valid(s3));
    vn_epoch_arena_restore(&a, mark);
    CHECK(!vn_epoch_arena_live(&a, s3));
    CHECK(vn_epoch_arena_used(&a) == 208);

    /* O(1) reset: generation advances, every old span becomes stale. */
    uint8_t gen_before = vn_epoch_arena_gen(&a);
    vn_epoch_arena_reset(&a);
    CHECK(vn_epoch_arena_gen(&a) == (uint8_t)(gen_before + 1));
    CHECK(vn_epoch_arena_epoch(&a) == 1);
    CHECK(vn_epoch_arena_used(&a) == 0);
    CHECK(!vn_epoch_arena_live(&a, s1));
    CHECK(!vn_epoch_arena_live(&a, s2));
    CHECK(vn_epoch_arena_ptr(&a, s1) == NULL);
    CHECK(vn_epoch_arena_resets(&a) == 1);

    vn_genspan_t s4 = vn_epoch_arena_alloc(&a, 16, 8);
    CHECK(vn_genspan_valid(s4) && vn_genspan_base(s4) == 0);
    CHECK(vn_genspan_gen(s4) == vn_epoch_arena_gen(&a));

    /* exhaustion is fail-closed and counted */
    vn_epoch_arena_reset(&a);
    vn_genspan_t big = vn_epoch_arena_alloc(&a, VN_GENSPAN_LEN_MAX, 1);
    CHECK(vn_genspan_valid(big));
    CHECK(vn_genspan_len(big) == VN_GENSPAN_LEN_MAX);
    CHECK(vn_epoch_arena_alloc(&a, VN_GENSPAN_LEN_MAX, 1) == VN_GENSPAN_NULL);
    CHECK(vn_epoch_arena_oom(&a) == 1);
    CHECK(vn_epoch_arena_watermark(&a) == VN_GENSPAN_LEN_MAX);
}

/* ---------------- Flat AST peephole ---------------- */

static void test_flat_ast(void) {
    CHECK(flat_ast_verify_all_rules() == FA_R_COUNT);
    size_t rule_count = 0;
    const fa_rule_info_t *rules = flat_ast_rule_table(&rule_count);
    CHECK(rule_count == (size_t)FA_R_COUNT);
    int all_verified = 1;
    for (size_t i = 0; i < rule_count; i++) {
        if (!flat_ast_rule_verified(rules[i].id)) all_verified = 0;
    }
    CHECK(all_verified);

    flat_ast_t ast;
    flat_ast_init(&ast);
    uint32_t x = flat_ast_var(&ast, 0);
    uint32_t zero = flat_ast_const(&ast, 0);
    uint32_t one = flat_ast_const(&ast, 1);
    uint32_t four = flat_ast_const(&ast, 4);
    uint32_t two = flat_ast_const(&ast, 2);
    uint32_t three = flat_ast_const(&ast, 3);
    uint32_t mul0 = flat_ast_add(&ast, FA_MUL, x, zero, 0);
    uint32_t add0 = flat_ast_add(&ast, FA_ADD, x, zero, 0);
    uint32_t mul1 = flat_ast_add(&ast, FA_MUL, x, one, 0);
    uint32_t mul4 = flat_ast_add(&ast, FA_MUL, x, four, 0);
    uint32_t shl2 = flat_ast_add(&ast, FA_SHL, x, two, 0);
    uint32_t shl_shl = flat_ast_add(&ast, FA_SHL, shl2, three, 0);
    uint32_t sub_self = flat_ast_add(&ast, FA_SUB, x, x, 0);
    uint32_t fold = flat_ast_add(&ast, FA_ADD, two, three, 0);
    uint32_t neg_neg = flat_ast_add(&ast, FA_NEG, flat_ast_add(&ast, FA_NEG, x, 0, 0), 0, 0);
    uint32_t copy_copy = flat_ast_add(&ast, FA_COPY, flat_ast_add(&ast, FA_COPY, x, 0, 0), 0, 0);

    uint32_t root = mul0;
    root = flat_ast_add(&ast, FA_ADD, root, add0, 0);
    root = flat_ast_add(&ast, FA_ADD, root, mul1, 0);
    root = flat_ast_add(&ast, FA_ADD, root, mul4, 0);
    root = flat_ast_add(&ast, FA_ADD, root, shl_shl, 0);
    root = flat_ast_add(&ast, FA_ADD, root, sub_self, 0);
    root = flat_ast_add(&ast, FA_ADD, root, fold, 0);
    root = flat_ast_add(&ast, FA_ADD, root, neg_neg, 0);
    root = flat_ast_add(&ast, FA_ADD, root, copy_copy, 0);
    int fi = flat_ast_func_add(&ast, "f", root, FA_FEAT_AUTO);
    CHECK(fi >= 0);
    CHECK(flat_ast_func_has_feature(&ast, (uint32_t)fi, FA_FEAT_SMT_PROOF));
    int rewrites = flat_ast_optimize(&ast, (uint32_t)fi);
    CHECK(rewrites > 0);
    CHECK(ast.nodes[mul0].op == FA_CONST && ast.nodes[mul0].imm == 0);
    CHECK(ast.nodes[add0].op == FA_COPY);
    CHECK(ast.nodes[mul1].op == FA_COPY);
    CHECK(ast.nodes[mul4].op == FA_SHL);
    CHECK(ast.nodes[shl_shl].op == FA_SHL);
    CHECK(ast.nodes[sub_self].op == FA_CONST && ast.nodes[sub_self].imm == 0);
    CHECK(ast.nodes[fold].op == FA_CONST && ast.nodes[fold].imm == 5);
    CHECK(ast.nodes[neg_neg].op == FA_COPY);
    CHECK(ast.nodes[copy_copy].op == FA_COPY);

    int64_t vars[1] = {21};
    int ok = 1;
    CHECK(flat_ast_eval(&ast, mul4, vars, &ok) == 84 && ok);
    CHECK(flat_ast_eval(&ast, shl_shl, vars, &ok) == 21 * 32 && ok);

    /* Proof gate closed: no rewrite is allowed. */
    flat_ast_t gated;
    flat_ast_init(&gated);
    uint32_t gx = flat_ast_var(&gated, 0);
    uint32_t gzero = flat_ast_const(&gated, 0);
    uint32_t gmul = flat_ast_add(&gated, FA_MUL, gx, gzero, 0);
    int gfi = flat_ast_func_add(&gated, "g", gmul, (uint16_t)(FA_FEAT_AUTO & ~FA_FEAT_SMT_PROOF));
    CHECK(gfi >= 0);
    CHECK(flat_ast_optimize(&gated, (uint32_t)gfi) == -1);
    CHECK(gated.nodes[gmul].op == FA_MUL);

    /* Feature gating: a function without FA_FEAT_STRENGTH keeps x * 4. */
    flat_ast_t feat;
    flat_ast_init(&feat);
    uint32_t fx = flat_ast_var(&feat, 0);
    uint32_t ffour = flat_ast_const(&feat, 4);
    uint32_t fmul = flat_ast_add(&feat, FA_MUL, fx, ffour, 0);
    int ffi = flat_ast_func_add(&feat, "h", fmul,
                                (uint16_t)(FA_FEAT_SMT_PROOF | FA_FEAT_IDEMPOT));
    CHECK(ffi >= 0);
    flat_ast_optimize(&feat, (uint32_t)ffi);
    CHECK(feat.nodes[fmul].op == FA_MUL);
}

/* ---------------- SMT v11 ---------------- */

static void test_smt_v11(void) {
    /* cone-of-influence pruning */
    dl_solver_t d, pruned;
    dl_init(&d, 4);
    CHECK(dl_add_diff(&d, 1, 2, 3) == 0);
    CHECK(dl_add_ge(&d, 3, 0) == 0);
    CHECK(dl_add_le(&d, 4, 5) == 0);
    int kept = dl_prune_to_target(&d, 1, 2, &pruned);
    CHECK(kept == 1);
    CHECK(pruned.num_edges == 1);

    /* bit-vector modular equality theory */
    bv_solver_t bv;
    bv_init(&bv, 2);
    CHECK(bv_add_eq(&bv, 1, 2, 5) == 0);
    CHECK(bv_check_sat(&bv) == 1);
    CHECK(bv_add_eq(&bv, 2, 1, (uint64_t)-5) == 0); /* x2 - x1 = -5 */
    CHECK(bv_check_sat(&bv) == 1);
    CHECK(bv_add_eq(&bv, 1, 2, 6) == 0);           /* contradiction */
    CHECK(bv_check_sat(&bv) == 0);

    dl_init(&d, 2);
    CHECK(dl_add_diff(&d, 1, 2, 5) == 0);
    CHECK(dl_add_diff(&d, 2, 1, -5) == 0);
    CHECK(bv_from_diff(&d, &bv) == 1);
    CHECK(bv_check_sat(&bv) == 1);
    CHECK(dl_add_diff(&d, 1, 2, 6) == 0);
    CHECK(dl_add_diff(&d, 2, 1, -6) == 0);
    CHECK(bv_from_diff(&d, &bv) == 2);
    CHECK(bv_check_sat(&bv) == 0);

    /* dual-theory cross-check */
    dl_init(&d, 2);
    CHECK(dl_add_ge(&d, 1, 0) == 0);
    CHECK(dl_add_le(&d, 1, 10) == 0);
    dl_dual_t dual = dl_dual_theory_check(&d, 1, 0, 10);
    CHECK(dual.lia == 1);
    CHECK(dual.verdict == 2);
    dual = dl_dual_theory_check(&d, 1, 0, 11);
    CHECK(dual.lia == 1);
    dual = dl_dual_theory_check(&d, 1, 0, 9);
    CHECK(dual.lia == 0);
    CHECK(dual.verdict == 0);

    /* UNSAT core extraction */
    dl_unsat_core_t core;
    CHECK(dl_unsat_core(&d, 1, 0, 10, &core) == 1);
    CHECK(core.count >= 1);
    CHECK(dl_unsat_core(&d, 1, 0, 9, &core) == 0); /* not entailed */
    const char *names[3] = { "x", NULL, NULL };
    vc_cond_term_t term;
    CHECK(vc_cond_term_render(&core, names, &term) >= 1);
    CHECK(strstr(term.text, "x <= 10") != NULL);

    char cond[128];
    CHECK(vc_infer_while_cond(0, 1, 10, 1, 10, cond, sizeof(cond)) == 1);
    CHECK(strstr(cond, "10") != NULL);
    CHECK(vc_infer_while_cond(-1, 1, 10, 1, 10, cond, sizeof(cond)) == 0);
}

/* ---------------- VeriCode v11 ---------------- */

static void test_vericode_v11(void) {
    vericode_report_t rep;
    const char *sig =
        "// @intent: safe increment\n"
        "fn inc(x) @require x >= 0 @require x < 100 @ensure ret >= 1 @ensure ret <= 100 {\n"
        "  return x + 1;\n"
        "}\n";
    CHECK(vericode_verify_source(sig, &rep) == VC_PROVED);
    CHECK(rep.signature_contracts == 4);
    CHECK(rep.ensures_proved == 2);

    const char *pure_ok =
        "fn f(x) @pure @require x >= 0 @ensure ret >= 1 {\n"
        "  let y = x + 1;\n"
        "  return y;\n"
        "}\n";
    CHECK(vericode_verify_source(pure_ok, &rep) == VC_PROVED);
    CHECK(rep.pure_count == 1);
    CHECK(rep.pure_violations == 0);

    const char *pure_bad =
        "fn f(x) @pure {\n"
        "  external = x;\n"
        "  return x;\n"
        "}\n";
    CHECK(vericode_verify_source(pure_bad, &rep) == VC_ERROR);
    CHECK(rep.pure_violations == 1);

    const char *za_bad =
        "fn f(x) @zero_alloc {\n"
        "  let p = malloc(x);\n"
        "  return x;\n"
        "}\n";
    CHECK(vericode_verify_source(za_bad, &rep) == VC_ERROR);
    CHECK(rep.zero_alloc_count == 1);
    CHECK(rep.zero_alloc_violations >= 1);
}

/* ---------------- VeriCode certificates ---------------- */

static void test_cert(void) {
    uint8_t seed[48];
    memset(seed, 0x5A, sizeof(seed));
    slh_pk_t pk;
    slh_sk_t sk;
    slh_keygen(seed, &pk, &sk);

    const char *payload = "int64_t genesis_entry(int64_t a, int64_t b) { return a + b; }";
    const char *proof = "lia: x<=10; bv: consistent";
    uint8_t cert[VC_CERT_HEADER_BYTES + VC_CERT_MAX_PROOF + SLH_SIG_BYTES];
    size_t clen = vc_cert_build((const uint8_t *)payload, strlen(payload), VC_PROVED,
                                (const uint8_t *)proof, strlen(proof), &sk,
                                cert, sizeof(cert));
    CHECK(clen == VC_CERT_HEADER_BYTES + strlen(proof) + SLH_SIG_BYTES);

    vc_cert_t parsed;
    CHECK(vc_cert_parse(cert, clen, &parsed) == 0);
    CHECK(parsed.payload_len == strlen(payload));
    CHECK(parsed.proof_len == strlen(proof));
    CHECK(parsed.status == VC_PROVED);
    CHECK((parsed.flags & VC_CERT_FLAG_PROOF) != 0);

    CHECK(vc_cert_verify((const uint8_t *)payload, strlen(payload), cert, clen, &pk) == 1);
    cert[60] ^= 0x01; /* tamper with the signed header */
    CHECK(vc_cert_verify((const uint8_t *)payload, strlen(payload), cert, clen, &pk) == 0);
    cert[60] ^= 0x01;

    uint8_t blob[20000];
    size_t blen = vc_cert_attach((const uint8_t *)payload, strlen(payload), cert, clen,
                                 blob, sizeof(blob));
    CHECK(blen == strlen(payload) + clen);
    size_t found_len = 0;
    long off = vc_cert_find(blob, blen, &found_len);
    CHECK(off == (long)strlen(payload));
    CHECK(found_len == clen);
    CHECK(vc_cert_verify((const uint8_t *)blob, (size_t)off, blob + off, found_len, &pk) == 1);
    CHECK(vc_cert_find(blob, 10, &found_len) == -1);
}

int main(void) {
    test_genspan();
    test_epoch_arena();
    test_flat_ast();
    test_smt_v11();
    test_vericode_v11();
    test_cert();
    printf("v11 core: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
