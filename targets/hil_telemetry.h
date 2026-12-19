#ifndef VN_HIL_TELEMETRY_H
#define VN_HIL_TELEMETRY_H
#include "hil_hal.h"
#include "transcendent_hw.h"
#include "embodied_vla.h"

/* Version 1 passive response schema: u8 version, u8 field count, two zero
 * bytes, then canonical little-endian binary64 fields in the order below.
 * Measurement exchange only: this schema deliberately cannot actuate. */
size_t hil_ising_telemetry(uint8_t *, size_t, uint32_t, const thw_thermo_report_t *);
size_t hil_mzi_telemetry(uint8_t *, size_t, uint32_t, const thw_photonic_report_t *);
size_t hil_aer_telemetry(uint8_t *, size_t, uint32_t, const thw_wetware_report_t *);
size_t hil_vqe_telemetry(uint8_t *, size_t, uint32_t, const thw_quantum_report_t *);
size_t hil_qec_telemetry(uint8_t *, size_t, uint32_t, const thw_quantum_report_t *);
size_t hil_matter_telemetry(uint8_t *, size_t, uint32_t, const evla_matter_report_t *);
/* Fields, in wire order:
 * Ising: spins, steps, initial/final energy, sign accuracy, flips.
 * MZI: modes, interferometers, reconstruction error, loss, extinction, truth pass.
 * AER: spikes, Hamming distance, firing rate, LTP, LTD, safety pass.
 * VQE: optimized angle, measured/reference energy, evaluations.
 * QEC: injected qubit, syndrome, fidelity.
 * Matter: catoms, steps, initial/final mean error, minimum separation, throttle. */
int hil_decode_telemetry(const hil_frame_t *, double *fields, size_t capacity);
#endif
