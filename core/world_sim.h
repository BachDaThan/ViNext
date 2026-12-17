/*
 * ViNext v3.1 — Adversarial World Architect & Autonomous Metamorphic Testing
 *
 * 1. Adversarial World Architect: evolutionary scenario mutator generating
 *    hostile physical/hardware/network/audio disaster episodes (NOT static scripts).
 *    Every episode outputs a bounded loss L_i in [0.0, 1.0].
 * 2. Autonomous Metamorphic Testing: checks mathematical metamorphic relations
 *    on 3D SDF graphics, Klatt TTS formant audio, and LZ77/rANS/BitNet compression
 *    without human eyes or ears.
 * 3. Emits machine-readable JSON calibration losses consumed by scripts/conformal_gate.mjs
 *    (Angelopoulos et al. finite-sample Conformal Risk Control + Clopper-Pearson UCB).
 */
#ifndef VINEXT_WORLD_SIM_H
#define VINEXT_WORLD_SIM_H

#include <stdint.h>

typedef struct {
    int    episodes;
    int    hard_failures;
    double loss_sum;
    double max_loss;
    char   worst_desc[160];
} ws_domain_stats_t;

typedef struct {
    uint64_t seed;
    ws_domain_stats_t robotics;
    ws_domain_stats_t flashdb;
    ws_domain_stats_t network;
    ws_domain_stats_t audio;
    ws_domain_stats_t mr_sdf;
    ws_domain_stats_t mr_tts;
    ws_domain_stats_t mr_compress;
    int    total_episodes;
    int    total_hard_failures;
    double total_loss_sum;
    double crc_upper_bound; /* (sum(L_i) + 1.0) / (n + 1.0), B = 1.0 */
} ws_report_t;

#endif
