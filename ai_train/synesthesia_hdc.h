#ifndef VINEXT_SYNESTHESIA_HDC_H
#define VINEXT_SYNESTHESIA_HDC_H

#include "ai_train.h"
#include "../targets/embodied_vla.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v9.0 OMNI-SYNTHESIS — Pillar 5b: synesthesia_hdc.
 *
 * Cross-sense binding of heterogeneous sensors into the shared 2048-bit HDC
 * substrate, so vision (SDF), audition (32-band PCM) and touch (6-DOF IMU +
 * 24^3 TSDF) become comparable, hashable, and wireable through the wetware
 * AER bridge (thw_hdc_to_aer / thw_wetware_sim_hdc).
 *
 * Three binding schemes were compared:
 *  (a) early concatenation — pack raw features end to end: cheap but the
 *      result is dimension-fragile and every sense needs its own layout;
 *  (b) hyperdimensional mapping (random isometry per sense, then binding by
 *      permutation/bundling) — classic HPC, but requires storing per-sense
 *      permutation tables in the embeddable build;
 *  (c) SNN LIF+STDP binding over quantized sense features (chosen): 32 leaky-
 *      integrate-and-fire neurons read out BOTH senses with spike-timing-
 *      dependent plasticity, and the learned weight pair is hashed into the
 *      2048-bit vector. Deterministic, table-free, and the association
 *      pattern — not the raw features — is what gets encoded.
 */

/* --- sense encoders ----------------------------------------------------- */

/* Vision: ray-march graphics_physics/sdf_scene from (cam_x,cam_y,cam_z)
 * through an 8x8 view grid; hit distance + normal sign become 32 features. */
void syn_vision_hdc(float cam_x, float cam_y, float cam_z, hdc_vec_t *out);

/* Audition: 32 Goertzel band energies over pcm[0..n) -> 32 log-scaled
 * features (works on any sample rate; n >= 1). */
void syn_audio_hdc(const int16_t *pcm, size_t n, uint32_t sample_rate,
                   hdc_vec_t *out);

/* Touch: sample the 24^3 TSDF around (px,py,pz) at 32 probes together with
 * the IMU-derived body tilt (roll/pitch in radians). */
void syn_touch_hdc(const evla_tsdf_t *tsdf, const evla_pose_t *pose,
                   float px, float py, float pz, hdc_vec_t *out);

/* --- SNN LIF+STDP binding ---------------------------------------------- */

typedef struct {
    float v[32];              /* LIF membrane potentials */
    float w_a[32];            /* STDP weights from sense A */
    float w_b[32];            /* STDP weights from sense B */
    uint32_t spikes_a;        /* AER-style spike raster (bit per neuron) */
    uint32_t spikes_b;
    uint32_t steps;
} syn_snn_t;

void syn_snn_init(syn_snn_t *snn);

/* Run the LIF+STDP binding for 24 timesteps and write the joint
 * association code into `out`. Deterministic: same inputs -> same output. */
void syn_bind(const hdc_vec_t *a, const hdc_vec_t *b, hdc_vec_t *out);

/* Same binding but exposes the trained SNN state for inspection/tests. */
void syn_bind_snn(const hdc_vec_t *a, const hdc_vec_t *b, hdc_vec_t *out,
                  syn_snn_t *snn_out);

#endif
