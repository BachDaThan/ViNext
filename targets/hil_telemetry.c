#include "hil_telemetry.h"
#include <float.h>
#include <string.h>

_Static_assert(sizeof(double) == 8 && FLT_RADIX == 2 && DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024,
               "HIL telemetry requires binary64");
static unsigned count_for(uint8_t kernel) {
    switch (kernel) {
    case HIL_ISING: case HIL_MZI: case HIL_AER: case HIL_MATTER: return 6;
    case HIL_VQE: return 4;
    case HIL_QEC: return 3;
    default: return 0;
    }
}
static int finite_bits(uint64_t raw) {
    return (raw & UINT64_C(0x7ff0000000000000)) != UINT64_C(0x7ff0000000000000);
}
static size_t emit(uint8_t *p, size_t cap, uint32_t seq, uint8_t kernel, const double *values) {
    unsigned n = count_for(kernel);
    if (!p || !n || cap < HIL_OVERHEAD + 4u + 8u * n) return 0;
    uint8_t *body = p + HIL_HEADER;
    body[0] = 1; body[1] = (uint8_t)n; body[2] = body[3] = 0;
    for (unsigned i = 0; i < n; ++i) {
        uint64_t raw;
        memcpy(&raw, &values[i], sizeof raw);
        if (!finite_bits(raw)) return 0;
        if (raw == UINT64_C(0x8000000000000000)) raw = 0;
        for (unsigned j = 0; j < 8; ++j) body[4 + i * 8 + j] = (uint8_t)(raw >> (j * 8));
    }
    return hil_seal(p, cap, kernel, HIL_RESPONSE, seq, (uint16_t)(4 + 8 * n));
}
int hil_decode_telemetry(const hil_frame_t *frame, double *fields, size_t capacity) {
    if (!frame || !fields || !frame->payload || frame->direction != HIL_RESPONSE) return -1;
    unsigned n = count_for(frame->kernel);
    const uint8_t *p = frame->payload;
    if (!n || capacity < n || frame->size != 4u + n * 8u || p[0] != 1 || p[1] != n || p[2] || p[3]) return -1;
    double decoded[6];
    for (unsigned i = 0; i < n; ++i) {
        uint64_t raw = 0;
        for (unsigned j = 0; j < 8; ++j) raw |= (uint64_t)p[4 + i * 8 + j] << (8 * j);
        if (!finite_bits(raw) || raw == UINT64_C(0x8000000000000000)) return -1;
        memcpy(&decoded[i], &raw, sizeof raw);
    }
    memcpy(fields, decoded, n * sizeof(double));
    return (int)n;
}
size_t hil_ising_telemetry(uint8_t *p, size_t cap, uint32_t seq, const thw_thermo_report_t *r) {
    return r ? emit(p, cap, seq, HIL_ISING, (double[]){r->n_spins, r->steps, r->energy_init,
        r->energy_final, r->sign_accuracy, r->total_flips}) : 0;
}
size_t hil_mzi_telemetry(uint8_t *p, size_t cap, uint32_t seq, const thw_photonic_report_t *r) {
    return r ? emit(p, cap, seq, HIL_MZI, (double[]){r->n_modes, r->n_mzis, r->frobenius_err,
        r->insertion_loss_db, r->extinction_ratio_db, r->gate_truth_passed}) : 0;
}
size_t hil_aer_telemetry(uint8_t *p, size_t cap, uint32_t seq, const thw_wetware_report_t *r) {
    return r ? emit(p, cap, seq, HIL_AER, (double[]){(double)r->spike_count, r->roundtrip_hamming,
        r->mean_firing_hz, r->stdp_ltp_delta, r->stdp_ltd_delta, r->safety_ok}) : 0;
}
size_t hil_vqe_telemetry(uint8_t *p, size_t cap, uint32_t seq, const thw_quantum_report_t *r) {
    return r ? emit(p, cap, seq, HIL_VQE, (double[]){r->vqe_theta_opt, r->vqe_energy_ha,
        r->vqe_exact_ha, r->vqe_evals}) : 0;
}
size_t hil_qec_telemetry(uint8_t *p, size_t cap, uint32_t seq, const thw_quantum_report_t *r) {
    return r ? emit(p, cap, seq, HIL_QEC, (double[]){r->qec_injected_qubit, r->qec_syndrome,
        r->qec_fidelity}) : 0;
}
size_t hil_matter_telemetry(uint8_t *p, size_t cap, uint32_t seq, const evla_matter_report_t *r) {
    return r ? emit(p, cap, seq, HIL_MATTER, (double[]){r->catom_count, r->steps, r->init_mean_err_m,
        r->final_mean_err_m, r->min_pair_dist_m, r->thermal_throttle}) : 0;
}
