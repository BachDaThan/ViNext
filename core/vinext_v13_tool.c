/*
 * ViNext v13.0 OMEGA AEGIS & HYPER-SUBSTRATE — CLI front-end.
 *
 * Subcommands:
 *   route "<natural language query>"   VHSR Top-3 MCP tool routing
 *   code-exec [file.vn]                Programmatic Tool Calling:
 *                                      sequential steps, multiverse-law
 *                                      vetting (SMT + CRC a=0.01), SLH-DSA
 *                                      VNM1 receipt over the run.
 *                                      (no file -> read stdin)
 *   scan-file <path> [--seed48 hex]    VAZE offline file guard + VI/EN report
 *   sandbox-run <path>                 Chrono-Sandbox both-environment run
 *   selftest                           deterministic internal checks
 *
 * Output is KEY=VALUE lines (grep-friendly), exit 0 iff status=OK.
 * The tool layer (this file) may use stdio files; all cores stay
 * 0-malloc / 0-float as contracted in their headers.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vhsr_router.h"
#include "hyper_space.h"
#include "../security/chrono_sandbox.h"
#include "../security/file_guard.h"
#include "../security/q_entropy.h"

static vhsr_registry_t g_reg;
static cs_sandbox_t    g_sb;
static wt_tree_t       g_wt;
static vhsr_code_report_t g_rep;
static uint8_t         g_filebuf[1u << 18];       /* 256 KiB scan buffer */
static char            g_progbuf[VHSR_PROG_BYTES + 1];
static char            g_sandboxprog[65536];

/* --------------------------------------------------------------- utils -- */

static void hex_encode(const uint8_t *in, size_t n, char *out) {
    static const char h[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = h[in[i] >> 4];
        out[2 * i + 1] = h[in[i] & 15];
    }
    out[2 * n] = '\0';
}

static int hex_decode(const char *s, uint8_t *out, size_t cap) {
    size_t n = strlen(s);
    if (n % 2 != 0 || n / 2 > cap) return -1;
    for (size_t i = 0; i < n; i += 2) {
        unsigned v = 0;
        if (sscanf(s + i, "%2x", &v) != 1) return -1;
        out[i / 2] = (uint8_t)v;
    }
    return (int)(n / 2);
}

/* Read a whole file / stream into buf (NUL-terminated). Returns bytes,
 * -1 on error, -2 when the input exceeds cap-1 (fail-closed). */
static long read_all(FILE *f, char *buf, size_t cap) {
    size_t n = 0;
    for (;;) {
        if (n + 1 >= cap) return -2;
        size_t got = fread(buf + n, 1, cap - 1 - n, f);
        n += got;
        if (got == 0) break;
    }
    buf[n] = '\0';
    return (long)n;
}

static const char *ext_of(const char *path) {
    const char *dot = strrchr(path, '.');
    const char *slash = strrchr(path, '/');
    if (!dot || (slash && dot < slash)) return "";
    return dot + 1;
}

/* ------------------------------------------------------------ dispatch -- */

static int arg_int(const char *args, const char *key, int dflt) {
    const char *p = strstr(args, key);
    if (!p) return dflt;
    p += strlen(key);
    int neg = 0, v = 0, any = 0;
    if (*p == '-') { neg = 1; p++; }
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p++ - '0'); any = 1; }
    return any ? (neg ? -v : v) : dflt;
}

static int dispatch_step(void *ctx, const char *tool, const char *args,
                         char *out, size_t cap) {
    (void)ctx;
    if (strcmp(tool, "vinext_route") == 0) {
        vhsr_route_t r = vhsr_route(&g_reg, args[0] ? args : "tool");
        snprintf(out, cap, "route:%s|%s|%s",
                 g_reg.tools[r.idx[0]].name,
                 r.n > 1 ? g_reg.tools[r.idx[1]].name : "-",
                 r.n > 2 ? g_reg.tools[r.idx[2]].name : "-");
        return 0;
    }
    if (strcmp(tool, "vinext_qdice") == 0) {
        int sides = arg_int(args, "sides=", 6);
        int count = arg_int(args, "count=", 1);
        if (sides < 2 || sides > 1000 || count < 1 || count > 64) {
            snprintf(out, cap, "qdice:bad-args");
            return VHSR_E_STEP;
        }
        uint32_t faces[64];
        uint8_t dig[32];
        int rc = qe_roll((uint32_t)sides, faces, (size_t)count, dig);
        if (rc != QE_OK) {
            snprintf(out, cap, "qdice:FAIL_CLOSED(%d)", rc);
            return VHSR_E_STEP;
        }
        int off = snprintf(out, cap, "qdice:d%d:", sides);
        for (int i = 0; i < count; i++)
            off += snprintf(out + off, cap - (size_t)off, "%s%u",
                            i ? "," : "", faces[i]);
        return 0;
    }
    if (strcmp(tool, "vinext_file_scan") == 0) {
        const char *path = args;
        while (*path == ' ') path++;
        FILE *f = fopen(path, "rb");
        if (!f) { snprintf(out, cap, "scan:ENOENT"); return VHSR_E_STEP; }
        long n = read_all(f, (char *)g_filebuf, sizeof(g_filebuf));
        fclose(f);
        if (n < 0) { snprintf(out, cap, "scan:IOERR"); return VHSR_E_STEP; }
        fg_report_t fr;
        fg_scan(g_filebuf, (size_t)n, ext_of(path), &fr);
        snprintf(out, cap, "scan:verdict=%d,risk=%d,pe=%u,elf=%u",
                 fr.verdict, (int)fr.risk_pct, fr.n_pe, fr.n_elf);
        return 0;
    }
    if (strcmp(tool, "vinext_chrono_sandbox") == 0) {
        const char *path = args;
        while (*path == ' ') path++;
        FILE *f = fopen(path, "rb");
        if (!f) { snprintf(out, cap, "sandbox:ENOENT"); return VHSR_E_STEP; }
        long n = read_all(f, g_sandboxprog, sizeof(g_sandboxprog));
        fclose(f);
        if (n < 0) { snprintf(out, cap, "sandbox:IOERR"); return VHSR_E_STEP; }
        static cs_insn_t ins[CS_MAX_INSNS];
        uint32_t err = 0;
        int cnt = cs_parse(g_sandboxprog, ins, CS_MAX_INSNS, &err);
        if (cnt < 0) { snprintf(out, cap, "sandbox:PARSE(%u)", err); return VHSR_E_STEP; }
        cs_init(&g_sb, &g_wt);
        cs_report_t rs, rb;
        (void)cs_run_both(&g_sb, ins, (uint32_t)cnt, &rs, &rb);
        snprintf(out, cap, "sandbox:exposed=%u,bare_verdict=%d,honey=%u",
                 rb.exposed_ops, rb.verdict, rb.honey_hits);
        return 0;
    }
    /* JS-side tools are executed for real by mcp/server.mjs
     * vinext_code_mode dispatch; the C kernel records the deferred
     * step explicitly (never a silent fake success). */
    snprintf(out, cap, "deferred:%s", tool);
    return 0;
}

/* --------------------------------------------------------------- route -- */

static int cmd_route(const char *query) {
    uint32_t n = vhsr_build_default(&g_reg);
    vhsr_route_t r = vhsr_route(&g_reg, query);
    printf("tools=%u\n", n);
    for (uint32_t i = 0; i < r.n; i++)
        printf("top%u=%s ham%u=%u\n", i, g_reg.tools[r.idx[i]].name, i, r.ham[i]);
    printf("scan_ns=%llu\n", (unsigned long long)r.elapsed_ns);
    printf("status=OK\n");
    return 0;
}

/* ------------------------------------------------------------ code-exec - */

static int cmd_code_exec(const char *path) {
    FILE *f = stdin;
    if (path) {
        f = fopen(path, "rb");
        if (!f) { printf("status=FAIL error=ENOENT\n"); return 2; }
    }
    long n = read_all(f, g_progbuf, sizeof(g_progbuf));
    if (path) fclose(f);
    if (n == -2) { printf("status=FAIL error=PROGRAM_TOO_LARGE\n"); return 2; }
    if (n < 0) { printf("status=FAIL error=IOERR\n"); return 2; }
    vhsr_build_default(&g_reg);

    uint8_t seed48[48];
    int have_seed = 0;
    if (qe_seed48(seed48, NULL) == QE_OK) have_seed = 1;
    else {
        /* documented fallback: deterministic seed from the program
         * digest (receipt still verifies against the printed pk) */
        uint8_t dig[32];
        sha3_256((const uint8_t *)g_progbuf, (size_t)n, dig);
        memcpy(seed48, dig, 32);
        uint8_t dig2[32];
        sha3_256(dig, 32, dig2);
        memcpy(seed48 + 32, dig2, 16);
        have_seed = 2;
    }
    int rc = vhsr_code_exec(&g_reg, g_progbuf, dispatch_step, NULL,
                            have_seed ? seed48 : NULL, &g_rep);
    char pkhex[65], dighex[65];
    hex_encode(g_rep.pk, 32, pkhex);
    hex_encode(g_rep.program_digest, 32, dighex);
    printf("steps_seen=%u steps_ok=%u steps_rejected=%u\n",
           g_rep.steps_seen, g_rep.steps_ok, g_rep.steps_rejected);
    printf("gate=%d require_sat=%d risk_pct=%d risk_q15=%d threshold_q15=%d\n",
           g_rep.gate, g_rep.require_sat, (int)g_rep.risk_pct,
           (int)g_rep.risk_q15, (int)g_rep.threshold_q15);
    printf("final=%s\n", g_rep.final);
    printf("program_sha3=%s\n", dighex);
    printf("receipt_ok=%d pk=%s seed_source=%s\n", g_rep.receipt_ok, pkhex,
           have_seed == 1 ? "physical(q_entropy)" : "program-sha3-fallback");
    if (g_rep.receipt_ok) {
        slh_pk_t pk; slh_sk_t sk;
        qe_receipt_keygen(seed48, &pk, &sk);
        qe_receipt_t rec;
        slh_sig_t sig;
        memcpy(sig.raw, g_rep.sig, SLH_SIG_BYTES);
        int drc = qe_receipt_deserialize(g_rep.receipt_ser,
                                         sizeof(g_rep.receipt_ser), &rec);
        int vrc = (drc == 0) ? qe_receipt_verify(&pk, &rec, &sig) : -99;
        printf("verify=%s\n", vrc == QE_OK ? "OK" : "FAIL");
        memset(&sk, 0, sizeof(sk));
    }
    printf("status=%s\n", rc == VHSR_OK ? "OK" : "FAIL");
    return rc == VHSR_OK ? 0 : 1;
}

/* ------------------------------------------------------------- scan-file  */

static int cmd_scan_file(const char *path, const char *seed_hex) {
    FILE *f = fopen(path, "rb");
    if (!f) { printf("status=FAIL error=ENOENT\n"); return 2; }
    long n = read_all(f, (char *)g_filebuf, sizeof(g_filebuf));
    fclose(f);
    if (n < 0) { printf("status=FAIL error=READ_TOO_LARGE_OR_IO\n"); return 2; }
    fg_report_t fr;
    fg_scan(g_filebuf, (size_t)n, ext_of(path), &fr);
    char dig[65];
    hex_encode(fr.digest, 32, dig);
    printf("file=%s bytes=%ld\n", path, n);
    printf("sniff=%u ext=%u verdict=%u risk_pct=%d risk_q15=%d\n",
           fr.kind_sniff, fr.kind_ext, fr.verdict, (int)fr.risk_pct,
           (int)fr.risk_q15);
    printf("embedded_pe=%u embedded_elf=%u embedded_dex=%u scripts=%u\n",
           fr.n_pe, fr.n_elf, fr.n_dex, fr.n_script);
    printf("flags=0x%x rules=0x%x entropy_max_q16=%u entropy_hi_blocks=%u/%u\n",
           fr.flags, fr.rule_mask, fr.entropy_max_q16,
           fr.entropy_hi_blocks, fr.entropy_blocks);
    printf("malhdc_nearest=%d malhdc_ham=%u sha3=%s elapsed_ns=%llu\n",
           (int)fr.nearest_known, fr.nearest_ham, dig,
           (unsigned long long)fr.elapsed_ns);
    char expl[1024];
    fg_explain(&fr, 0, expl, sizeof(expl));
    printf("%s", expl);
    fg_explain(&fr, 1, expl, sizeof(expl));
    printf("%s", expl);

    uint8_t seed48[48];
    int have_seed = 0;
    if (seed_hex) {
        if (hex_decode(seed_hex, seed48, sizeof(seed48)) == 48) have_seed = 1;
    } else if (qe_seed48(seed48, NULL) == QE_OK) {
        have_seed = 1;
    }
    if (have_seed) {
        static uint8_t sig[17088];
        uint8_t ser[84], pk[32];
        if (fg_receipt_sign(&fr, seed48, ser, pk, sig) == FG_OK) {
            char pkhex[65];
            hex_encode(pk, 32, pkhex);
            slh_pk_t P; slh_sig_t S;
            memcpy(P.raw, pk, 32);
            memcpy(S.raw, sig, SLH_SIG_BYTES);
            qe_receipt_t rec;
            int ok = 0;
            if (qe_receipt_deserialize(ser, sizeof(ser), &rec) == 0)
                ok = qe_receipt_verify(&P, &rec, &S) == QE_OK;
            printf("receipt_verify=%s pk=%s\n", ok ? "OK" : "FAIL", pkhex);
        }
    }
    printf("status=OK\n");
    return 0;
}

/* ---------------------------------------------------------- sandbox-run - */

static int cmd_sandbox_run(const char *path) {
    FILE *f = stdin;
    if (strcmp(path, "-") != 0) {
        f = fopen(path, "rb");
        if (!f) { printf("status=FAIL error=ENOENT\n"); return 2; }
    }
    long n = read_all(f, g_sandboxprog, sizeof(g_sandboxprog));
    if (f != stdin) fclose(f);
    if (n < 0) { printf("status=FAIL error=READ_TOO_LARGE_OR_IO\n"); return 2; }
    static cs_insn_t ins[CS_MAX_INSNS];
    uint32_t err = 0;
    int cnt = cs_parse(g_sandboxprog, ins, CS_MAX_INSNS, &err);
    if (cnt < 0) { printf("status=FAIL error=PARSE line=%u\n", err); return 2; }
    cs_init(&g_sb, &g_wt);
    cs_report_t rs, rb;
    (void)cs_run_both(&g_sb, ins, (uint32_t)cnt, &rs, &rb);
    printf("insns=%d\n", cnt);
    printf("sandbox_env: verdict=%d risk=%d ops=%u skipped=%u honey=%u heracles=%d unguarded=%d smocq=%d gate=%d\n",
           rs.verdict, (int)rs.risk_pct, rs.ops_executed, rs.ops_skipped_branch,
           rs.honey_hits, rs.heracles_status, rs.heracles_unguarded,
           rs.smocq_status, rs.gate);
    printf("bare_env: verdict=%d risk=%d ops=%u exposed=%u honey=%u fault=%d rollbacks=%u\n",
           rb.verdict, (int)rb.risk_pct, rb.ops_executed, rb.exposed_ops,
           rb.honey_hits, rb.faulted, rb.rollbacks);
    printf("virtual_ns=%llu real_ns=%llu dilation_x1000=%llu\n",
           (unsigned long long)rb.virtual_elapsed_ns,
           (unsigned long long)rb.real_elapsed_ns,
           (unsigned long long)rb.dilation_x1000);
    printf("causal_events=%u causal_violations=%u branch_worlds_sandbox=%u branch_worlds_bare=%u wt_verify_bad=%u\n",
           rb.causal_events, rb.causal_violations, rs.branch_worlds,
           rb.branch_worlds, wt_verify_all(&g_wt));
    printf("status=OK\n");
    return 0;
}

/* -------------------------------------------------------------- selftest  */

static int cmd_selftest(void) {
    int fails = 0;
    uint32_t n = vhsr_build_default(&g_reg);
    if (n != 37) fails++;
    vhsr_route_t r = vhsr_route(&g_reg, "roll quantum dice entropy tamper receipt");
    if (strcmp(g_reg.tools[r.idx[0]].name, "vinext_qdice") != 0) fails++;
    r = vhsr_route(&g_reg, "route to similar tool defer loading context");
    if (strcmp(g_reg.tools[r.idx[0]].name, "vinext_route") != 0) fails++;

    uint8_t seed48[48];
    memset(seed48, 0x5a, sizeof(seed48));
    int rc = vhsr_code_exec(&g_reg,
        "call vinext_route roll dice entropy\n"
        "call vinext_qdice sides=2 count=1\n",
        NULL, NULL, seed48, &g_rep);
    if (rc != VHSR_OK || g_rep.steps_ok != 2 || !g_rep.receipt_ok) fails++;
    if (g_rep.receipt_ok) {
        slh_pk_t pk; slh_sk_t sk; qe_receipt_keygen(seed48, &pk, &sk);
        qe_receipt_t rec; slh_sig_t sig;
        memcpy(sig.raw, g_rep.sig, SLH_SIG_BYTES);
        if (qe_receipt_deserialize(g_rep.receipt_ser,
                                   sizeof(g_rep.receipt_ser), &rec) != 0 ||
            qe_receipt_verify(&pk, &rec, &sig) != QE_OK) fails++;
        memset(&sk, 0, sizeof(sk));
    }
    rc = vhsr_code_exec(&g_reg,
        "call vinext_chrono_sandbox a\n"
        "call vinext_chrono_sandbox b\n"
        "call vinext_chrono_sandbox c\n",
        NULL, NULL, seed48, &g_rep);
    if (rc != VHSR_E_DENIED || g_rep.steps_ok != 0) fails++;

    /* VAZE: clean vs polyglot */
    fg_report_t fr;
    uint8_t buf[512];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, "%PDF-1.7\nhello\n", 15);
    fg_scan(buf, 15, "pdf", &fr);
    if (fr.verdict != FG_CLEAN) fails++;
    memset(buf, 0, sizeof(buf));
    memcpy(buf, "%PDF-1.7\n", 9);
    buf[100] = 'M'; buf[101] = 'Z'; buf[100 + 0x3C] = 64;
    memcpy(buf + 100 + 64, "PE\0\0", 4);
    fg_scan(buf, 300, "pdf", &fr);
    if (fr.verdict != FG_MALICIOUS || fr.n_pe != 1) fails++;

    /* Chrono: clean vs hidden payload */
    static cs_sandbox_t sb;
    static cs_insn_t ins[CS_MAX_INSNS];
    uint32_t err = 0;
    int cnt = cs_parse("PRINT hi\nSLEEP 5\nWRITE notes.txt\n",
                       ins, CS_MAX_INSNS, &err);
    cs_init(&sb, NULL);
    cs_report_t rep;
    if (cnt < 0 || cs_run(&sb, ins, (uint32_t)cnt, 0, &rep) != CS_OK ||
        rep.verdict != CS_CLEAN) fails++;
    cnt = cs_parse("PRINT a\nIF_NOT_SANDBOX\nEXEC Temp/x.exe\nENDIF\n"
                   "WRITE Temp/x.exe\n", ins, CS_MAX_INSNS, &err);
    /* note: EXEC before WRITE executes nothing written -> low risk in
     * either env; the exposed-op diff is what run_both must surface */
    cs_init(&sb, NULL);
    cs_report_t rs, rb;
    (void)cs_run_both(&sb, ins, (uint32_t)cnt, &rs, &rb);
    if (rb.exposed_ops < 1) fails++;

    printf("V13-SELFTEST failures=%d tools=%u state_bytes=%zu\n",
           fails, n, sizeof(cs_sandbox_t));
    return fails ? 1 : 0;
}

/* ------------------------------------------------------------------ main  */

static void usage(void) {
    fprintf(stderr,
        "usage: vinext_v13_tool <route \"<query>\" | code-exec [file] | "
        "scan-file <path> [--seed48 hex] | sandbox-run <path> | selftest>\n");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    if (strcmp(argv[1], "route") == 0) {
        if (argc < 3) { usage(); return 2; }
        return cmd_route(argv[2]);
    }
    if (strcmp(argv[1], "code-exec") == 0)
        return cmd_code_exec(argc > 2 ? argv[2] : NULL);
    if (strcmp(argv[1], "scan-file") == 0) {
        if (argc < 3) { usage(); return 2; }
        const char *seed = NULL;
        for (int i = 3; i + 1 < argc; i++)
            if (strcmp(argv[i], "--seed48") == 0) seed = argv[i + 1];
        return cmd_scan_file(argv[2], seed);
    }
    if (strcmp(argv[1], "sandbox-run") == 0) {
        if (argc < 3) { usage(); return 2; }
        return cmd_sandbox_run(argv[2]);
    }
    if (strcmp(argv[1], "selftest") == 0) return cmd_selftest();
    usage();
    return 2;
}
