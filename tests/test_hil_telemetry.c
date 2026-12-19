#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../targets/hil_telemetry.h"

#define CHECK(K, N, CALL, EXPR) do { \
    size_t n = (CALL); \
    assert(n > 0 && hil_open(packet, n, &frame, &used) == 1 && used == n); \
    assert(frame.kernel == (K) && frame.sequence == 77); \
    assert(hil_decode_telemetry(&frame, v, 6) == (N) && (EXPR)); \
} while (0)

int main(void) {
    uint8_t packet[128], weights[8];
    const float w[4] = {1, -1, -1, 1}, x[2] = {1, 0.125f};
    const double ur[4] = {1, 0, 0, 1}, ui[4] = {0};
    const double h[16] = {1,0,0,.9, 0,.8,.2,0, 0,.2,-.8,0, .9,0,0,-1};
    char output[8192];
    double v[6];
    hil_frame_t frame;
    size_t used;
    bitnet_mat_t b;
    bitnet_quantize(w, 2, 2, weights, &b);
    thw_thermo_report_t ising;
    assert(!thw_thermo_compile_and_sim(&b, x, 25, 42, output, sizeof output, &ising));
    CHECK(HIL_ISING, 6, hil_ising_telemetry(packet, sizeof packet, 77, &ising), v[3] == ising.energy_final);
    thw_photonic_report_t mzi;
    assert(!thw_photonic_decompose_unitary(ur, ui, 2, "X", output, sizeof output, &mzi));
    CHECK(HIL_MZI, 6, hil_mzi_telemetry(packet, sizeof packet, 77, &mzi), v[2] == mzi.frobenius_err);
    thw_wetware_report_t aer;
    hdc_vec_t hv;
    hdc_random(&hv, 42);
    assert(!thw_wetware_sim_hdc(&hv, output, sizeof output, &aer));
    CHECK(HIL_AER, 6, hil_aer_telemetry(packet, sizeof packet, 77, &aer), v[0] == (double)aer.spike_count);
    thw_quantum_report_t quantum;
    assert(!thw_quantum_hybrid_compile(h, 4, 4, 1, "hil-telemetry-test", output, sizeof output, &quantum));
    CHECK(HIL_VQE, 4, hil_vqe_telemetry(packet, sizeof packet, 77, &quantum), v[1] == quantum.vqe_energy_ha);
    CHECK(HIL_QEC, 3, hil_qec_telemetry(packet, sizeof packet, 77, &quantum), v[1] == quantum.qec_syndrome);
    evla_matter_report_t matter;
    assert(!evla_matter_assemble(EVLA_SHAPE_TORUS, 8, 20, 42, NULL, &matter));
    CHECK(HIL_MATTER, 6, hil_matter_telemetry(packet, sizeof packet, 77, &matter), v[3] == matter.final_mean_err_m);
    assert(hil_decode_telemetry(&frame, v, 5) == -1);
    matter.final_mean_err_m = NAN;
    assert(!hil_matter_telemetry(packet, sizeof packet, 77, &matter));
    puts("[hil telemetry] real kernel reports round-trip for all six routes PASS");
}
