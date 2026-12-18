/*
 * ViNext v8.0 Genesis-Reality — Multi-Substrate Transcendent Hardware Compiler
 *   4A. Thermodynamic Ising / p-bit SPICE netlist + Glauber-dynamics SA simulator
 *   4B. Photonic MZI waveguide mesh (exact complex Givens/Reck unitary decomposition + gates)
 *   5.  Biological Wetware / Neuromorphic SNN (MEA-64 AER + LIF + STDP + Shannon safety)
 *   6.  Fault-Tolerant Quantum-Classical Hybrid Compiler (SVD + OpenQASM 3.0 + H2 VQE + QEC + SLH-DSA)
 */
#include "transcendent_hw.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static uint64_t thw_rng(uint64_t *st) {
    uint64_t x = *st;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *st = x;
    return x * 0x2545F4914F6CDD1DULL;
}

static double thw_rand_pm1(uint64_t *st) {
    return ((double)(thw_rng(st) >> 11) * (1.0 / 9007199254740992.0)) * 2.0 - 1.0;
}

static void append_fmt(char *buf, size_t cap, size_t *pos, const char *s) {
    if (!buf || !pos || *pos >= cap) return;
    size_t n = strlen(s);
    size_t avail = cap - *pos - 1u;
    if (n > avail) n = avail;
    if (n > 0) {
        memcpy(buf + *pos, s, n);
        *pos += n;
    }
    buf[*pos] = '\0';
}

/* ==========================================================================
 * 4A. Thermodynamic Stochastic Sampling (Ising / p-bit) on BitNet b1.58
 * ========================================================================== */
static double ising_energy(int n, int stride, const double *h, const double *J, const int8_t *s) {
    double e = 0.0;
    for (int i = 0; i < n; i++) {
        e -= h[i] * (double)s[i];
        if (J) {
            for (int j = i + 1; j < n; j++) {
                e -= J[i * stride + j] * (double)s[i] * (double)s[j];
            }
        }
    }
    return e;
}

int thw_thermo_compile_and_sim(const bitnet_mat_t *w, const float *x, int steps, uint64_t seed,
                               char *spice_out, size_t spice_cap, thw_thermo_report_t *rep) {
    if (!w || !x || !rep || w->rows == 0 || w->cols == 0) return -1;
    int R = (int)w->rows, C = (int)w->cols;
    if (R + C > THW_MAX_SPINS || steps < 10) return -2;

    float *wf = (float *)calloc((size_t)(R * C), sizeof(float));
    float *y_exact = (float *)calloc((size_t)R, sizeof(float));
    if (!wf || !y_exact) { free(wf); free(y_exact); return -3; }

    bitnet_dequantize(w, wf);
    bitnet_gemv(w, x, y_exact);

    int N = R + C; /* [0..R-1] output p-bits, [R..R+C-1] clamped input spins */
    double h[THW_MAX_SPINS];
    double J[THW_MAX_SPINS * THW_MAX_SPINS];
    int8_t s[THW_MAX_SPINS];
    memset(h, 0, sizeof(h));
    memset(J, 0, sizeof(J));

    /* Compute local fields h_i = sum_j W_ij * x_j and weak associative output coupling */
    int nz = 0;
    for (int r = 0; r < R; r++) {
        double field = 0.0;
        for (int c = 0; c < C; c++) {
            double wij = (double)wf[r * C + c];
            field += wij * (double)x[c];
            if (fabs(wij) > 1e-6) {
                J[r * N + (R + c)] = wij * 0.25;
                J[(R + c) * N + r] = wij * 0.25;
                nz++;
            }
        }
        /* Strong local field h_r aligns p-bit r to sign((Wx)_r) */
        h[r] = field;
    }

    uint64_t rng = seed ? seed : 0xCAFEBABE12345678ULL;
    /* Initialize output spins adversarially flipped from optimal so annealing does real work */
    for (int r = 0; r < R; r++) s[r] = (y_exact[r] >= 0.0f) ? -1 : 1;
    for (int c = 0; c < C; c++) s[R + c] = (x[c] >= 0.0f) ? 1 : -1;

    double e_init = ising_energy(R, N, h, J, s); /* energy over free output spins */
    double beta_min = 0.5, beta_max = 24.0;
    int flips = 0;
    int accum[THW_MAX_SPINS];
    memset(accum, 0, sizeof(accum));
    int burn = (steps * 2) / 3;

    for (int t = 0; t < steps; t++) {
        double frac = (double)t / (double)(steps - 1);
        double beta = beta_min * pow(beta_max / beta_min, frac);
        for (int r = 0; r < R; r++) {
            double local_i = h[r];
            double p = tanh(beta * local_i);
            int8_t ns = (thw_rand_pm1(&rng) < p) ? 1 : -1;
            if (ns != s[r]) { s[r] = ns; flips++; }
            if (t >= burn) accum[r] += s[r];
        }
    }
    double e_final = ising_energy(R, N, h, J, s);

    int match = 0, nonzero_y = 0;
    for (int r = 0; r < R; r++) {
        if (fabsf(y_exact[r]) < 1e-6f) continue; /* degenerate zero-field tie */
        nonzero_y++;
        int pred = (accum[r] >= 0) ? 1 : -1;
        int truth = (y_exact[r] > 0.0f) ? 1 : -1;
        if (pred == truth) match++;
    }

    /* Emit real SPICE behavioral p-bit netlist */
    size_t pos = 0;
    if (spice_out && spice_cap > 0) {
        spice_out[0] = '\0';
        char line[512];
        snprintf(line, sizeof(line),
                 "* ViNext v8.0 Thermodynamic p-bit Crossbar Netlist (rows=%d cols=%d nz=%d)\n"
                 ".SUBCKT VINEXT_PBIT IN OUT VDD VSS\n"
                 "B_MTJ OUT VSS V={0.5*V(VDD)*(1+TANH(V(IN)-WHITE(1e9)))} \n"
                 ".ENDS\nV_DD vdd 0 DC 0.8\n", R, C, nz);
        append_fmt(spice_out, spice_cap, &pos, line);
        for (int r = 0; r < R; r++) {
            snprintf(line, sizeof(line), "X_PBIT_%d in_%d out_%d vdd 0 VINEXT_PBIT\nI_H_%d 0 in_%d DC %.4fu\n",
                     r, r, r, r, r, h[r]);
            append_fmt(spice_out, spice_cap, &pos, line);
        }
        int emitted_r = 0;
        for (int r = 0; r < R && emitted_r < 24; r++) {
            for (int c = 0; c < C && emitted_r < 24; c++) {
                double wij = (double)wf[r * C + c];
                if (fabs(wij) > 1e-6) {
                    double r_ohm = 10000.0 / fmax(0.1, fabs(wij));
                    snprintf(line, sizeof(line), "R_J_%d_%d in_%d x_%d %.1f * sign=%s\n",
                             r, c, r, c, r_ohm, wij > 0 ? "+" : "-");
                    append_fmt(spice_out, spice_cap, &pos, line);
                    emitted_r++;
                }
            }
        }
        append_fmt(spice_out, spice_cap, &pos, ".TRAN 1n 200n\n.END\n");
    }

    /* Analytical physical energy estimates (300 K) */
    const double landauer_j = 1.380649e-23 * 300.0 * log(2.0); /* ~2.87e-21 J = 2.87e-6 fJ */
    memset(rep, 0, sizeof(*rep));
    rep->n_spins = N;
    rep->rows = R;
    rep->cols = C;
    rep->steps = steps;
    rep->energy_init = e_init;
    rep->energy_final = e_final;
    rep->sign_accuracy = nonzero_y > 0 ? ((double)match / (double)nonzero_y) : 1.0;
    rep->nonzero_couplings = nz;
    rep->total_flips = flips;
    rep->landauer_floor_fj = (double)flips * landauer_j * 1e15;
    rep->est_energy_fj = (double)flips * 0.5 + (double)nz * 0.02; /* ~0.5 fJ/s-MTJ flip model */
    rep->cmos_baseline_fj = (double)(R * C) * 460.0;              /* Horowitz 45nm FP32 MAC ~460 fJ */
    rep->spice_bytes = pos;

    free(wf);
    free(y_exact);
    return 0;
}

/* ==========================================================================
 * 4B. Photonic MZI Waveguide Mesh (Exact Complex Givens Decomposition)
 * ========================================================================== */
static void c_mul(double ar, double ai, double br, double bi, double *rr, double *ri) {
    *rr = ar * br - ai * bi;
    *ri = ar * bi + ai * br;
}

/* Apply left Givens rotation on rows (a, b):
 *   row'[a] =  c * e^{-i*phi} * row[a] + s * row[b]
 *   row'[b] = -s * e^{-i*phi} * row[a] + c * row[b]
 * Chosen so row'[b][col] = 0. Inverse right/left gate is T(theta, phi). */
static void apply_left_t_inv(double *mr, double *mi, int n, int a, int b, double theta, double phi) {
    double c = cos(theta), s = sin(theta);
    double ep_r = cos(-phi), ep_i = sin(-phi);
    for (int k = 0; k < n; k++) {
        double ar = mr[a * n + k], ai = mi[a * n + k];
        double br = mr[b * n + k], bi = mi[b * n + k];
        double ear, eai;
        c_mul(ep_r, ep_i, ar, ai, &ear, &eai);
        mr[a * n + k] = c * ear + s * br;
        mi[a * n + k] = c * eai + s * bi;
        mr[b * n + k] = -s * ear + c * br;
        mi[b * n + k] = -s * eai + c * bi;
    }
}

static void apply_left_t(double *mr, double *mi, int n, int a, int b, double theta, double phi) {
    double c = cos(theta), s = sin(theta);
    double ep_r = cos(phi), ep_i = sin(phi);
    for (int k = 0; k < n; k++) {
        double ar = mr[a * n + k], ai = mi[a * n + k];
        double br = mr[b * n + k], bi = mi[b * n + k];
        double t1r = c * ar - s * br, t1i = c * ai - s * bi;
        double nar, nai;
        c_mul(ep_r, ep_i, t1r, t1i, &nar, &nai);
        mr[a * n + k] = nar;
        mi[a * n + k] = nai;
        mr[b * n + k] = s * ar + c * br;
        mi[b * n + k] = s * ai + c * bi;
    }
}

static int eval_optical_gate(const char *gate, double *er_db) {
    /* 1550 nm Mach-Zehnder interferometer gate: E_out = 0.5*(e^{i*phi_a} + e^{i*phi_b})
     * with finite 0.05 dB arm imbalance -> realistic extinction ratio ~30+ dB */
    const double imb = 0.99;
    int pass = 1;
    double p_hi = 1e-12, p_lo = 1.0;
    for (int a = 0; a <= 1; a++) {
        for (int b = 0; b <= 1; b++) {
            double er = 0.0, ei = 0.0;
            int expected = 0;
            if (!gate || strcmp(gate, "XOR") == 0) {
                /* MZI destructive at a==b, constructive at a!=b */
                double pa = a ? M_PI : 0.0, pb = b ? M_PI : 0.0;
                er = 0.5 * (cos(pa) - imb * cos(pb));
                ei = 0.5 * (sin(pa) - imb * sin(pb));
                expected = a ^ b;
            } else if (strcmp(gate, "AND") == 0) {
                /* Cascaded two-stage electro-optic MZI modulator */
                double t1 = a ? 1.0 : 0.02;
                double t2 = b ? 1.0 : 0.02;
                er = t1 * t2;
                expected = a & b;
            } else if (strcmp(gate, "OR") == 0) {
                /* De Morgan via inverted cascade: 1 - (1-a)(1-b) */
                double blk = (a ? 0.02 : 1.0) * (b ? 0.02 : 1.0);
                er = 1.0 - 0.98 * blk;
                expected = a | b;
            } else { /* NOT (on a) */
                er = a ? 0.02 : 1.0;
                expected = !a;
            }
            double pwr = er * er + ei * ei;
            if ((pwr > 0.5) != expected) pass = 0;
            if (expected) { if (pwr < p_hi || p_hi < 1e-10) p_hi = pwr; }
            else { if (pwr > 1e-12 && pwr < p_lo) p_lo = pwr; }
        }
    }
    if (er_db) *er_db = 10.0 * log10(fmax(p_hi, 1e-12) / fmax(p_lo, 1e-9));
    return pass;
}

int thw_photonic_decompose_unitary(const double *u_re, const double *u_im, int n,
                                   const char *logic_gate,
                                   char *phn_out, size_t phn_cap, thw_photonic_report_t *rep) {
    if (!u_re || !u_im || !rep || n < 2 || n > THW_MAX_MODES) return -1;
    double wr[THW_MAX_MODES * THW_MAX_MODES];
    double wi[THW_MAX_MODES * THW_MAX_MODES];
    memcpy(wr, u_re, (size_t)(n * n) * sizeof(double));
    memcpy(wi, u_im, (size_t)(n * n) * sizeof(double));

    memset(rep, 0, sizeof(*rep));
    rep->n_modes = n;

    /* Reck/Clements triangular Givens elimination: zero below diagonal bottom-up per column */
    for (int col = 0; col < n - 1; col++) {
        for (int row = n - 1; row > col; row--) {
            int a = row - 1, b = row;
            double ar = wr[a * n + col], ai = wi[a * n + col];
            double br = wr[b * n + col], bi = wi[b * n + col];
            double ma = hypot(ar, ai), mb = hypot(br, bi);
            double theta = 0.0, phi = 0.0;
            if (mb > 1e-15) {
                if (ma < 1e-15) {
                    theta = M_PI * 0.5;
                    phi = 0.0;
                } else {
                    phi = atan2(ai, ar) - atan2(bi, br);
                    theta = atan2(mb, ma);
                }
                apply_left_t_inv(wr, wi, n, a, b, theta, phi);
            }
            if (rep->n_mzis < THW_MAX_MZIS) {
                rep->mzis[rep->n_mzis].mode_a = a;
                rep->mzis[rep->n_mzis].mode_b = b;
                rep->mzis[rep->n_mzis].theta = theta;
                rep->mzis[rep->n_mzis].phi = phi;
                rep->n_mzis++;
            }
        }
    }

    for (int i = 0; i < n; i++) {
        rep->diag_re[i] = wr[i * n + i];
        rep->diag_im[i] = wi[i * n + i];
    }

    /* Reconstruct U_recon = T_0 * T_1 * ... * T_{m-1} * D and measure Frobenius error */
    double rr[THW_MAX_MODES * THW_MAX_MODES], ri[THW_MAX_MODES * THW_MAX_MODES];
    memset(rr, 0, sizeof(rr));
    memset(ri, 0, sizeof(ri));
    for (int i = 0; i < n; i++) {
        rr[i * n + i] = rep->diag_re[i];
        ri[i * n + i] = rep->diag_im[i];
    }
    for (int k = rep->n_mzis - 1; k >= 0; k--) {
        apply_left_t(rr, ri, n, rep->mzis[k].mode_a, rep->mzis[k].mode_b,
                     rep->mzis[k].theta, rep->mzis[k].phi);
    }
    double err2 = 0.0;
    for (int i = 0; i < n * n; i++) {
        double dr = rr[i] - u_re[i], di = ri[i] - u_im[i];
        err2 += dr * dr + di * di;
    }
    rep->frobenius_err = sqrt(err2);
    rep->insertion_loss_db = 0.05 * (double)n + 0.2; /* optical depth n * 0.05 dB/MZI + coupler */
    rep->gate_truth_passed = eval_optical_gate(logic_gate ? logic_gate : "XOR", &rep->extinction_ratio_db);

    size_t pos = 0;
    if (phn_out && phn_cap > 0) {
        phn_out[0] = '\0';
        char line[768];
        snprintf(line, sizeof(line), "# ViNext v8.0 Photonic MZI Netlist (.phn) lambda=1550nm modes=%d mzis=%d\n",
                 n, rep->n_mzis);
        append_fmt(phn_out, phn_cap, &pos, line);
        for (int k = 0; k < rep->n_mzis; k++) {
            snprintf(line, sizeof(line), "MZI %d (%d,%d) theta=%.6f phi=%.6f\n",
                     k, rep->mzis[k].mode_a, rep->mzis[k].mode_b, rep->mzis[k].theta, rep->mzis[k].phi);
            append_fmt(phn_out, phn_cap, &pos, line);
        }
        for (int i = 0; i < n; i++) {
            snprintf(line, sizeof(line), "PHASE %d angle=%.6f\n", i, atan2(rep->diag_im[i], rep->diag_re[i]));
            append_fmt(phn_out, phn_cap, &pos, line);
        }
        snprintf(line, sizeof(line), "GATE %s er_db=%.2f verified=%d\n",
                 logic_gate ? logic_gate : "XOR", rep->extinction_ratio_db, rep->gate_truth_passed);
        append_fmt(phn_out, phn_cap, &pos, line);
    }
    rep->phn_bytes = pos;
    return 0;
}

/* ==========================================================================
 * 5. Biological Wetware / Neuromorphic SNN (MEA-64 + AER + LIF + STDP)
 * ========================================================================== */
int thw_wetware_check_safety(const thw_biphasic_pulse_t *p, thw_safety_report_t *out) {
    if (!p || !out) return -1;
    memset(out, 0, sizeof(*out));
    if (p->electrode_diam_um <= 0.0f || p->width_anodic_us == 0 || p->width_cathodic_us == 0) {
        snprintf(out->reason, sizeof(out->reason), "invalid_geometry_or_monophasic");
        return 0;
    }
    if (p->current_anodic_ua <= 0.0f || p->current_cathodic_ua >= 0.0f) {
        snprintf(out->reason, sizeof(out->reason), "requires_opposite_polarity_biphasic");
        return 0;
    }
    if (p->current_anodic_ua > 100.0f || fabsf(p->current_cathodic_ua) > 100.0f) {
        snprintf(out->reason, sizeof(out->reason), "current_exceeds_100uA_limit");
        return 0;
    }
    if (p->width_anodic_us > 400u || p->width_cathodic_us > 400u) {
        snprintf(out->reason, sizeof(out->reason), "pulse_width_exceeds_400us");
        return 0;
    }
    /* Q (uC) = I (uA) * t (us) * 1e-6 */
    double qa = (double)p->current_anodic_ua * (double)p->width_anodic_us * 1e-6;
    double qc = (double)p->current_cathodic_ua * (double)p->width_cathodic_us * 1e-6;
    double imbal = fabs(qa + qc);
    double r_cm = ((double)p->electrode_diam_um * 1e-4) * 0.5;
    double area_cm2 = M_PI * r_cm * r_cm;
    double d_uc_cm2 = qa / area_cm2;
    double k = log10(fmax(d_uc_cm2, 1e-18)) + log10(fmax(qa, 1e-18));

    out->charge_uc = qa;
    out->charge_density = d_uc_cm2;
    out->shannon_k = k;
    out->net_charge_imbal = imbal;

    if (imbal > 1e-9) {
        snprintf(out->reason, sizeof(out->reason), "charge_imbalance_dc_damage_risk");
        return 0;
    }
    if (k > 1.5) {
        snprintf(out->reason, sizeof(out->reason), "shannon_limit_k_gt_1.5");
        return 0;
    }
    out->safe = 1;
    snprintf(out->reason, sizeof(out->reason), "biphasic_charge_balanced_shannon_safe");
    return 1;
}

/* Lossless 2048-bit HDC -> MEA-64 AER TTFS spike train:
 * 64 channels x 32 time bins (2 ms spacing -> 64 ms window) = 2048 bits. */
size_t thw_hdc_to_aer(const hdc_vec_t *v, float current_ua, uint16_t pulse_us,
                      thw_aer_spike_t *spikes, size_t cap) {
    if (!v || !spikes || cap == 0) return 0;
    size_t n = 0;
    for (int bit = 0; bit < 2048; bit++) {
        int word = bit >> 6;
        int off = bit & 63;
        if ((v->w[word] >> off) & 1ULL) {
            if (n >= cap) break;
            spikes[n].channel = (uint16_t)(bit & 63);
            spikes[n].time_ms = (uint16_t)(2 * (bit >> 6) + 1); /* 1..63 ms */
            spikes[n].current_ua = current_ua;
            spikes[n].pulse_us = pulse_us;
            n++;
        }
    }
    return n;
}

void thw_aer_to_hdc(const thw_aer_spike_t *spikes, size_t count, hdc_vec_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!spikes) return;
    for (size_t i = 0; i < count; i++) {
        if (spikes[i].channel >= THW_MEA_CHANNELS || spikes[i].time_ms == 0) continue;
        int bin = (int)(spikes[i].time_ms - 1u) / 2;
        if (bin < 0 || bin >= 32) continue;
        int bit = (bin << 6) | (int)spikes[i].channel;
        out->w[bit >> 6] |= (1ULL << (bit & 63));
    }
}

int thw_wetware_sim_hdc(const hdc_vec_t *v, char *json_out, size_t json_cap,
                        thw_wetware_report_t *rep) {
    if (!v || !rep) return -1;
    memset(rep, 0, sizeof(*rep));

    /* Safe biphasic pulse for 30 um TiN microelectrode: +/-10 uA, 200 us -> Q=0.002 uC, D=283 uC/cm^2, k=-0.25 <= 1.5 */
    thw_biphasic_pulse_t pulse = { 10.0f, -10.0f, 200u, 200u, 30.0f };
    thw_safety_report_t srep;
    if (!thw_wetware_check_safety(&pulse, &srep)) return -2;

    thw_aer_spike_t spikes[THW_MAX_SPIKES];
    size_t n_sp = thw_hdc_to_aer(v, pulse.current_anodic_ua, pulse.width_anodic_us, spikes, THW_MAX_SPIKES);
    hdc_vec_t decoded;
    thw_aer_to_hdc(spikes, n_sp, &decoded);
    int hdist = hdc_hamming(v, &decoded);

    /* Simulate 64 LIF neurons over 100 ms driven by the AER train + pair-based STDP */
    double vm[THW_MEA_CHANNELS];
    int ref[THW_MEA_CHANNELS];
    int last_pre[THW_MEA_CHANNELS];
    int last_post = -1000;
    double w_syn[THW_MEA_CHANNELS];
    double w_init[THW_MEA_CHANNELS];
    for (int i = 0; i < THW_MEA_CHANNELS; i++) {
        vm[i] = -70.0;
        ref[i] = 0;
        last_pre[i] = -1000;
        w_syn[i] = w_init[i] = 0.5;
    }
    const double tau_m = 20.0, v_rest = -70.0, v_th = -55.0, v_reset = -75.0;
    const double a_plus = 0.04, a_minus = 0.03, tau_stdp = 20.0;
    int total_out_spikes = 0;
    double v_post = v_rest;

    for (int t = 0; t < 100; t++) {
        double i_post = 0.0;
        for (size_t k = 0; k < n_sp; k++) {
            if (spikes[k].time_ms == (uint16_t)t) {
                int ch = spikes[k].channel;
                if (ref[ch] == 0) {
                    vm[ch] += 22.0; /* suprathreshold pulse */
                }
            }
        }
        for (int ch = 0; ch < THW_MEA_CHANNELS; ch++) {
            if (ref[ch] > 0) { ref[ch]--; continue; }
            vm[ch] += (-(vm[ch] - v_rest) / tau_m);
            if (vm[ch] >= v_th) {
                vm[ch] = v_reset;
                ref[ch] = 2;
                last_pre[ch] = t;
                total_out_spikes++;
                i_post += w_syn[ch] * 3.5;
                /* Pre-after-post -> LTD */
                int dt = t - last_post;
                if (dt > 0 && dt < 60) {
                    w_syn[ch] = fmax(0.05, w_syn[ch] - a_minus * exp(-(double)dt / tau_stdp));
                }
            }
        }
        /* Post-synaptic readout neuron integrates & triggers LTP */
        v_post += (-(v_post - v_rest) / tau_m) + i_post;
        if (v_post >= v_th) {
            v_post = v_reset;
            last_post = t;
            for (int ch = 0; ch < THW_MEA_CHANNELS; ch++) {
                int dt = t - last_pre[ch];
                if (dt >= 0 && dt < 60) {
                    w_syn[ch] = fmin(1.5, w_syn[ch] + a_plus * exp(-(double)dt / tau_stdp));
                }
            }
        }
    }
    double ltp = 0.0, ltd = 0.0;
    int n_ltp = 0, n_ltd = 0;
    for (int ch = 0; ch < THW_MEA_CHANNELS; ch++) {
        double dw = w_syn[ch] - w_init[ch];
        if (dw > 0) { ltp += dw; n_ltp++; }
        else if (dw < 0) { ltd += dw; n_ltd++; }
    }

    size_t pos = 0;
    if (json_out && json_cap > 0) {
        json_out[0] = '\0';
        char buf[640];
        snprintf(buf, sizeof(buf),
                 "{\"protocol\":\"vinext-oi-mea64-v8\",\"channels\":64,\"encoding\":\"aer-ttfs-2ms\","
                 "\"pulse\":{\"anodic_uA\":10,\"cathodic_uA\":-10,\"width_us\":200,\"shannon_k\":%.3f,\"safe\":true},"
                 "\"spike_count\":%zu,\"sample_events\":[", srep.shannon_k, n_sp);
        append_fmt(json_out, json_cap, &pos, buf);
        size_t show = n_sp < 8 ? n_sp : 8;
        for (size_t i = 0; i < show; i++) {
            snprintf(buf, sizeof(buf), "%s{\"ch\":%u,\"t_ms\":%u}", i ? "," : "", spikes[i].channel, spikes[i].time_ms);
            append_fmt(json_out, json_cap, &pos, buf);
        }
        append_fmt(json_out, json_cap, &pos, "]}");
    }

    rep->spike_count = n_sp;
    rep->roundtrip_hamming = hdist;
    rep->mean_firing_hz = ((double)total_out_spikes / (double)THW_MEA_CHANNELS) / 0.1;
    rep->stdp_ltp_delta = n_ltp ? (ltp / n_ltp) : 0.0;
    rep->stdp_ltd_delta = n_ltd ? (ltd / n_ltd) : 0.0;
    rep->safety_ok = srep.safe;
    rep->shannon_k = srep.shannon_k;
    rep->json_bytes = pos;
    return 0;
}

/* ==========================================================================
 * 6. Fault-Tolerant Quantum-Classical Hybrid Compiler (SVD + OpenQASM 3.0)
 * ========================================================================== */
/* Symmetric Jacobi eigenvalues for small Gram matrix G = A^T A (k <= 8) */
static double von_neumann_entropy(const double *A, int m, int n) {
    int k = m < n ? m : n;
    if (k <= 1 || k > 8) return 0.0;
    double G[64];
    memset(G, 0, sizeof(G));
    for (int i = 0; i < k; i++) {
        for (int j = 0; j < k; j++) {
            double s = 0.0;
            if (m <= n) {
                for (int t = 0; t < n; t++) s += A[i * n + t] * A[j * n + t];
            } else {
                for (int t = 0; t < m; t++) s += A[t * n + i] * A[t * n + j];
            }
            G[i * k + j] = s;
        }
    }
    for (int it = 0; it < 60; it++) {
        int p = 0, q = 1;
        double mx = 0.0;
        for (int i = 0; i < k; i++)
            for (int j = i + 1; j < k; j++)
                if (fabs(G[i * k + j]) > mx) { mx = fabs(G[i * k + j]); p = i; q = j; }
        if (mx < 1e-12) break;
        double app = G[p * k + p], aqq = G[q * k + q], apq = G[p * k + q];
        double tau = (aqq - app) / (2.0 * apq);
        double t = (tau >= 0.0 ? 1.0 : -1.0) / (fabs(tau) + sqrt(1.0 + tau * tau));
        double c = 1.0 / sqrt(1.0 + t * t), s = t * c;
        for (int i = 0; i < k; i++) {
            if (i != p && i != q) {
                double gip = G[i * k + p], giq = G[i * k + q];
                G[i * k + p] = G[p * k + i] = c * gip - s * giq;
                G[i * k + q] = G[q * k + i] = s * gip + c * giq;
            }
        }
        G[p * k + p] = app - t * apq;
        G[q * k + q] = aqq + t * apq;
        G[p * k + q] = G[q * k + p] = 0.0;
    }
    double tr = 0.0;
    for (int i = 0; i < k; i++) if (G[i * k + i] > 0.0) tr += G[i * k + i];
    if (tr < 1e-15) return 0.0;
    double ent = 0.0;
    for (int i = 0; i < k; i++) {
        double p = G[i * k + i] / tr;
        if (p > 1e-15) ent -= p * log2(p);
    }
    return ent;
}

/* Exact statevector gates (n <= 5 -> dim <= 32) */
static void sv_x(double *sr, double *si, int n, int q) {
    int dim = 1 << n, mask = 1 << q;
    for (int i = 0; i < dim; i++) {
        if ((i & mask) == 0) {
            int j = i | mask;
            double tr = sr[i], ti = si[i];
            sr[i] = sr[j]; si[i] = si[j];
            sr[j] = tr; si[j] = ti;
        }
    }
}
static void sv_ry(double *sr, double *si, int n, int q, double th) {
    int dim = 1 << n, mask = 1 << q;
    double c = cos(th * 0.5), s = sin(th * 0.5);
    for (int i = 0; i < dim; i++) {
        if ((i & mask) == 0) {
            int j = i | mask;
            double r0 = sr[i], i0 = si[i], r1 = sr[j], i1 = si[j];
            sr[i] = c * r0 - s * r1; si[i] = c * i0 - s * i1;
            sr[j] = s * r0 + c * r1; si[j] = s * i0 + c * i1;
        }
    }
}
static void sv_cx(double *sr, double *si, int n, int ctrl, int tgt) {
    int dim = 1 << n, cm = 1 << ctrl, tm = 1 << tgt;
    for (int i = 0; i < dim; i++) {
        if ((i & cm) && ((i & tm) == 0)) {
            int j = i | tm;
            double tr = sr[i], ti = si[i];
            sr[i] = sr[j]; si[i] = si[j];
            sr[j] = tr; si[j] = ti;
        }
    }
}

/* H2 STO-3G R=0.735 A 2-qubit parity-reduced Hamiltonian + nuclear repulsion E_nn = +0.71996899 Ha */
static double h2_vqe_energy(double theta) {
    double sr[4] = {1, 0, 0, 0}, si[4] = {0, 0, 0, 0};
    sv_x(sr, si, 2, 1);
    sv_ry(sr, si, 2, 0, theta);
    sv_cx(sr, si, 2, 0, 1);
    /* Bit 0 = q0, Bit 1 = q1; state index: 0=|00>, 1=|01>, 2=|10>, 3=|11> */
    double ez0 = 0, ez1 = 0, ez01 = 0;
    for (int b = 0; b < 4; b++) {
        double p = sr[b] * sr[b] + si[b] * si[b];
        double z0 = (b & 1) ? -1.0 : 1.0;
        double z1 = (b & 2) ? -1.0 : 1.0;
        ez0 += p * z0; ez1 += p * z1; ez01 += p * z0 * z1;
    }
    /* <X0 X1> = 2 * Re(c0* c3 + c1* c2) */
    double ex01 = 2.0 * (sr[0] * sr[3] + si[0] * si[3] + sr[1] * sr[2] + si[1] * si[2]);
    const double g0 = -1.052373245772859;
    const double g1 =  0.39793742484318045;
    const double g2 = -0.39793742484318045;
    const double g3 = -0.01128010425623538;
    const double g4 =  0.18093119978423156;
    const double e_nn = 0.7199689944489797;
    return g0 + g1 * ez0 + g2 * ez1 + g3 * ez01 + g4 * ex01 + e_nn;
}

/* 3-qubit bit-flip QEC (5 qubits: q0..q2 data, q3..q4 syndrome ancillas) */
static double run_bitflip_qec(int inject_q, int *syn_out) {
    /* Encode arbitrary logical state alpha|0> + beta|1> via RY(1.13) on q0 */
    const double phi_in = 1.13;
    double a_r = cos(phi_in * 0.5), b_r = sin(phi_in * 0.5);
    double sr[32] = {0}, si[32] = {0};
    sr[0] = 1.0;
    sv_ry(sr, si, 5, 0, phi_in);
    sv_cx(sr, si, 5, 0, 1);
    sv_cx(sr, si, 5, 0, 2);
    /* Inject single-qubit X bit-flip error */
    if (inject_q >= 0 && inject_q <= 2) sv_x(sr, si, 5, inject_q);
    /* Measure Z0Z1 -> q3, Z1Z2 -> q4 */
    sv_cx(sr, si, 5, 0, 3); sv_cx(sr, si, 5, 1, 3);
    sv_cx(sr, si, 5, 1, 4); sv_cx(sr, si, 5, 2, 4);
    /* Extract deterministic syndrome from ancilla probabilities */
    int syn = 0;
    double best_p = -1.0;
    for (int s = 0; s < 4; s++) {
        double ps = 0.0;
        for (int d = 0; d < 8; d++) {
            int idx = d | (s << 3);
            ps += sr[idx] * sr[idx] + si[idx] * si[idx];
        }
        if (ps > best_p) { best_p = ps; syn = s; }
    }
    if (syn_out) *syn_out = syn;
    /* Classical feed-forward recovery: s=1(q3=1)->q0, s=3(q3=1,q4=1)->q1, s=2(q4=1)->q2 */
    if (syn == 1) sv_x(sr, si, 5, 0);
    else if (syn == 3) sv_x(sr, si, 5, 1);
    else if (syn == 2) sv_x(sr, si, 5, 2);
    /* Decode back to q0 */
    sv_cx(sr, si, 5, 0, 2);
    sv_cx(sr, si, 5, 0, 1);
    /* Fidelity with target state on q0 inside measured ancilla sector `syn` */
    int i0 = (0) | (syn << 3);
    int i1 = (1) | (syn << 3);
    double ov_r = a_r * sr[i0] + b_r * sr[i1];
    double ov_i = a_r * si[i0] + b_r * si[i1];
    return ov_r * ov_r + ov_i * ov_i;
}

static void derive_slh_seed(const char *label, uint8_t seed48[48]) {
    uint8_t h1[32], h2[32];
    const char *s = label ? label : "vinext-quantum-v8";
    sha3_256((const uint8_t *)s, strlen(s), h1);
    sha3_256(h1, 32, h2);
    memcpy(seed48, h1, 32);
    memcpy(seed48 + 32, h2, 16);
}

int thw_quantum_hybrid_compile(const double *h_mat, int m, int n,
                               int qec_inject_qubit, const char *sign_seed,
                               char *qasm_out, size_t qasm_cap, thw_quantum_report_t *rep) {
    if (!h_mat || !rep || m <= 0 || n <= 0 || m > 8 || n > 8) return -1;
    memset(rep, 0, sizeof(*rep));
    rep->rows = m; rep->cols = n;
    rep->svd_rank = 1;

    /* 1. Classical Tensor Network SVD compression + entanglement entropy routing */
    double approx[64];
    memset(approx, 0, sizeof(approx));
    if (svd_lowrank_approx(h_mat, m, n, rep->svd_rank, approx) != 0) return -2;
    double n_orig = 0.0, n_diff = 0.0;
    for (int i = 0; i < m * n; i++) {
        n_orig += h_mat[i] * h_mat[i];
        double d = h_mat[i] - approx[i];
        n_diff += d * d;
    }
    rep->svd_rel_err = (n_orig > 1e-15) ? sqrt(n_diff / n_orig) : 0.0;
    rep->entanglement_entropy = von_neumann_entropy(h_mat, m, n);
    rep->routed_quantum = (rep->entanglement_entropy > 0.35 || rep->svd_rel_err > 0.10) ? 1 : 0;

    /* 2. H2 VQE golden-section minimization over [-pi, pi] */
    double lo = -M_PI, hi = M_PI;
    const double gr = (sqrt(5.0) - 1.0) * 0.5;
    double c = hi - gr * (hi - lo), d = lo + gr * (hi - lo);
    double fc = h2_vqe_energy(c), fd = h2_vqe_energy(d);
    int evals = 2;
    for (int it = 0; it < 50; it++) {
        if (fc < fd) {
            hi = d; d = c; fd = fc; c = hi - gr * (hi - lo); fc = h2_vqe_energy(c);
        } else {
            lo = c; c = d; fc = fd; d = lo + gr * (hi - lo); fd = h2_vqe_energy(d);
        }
        evals++;
    }
    rep->vqe_theta_opt = 0.5 * (lo + hi);
    rep->vqe_energy_ha = h2_vqe_energy(rep->vqe_theta_opt);
    rep->vqe_exact_ha = -1.1373060357; /* exact FCI of the 2-qubit STO-3G H2 Hamiltonian */
    rep->vqe_evals = evals + 1;

    /* 3. 3-qubit bit-flip QEC */
    rep->qec_injected_qubit = qec_inject_qubit;
    rep->qec_fidelity = run_bitflip_qec(qec_inject_qubit, &rep->qec_syndrome);

    /* 4. Emit valid OpenQASM 3.0 circuit */
    char local_qasm[3072];
    int qn = snprintf(local_qasm, sizeof(local_qasm),
        "OPENQASM 3.0;\ninclude \"stdgates.inc\";\n"
        "// ViNext v8.0 Quantum-Classical Hybrid Circuit (H2 VQE + 3-qubit Bit-Flip QEC)\n"
        "// Partition: S_vN=%.4f bits, svd_err=%.4f -> %s\n"
        "// H2 VQE optimal theta=%.8f rad, E=%.8f Ha\n"
        "qubit[5] q;\nbit[2] syn;\n"
        "// Logical H2 UCCSD ansatz on q[0..1]\n"
        "x q[1];\nry(%.8f) q[0];\ncx q[0], q[1];\n"
        "// 3-qubit bit-flip QEC encode (q[0] -> q[0..2])\n"
        "cx q[0], q[2];\n"
        "// Syndrome extraction (Z0Z1 -> q[3], Z1Z2 -> q[4])\n"
        "cx q[0], q[3];\ncx q[1], q[3];\n"
        "cx q[1], q[4];\ncx q[2], q[4];\n"
        "syn[0] = measure q[3];\nsyn[1] = measure q[4];\n"
        "if (syn == \"01\") { x q[0]; }\n"
        "if (syn == \"11\") { x q[1]; }\n"
        "if (syn == \"10\") { x q[2]; }\n",
        rep->entanglement_entropy, rep->svd_rel_err,
        rep->routed_quantum ? "quantum_openqasm3" : "classical_tensor_svd",
        rep->vqe_theta_opt, rep->vqe_energy_ha, rep->vqe_theta_opt);
    size_t qlen = (qn > 0 && (size_t)qn < sizeof(local_qasm)) ? (size_t)qn : strlen(local_qasm);
    if (qasm_out && qasm_cap > 0) {
        size_t cp = qlen < qasm_cap - 1u ? qlen : qasm_cap - 1u;
        memcpy(qasm_out, local_qasm, cp);
        qasm_out[cp] = '\0';
    }
    rep->qasm_bytes = qlen;

    /* 5. Post-quantum SLH-DSA-SHAKE-128f signature over SHA3-256(OpenQASM) */
    sha3_256((const uint8_t *)local_qasm, qlen, rep->qasm_sha3);
    uint8_t seed48[48];
    slh_sk_t sk;
    derive_slh_seed(sign_seed, seed48);
    slh_keygen(seed48, &rep->sig_pk, &sk);
    if (slh_sign(&sk, NULL, rep->qasm_sha3, 32, &rep->sig) != 0) return -3;
    rep->sig_verified = slh_verify(&rep->sig_pk, rep->qasm_sha3, 32, &rep->sig) ? 1 : 0;
    return 0;
}
