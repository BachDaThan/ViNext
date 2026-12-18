#ifndef VINEXT_TRANSCENDENT_HW_H
#define VINEXT_TRANSCENDENT_HW_H

#include "../ai_train/ai_train.h"
#include "../compression/compression.h"
#include "../security/security.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v8.0 Genesis-Reality — Multi-Substrate Transcendent Hardware Compiler
 *   Part 4: Thermodynamic Stochastic Sampling (Ising / p-bit) & Photonic MZI Mesh
 *   Part 5: Biological Wetware / Neuromorphic SNN (AER + LIF + STDP + Shannon safety)
 *   Part 6: Fault-Tolerant Quantum-Classical Hybrid Compiler (SVD + OpenQASM 3.0 + QEC + SLH-DSA)
 */

/* ---- 4A. Thermodynamic Ising / p-bit Backend ---- */
#define THW_MAX_SPINS 64

typedef struct {
    int    n_spins;
    int    rows;
    int    cols;
    int    steps;
    double energy_init;
    double energy_final;
    double sign_accuracy;        /* agreement vs exact bitnet_gemv */
    double est_energy_fj;        /* analytical s-MTJ p-bit model (fJ) */
    double cmos_baseline_fj;     /* analytical FP32 CMOS MAC model (fJ) */
    double landauer_floor_fj;    /* k_B * T * ln(2) * flips (300 K) */
    int    nonzero_couplings;
    int    total_flips;
    size_t spice_bytes;
} thw_thermo_report_t;

int thw_thermo_compile_and_sim(const bitnet_mat_t *w, const float *x, int steps, uint64_t seed,
                               char *spice_out, size_t spice_cap, thw_thermo_report_t *rep);

/* ---- 4B. Photonic MZI Waveguide Mesh (Clements/Reck Givens + Optical Gates) ---- */
#define THW_MAX_MODES 8
#define THW_MAX_MZIS  ((THW_MAX_MODES * (THW_MAX_MODES - 1)) / 2)

typedef struct {
    int    mode_a;
    int    mode_b;
    double theta; /* splitting phase [0, pi/2] */
    double phi;   /* external phase [-pi, pi] */
} thw_mzi_t;

typedef struct {
    int       n_modes;
    int       n_mzis;
    thw_mzi_t mzis[THW_MAX_MZIS];
    double    diag_re[THW_MAX_MODES];
    double    diag_im[THW_MAX_MODES];
    double    frobenius_err;       /* ||U_recon - U_target||_F */
    double    insertion_loss_db;   /* optical loss at 1550 nm (0.05 dB/MZI + waveguide) */
    double    extinction_ratio_db; /* optical gate contrast ratio */
    int       gate_truth_passed;   /* 1 if all truth-table entries match */
    size_t    phn_bytes;
} thw_photonic_report_t;

int thw_photonic_decompose_unitary(const double *u_re, const double *u_im, int n,
                                   const char *logic_gate,
                                   char *phn_out, size_t phn_cap, thw_photonic_report_t *rep);

/* ---- 5. Biological Wetware / Neuromorphic SNN (MEA-64 + AER + LIF + STDP) ---- */
#define THW_MEA_CHANNELS 64
#define THW_MAX_SPIKES   4096

typedef struct {
    uint16_t channel;    /* 0..63 electrode index */
    uint16_t time_ms;    /* spike timestamp in ms */
    float    current_ua; /* biphasic phase amplitude (uA) */
    uint16_t pulse_us;   /* per-phase pulse width (us) */
} thw_aer_spike_t;

typedef struct {
    float    current_anodic_ua;
    float    current_cathodic_ua; /* negative for charge balance */
    uint16_t width_anodic_us;
    uint16_t width_cathodic_us;
    float    electrode_diam_um;   /* e.g. 30.0 um TiN microelectrode */
} thw_biphasic_pulse_t;

typedef struct {
    int    safe;
    double charge_uc;          /* Q (uC/phase) */
    double charge_density;     /* D (uC/cm^2) */
    double shannon_k;          /* log10(D) + log10(Q); safe <= 1.5 */
    double net_charge_imbal;   /* |Qa + Qc| (uC) */
    char   reason[64];
} thw_safety_report_t;

typedef struct {
    size_t spike_count;
    int    roundtrip_hamming;  /* 0 = lossless 2048-bit HDC -> AER -> HDC */
    double mean_firing_hz;
    double stdp_ltp_delta;     /* mean potentiation on correlated synapses */
    double stdp_ltd_delta;     /* mean depression on anti-correlated synapses */
    int    safety_ok;
    double shannon_k;
    size_t json_bytes;
} thw_wetware_report_t;

int    thw_wetware_check_safety(const thw_biphasic_pulse_t *p, thw_safety_report_t *out);
size_t thw_hdc_to_aer(const hdc_vec_t *v, float current_ua, uint16_t pulse_us,
                      thw_aer_spike_t *spikes, size_t cap);
void   thw_aer_to_hdc(const thw_aer_spike_t *spikes, size_t count, hdc_vec_t *out);
int    thw_wetware_sim_hdc(const hdc_vec_t *v, char *json_out, size_t json_cap,
                           thw_wetware_report_t *rep);

/* ---- 6. Fault-Tolerant Quantum-Classical Hybrid Compiler ---- */
typedef struct {
    /* Hybrid SVD partition */
    int      rows;
    int      cols;
    int      svd_rank;
    double   svd_rel_err;
    double   entanglement_entropy; /* von Neumann S_vN (bits) */
    int      routed_quantum;       /* 1 if S_vN > threshold */
    /* H2 VQE (STO-3G, R=0.735 A, 2-qubit parity mapping) */
    double   vqe_theta_opt;
    double   vqe_energy_ha;        /* target FCI ~ -1.1373 Ha */
    double   vqe_exact_ha;
    int      vqe_evals;
    /* 3-qubit bit-flip QEC (5-qubit: 3 data + 2 syndrome ancillas) */
    int      qec_injected_qubit;   /* -1 = none, 0..2 = data qubit flipped */
    int      qec_syndrome;         /* 2-bit measured syndrome */
    double   qec_fidelity;         /* |<psi_in | psi_out>|^2, 1.0 when corrected */
    /* Post-quantum SLH-DSA-SHAKE-128f signature over OpenQASM 3.0 output */
    size_t   qasm_bytes;
    uint8_t  qasm_sha3[32];
    slh_pk_t sig_pk;
    slh_sig_t sig;
    int      sig_verified;
} thw_quantum_report_t;

int thw_quantum_hybrid_compile(const double *h_mat, int m, int n,
                               int qec_inject_qubit, const char *sign_seed,
                               char *qasm_out, size_t qasm_cap, thw_quantum_report_t *rep);

#endif
