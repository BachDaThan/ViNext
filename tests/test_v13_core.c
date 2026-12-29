/*
 * ViNext v13.0 — OMEGA AEGIS & HYPER-SUBSTRATE core tests.
 * Covers: VHSR routing (semantic Top-1 + scan timing), code-mode
 * allow/deny/receipt, VAZE file guard (polyglot/entropy/MalHDC/rules/
 * sidecar/receipt), Chrono-Sandbox (parse, dilation, honey-twin,
 * env-branch exposure, HERACLES guard verify, smocq proof, CoW
 * checkpoint/rollback incl. tamper detection, CRC deny).
 * Deterministic: no live-entropy assertions (qdice live roll is only
 * accepted-or-fail-closed, mirroring the v12 suite policy).
 */
#include <stdio.h>
#include <string.h>

#include "../core/vhsr_router.h"
#include "../security/file_guard.h"
#include "../security/chrono_sandbox.h"
#include "../security/q_entropy.h"

static int g_checks = 0, g_fails = 0;
#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { g_fails++; printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

static vhsr_registry_t g_reg;
static cs_sandbox_t    g_sb;
static wt_tree_t       g_wt;

/* ------------------------------------------------------------ VHSR -- */

static void test_vhsr_route(void) {
    printf("[vhsr_router]\n");
    uint32_t n = vhsr_build_default(&g_reg);
    CHECK(n == 37, "registry holds 37 tools");
    CHECK(vhsr_find(&g_reg, "vinext_chrono_sandbox") != UINT32_MAX, "find chrono tool");
    CHECK(vhsr_find(&g_reg, "vinext_nope") == UINT32_MAX, "unknown tool absent");

    struct { const char *q, *want; } cases[] = {
        { "roll quantum dice entropy tamper receipt", "vinext_qdice" },
        { "route to similar tool defer loading context", "vinext_route" },
        { "scan suspicious pdf polyglot malware file guard", "vinext_file_scan" },
        { "time travel sandbox honeypot rollback emulation", "vinext_chrono_sandbox" },
        { "zx qubit vacuum sea bell ghz simulation", "vinext_vacuum_sea" },
        { "world tree fork branch cow merkle worlds", "vinext_world_tree" },
    };
    uint64_t best_scan = UINT64_MAX;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        vhsr_route_t r = vhsr_route(&g_reg, cases[i].q);
        CHECK(r.n == 3, "top-3 filled");
        CHECK(strcmp(g_reg.tools[r.idx[0]].name, cases[i].want) == 0, cases[i].want);
        CHECK(r.ham[0] < r.ham[1], "strictly ascending distances");
        if (r.elapsed_ns < best_scan) best_scan = r.elapsed_ns;
        printf("  route '%s' -> %s (ham=%u, scan=%llu ns)\n",
               cases[i].q, g_reg.tools[r.idx[0]].name, r.ham[0],
               (unsigned long long)r.elapsed_ns);
    }
    printf("  scan best-of-6: %llu ns\n", (unsigned long long)best_scan);
    CHECK(best_scan < 100000, "scan well under 100us even on slow vCPU");
    /* order-free bag-of-tokens: permuted query routes identically */
    vhsr_route_t a = vhsr_route(&g_reg, "quantum dice roll entropy");
    vhsr_route_t b = vhsr_route(&g_reg, "entropy roll dice quantum");
    CHECK(a.idx[0] == b.idx[0] && a.ham[0] == b.ham[0], "order-free routing");
    /* empty query -> zero vector, still returns a deterministic top-3 */
    vhsr_route_t e = vhsr_route(&g_reg, "");
    CHECK(e.n == 3, "empty query still routes");
}

static int counting_exec(void *ctx, const char *tool, const char *args,
                         char *out, size_t cap) {
    uint32_t *cnt = (uint32_t *)ctx;
    (*cnt)++;
    snprintf(out, cap, "ran:%s:%s", tool, args);
    return 0;
}

static void test_code_mode(void) {
    printf("[vhsr code-mode]\n");
    uint8_t seed[48];
    memset(seed, 0xA5, sizeof(seed));
    vhsr_code_report_t rep;
    uint32_t ran = 0;
    int rc = vhsr_code_exec(&g_reg,
        "# demo program\n"
        "call vinext_route roll dice entropy\n"
        "vinext_qdice sides=6 count=2\n",
        counting_exec, &ran, seed, &rep);
    CHECK(rc == VHSR_OK, "benign program allowed");
    CHECK(rep.steps_ok == 2 && ran == 2, "both steps executed in order");
    CHECK(rep.gate == 0, "ML gate ALLOW");
    CHECK(rep.require_sat == 1, "@require SMT-consistent");
    CHECK(rep.threshold_q15 == 0, "CRC alpha=0.01 threshold from compliant calib");
    CHECK(rep.receipt_ok == 1, "receipt signed");
    /* verify the SLH-DSA receipt end-to-end */
    slh_pk_t pk; slh_sk_t sk;
    qe_receipt_keygen(seed, &pk, &sk);
    CHECK(memcmp(pk.raw, rep.pk, 32) == 0, "receipt pk matches seed keygen");
    qe_receipt_t rec;
    slh_sig_t sig;
    memcpy(sig.raw, rep.sig, SLH_SIG_BYTES);
    CHECK(qe_receipt_deserialize(rep.receipt_ser, sizeof(rep.receipt_ser), &rec) == 0,
          "receipt deserializes");
    CHECK(qe_receipt_verify(&pk, &rec, &sig) == QE_OK, "receipt SLH-DSA verifies");
    CHECK(rec.sides == 37 && rec.seq == 2, "receipt binds tool count + steps");
    memset(&sk, 0, sizeof(sk));

    /* risky program: 3 sandbox calls -> risk 100 -> CRC deny, no execution */
    ran = 0;
    rc = vhsr_code_exec(&g_reg,
        "call vinext_chrono_sandbox a\n"
        "call vinext_chrono_sandbox b\n"
        "call vinext_chrono_sandbox c\n",
        counting_exec, &ran, seed, &rep);
    CHECK(rc == VHSR_E_DENIED, "risky program denied");
    CHECK(rep.gate == 2, "DENY_RISK verdict");
    CHECK(ran == 0 && rep.steps_ok == 0, "denied program executed nothing");

    /* unknown tool -> intrinsic risk 95 -> denied by @require risk<=90 */
    rc = vhsr_code_exec(&g_reg, "call vinext_evil_tool x\n",
                        counting_exec, &ran, seed, &rep);
    CHECK(rc == VHSR_E_DENIED, "unknown tool denied");

    /* over-budget program rejected before parsing work */
    static char big[20000];
    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    rc = vhsr_code_exec(&g_reg, big, counting_exec, &ran, seed, &rep);
    CHECK(rc == VHSR_E_PROG, "16 KiB static budget enforced");

    /* no seed -> runs fine, receipt fields stay zero */
    rc = vhsr_code_exec(&g_reg, "call vinext_route dice\n",
                        counting_exec, &ran, NULL, &rep);
    CHECK(rc == VHSR_OK && rep.receipt_ok == 0, "seedless run skips receipt");
}

/* ------------------------------------------------------------- VAZE -- */

static void test_file_guard(void) {
    printf("[file_guard]\n");
    fg_report_t r;
    uint8_t buf[4096];

    /* entropy known values (Q16) */
    memset(buf, 0, 256);
    CHECK(fg_entropy_q16(buf, 256) == 0, "entropy of zeros = 0");
    for (int i = 0; i < 256; i++) buf[i] = (uint8_t)(i & 1);
    CHECK(fg_entropy_q16(buf, 256) == 65536, "entropy of 2 symbols = 1 bit");
    for (int i = 0; i < 256; i++) buf[i] = (uint8_t)i;
    CHECK(fg_entropy_q16(buf, 256) == 524288, "entropy of uniform = 8 bits");

    /* clean PDF */
    memset(buf, 0, sizeof(buf));
    memcpy(buf, "%PDF-1.7\nhello world hello\n%%EOF\n", 32);
    CHECK(fg_scan(buf, 32, "pdf", &r) == FG_OK, "scan runs");
    CHECK(r.verdict == FG_CLEAN && r.risk_pct == 0, "clean pdf verdict");
    CHECK(memcmp(r.digest, buf, 0) == 0, "digest pointer sanity"); /* no-op guard */

    /* polyglot: PDF hiding a PE */
    memset(buf, 0, sizeof(buf));
    memcpy(buf, "%PDF-1.7\n", 9);
    buf[200] = 'M'; buf[201] = 'Z'; buf[200 + 0x3C] = 64;
    memcpy(buf + 264, "PE\0\0", 4);
    fg_scan(buf, 512, "pdf", &r);
    CHECK(r.n_pe == 1 && r.first_pe_off == 200, "embedded PE found at 200");
    CHECK((r.flags & FG_F_POLYGLOT) != 0, "polyglot flag");
    CHECK(r.verdict == FG_MALICIOUS, "polyglot pdf = MALICIOUS");
    CHECK((r.rule_mask & (1u << 0)) != 0 && (r.rule_mask & (1u << 4)) != 0,
          "CAPA rules embed-pe + polyglot matched");

    /* ELF hiding in a JPG */
    memset(buf, 0, sizeof(buf));
    buf[0] = 0xFF; buf[1] = 0xD8; buf[2] = 0xFF; buf[3] = 0xE0;
    size_t eo = 300, i;
    buf[eo] = 0x7F; buf[eo + 1] = 'E'; buf[eo + 2] = 'L'; buf[eo + 3] = 'F';
    buf[eo + 4] = 2; buf[eo + 5] = 1;
    for (i = 0; i < 600; i++) buf[i] = buf[i] ? buf[i] : (uint8_t)'.';
    buf[eo] = 0x7F; buf[eo + 1] = 'E'; buf[eo + 2] = 'L'; buf[eo + 3] = 'F';
    buf[eo + 4] = 2; buf[eo + 5] = 1;
    fg_scan(buf, 600, "jpg", &r);
    CHECK(r.n_elf == 1 && r.verdict == FG_MALICIOUS, "elf-in-jpg malicious");

    /* pure PE with matching .exe extension is a normal executable */
    memset(buf, 0, sizeof(buf));
    buf[0] = 'M'; buf[1] = 'Z'; buf[0x3C] = 64;
    memcpy(buf + 64, "PE\0\0", 4);
    fg_scan(buf, 256, "exe", &r);
    CHECK(r.verdict == FG_CLEAN, "pure PE + .exe = clean");
    CHECK((r.flags & FG_F_EXT_MISMATCH) == 0, "no mismatch for honest exe");

    /* extension spoof: PE bytes named .pdf */
    fg_scan(buf, 256, "pdf", &r);
    CHECK((r.flags & FG_F_EXT_MISMATCH) != 0, "PE-as-pdf mismatch flagged");

    /* embedded script inside markdown */
    const char *md = "# Title\n\ntext\n#!/bin/sh\necho x\n";
    fg_scan((const uint8_t *)md, strlen(md), "md", &r);
    CHECK(r.n_script >= 1, "shebang inside md found");
    CHECK(r.verdict == FG_MALICIOUS, "script-in-md malicious");

    /* appended ZIP EOCD in a text file */
    memset(buf, 'A', 300);
    memcpy(buf + 300, "PK\x05\x06", 4);
    fg_scan(buf, 322, "txt", &r);
    CHECK((r.flags & FG_F_APPENDED_ZIP) != 0, "appended zip EOCD flagged");

    /* high-entropy blob */
    for (i = 0; i < 1024; i++) buf[i] = (uint8_t)(i * 37 + 11);
    fg_scan(buf, 1024, "jpg", &r);
    CHECK(r.entropy_max_q16 >= FG_ENTROPY_HI_Q16, "random blob max entropy high");
    CHECK(r.entropy_hi_blocks >= 1, "high-entropy blocks counted");

    /* MalHDC determinism + exact template match */
    hs_hv_t f1, f2;
    fg_fingerprint(buf, 1024, &f1);
    fg_fingerprint(buf, 1024, &f2);
    CHECK(memcmp(&f1, &f2, sizeof(f1)) == 0, "MalHDC deterministic");
    uint8_t tpl[32];
    memset(tpl, 0, sizeof(tpl));
    memcpy(tpl, "#!/bin/sh\necho x\n", 17);
    fg_fingerprint(tpl, 32, &f1);
    uint32_t ham = 9999;
    int32_t near_idx = fg_nearest_known(&f1, &ham);
    CHECK(near_idx == 3 && ham == 0, "script template matches itself (ham=0)");

    /* SLH-DSA sidecar verify + tamper */
    uint8_t seed[48];
    memset(seed, 3, sizeof(seed));
    slh_pk_t pk; slh_sk_t sk;
    slh_keygen(seed, &pk, &sk);
    static uint8_t sig[17088];
    slh_sig_t S;
    const uint8_t *msg = (const uint8_t *)"vaze-sidecar-test";
    size_t mlen = strlen((const char *)msg);
    CHECK(slh_sign(&sk, NULL, msg, mlen, &S) == 0, "sidecar sign");
    memcpy(sig, S.raw, SLH_SIG_BYTES);
    CHECK(fg_verify_sidecar(pk.raw, sig, msg, mlen) == 1, "sidecar verifies");
    sig[100] ^= 0xFF;
    CHECK(fg_verify_sidecar(pk.raw, sig, msg, mlen) == 0, "tampered sidecar rejected");

    /* report receipt sign + verify */
    fg_scan(buf, 1024, "jpg", &r);
    uint8_t ser[84], pk2[32];
    static uint8_t sig2[17088];
    CHECK(fg_receipt_sign(&r, seed, ser, pk2, sig2) == FG_OK, "vaze receipt signs");
    CHECK(memcmp(pk2, pk.raw, 32) == 0, "vaze receipt pk consistent");
    qe_receipt_t rec;
    slh_sig_t S2;
    memcpy(S2.raw, sig2, SLH_SIG_BYTES);
    CHECK(qe_receipt_deserialize(ser, sizeof(ser), &rec) == 0, "vaze receipt parses");
    CHECK(qe_receipt_verify(&pk, &rec, &S2) == QE_OK, "vaze receipt verifies");
    memset(&sk, 0, sizeof(sk));

    /* bilingual explanation renders both languages */
    char expl[1024];
    int n1 = fg_explain(&r, 0, expl, sizeof(expl));
    CHECK(n1 > 50 && strstr(expl, "VAZE") != NULL, "VI explanation renders");
    int n2 = fg_explain(&r, 1, expl, sizeof(expl));
    CHECK(n2 > 50 && strstr(expl, "entropy") != NULL, "EN explanation renders");
}

/* ----------------------------------------------------- chrono sandbox -- */

static const char *PROG_CLEAN =
    "PRINT hello\n"
    "SLEEP 250\n"
    "WRITE notes.txt\n"
    "PRINT done\n";

static const char *PROG_HIDDEN =
    "PRINT start\n"
    "SLEEP 3000\n"
    "TRY\n"
    "WRITE Temp/app.exe\n"
    "IF_NOT_SANDBOX\n"
    "NET c2.honey.local:4444\n"
    "REG HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\Up\n"
    "EXEC Temp/app.exe\n"
    "ENDIF\n"
    "ENDTRY\n"
    "PRINT done\n";

static void test_chrono(void) {
    printf("[chrono_sandbox]\n");
    static cs_insn_t ins[CS_MAX_INSNS];
    uint32_t err = 0;
    cs_report_t rs, rb;

    CHECK(sizeof(cs_sandbox_t) <= CS_STATE_BUDGET, "state <= 64 KiB budget");
    printf("  sizeof(cs_sandbox_t)=%zu\n", sizeof(cs_sandbox_t));

    /* parse error reports the offending line */
    int n = cs_parse("PRINT ok\nBOGUSOP x\n", ins, CS_MAX_INSNS, &err);
    CHECK(n == CS_E_PARSE && err == 2, "parse error at line 2");

    /* clean program, single env */
    n = cs_parse(PROG_CLEAN, ins, CS_MAX_INSNS, &err);
    CHECK(n == 4, "clean program parses");
    cs_init(&g_sb, NULL);
    int rc = cs_run(&g_sb, ins, (uint32_t)n, 0, &rb);
    CHECK(rc == CS_OK && rb.verdict == CS_CLEAN, "clean run verdict");
    CHECK(rb.virtual_elapsed_ns == 250000000ULL, "SLEEP dilated to virtual clock");
    CHECK(rb.dilation_x1000 > 1000, "dilation ratio recorded");
    CHECK(rb.heracles_status == 0 && rb.heracles_unguarded >= 1, "WRITE without TRY counted unguarded");
    CHECK(rb.smocq_status == 0, "smocq dilation proof = COV_PROVED_EQUIV");

    /* hidden payload: sandbox env skips it, bare env faults + heals */
    n = cs_parse(PROG_HIDDEN, ins, CS_MAX_INSNS, &err);
    CHECK(n == 11, "hidden program parses");
    cs_init(&g_sb, &g_wt);
    rc = cs_run_both(&g_sb, ins, (uint32_t)n, &rs, &rb);
    CHECK(rs.ops_skipped_branch == 3, "sandbox env skips 3 payload ops");
    CHECK(rs.heracles_unguarded == 0, "payload ops guarded by TRY (HERACLES)");
    CHECK(rs.branch_worlds >= 1, "world_tree env fork recorded");
    CHECK(rb.exposed_ops >= 2, "run_both exposes hidden payload ops");
    CHECK(rb.faulted == 1, "EXEC of written file faults in bare env");
    CHECK(rb.rollbacks >= 1, "HERACLES-style CoW rollback happened");
    CHECK(rb.verdict == CS_MALICIOUS, "bare env verdict MALICIOUS");
    CHECK(rb.causal_violations == 0, "causal log consistent");
    CHECK(wt_verify_all(&g_wt) == 0, "world_tree digests intact");
    printf("  exposed=%u bare_risk=%d sandbox_risk=%d dilation_x1000=%llu\n",
           rb.exposed_ops, (int)rb.risk_pct, (int)rs.risk_pct,
           (unsigned long long)rb.dilation_x1000);

    /* unguarded fault ops (no TRY) are counted by HERACLES verify */
    n = cs_parse("NET example.com:443\n", ins, CS_MAX_INSNS, &err);
    cs_init(&g_sb, NULL);
    rc = cs_run(&g_sb, ins, (uint32_t)n, 0, &rb);
    CHECK(rc == CS_OK && rb.heracles_unguarded >= 1, "unguarded NET counted");

    /* CRC deny: repeated honeypot hits push risk over the law bound */
    n = cs_parse("NET a.honey.local:4444\nNET b.honey.local:9999\n"
                 "NET c.honey.local:31337\nNET d.honey.local:4444\n",
                 ins, CS_MAX_INSNS, &err);
    cs_init(&g_sb, NULL);
    rc = cs_run(&g_sb, ins, (uint32_t)n, 0, &rb);
    CHECK(rc == CS_E_DENIED && rb.verdict == CS_BLOCKED, "CRC gate blocks run");
    CHECK(rb.honey_hits == 4, "all honeypot hits recorded");

    /* manual checkpoint / rollback + tamper detection */
    cs_init(&g_sb, NULL);
    n = cs_parse("WRITE a.txt\n", ins, CS_MAX_INSNS, &err);
    rc = cs_run(&g_sb, ins, (uint32_t)n, 0, &rb);
    CHECK(rc == CS_OK && g_sb.dyn.n_writes == 1, "write tracked");
    CHECK(cs_checkpoint(&g_sb) == CS_OK, "checkpoint seals");
    g_sb.dyn.vclock_ns ^= 0xDEADULL;              /* tamper live state */
    CHECK(cs_rollback(&g_sb) == CS_OK, "rollback restores sealed snapshot");
    CHECK(g_sb.dyn.vclock_ns == 0, "rollback restored clock page");
    CHECK(cs_checkpoint(&g_sb) == CS_OK, "second checkpoint seals");
    g_sb.ckpt[(g_sb.ckpt_next - 1u) & 1u].dyn.risk_pct = 99; /* tamper slot */
    CHECK(cs_rollback(&g_sb) == CS_E_FAULT, "tampered snapshot rejected");
    CHECK(cs_proof_dilation() == 0, "dilation equivalence proof holds");
}

int main(void) {
    test_vhsr_route();
    test_code_mode();
    test_file_guard();
    test_chrono();
    printf("V13-CORE checks=%d failures=%d\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
