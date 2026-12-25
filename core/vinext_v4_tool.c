/*
 * build/vinext_v4_tool — Unified CLI harness exposing ViNext v4.0 C11 subsystems
 * for `./vinext`, `mcp/server.mjs`, `scripts/`, and automated verification suites.
 */
#include "egraph.h"
#include "ffi_runtime.h"
#include "smocq_cov.h"
#include "smt.h"
#include "type_effects.h"
#include "vericode.h"
#include "../ai_train/hdc_memory.h"
#include "../compression/compression.h"
#include "../graphics_physics/liquid_gpu.h"
#include "../security/heracles.h"
#include "../security/hotpatch.h"
#include "../security/security.h"
#include "../targets/proofgrid_proto.h"
#include "../targets/vn_transpile.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file_text(const char *path, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return NULL; }
    char *b = (char *)malloc((size_t)sz + 1u);
    if (!b) { fclose(f); return NULL; }
    size_t got = (sz > 0) ? fread(b, 1, (size_t)sz, f) : 0;
    fclose(f);
    b[got] = '\0';
    if (len_out) *len_out = got;
    return b;
}

static int parse_hex(const char *hex, uint8_t *out, size_t max_len) {
    size_t n = strlen(hex);
    if (n % 2 != 0 || n / 2 > max_len) return -1;
    for (size_t i = 0; i < n; i += 2) {
        unsigned v = 0;
        if (sscanf(hex + i, "%2x", &v) != 1) return -1;
        out[i / 2] = (uint8_t)v;
    }
    return (int)(n / 2);
}

static void print_json_escaped(const char *s) {
    putchar('"');
    for (; s && *s; s++) {
        if (*s == '"') fputs("\\\"", stdout);
        else if (*s == '\\') fputs("\\\\", stdout);
        else if (*s == '\n') fputs("\\n", stdout);
        else if (*s == '\r') fputs("\\r", stdout);
        else if (*s == '\t') fputs("\\t", stdout);
        else putchar(*s);
    }
    putchar('"');
}

static int64_t initial_add(int64_t a, int64_t b) { return a + b; }

static int cmd_selftest(void) {
    /* 1. FFI runtime declaration parser + libm.so.6 invocation */
    vn_ffi_sig_t sig;
    assert(vn_ffi_parse_decl("extern \"C\" fn vinext_add3(a: i64, b: i64, c: i64) -> i64 from \"libffi_sample.so\";", &sig) == 0);
    assert(strcmp(sig.name, "vinext_add3") == 0 && sig.nargs == 3 && sig.ret == FFI_TY_I64);
    assert(strcmp(sig.lib, "libffi_sample.so") == 0);
    vn_ffi_ctx_t fctx; vn_ffi_init(&fctx);
    int lm = vn_ffi_open(&fctx, "libm.so.6");
    if (lm >= 0) {
        void *fcos = vn_ffi_sym(&fctx, lm, "cos");
        assert(fcos != NULL);
        double cv = 0.0;
        assert(vn_ffi_invoke_f64_1(fcos, 0.0, &cv) == 0 && fabs(cv - 1.0) < 1e-12);
    }
    vn_ffi_shutdown(&fctx);

    /* 2. Optimistic e-graph bounds elision + strict_modular + SMT overflow safety */
    dl_solver_t dl; dl_init(&dl, 2);
    dl_add_ge(&dl, 1, INT64_MIN);
    dl_add_le(&dl, 1, INT64_MAX);
    assert(dl_check_sat(&dl) == 1);
    assert(dl_prove_diff(&dl, 1, 0, INT64_MAX) == 0);
    assert(dl_prove_loop_bounds(0, 1, 10, 1, 10) == 1);
    assert(dl_prove_loop_bounds(0, 1, 10, 0, 10) == 0);
    assert(dl_prove_loop_bounds(-1, 1, 10, 1, 10) == 0);

    egraph_t *eg = (egraph_t *)malloc(sizeof(egraph_t));
    assert(eg != NULL);
    eg_init(eg);
    eg->strict_modular = 1;
    int vx = eg_add_var(eg, 0);
    int muldiv = eg_add(eg, EN_DIV, 0, eg_add(eg, EN_MUL, 0, vx, eg_add_const(eg, 2)), eg_add_const(eg, 2));
    eg_saturate(eg, 6);
    assert(!eg_equiv(eg, muldiv, vx)); /* strict modular preserves wrapping */
    int shr0 = eg_add(eg, EN_SHR, 0, vx, eg_add_const(eg, 0));
    int shl63 = eg_add(eg, EN_SHL, 0, eg_add_const(eg, 1), eg_add_const(eg, 63));
    eg_saturate(eg, 4);
    assert(eg_equiv(eg, shr0, vx));
    assert(eg_equiv(eg, shl63, eg_add_const(eg, INT64_MIN)));

    eg_init(eg);
    int vi = eg_add_var(eg, 0), vn = eg_add_var(eg, 1), vk = eg_add_var(eg, 2);
    eg_loop_ctx_t lctx = { 0, 0, 1, 1, 0, 1 };
    assert(eg_is_loop_invariant(eg, eg_add(eg, EN_MUL, 0, vk, eg_add_const(eg, 4)), &lctx) == 1);
    assert(eg_is_loop_invariant(eg, eg_add(eg, EN_ADD, 0, vi, eg_add_const(eg, 1)), &lctx) == 0);
    int c_ok = eg_add(eg, EN_BOUNDS_CHK, 0, vi, vn);
    int c_bad = eg_add(eg, EN_BOUNDS_CHK, 0, eg_add(eg, EN_ADD, 0, vi, eg_add_const(eg, 1)), vn);
    int checked = 0;
    int elided = eg_elide_bounds_checks(eg, &lctx, &checked);
    assert(checked == 2 && elided == 1);
    assert(eg_equiv(eg, c_ok, eg_add_const(eg, 1)));
    assert(!eg_equiv(eg, c_bad, eg_add_const(eg, 1)));
    free(eg);

    /* 3. Third Futamura Projection + PE_MAX_NODES safety + snprintf clamp */
    pe_pool_t pp; pe_init(&pp);
    int m = pe_add(&pp, PE_VAR, 0, -1, -1, -1);
    int x = pe_add(&pp, PE_VAR, 1, -1, -1, -1);
    int rt = pe_add(&pp, PE_IFZ, 0, m, pe_add(&pp, PE_MUL, 0, x, pe_add(&pp, PE_CONST, 5, -1, -1, -1), -1),
                    pe_add(&pp, PE_ADD, 0, x, pe_add(&pp, PE_CONST, 1, -1, -1, -1), -1));
    pe_env_t penv; memset(&penv, 0, sizeof(penv));
    penv.known[0] = 1; penv.val[0] = 0;
    char cg_buf[1024]; pe_cogen_report_t cgr;
    assert(pe_futamura_third_cogen("dsl", &pp, rt, &penv, cg_buf, sizeof(cg_buf), &cgr) == 0);
    assert(cgr.folded_branches == 1 && cgr.nodes_after < cgr.nodes_before);
    char tiny[12];
    assert(polyglot_import_c_proto("int very_long_function_name(int a, int b, int c);", tiny, sizeof(tiny)) == -1);

    /* 4. Dual-track Vericoding (PROVED + REFUTED with counterexample) */
    vericode_report_t vcr;
    const char *good_vn =
        "// @intent: Increment non-negative index\n"
        "// @require: x >= 0\n"
        "// @require: x < 100\n"
        "// @ensure: ret >= 1\n"
        "// @ensure: ret <= 100\n"
        "fn inc(x) {\n  return x + 1;\n}\n";
    assert(vericode_verify_source(good_vn, &vcr) == VC_PROVED && vcr.ensures_proved == 2);
    const char *bad_vn =
        "// @require: x >= 0\n"
        "// @ensure: ret >= 5\n"
        "fn inc(x) {\n  return x + 1;\n}\n";
    assert(vericode_verify_source(bad_vn, &vcr) == VC_REFUTED && vcr.counterexample[0] != '\0');

    /* 5. Smocq-CoV x86-64 equivalence (lea rax,[rdi*4] == imul/shl) + refutation + guard */
    /* orig: mov rax, rdi; shl rax, 2; ret */
    const uint8_t orig_c[] = { 0x48, 0x89, 0xf8, 0x48, 0xc1, 0xe0, 0x02, 0xc3 };
    /* cand: imul rax, rdi, 4; ret */
    const uint8_t cand_ok[] = { 0x48, 0x6b, 0xc7, 0x04, 0xc3 };
    /* cand2: lea rax, [rdi + rdi*2]; add rax, rdi; ret (also 4*rdi via add+mul) */
    const uint8_t cand_bad[] = { 0x48, 0x6b, 0xc7, 0x03, 0xc3 };
    /* cand_branch: unsupported cmp+je -> guard inserted */
    const uint8_t cand_br[] = { 0x48, 0x39, 0xf7, 0x74, 0x03, 0x48, 0x89, 0xf8, 0xc3 };
    cov_report_t cr;
    assert(smocq_cov_check(orig_c, sizeof(orig_c), cand_ok, sizeof(cand_ok), &cr) == COV_PROVED_EQUIV);
    assert(smocq_cov_check(orig_c, sizeof(orig_c), cand_bad, sizeof(cand_bad), &cr) == COV_REFUTED);
    assert(smocq_cov_check(orig_c, sizeof(orig_c), cand_br, sizeof(cand_br), &cr) == COV_GUARD_INSERTED);
    uint8_t gw[64]; size_t gwl = 0;
    assert(smocq_cov_emit_guard_wrapper(0x1000, 0x2000, gw, sizeof(gw), &gwl) == 0 && gwl > 40);

    /* 6. HERACLES CFG verifier + HFCL causal actor log crash recovery & multi-device sync */
    const heracles_insn_t ok_cfg[] = {
        { 50, 1 }, { 18, 0 }, { 51, 0 }, { 35, 2 }, { 34, 1 }, { 34, 2 }, { 39, 0 }
    };
    const heracles_insn_t bad_cfg[] = { { 50, 1 }, { 39, 0 }, { 34, 1 }, { 39, 0 } };
    const heracles_insn_t ung_cfg[] = { { 18, 0 }, { 39, 0 } };
    heracles_report_t hrep;
    assert(heracles_cfg_verify(ok_cfg, 7, 1, &hrep) == H_OK && hrep.guarded_faults == 1);
    assert(heracles_cfg_verify(bad_cfg, 4, 0, &hrep) == H_ERR_UNBALANCED);
    assert(heracles_cfg_verify(ung_cfg, 2, 1, &hrep) == H_ERR_UNGUARDED);

    const char *log_a = "build/v4_actor_a.hfdb";
    const char *log_b = "build/v4_actor_b.hfdb";
    remove(log_a); remove(log_b);
    /* Verify HFDB + HFCL interoperability & small-buffer format_context safety */
    hdcmem_db_t hdb;
    assert(hdcmem_open(&hdb, log_a) == 0);
    assert(hdcmem_remember(&hdb, MEM_FACT, "ViNext v4 causal actor compatibility test", NULL) == 0);
    char tiny_ctx[10];
    (void)hdcmem_format_context(&hdb, "ViNext causal actor", 4, tiny_ctx, sizeof(tiny_ctx));
    hdcmem_close(&hdb);

    uint8_t aid[16], dev_a[16], dev_b[16];
    hdcmem_derive_id16("actor:wallet:1", aid);
    hdcmem_derive_id16("dev:pc", dev_a);
    hdcmem_derive_id16("dev:esp32", dev_b);
    vn_causal_log_t la, lb;
    assert(hdcmem_causal_open(&la, log_a) == 0);
    assert(hdcmem_causal_open(&lb, log_b) == 0);
    assert(heracles_checkpoint(&la, aid, dev_a, "bal=100", 7) == 0);
    assert(hdcmem_causal_append(&la, aid, dev_a, ACT_STATE, "bal=CORRUPT", 11, NULL) == 0);
    uint8_t rec[32]; uint16_t rlen = 0;
    assert(heracles_recover_from_log(&la, aid, dev_a, 1, rec, sizeof(rec), &rlen) == 0);
    assert(rlen == 7 && memcmp(rec, "bal=100", 7) == 0);
    assert(hdcmem_causal_append(&lb, aid, dev_b, ACT_STATE, "bal=125", 7, NULL) == 0);
    size_t added = 0;
    assert(hdcmem_causal_merge_sync(&la, &lb, &added) == 0 && added == 1);
    assert(hdcmem_causal_merge_sync(&la, &lb, &added) == 0 && added == 0); /* idempotent */
    assert(hdcmem_causal_verify_chain(&la, NULL) == 0);
    hdcmem_causal_close(&la); hdcmem_causal_close(&lb);
    /* Append corrupt tail byte and verify crash recovery skips it cleanly */
    FILE *cf = fopen(log_a, "ab");
    assert(cf != NULL && fwrite("TRUNC", 1, 5, cf) == 5);
    assert(fclose(cf) == 0);
    assert(hdcmem_causal_open(&la, log_a) == 0);
    assert(la.corrupt_tail_skipped == 1 && la.count == 4);
    assert(hdcmem_causal_verify_chain(&la, NULL) == 0);
    hdcmem_causal_close(&la);
    assert(hdcmem_open(&hdb, log_a) == 0 && hdb.count == 1 && hdb.corrupt_tail_skipped == 1);
    hdcmem_close(&hdb);
    remove(log_a); remove(log_b);

    /* 7. Liquid CPU / Wasm 1.0 / WebGPU (WGSL) dispatch */
    float a[8] = {1,2,3,4,5,6,7,8}, b[8] = {8,7,6,5,4,3,2,1}, out[8] = {0};
    liquid_plan_t lp;
    assert(liquid_dispatch_f32(LIQ_OP_VEC_ADD, a, b, out, 8, 0, 0, 64, &lp) == 0);
    assert(lp.chosen == LIQ_TARGET_CPU && fabs(out[0] - 9.0f) < 1e-6f);
    assert(liquid_dispatch_f32(LIQ_OP_VEC_ADD, a, b, out, 8, 0, 0, 4, &lp) == 0);
    assert(lp.chosen == LIQ_TARGET_WASM1 && lp.wgsl_bytes > 100 && lp.wasm_bytes > 30);
    assert(liquid_choose_target(EFF_PAR_MAP | EFF_IO, 10000, 4, NULL) == LIQ_TARGET_CPU);
    float ma[4] = {1,2,3,4}, mb[4] = {5,6,7,8}, mo[4] = {0};
    assert(liquid_dispatch_f32(LIQ_OP_MATMUL, ma, mb, mo, 2, 0, 0, 2, &lp) == 0);
    assert(fabs(mo[0] - 19.0f) < 1e-6f && fabs(mo[3] - 50.0f) < 1e-6f);

    /* 8. Hot-patch sandbox (SLH-DSA sign/verify, W^X, fork probe, tamper & syscall reject, rollback) */
    uint8_t seed[48];
    for (int i = 0; i < 48; i++) seed[i] = (uint8_t)(0xa5 ^ (i * 11));
    slh_pk_t pk; slh_sk_t sk;
    slh_keygen(seed, &pk, &sk);
    vn_hotpatch_t *hp = (vn_hotpatch_t *)calloc(1, sizeof(vn_hotpatch_t));
    assert(hp != NULL);
    /* mov rax, rdi; imul rax, rsi; ret  (a * b) */
    const uint8_t mul_code[] = { 0x48, 0x89, 0xf8, 0x48, 0x0f, 0xaf, 0xc6, 0xc3 };
    hp->version = 2; hp->code_len = sizeof(mul_code);
    snprintf(hp->name, sizeof(hp->name), "mul_i64");
    memcpy(hp->code, mul_code, sizeof(mul_code));
    assert(vn_hotpatch_sign(hp, &sk) == 0);
    vn_hotpatch_slot_t slot;
    vn_hotpatch_slot_init(&slot, initial_add);
    assert(vn_hotpatch_call(&slot, 6, 7) == 13);
    /* Tampered code rejected */
    hp->code[0] ^= 0x01;
    assert(vn_hotpatch_apply(&slot, hp, &pk, NULL, 0) == HP_ERR_SIG);
    hp->code[0] ^= 0x01;
    /* Signed malicious syscall rejected by static validator */
    vn_hotpatch_t *bad_hp = (vn_hotpatch_t *)calloc(1, sizeof(vn_hotpatch_t));
    assert(bad_hp != NULL);
    const uint8_t evil[] = { 0x0f, 0x05, 0xc3 };
    bad_hp->version = 3; bad_hp->code_len = sizeof(evil);
    memcpy(bad_hp->code, evil, sizeof(evil));
    assert(vn_hotpatch_sign(bad_hp, &sk) == 0);
    assert(vn_hotpatch_apply(&slot, bad_hp, &pk, NULL, 0) == HP_ERR_SANDBOX_IL);
    free(bad_hp);
    /* Callee-saved clobber (mov rbx, rdi) and mid-instruction jcc target rejected */
    const uint8_t clobber_rbx[] = { 0x48, 0x89, 0xfb, 0xc3 };
    const uint8_t mid_jcc[] = { 0x74, 0x01, 0xb8, 0x0f, 0x05, 0x00, 0x00, 0xc3 };
    const uint8_t back_jcc[] = { 0x90, 0x74, 0xfd, 0xc3 };
    assert(vn_hotpatch_validate_x86_64(clobber_rbx, sizeof(clobber_rbx), NULL) != 0);
    assert(vn_hotpatch_validate_x86_64(mid_jcc, sizeof(mid_jcc), NULL) != 0);
    assert(vn_hotpatch_validate_x86_64(back_jcc, sizeof(back_jcc), NULL) != 0);
    /* Bad probe rejected by fork sandbox */
    const vn_patch_probe_t bad_p[] = { { 6, 7, 999 } };
    assert(vn_hotpatch_apply(&slot, hp, &pk, bad_p, 1) == HP_ERR_PROBE);
    assert(vn_hotpatch_call(&slot, 6, 7) == 13);
    /* Good probe passes, swaps atomically, then rolls back cleanly */
    const vn_patch_probe_t ok_p[] = { { 6, 7, 42 }, { -3, 5, -15 } };
    assert(vn_hotpatch_apply(&slot, hp, &pk, ok_p, 2) == HP_OK);
    assert(vn_hotpatch_call(&slot, 6, 7) == 42 && slot.swaps == 1);
    assert(vn_hotpatch_rollback(&slot) == 0);
    assert(vn_hotpatch_call(&slot, 6, 7) == 13 && slot.rollbacks == 1);
    vn_hotpatch_slot_free(&slot);
    free(hp);

    /* 9. v5.0 E-Graph Plotkin anti-unification & subtree isomorphism */
    egraph_t *eg5 = (egraph_t *)calloc(1, sizeof(egraph_t));
    assert(eg5 != NULL);
    eg_init(eg5);
    int v0 = eg_add_var(eg5, 0), v1 = eg_add_var(eg5, 1), v2 = eg_add_var(eg5, 2), v3 = eg_add_var(eg5, 3);
    int c16 = eg_add_const(eg5, 16), c24 = eg_add_const(eg5, 24);
    int e_a = eg_add(eg5, EN_ADD, 0, eg_add(eg5, EN_MUL, 0, v0, c16), v1);
    int e_b = eg_add(eg5, EN_ADD, 0, eg_add(eg5, EN_SHL, 0, v2, eg_add_const(eg5, 4)), v3);
    int e_c = eg_add(eg5, EN_ADD, 0, eg_add(eg5, EN_MUL, 0, v0, c24), v1);
    eg_saturate(eg5, 4);
    assert(eg_subtree_isomorphic(eg5, e_a, e_b) == 1); /* v0*16+v1 iso (v2<<4)+v3 after saturation! */
    eg_anti_unify_t au;
    assert(eg_anti_unify(eg5, e_a, e_c, &au) == 0 && au.shared_ops >= 2 && au.num_holes >= 1);
    free(eg5);

    /* 10. v5.0 Knowledge Graph on HDC FlashDB v2 (role-bound triples + 2-hop BFS) */
    const char *kgp = "build/v5_kg_st.hfdb";
    remove(kgp);
    hdcmem_db_t kgdb;
    assert(hdcmem_open(&kgdb, kgp) == 0);
    assert(hdcmem_kg_add(&kgdb, "base64_codec", "implements", "rfc4648", "MIT", NULL) == 0);
    assert(hdcmem_kg_add(&kgdb, "rfc4648", "category", "binary_to_text", "O(n)", NULL) == 0);
    assert(hdcmem_kg_add(&kgdb, "base64_codec", "implements", "rfc4648", "MIT", NULL) == 0); /* idempotent */
    hdcmem_kg_hit_t khits[8];
    size_t kn = hdcmem_kg_query(&kgdb, "base64_codec", 2, 8, khits);
    assert(kn == 2);
    hdcmem_close(&kgdb);
    remove(kgp);

    /* 11. v5.0 Universal Official-Language Emitter (C11/Rust/TS/WASI) */
    const char *sample_vn = "const K = 7; fn addk(x: i64) -> i64 { return x + K; } fn main() { print_int(addk(35)); return 0; }";
    vn_emit_result_t er;
    char *oc = vn_transpile_source(sample_vn, "demo", VN_EMIT_C, NULL, NULL, &er);
    assert(oc && er.ok && strstr(oc, "vn_fn_addk") != NULL); free(oc);
    char *or_ = vn_transpile_source(sample_vn, "demo", VN_EMIT_RUST, NULL, NULL, &er);
    assert(or_ && er.ok && strstr(or_, "forbid(unsafe_code)") != NULL); free(or_);
    char *ot = vn_transpile_source(sample_vn, "demo", VN_EMIT_TS, NULL, NULL, &er);
    assert(ot && er.ok && strstr(ot, "BigInt.asIntN(64") != NULL); free(ot);
    char *ow = vn_transpile_source(sample_vn, "demo", VN_EMIT_WASI, "build/v5_st.wasm", "build/v5_st.component.wasm", &er);
    assert(ow && er.ok && er.wasm_bytes > 20 && er.component_bytes > er.wasm_bytes); free(ow);
    remove("build/v5_st.wasm"); remove("build/v5_st.component.wasm");

    /* 12. v5.0 Swarm Cognitive Mesh (PG_SKILL_BUNDLE + HFCL + FedAvg) */
    pg_skill_bundle_t sb1, sb2;
    memset(&sb1, 0, sizeof(sb1));
    snprintf(sb1.name, sizeof(sb1.name), "norm_v1");
    snprintf(sb1.skill_md, sizeof(sb1.skill_md), "norm(x) -> Q10 unit");
    sb1.n_weights = 2; sb1.loss_q16 = 6554; sb1.weights_q10[0] = 1024; sb1.weights_q10[1] = -512;
    sb2 = sb1; sb2.loss_q16 = 65536; sb2.weights_q10[0] = 2048; sb2.weights_q10[1] = 0;
    pg_shard_t *ss = (pg_shard_t *)calloc(1, sizeof(pg_shard_t));
    pg_receipt_t *sr = (pg_receipt_t *)calloc(1, sizeof(pg_receipt_t));
    assert(ss && sr && pg_make_skill_shard(ss, 7, 1, &sb1) == 0);
    assert(pg_solve_shard(ss, &sk, sr) == PG_OK);
    pg_trustlist_t tl; pg_trust_init(&tl); pg_trust_add(&tl, &pk);
    assert(pg_verify_receipt(ss, sr, &tl) == PG_OK);
    pg_skill_bundle_t ps[2] = { sb1, sb2 }; int16_t mw[2] = {0}; uint32_t ml = 0;
    assert(pg_mesh_fedavg_weights(ps, 2, mw, &ml) == 0 && mw[0] < 1200);
    free(ss); free(sr);

    printf("{\"ok\":true,\"suite\":\"vinext-v5-selftest\",\"checks\":12}\n");
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: vinext_v4_tool <selftest|vericode|cov|liquid-emit|sign-file|verify-file|sha3-file|ffi-exports|emit|anti-unify|kg-add|kg-query|hdc-sim|bitnet-ref>\n");
        return 2;
    }
    const char *cmd = argv[1];
    if (strcmp(cmd, "selftest") == 0) return cmd_selftest();

    if (strcmp(cmd, "vericode") == 0 && argc >= 3) {
        char *src = read_file_text(argv[2], NULL);
        if (!src) { fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
        vericode_report_t r;
        vericode_status_t st = vericode_verify_source(src, &r);
        free(src);
        const char *sn = st == VC_PROVED ? "proved" : (st == VC_REFUTED ? "refuted" :
                         (st == VC_ERROR ? "error" : "guarded"));
        printf("{\"status\":\"%s\",\"vars\":%d,\"requires\":%d,\"ensures\":%d,\"proved\":%d,\"guards\":%d,\"parse_errors\":%d,\"error\":",
               sn, r.vars_count, r.requires_count, r.ensures_count, r.ensures_proved, r.guards_emitted, r.parse_errors);
        print_json_escaped(r.error);
        fputs(",\"intent\":", stdout);
        print_json_escaped(r.intent);
        fputs(",\"counterexample\":", stdout);
        print_json_escaped(r.counterexample);
        fputs(",\"synth_code\":", stdout);
        print_json_escaped(r.synth_code);
        puts("}");
        return st == VC_REFUTED ? 1 : (st == VC_ERROR ? 2 : 0);
    }

    if (strcmp(cmd, "cov") == 0 && argc >= 4) {
        uint8_t o[256], c[256];
        int ol = parse_hex(argv[2], o, sizeof(o));
        int cl = parse_hex(argv[3], c, sizeof(c));
        if (ol <= 0 || cl <= 0) { fprintf(stderr, "invalid hex\n"); return 2; }
        cov_report_t r;
        cov_status_t st = smocq_cov_check(o, (size_t)ol, c, (size_t)cl, &r);
        const char *sn = st == COV_PROVED_EQUIV ? "proved_equiv" : (st == COV_REFUTED ? "refuted" : "guard_inserted");
        printf("{\"status\":\"%s\",\"orig_insns\":%d,\"cand_insns\":%d,\"merges\":%d,\"guards\":%d,\"reason\":\"%s\"}\n",
               sn, r.orig_insns, r.cand_insns, r.egraph_merges, r.guards_needed, r.reason);
        return 0;
    }

    if (strcmp(cmd, "liquid-emit") == 0 && argc >= 4) {
        liquid_op_t op = LIQ_OP_VEC_ADD;
        if (strcmp(argv[2], "vec_mul") == 0) op = LIQ_OP_VEC_MUL;
        else if (strcmp(argv[2], "map_fma") == 0) op = LIQ_OP_MAP_FMA;
        else if (strcmp(argv[2], "reduce_sum") == 0) op = LIQ_OP_REDUCE_SUM;
        else if (strcmp(argv[2], "matmul") == 0) op = LIQ_OP_MATMUL;
        char wgsl[2048]; size_t wl = 0;
        uint8_t wasm[256]; size_t bl = 0;
        if (liquid_emit_wgsl(op, wgsl, sizeof(wgsl), &wl) != 0 ||
            liquid_emit_wasm(op, wasm, sizeof(wasm), &bl) != 0) return 1;
        char wp[512], bp[512];
        snprintf(wp, sizeof(wp), "%s.wgsl", argv[3]);
        snprintf(bp, sizeof(bp), "%s.wasm", argv[3]);
        FILE *f = fopen(wp, "wb");
        if (!f) return 1;
        int we1 = (fwrite(wgsl, 1, wl, f) != wl);
        if (fclose(f) != 0 || we1) return 1;
        f = fopen(bp, "wb");
        if (!f) return 1;
        int we2 = (fwrite(wasm, 1, bl, f) != bl);
        if (fclose(f) != 0 || we2) return 1;
        printf("{\"op\":\"%s\",\"wgsl_bytes\":%zu,\"wasm_bytes\":%zu,\"webgpu_hw\":%s}\n",
               argv[2], wl, bl, liquid_detect_webgpu() ? "true" : "false");
        return 0;
    }

    if (strcmp(cmd, "ffi-exports") == 0 && argc >= 3) {
        char names[64][64];
        int n = vn_ffi_inspect_elf_exports(argv[2], names, 64);
        if (n < 0) { fprintf(stderr, "not an ELF64\n"); return 1; }
        printf("{\"path\":\"%s\",\"count\":%d,\"exports\":[", argv[2], n);
        for (int i = 0; i < n; i++) printf("%s\"%s\"", i ? "," : "", names[i]);
        puts("]}");
        return 0;
    }

    if (strcmp(cmd, "sign-file") == 0 && argc >= 5) {
        /* sign-file <seed_str> <in_file> <out_sig> */
        uint8_t h1[32], h2[32], seed[48];
        sha3_256((const uint8_t *)argv[2], strlen(argv[2]), h1);
        sha3_256(h1, 32, h2);
        memcpy(seed, h1, 32); memcpy(seed + 32, h2, 16);
        slh_pk_t pk; slh_sk_t sk;
        slh_keygen(seed, &pk, &sk);
        size_t mlen = 0;
        char *msg = read_file_text(argv[3], &mlen);
        if (!msg) return 1;
        slh_sig_t *sig = (slh_sig_t *)malloc(sizeof(slh_sig_t));
        if (!sig) { free(msg); return 1; }
        int rc = slh_sign(&sk, NULL, (const uint8_t *)msg, mlen, sig);
        free(msg);
        if (rc != 0) { free(sig); return 1; }
        FILE *sf = fopen(argv[4], "wb");
        if (!sf || fwrite(sig->raw, 1, SLH_SIG_BYTES, sf) != SLH_SIG_BYTES) {
            if (sf) { fclose(sf); }
            free(sig);
            return 1;
        }
        fclose(sf); free(sig);
        char pkh[65]; keccak_hex(pk.raw, SLH_PK_BYTES, pkh);
        printf("{\"ok\":true,\"scheme\":\"SLH-DSA-SHAKE-128f\",\"pk\":\"%s\",\"sig_bytes\":%d}\n",
               pkh, SLH_SIG_BYTES);
        return 0;
    }

    if (strcmp(cmd, "verify-file") == 0 && argc >= 5) {
        /* verify-file <pk_hex> <in_file> <sig_file> */
        slh_pk_t pk;
        if (parse_hex(argv[2], pk.raw, SLH_PK_BYTES) != SLH_PK_BYTES) return 2;
        size_t mlen = 0, slen = 0;
        char *msg = read_file_text(argv[3], &mlen);
        char *sb = read_file_text(argv[4], &slen);
        if (!msg || !sb || slen != SLH_SIG_BYTES) { free(msg); free(sb); return 1; }
        slh_sig_t *sig = (slh_sig_t *)malloc(sizeof(slh_sig_t));
        if (!sig) { free(msg); free(sb); return 1; }
        memcpy(sig->raw, sb, SLH_SIG_BYTES);
        int ok = slh_verify(&pk, (const uint8_t *)msg, mlen, sig);
        free(msg); free(sb); free(sig);
        printf("{\"ok\":%s,\"scheme\":\"SLH-DSA-SHAKE-128f\"}\n", ok == 1 ? "true" : "false");
        return ok == 1 ? 0 : 1;
    }

    if (strcmp(cmd, "sha3-file") == 0 && argc >= 3) {
        size_t mlen = 0;
        char *msg = read_file_text(argv[2], &mlen);
        if (!msg) return 1;
        uint8_t h[32]; char hex[65];
        sha3_256((const uint8_t *)msg, mlen, h);
        keccak_hex(h, 32, hex);
        free(msg);
        printf("{\"ok\":true,\"sha3_256\":\"%s\",\"bytes\":%zu}\n", hex, mlen);
        return 0;
    }

    if (strcmp(cmd, "emit") == 0 && argc >= 5) {
        /* emit <in.vn> <c|rust|ts|wasi> <out> [--wasm p] [--comp p] */
        const char *in_p = argv[2], *tgt_s = argv[3], *out_p = argv[4];
        const char *wasm_p = NULL, *comp_p = NULL;
        char wasm_def[560], comp_def[560];
        for (int i = 5; i + 1 < argc; i++) {
            if (strcmp(argv[i], "--wasm") == 0) wasm_p = argv[++i];
            else if (strcmp(argv[i], "--comp") == 0) comp_p = argv[++i];
        }
        vn_emit_target_t tgt = VN_EMIT_C;
        if (strcmp(tgt_s, "c") == 0) tgt = VN_EMIT_C;
        else if (strcmp(tgt_s, "rust") == 0 || strcmp(tgt_s, "rs") == 0) tgt = VN_EMIT_RUST;
        else if (strcmp(tgt_s, "ts") == 0) tgt = VN_EMIT_TS;
        else if (strcmp(tgt_s, "wasi") == 0 || strcmp(tgt_s, "wit") == 0) tgt = VN_EMIT_WASI;
        else { fprintf(stderr, "unknown emit target: %s\n", tgt_s); return 2; }
        if (tgt == VN_EMIT_WASI) {
            if (!wasm_p) { snprintf(wasm_def, sizeof(wasm_def), "%.500s.wasm", out_p); wasm_p = wasm_def; }
            if (!comp_p) { snprintf(comp_def, sizeof(comp_def), "%.500s.component.wasm", out_p); comp_p = comp_def; }
        }
        char *src = read_file_text(in_p, NULL);
        if (!src) { fprintf(stderr, "cannot read %s\n", in_p); return 1; }
        const char *base = strrchr(in_p, '/'); base = base ? base + 1 : in_p;
        char pkg[64]; snprintf(pkg, sizeof(pkg), "%.63s", base);
        char *dot = strrchr(pkg, '.'); if (dot) *dot = '\0';
        vn_emit_result_t er;
        char *code = vn_transpile_source(src, pkg, tgt, wasm_p, comp_p, &er);
        free(src);
        if (!code || !er.ok) {
            fprintf(stderr, "emit error: %s\n", er.error);
            free(code);
            return 1;
        }
        FILE *of = fopen(out_p, "wb");
        size_t cl = strlen(code);
        int we = (!of || fwrite(code, 1, cl, of) != cl);
        if (of) { if (fclose(of) != 0) we = 1; }
        free(code);
        if (we) return 1;
        printf("{\"ok\":true,\"target\":\"%s\",\"out\":\"%s\",\"bytes\":%zu,\"fns\":%d,\"structs\":%d,\"consts\":%d,\"wasm_fns\":%d,\"wasm_bytes\":%zu,\"component_bytes\":%zu}\n",
               tgt_s, out_p, cl, er.fn_count, er.struct_count, er.const_count,
               er.wasm_fn_count, er.wasm_bytes, er.component_bytes);
        return 0;
    }

    if (strcmp(cmd, "anti-unify") == 0 && argc >= 4) {
        /* anti-unify <rpn1> <rpn2>  e.g. "v0 16 * v1 +" "v2 4 << v3 +" */
        egraph_t *eg = (egraph_t *)calloc(1, sizeof(egraph_t));
        if (!eg) return 1;
        eg_init(eg);
        int roots[2] = { -1, -1 };
        for (int s = 0; s < 2; s++) {
            int stk[64], sp = 0;
            char copy[512]; snprintf(copy, sizeof(copy), "%.511s", argv[2 + s]);
            for (char *tok = strtok(copy, " \t"); tok; tok = strtok(NULL, " \t")) {
                if (tok[0] == 'v' && tok[1] >= '0' && tok[1] <= '9') {
                    if (sp < 64) stk[sp++] = eg_add_var(eg, atoi(tok + 1));
                } else if ((tok[0] >= '0' && tok[0] <= '9') || (tok[0] == '-' && tok[1] >= '0')) {
                    if (sp < 64) stk[sp++] = eg_add_const(eg, strtoll(tok, NULL, 0));
                } else if (strcmp(tok, "neg") == 0 && sp >= 1) {
                    stk[sp - 1] = eg_add(eg, EN_NEG, 0, stk[sp - 1], -1);
                } else if (sp >= 2) {
                    eop_t op = EN_ADD;
                    if (!strcmp(tok, "+")) op = EN_ADD; else if (!strcmp(tok, "-")) op = EN_SUB;
                    else if (!strcmp(tok, "*")) op = EN_MUL; else if (!strcmp(tok, "/")) op = EN_DIV;
                    else if (!strcmp(tok, "<<")) op = EN_SHL; else if (!strcmp(tok, ">>")) op = EN_SHR;
                    else if (!strcmp(tok, "&")) op = EN_AND; else if (!strcmp(tok, "|")) op = EN_OR;
                    else if (!strcmp(tok, "^")) op = EN_XOR;
                    int r = stk[--sp], l = stk[--sp];
                    stk[sp++] = eg_add(eg, op, 0, l, r);
                }
            }
            if (sp > 0) roots[s] = stk[sp - 1];
        }
        eg_saturate(eg, 4);
        eg_anti_unify_t au;
        memset(&au, 0, sizeof(au));
        int iso = 0;
        if (roots[0] >= 0 && roots[1] >= 0) {
            eg_anti_unify(eg, roots[0], roots[1], &au);
            iso = eg_subtree_isomorphic(eg, roots[0], roots[1]);
        }
        printf("{\"ok\":true,\"isomorphic\":%s,\"shared_ops\":%d,\"holes\":%d,\"similarity\":%.4f,\"pattern\":",
               iso ? "true" : "false", au.shared_ops, au.num_holes, au.similarity);
        print_json_escaped(au.pattern);
        puts("}");
        free(eg);
        return 0;
    }

    if (strcmp(cmd, "kg-add") == 0 && argc >= 6) {
        hdcmem_db_t db;
        if (hdcmem_open(&db, argv[2]) != 0) return 1;
        uint32_t id = 0;
        int rc = hdcmem_kg_add(&db, argv[3], argv[4], argv[5], argc >= 7 ? argv[6] : "", &id);
        size_t cnt = db.count;
        hdcmem_close(&db);
        if (rc != 0) return 1;
        printf("{\"ok\":true,\"id\":%u,\"entries\":%zu}\n", id, cnt);
        return 0;
    }

    if (strcmp(cmd, "kg-query") == 0 && argc >= 4) {
        hdcmem_db_t db;
        if (hdcmem_open(&db, argv[2]) != 0) return 1;
        int hops = argc >= 5 ? atoi(argv[4]) : 2;
        int topk = argc >= 6 ? atoi(argv[5]) : 16;
        if (topk < 1) topk = 1;
        if (topk > 64) topk = 64;
        hdcmem_kg_hit_t hits[64];
        size_t n = hdcmem_kg_query(&db, argv[3], hops, (size_t)topk, hits);
        hdcmem_close(&db);
        printf("{\"ok\":true,\"count\":%zu,\"hits\":[", n);
        for (size_t i = 0; i < n; i++) {
            if (i) putchar(',');
            fputs("{\"s\":", stdout); print_json_escaped(hits[i].subj);
            fputs(",\"p\":", stdout); print_json_escaped(hits[i].pred);
            fputs(",\"o\":", stdout); print_json_escaped(hits[i].obj);
            fputs(",\"meta\":", stdout); print_json_escaped(hits[i].meta);
            printf(",\"hop\":%d,\"score\":%.4f}", hits[i].hop, hits[i].score);
        }
        puts("]}");
        return 0;
    }

    if (strcmp(cmd, "hdc-sim") == 0 && argc >= 4) {
        hdc_vec_t va, vb;
        hdc_encode_text_utf8(argv[2], &va);
        hdc_encode_text_utf8(argv[3], &vb);
        int d = hdc_hamming(&va, &vb);
        printf("{\"hamming\":%d,\"similarity\":%.5f}\n", d, 1.0 - (double)d / 2048.0);
        return 0;
    }

    if (strcmp(cmd, "bitnet-ref") == 0) {
        /* Quantize a deterministic 4x5 matrix to 1.60 bpw (5 trits/byte) & print JSON + C GEMV */
        const float w[20] = {
             1.2f, -0.9f,  0.1f,  1.0f, -1.3f,
            -0.8f,  0.0f,  1.1f, -0.7f,  0.2f,
             0.9f,  1.4f, -1.1f,  0.0f,  0.8f,
            -0.2f, -1.0f, -0.9f,  1.2f, -1.0f
        };
        const float x[5] = { 2.0f, -1.0f, 3.0f, 0.5f, -2.0f };
        uint8_t packed[8] = {0};
        bitnet_mat_t bm;
        bitnet_quantize(w, 4, 5, packed, &bm);
        float y[4] = {0};
        bitnet_gemv(&bm, x, y);
        printf("{\"rows\":4,\"cols\":5,\"packed_bytes\":%zu,\"bpw\":%.2f,\"scale_q10\":%ld,\"packed\":[",
               bm.packed_bytes, (double)(bm.packed_bytes * 8) / 20.0, lround((double)bm.scale * 1024.0));
        for (size_t i = 0; i < bm.packed_bytes; i++) printf("%s%u", i ? "," : "", packed[i]);
        fputs("],\"y_q10\":[", stdout);
        for (int r = 0; r < 4; r++) printf("%s%ld", r ? "," : "", lround((double)y[r] * 1024.0));
        puts("]}");
        return 0;
    }

    fprintf(stderr, "unknown command: %s\n", cmd);
    return 2;
}
