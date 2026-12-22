/*
 * build/vinext_v8 — Unified CLI & Verification Harness for ViNext v8.0 Genesis-Reality
 *   - os-check:          freestanding core/os_kernel (MMU W^X + SipHash-128 caps + 10 kHz RT + FDT + POSIX ABI)
 *   - heracles-drv-test: HERACLES isolated driver supervisor (MMIO/DMA proxy, SIGFPE < 1 ms restart, breaker)
 *   - thermo-compile:    Thermodynamic Ising / p-bit SPICE netlist + Glauber SA on BitNet b1.58
 *   - photonic-compile:  Photonic MZI Givens unitary decomposition + 1550 nm optical logic gates
 *   - wetware-sim:       MEA-64 AER 2048-bit HDC codec + LIF + STDP + Shannon biphasic safety
 *   - quantum-vqe:       SVD entanglement partitioner + H2 VQE + 3-qubit QEC + OpenQASM 3.0 + SLH-DSA
 *   - matter-sim:        128-catom SDF+PINO+PID Programmable Matter + PG_MATTER_PLAN=8 ProofGrid
 *   - sensor-fusion:     6-DOF IMU quaternion + 24^3 TSDF fusion + VLA reflex guard
 *   - selftest:          runs all 10 verification checks (exit 0 iff 10/10 PASS)
 */
#include "../ai_train/ai_train.h"
#include "../compression/compression.h"
#include "../core/os_kernel/kernel.h"
#include "../security/heracles.h"
#include "../security/security.h"
#include "../targets/embodied_vla.h"
#include "../targets/transcendent_hw.h"
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static char g_serial_buf[4096];
static size_t g_serial_pos = 0;
static uint64_t g_host_us = 1000;

static void host_putc(char c) {
    if (g_serial_pos + 1u < sizeof(g_serial_buf)) {
        g_serial_buf[g_serial_pos++] = c;
        g_serial_buf[g_serial_pos] = '\0';
    }
}
static uint64_t host_read_us(void) { g_host_us += 25; return g_host_us; }

/* Build a minimal valid FDT v17 blob in big-endian matching QEMU virt */
static void wr32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static void build_test_fdt(uint8_t *buf, size_t cap) {
    memset(buf, 0, cap);
    const char *strs = "compatible\0reg\0";
    uint32_t off_struct = 64, off_strings = 256, sz_strings = 15;
    uint32_t p = off_struct;
    /* FDT_BEGIN_NODE "" */
    wr32be(buf + p, 1); p += 8;
    /* FDT_BEGIN_NODE "memory@40000000" */
    wr32be(buf + p, 1); p += 4;
    memcpy(buf + p, "memory@40000000", 16); p += 16;
    /* FDT_PROP reg (16 bytes: base=0x40000000, size=0x08000000) */
    wr32be(buf + p, 3); wr32be(buf + p + 4, 16); wr32be(buf + p + 8, 11); p += 12;
    wr32be(buf + p, 0); wr32be(buf + p + 4, 0x40000000u);
    wr32be(buf + p + 8, 0); wr32be(buf + p + 12, 0x08000000u); p += 16;
    /* FDT_END_NODE */
    wr32be(buf + p, 2); p += 4;
    /* FDT_BEGIN_NODE "pl011@9000000" */
    wr32be(buf + p, 1); p += 4;
    memcpy(buf + p, "pl011@9000000", 14); p += 16;
    wr32be(buf + p, 3); wr32be(buf + p + 4, 10); wr32be(buf + p + 8, 0); p += 12;
    memcpy(buf + p, "arm,pl011", 10); p += 12;
    wr32be(buf + p, 2); p += 4;
    /* FDT_BEGIN_NODE "virtio_mmio@a000000" */
    wr32be(buf + p, 1); p += 4;
    memcpy(buf + p, "virtio_mmio@a000000", 20); p += 20;
    wr32be(buf + p, 3); wr32be(buf + p + 4, 12); wr32be(buf + p + 8, 0); p += 12;
    memcpy(buf + p, "virtio,mmio", 12); p += 12;
    wr32be(buf + p, 2); p += 4;
    /* close root + FDT_END */
    wr32be(buf + p, 2); p += 4;
    wr32be(buf + p, 9); p += 4;
    memcpy(buf + off_strings, strs, sz_strings);
    wr32be(buf + 0, 0xD00DFEEDu);
    wr32be(buf + 4, (uint32_t)cap);
    wr32be(buf + 8, off_struct);
    wr32be(buf + 12, off_strings);
    wr32be(buf + 20, 17);
    wr32be(buf + 24, 16);
    wr32be(buf + 32, sz_strings);
    wr32be(buf + 36, p - off_struct);
}

static int run_os_check(int verbose) {
    uint8_t dtb[512];
    build_test_fdt(dtb, sizeof(dtb));
    kpt_page_t *pool = (kpt_page_t *)calloc(VINOS_MAX_PT_PAGES, sizeof(kpt_page_t));
    kstate_t *ks = (kstate_t *)calloc(1, sizeof(kstate_t));
    if (!pool || !ks) { free(pool); free(ks); return 0; }
    kplatform_t plat;
    memset(&plat, 0, sizeof(plat));
    plat.arch_name = "host-x86_64";
    plat.boot_proto = "vinext-v8-harness";
    plat.putc = host_putc;
    plat.read_us = host_read_us;
    plat.irq_vector_count = 256;
    plat.irq_controller_ok = 1;
    plat.dtb_ptr = dtb;
    g_serial_pos = 0; g_serial_buf[0] = '\0';
    int rc = vinos_kernel_init(ks, &plat, pool, VINOS_MAX_PT_PAGES);
    vinos_phantom_render(ks);
    int ok = (rc == 0 && ks->ready == 1u && ks->self_check_mask == 0x7Fu &&
              ks->phantom_edition_abi == VN_PHANTOM_EDITION_ABI &&
              ks->phantom_launcher_edition == VN_PHANTOM_LAUNCHER_EDITION &&
              ks->phantom_feature_contract == VN_PHANTOM_FEATURE_MASK &&
              ks->fdt.valid && ks->fdt.mem_base == 0x40000000ULL &&
              ks->fdt.has_pl011 && ks->fdt.has_virtio_mmio &&
              strstr(g_serial_buf, "Phantom Shell (Edition 1; Edition 2 ABI marker only)") != NULL &&
              strstr(g_serial_buf, "[edition] os=1 launcher=2 abi=0x2010001 feature_contract=0x1f") != NULL &&
              strstr(g_serial_buf, "shell=phantom_shell libc=0") != NULL &&
              strstr(g_serial_buf, "VINEXT_OS_BOOT_READY") != NULL);
    if (verbose) {
        printf("{\"ok\":%s,\"mask\":\"0x%x\",\"edition_abi\":\"0x%08x\","
               "\"launcher_edition\":%u,\"feature_contract\":\"0x%x\","
               "\"mapped_pages\":%u,\"wx_blocked\":%u,\"pi_boosts\":%u,"
               "\"fdt_nodes\":%u,\"drivers\":%u,\"boot_us\":%llu}\n",
               ok ? "true" : "false", ks->self_check_mask, ks->phantom_edition_abi,
               ks->phantom_launcher_edition, ks->phantom_feature_contract, ks->mmu.mapped_pages,
               ks->mmu.wx_violations, ks->sched.pi_boosts, ks->fdt.node_count,
               ks->driver_count, (unsigned long long)(ks->boot_ready_us - ks->boot_start_us));
    }
    free(pool); free(ks);
    return ok;
}

static int drv_step_sigfpe(uint8_t *st, size_t n, void *ctx) {
    (void)ctx;
    if (n > 0) st[0] = 0xDE; /* corrupt driver state before faulting */
    raise(SIGFPE);
    return 0;
}
static int drv_step_err(uint8_t *st, size_t n, void *ctx) {
    (void)ctx;
    if (n > 0) st[0] = 0xAD;
    return -99;
}

static int run_heracles_drv_test(int verbose) {
    vn_causal_log_t *log = (vn_causal_log_t *)calloc(1, sizeof(vn_causal_log_t));
    heracles_drv_sup_t *sup = (heracles_drv_sup_t *)calloc(1, sizeof(heracles_drv_sup_t));
    if (!log || !sup) { free(log); free(sup); return 0; }
    const char *lp = "/tmp/vinext_v8_heracles_drv.hfcl";
    remove(lp);
    if (hdcmem_causal_open(log, lp) != 0) { free(log); free(sup); return 0; }
    uint8_t dev[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    heracles_drv_sup_init(sup, log, dev);
    uint8_t init_st[16] = {0x42, 0x11, 0x22, 0x33};
    int id = heracles_drv_register(sup, "virtio_net", 0x0A000200ULL, 0x1000ULL,
                                   0x03000000ULL, 0x10000ULL, init_st, 16, 3);
    int mmio_ok = (heracles_drv_mmio_write32(sup, id, 0x0A000204ULL, 0x12345678u) == HDRV_OK);
    uint32_t rv = 0;
    mmio_ok &= (heracles_drv_mmio_read32(sup, id, 0x0A000204ULL, &rv) == HDRV_OK && rv == 0x12345678u);
    int oob_blk = (heracles_drv_mmio_write32(sup, id, 0x0A001200ULL, 1u) == HDRV_ERR_BOUNDS) &&
                  (heracles_drv_mmio_write32(sup, id, 0x0A000201ULL, 1u) == HDRV_ERR_ALIGN) &&
                  (heracles_drv_dma_check(sup, id, 0x0300FFFFULL, 0x100ULL) == HDRV_ERR_BOUNDS) &&
                  (heracles_drv_dma_check(sup, id, 0x03001000ULL, 0x1000ULL) == HDRV_OK);
    /* Inject SIGFPE -> must recover state[0] == 0x42 in < 1 ms (1,000,000 ns) */
    hdrv_status_t s1 = heracles_drv_call(sup, id, drv_step_sigfpe, NULL);
    int rec1 = (s1 == HDRV_ERR_FAULT && sup->domains[id].state[0] == 0x42 &&
                sup->domains[id].last_restart_ns < 1000000ULL);
    /* Trip circuit breaker on 3rd fault */
    (void)heracles_drv_call(sup, id, drv_step_err, NULL);
    hdrv_status_t s3 = heracles_drv_call(sup, id, drv_step_err, NULL);
    int brk = (s3 == HDRV_ERR_QUARANT && sup->domains[id].quarantined == 1u);
    (void)heracles_drv_reset_breaker(sup, id);
    int rst = (sup->domains[id].quarantined == 0u);
    int chain_ok = (hdcmem_causal_verify_chain(log, NULL) == 0);
    int ok = (id == 0 && mmio_ok && oob_blk && rec1 && brk && rst && chain_ok);
    if (verbose) {
        printf("{\"ok\":%s,\"restart_ns\":%llu,\"max_restart_ns\":%llu,\"faults\":%u,"
               "\"bounds_blocked\":%u,\"quarantined_and_reset\":%s,\"hfcl_chain_ok\":%s}\n",
               ok ? "true" : "false",
               (unsigned long long)sup->domains[id].last_restart_ns,
               (unsigned long long)sup->domains[id].max_restart_ns,
               sup->total_faults, sup->total_bounds_blocked, (brk && rst) ? "true" : "false",
               chain_ok ? "true" : "false");
    }
    hdcmem_causal_close(log);
    remove(lp);
    free(log); free(sup);
    return ok;
}

static int run_thermo(int rows, int cols, int steps, int verbose) {
    float *wf = (float *)calloc((size_t)(rows * cols), sizeof(float));
    float *x = (float *)calloc((size_t)cols, sizeof(float));
    uint8_t *pk = (uint8_t *)calloc((size_t)((rows * cols + 4) / 5 + 1), 1);
    char *spice = (char *)calloc(1, 8192);
    if (!wf || !x || !pk || !spice) { free(wf); free(x); free(pk); free(spice); return 0; }
    for (int i = 0; i < rows * cols; i++) wf[i] = ((i * 7 + 3) % 5 == 0) ? 0.0f : (((i * 13) & 1) ? 1.0f : -1.0f);
    for (int j = 0; j < cols; j++) x[j] = ((j * 11 + 1) % 3 == 0) ? -1.2f : 0.9f;
    bitnet_mat_t bm;
    bitnet_quantize(wf, (size_t)rows, (size_t)cols, pk, &bm);
    thw_thermo_report_t rep;
    int rc = thw_thermo_compile_and_sim(&bm, x, steps, 4242ULL, spice, 8192, &rep);
    int ok = (rc == 0 && rep.energy_final <= rep.energy_init && rep.sign_accuracy >= 0.85 &&
              rep.spice_bytes > 100 && strstr(spice, "VINEXT_PBIT") != NULL);
    if (verbose) {
        printf("{\"ok\":%s,\"spins\":%d,\"e_init\":%.4f,\"e_final\":%.4f,\"sign_acc\":%.4f,"
               "\"est_fj\":%.3f,\"cmos_fj\":%.1f,\"spice_bytes\":%zu}\n",
               ok ? "true" : "false", rep.n_spins, rep.energy_init, rep.energy_final,
               rep.sign_accuracy, rep.est_energy_fj, rep.cmos_baseline_fj, rep.spice_bytes);
    }
    free(wf); free(x); free(pk); free(spice);
    return ok;
}

static int run_photonic(int n, const char *gate, int verbose) {
    /* Construct exact N x N unitary DFT matrix: U_{jk} = exp(-2*pi*i*j*k/n) / sqrt(n) */
    double ur[64] = {0}, ui[64] = {0};
    double s = 1.0 / sqrt((double)n);
    for (int j = 0; j < n; j++) {
        for (int k = 0; k < n; k++) {
            double ang = -2.0 * M_PI * (double)(j * k) / (double)n;
            ur[j * n + k] = cos(ang) * s;
            ui[j * n + k] = sin(ang) * s;
        }
    }
    char phn[4096];
    thw_photonic_report_t rep;
    int rc = thw_photonic_decompose_unitary(ur, ui, n, gate, phn, sizeof(phn), &rep);
    int ok = (rc == 0 && rep.frobenius_err < 1e-6 && rep.gate_truth_passed == 1 && rep.phn_bytes > 50);
    if (verbose) {
        printf("{\"ok\":%s,\"modes\":%d,\"mzis\":%d,\"frob_err\":%.2e,\"loss_db\":%.3f,"
               "\"gate\":\"%s\",\"er_db\":%.2f,\"phn_bytes\":%zu}\n",
               ok ? "true" : "false", rep.n_modes, rep.n_mzis, rep.frobenius_err,
               rep.insertion_loss_db, gate, rep.extinction_ratio_db, rep.phn_bytes);
    }
    return ok;
}

static int run_wetware(uint64_t seed, int verbose) {
    hdc_vec_t v;
    hdc_random(&v, seed);
    char json[2048];
    thw_wetware_report_t rep;
    int rc = thw_wetware_sim_hdc(&v, json, sizeof(json), &rep);
    /* Verify safety firewall rejects unsafe monophasic and high-current pulses */
    thw_biphasic_pulse_t bad_mono = { 10.0f, 10.0f, 200, 200, 30.0f };
    thw_biphasic_pulse_t bad_hi = { 250.0f, -250.0f, 200, 200, 30.0f };
    thw_safety_report_t s1, s2;
    int rej = (!thw_wetware_check_safety(&bad_mono, &s1) && !thw_wetware_check_safety(&bad_hi, &s2));
    int ok = (rc == 0 && rep.roundtrip_hamming == 0 && rep.safety_ok && rep.shannon_k <= 1.5 &&
              rep.spike_count > 500 && rej);
    if (verbose) {
        printf("{\"ok\":%s,\"spikes\":%zu,\"roundtrip_hamming\":%d,\"mean_hz\":%.2f,"
               "\"ltp_delta\":%.4f,\"ltd_delta\":%.4f,\"shannon_k\":%.3f,\"unsafe_rejected\":%s}\n",
               ok ? "true" : "false", rep.spike_count, rep.roundtrip_hamming, rep.mean_firing_hz,
               rep.stdp_ltp_delta, rep.stdp_ltd_delta, rep.shannon_k, rej ? "true" : "false");
    }
    return ok;
}

static int run_quantum(int inject_q, const char *seed, int verbose) {
    /* High-entanglement 4x4 Bell-like Hamiltonian -> must route to quantum */
    double h_ent[16] = {
        1, 0, 0, 0.9,
        0, 0.8, 0.2, 0,
        0, 0.2, -0.8, 0,
        0.9, 0, 0, -1
    };
    /* Rank-1 classical separable matrix -> must route to classical SVD */
    double h_cls[16] = {
        1, 2, 3, 4,
        2, 4, 6, 8,
        3, 6, 9, 12,
        4, 8, 12, 16
    };
    char qasm[2048];
    thw_quantum_report_t *rep = (thw_quantum_report_t *)calloc(1, sizeof(thw_quantum_report_t));
    thw_quantum_report_t *rcls = (thw_quantum_report_t *)calloc(1, sizeof(thw_quantum_report_t));
    if (!rep || !rcls) { free(rep); free(rcls); return 0; }
    int rc = thw_quantum_hybrid_compile(h_ent, 4, 4, inject_q, seed, qasm, sizeof(qasm), rep);
    int rc2 = thw_quantum_hybrid_compile(h_cls, 4, 4, -1, seed, NULL, 0, rcls);
    int ok = (rc == 0 && rc2 == 0 && rep->routed_quantum == 1 && rcls->routed_quantum == 0 &&
              fabs(rep->vqe_energy_ha - rep->vqe_exact_ha) < 1e-4 &&
              rep->qec_fidelity > 0.999999 && rep->sig_verified == 1 &&
              strstr(qasm, "OPENQASM 3.0;") != NULL);
    if (verbose) {
        printf("{\"ok\":%s,\"entropy_bits\":%.4f,\"routed_quantum\":%s,\"classical_rank1_routed_svd\":%s,"
               "\"h2_vqe_ha\":%.6f,\"h2_exact_ha\":%.6f,\"qec_inject\":%d,\"qec_syn\":%d,"
               "\"qec_fidelity\":%.6f,\"qasm_bytes\":%zu,\"slh_dsa_verified\":%s}\n",
               ok ? "true" : "false", rep->entanglement_entropy,
               rep->routed_quantum ? "true" : "false",
               (!rcls->routed_quantum) ? "true" : "false",
               rep->vqe_energy_ha, rep->vqe_exact_ha, rep->qec_injected_qubit,
               rep->qec_syndrome, rep->qec_fidelity, rep->qasm_bytes,
               rep->sig_verified ? "true" : "false");
    }
    free(rep); free(rcls);
    return ok;
}

static int run_matter(const char *shape_s, int catoms, int steps, int verbose) {
    evla_shape_t sh = EVLA_SHAPE_SPHERE;
    if (shape_s) {
        if (strcmp(shape_s, "torus") == 0) sh = EVLA_SHAPE_TORUS;
        else if (strcmp(shape_s, "box") == 0) sh = EVLA_SHAPE_BOX;
        else if (strcmp(shape_s, "scene") == 0) sh = EVLA_SHAPE_SCENE;
    }
    evla_matter_report_t rep;
    int rc = evla_matter_assemble(sh, catoms, steps, 2026ULL, NULL, &rep);
    int ok = (rc == 0 && rep.final_mean_err_m < rep.init_mean_err_m * 0.15 &&
              rep.final_mean_err_m < 0.08 && rep.pino_l2_err < 1e-3 && rep.shard_verified == 1);
    if (verbose) {
        printf("{\"ok\":%s,\"shape\":\"%s\",\"catoms\":%d,\"init_err_m\":%.4f,\"final_err_m\":%.4f,"
               "\"max_sdf_m\":%.4f,\"min_pair_m\":%.4f,\"col_prevented\":%d,"
               "\"pino_l2_err\":%.2e,\"throttle\":%.2f,\"pg_shard_verified\":%s}\n",
               ok ? "true" : "false", shape_s ? shape_s : "sphere", rep.catom_count,
               rep.init_mean_err_m, rep.final_mean_err_m, rep.final_max_sdf_m,
               rep.min_pair_dist_m, rep.collisions_prevented, rep.pino_l2_err,
               rep.thermal_throttle, rep.shard_verified ? "true" : "false");
    }
    return ok;
}

static int run_fusion(int verbose) {
    evla_fusion_report_t rep;
    int rc = evla_sensor_fusion_selftest(&rep);
    int ok = (rc == 0 && fabs(rep.quat_norm - 1.0) < 1e-4 && rep.tilt_err_deg < 0.5 &&
              rep.observed_voxels > 1000 && rep.surface_rmse_m < 0.12 &&
              rep.reflex_blocked_obs == 1 && rep.reflex_clear_ok == 1);
    if (verbose) {
        printf("{\"ok\":%s,\"quat_norm\":%.6f,\"tilt_err_deg\":%.4f,\"rays\":%llu,"
               "\"observed_voxels\":%d,\"surface_rmse_m\":%.4f,\"reflex_blocked\":%s,\"reflex_clear\":%s}\n",
               ok ? "true" : "false", rep.quat_norm, rep.tilt_err_deg,
               (unsigned long long)rep.rays_integrated, rep.observed_voxels, rep.surface_rmse_m,
               rep.reflex_blocked_obs ? "true" : "false", rep.reflex_clear_ok ? "true" : "false");
    }
    return ok;
}

int main(int argc, char **argv) {
    const char *cmd = (argc >= 2) ? argv[1] : "selftest";
    if (strcmp(cmd, "os-check") == 0) return run_os_check(1) ? 0 : 1;
    if (strcmp(cmd, "heracles-drv-test") == 0) return run_heracles_drv_test(1) ? 0 : 1;
    if (strcmp(cmd, "thermo-compile") == 0) {
        int r = 12, c = 12, s = 180;
        for (int i = 2; i + 1 < argc; i++) {
            if (strcmp(argv[i], "--rows") == 0) r = atoi(argv[++i]);
            else if (strcmp(argv[i], "--cols") == 0) c = atoi(argv[++i]);
            else if (strcmp(argv[i], "--steps") == 0) s = atoi(argv[++i]);
        }
        return run_thermo(r, c, s, 1) ? 0 : 1;
    }
    if (strcmp(cmd, "photonic-compile") == 0) {
        int n = 4; const char *g = "XOR";
        for (int i = 2; i + 1 < argc; i++) {
            if (strcmp(argv[i], "--n") == 0) n = atoi(argv[++i]);
            else if (strcmp(argv[i], "--gate") == 0) g = argv[++i];
        }
        return run_photonic(n, g, 1) ? 0 : 1;
    }
    if (strcmp(cmd, "wetware-sim") == 0) return run_wetware(8888ULL, 1) ? 0 : 1;
    if (strcmp(cmd, "quantum-vqe") == 0) {
        int inj = 1;
        for (int i = 2; i + 1 < argc; i++) {
            if (strcmp(argv[i], "--inject-err") == 0) inj = atoi(argv[++i]);
        }
        return run_quantum(inj, "vinext-v8-qasm", 1) ? 0 : 1;
    }
    if (strcmp(cmd, "matter-sim") == 0) {
        const char *sh = "sphere"; int n = 64, s = 180;
        for (int i = 2; i + 1 < argc; i++) {
            if (strcmp(argv[i], "--shape") == 0) sh = argv[++i];
            else if (strcmp(argv[i], "--catoms") == 0) n = atoi(argv[++i]);
            else if (strcmp(argv[i], "--steps") == 0) s = atoi(argv[++i]);
        }
        return run_matter(sh, n, s, 1) ? 0 : 1;
    }
    if (strcmp(cmd, "sensor-fusion") == 0) return run_fusion(1) ? 0 : 1;
    if (strcmp(cmd, "selftest") == 0) {
        int c0 = run_os_check(0);
        int c1 = run_heracles_drv_test(0);
        int c2 = run_thermo(12, 12, 180, 0);
        int c3 = run_photonic(6, "XOR", 0);
        int c4 = run_photonic(4, "AND", 0) && run_photonic(4, "OR", 0) && run_photonic(4, "NOT", 0);
        int c5 = run_wetware(20261217ULL, 0);
        int c6 = run_quantum(0, "vinext-v8-q0", 0);
        int c7 = run_quantum(2, "vinext-v8-q2", 0);
        int c8 = run_matter("torus", 64, 180, 0);
        int c9 = run_fusion(0);
        int passed = c0 + c1 + c2 + c3 + c4 + c5 + c6 + c7 + c8 + c9;
        printf("{\"version\":\"9.0.0-vinext\",\"passed\":%d,\"total\":10,\"checks\":{"
               "\"os_kernel\":%d,\"heracles_drv\":%d,\"thermo_ising\":%d,\"photonic_dft6\":%d,"
               "\"photonic_gates\":%d,\"wetware_snn\":%d,\"quantum_vqe_qec0\":%d,"
               "\"quantum_qec2\":%d,\"matter_torus_64\":%d,\"sensor_fusion_vla\":%d}}\n",
               passed, c0, c1, c2, c3, c4, c5, c6, c7, c8, c9);
        return (passed == 10) ? 0 : 1;
    }
    fprintf(stderr, "Usage: vinext_v8 <os-check|heracles-drv-test|thermo-compile|photonic-compile|"
                    "wetware-sim|quantum-vqe|matter-sim|sensor-fusion|selftest>\n");
    return 2;
}
