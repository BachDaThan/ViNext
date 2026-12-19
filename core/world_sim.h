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

/* ViNext v5.0 — OMNI-EPIC / POET Open-Ended Problem Forge */
#define WS_POET_MAX_TOP 6
typedef struct {
    char   family[24];
    double params[4];
    double difficulty;
    double novelty;
    double learnability;
    double transfer_surprise;
    double interestingness;
    double best_score;
} ws_poet_niche_t;

typedef struct {
    int    generations;
    int    candidates_eval;
    int    niches_created;
    int    niches_archived;
    int    transfers_succeeded;
    int    safety_violations;
    double mean_interestingness;
    double max_interestingness;
    int    top_count;
    ws_poet_niche_t top[WS_POET_MAX_TOP];
} ws_poet_stats_t;

typedef struct {
    uint64_t seed;
    ws_domain_stats_t robotics;
    ws_domain_stats_t flashdb;
    ws_domain_stats_t network;
    ws_domain_stats_t audio;
    ws_domain_stats_t mr_sdf;
    ws_domain_stats_t mr_tts;
    ws_domain_stats_t mr_compress;
    ws_poet_stats_t   poet;
    int    total_episodes;
    int    total_hard_failures;
    double total_loss_sum;
    double crc_upper_bound; /* (sum(L_i) + 1.0) / (n + 1.0), B = 1.0 */
} ws_report_t;

/* Version 1 reversible byte-codec grammar. IDs regenerate the specification. */
#define WS_CODEC_MAX 7u
#define WS_CODEC_OPS 4u
static inline unsigned ws_codec_generate(uint64_t id, uint8_t ops[WS_CODEC_MAX]) {
    unsigned n = 3u + (unsigned)(id % 5u);
    for (unsigned i = 0; i < n; ++i) ops[i] = (uint8_t)((id >> (8u + 2u * i)) & 3u);
    return n;
}

static inline uint8_t ws_codec_step(uint8_t x, uint8_t key, unsigned op, int inverse) {
    switch (op) {
    case 0: return (uint8_t)(x ^ key);
    case 1: return (uint8_t)(inverse ? x - key : x + key);
    case 2: return (uint8_t)(inverse ? x - 1 : x + 1);
    default: return (uint8_t)(inverse ? (x >> 1) | (x << 7) : (x << 1) | (x >> 7));
    }
}

static inline uint8_t ws_codec_run(const uint8_t *ops, unsigned n, uint8_t x,
                                  uint8_t key, int inverse) {
    for (unsigned i = 0; i < n; ++i)
        x = ws_codec_step(x, key, ops[inverse ? n - 1u - i : i], inverse);
    return x;
}

/* All 65,536 input/key pairs, not a sampled equivalence claim. */
static inline int ws_codec_verify(uint64_t id, const uint8_t *ops, unsigned n) {
    if (!ops || n == 0 || n > WS_CODEC_MAX) return 0;
    for (unsigned i = 0; i < n; ++i) if (ops[i] >= WS_CODEC_OPS) return 0;
    uint8_t ref[WS_CODEC_MAX];
    unsigned len = ws_codec_generate(id, ref);
    for (unsigned k = 0; k < 256; ++k) for (unsigned x = 0; x < 256; ++x) {
        uint8_t out = ws_codec_run(ops, n, (uint8_t)x, (uint8_t)k, 0);
        if (out != ws_codec_run(ref, len, (uint8_t)x, (uint8_t)k, 0) ||
            ws_codec_run(ops, n, out, (uint8_t)k, 1) != x) return 0;
    }
    return 1;
}

enum { WS_DYN_CODEC, WS_DYN_STREAM, WS_DYN_HASH, WS_DYN_FAMILIES };

/* Stream transition: high byte is next state, low byte is output.
 * Hash domain: x, y, z are all four-bit inputs, packed in x/y. */
static inline uint16_t ws_dynamic_eval(unsigned family, const uint8_t *ops, unsigned n,
                                       uint8_t x, uint8_t y) {
    if (family == WS_DYN_STREAM) {
        uint8_t filtered = ws_codec_run(ops, n, x, y, 0);
        uint8_t state = (uint8_t)(((unsigned)x + filtered) / 2u);
        return (uint16_t)(((unsigned)state << 8) | filtered);
    }
    if (family == WS_DYN_HASH) {
        uint8_t a = x & 15u, b = x >> 4, c = y & 15u;
        uint8_t acc = (uint8_t)(a + b);
        for (unsigned i = 0; i < n; ++i) {
            uint8_t key = (i & 1u) ? (uint8_t)(a ^ b ^ c) : c;
            acc = ws_codec_step(acc, key, ops[i], 0);
        }
        return acc;
    }
    return ws_codec_run(ops, n, x, y, 0);
}

static inline int ws_dynamic_verify(unsigned family, uint64_t id, const uint8_t *ops, unsigned n) {
    if (family >= WS_DYN_FAMILIES || !ops || n == 0 || n > WS_CODEC_MAX) return 0;
    if (family == WS_DYN_CODEC) return ws_codec_verify(id, ops, n);
    for (unsigned i = 0; i < n; ++i) if (ops[i] >= WS_CODEC_OPS) return 0;
    uint8_t ref[WS_CODEC_MAX];
    unsigned len = ws_codec_generate(id, ref);
    unsigned bound = family == WS_DYN_HASH ? 16u : 256u;
    for (unsigned y = 0; y < bound; ++y) for (unsigned x = 0; x < 256; ++x) {
        uint16_t out = ws_dynamic_eval(family, ops, n, (uint8_t)x, (uint8_t)y);
        if (out != ws_dynamic_eval(family, ref, len, (uint8_t)x, (uint8_t)y)) return 0;
        if (family == WS_DYN_HASH && out != ws_dynamic_eval(family, ops, n,
            (uint8_t)((x << 4) | (x >> 4)), (uint8_t)y)) return 0;
    }
    /* Exhaustive equality of stream transitions proves equality of all traces
     * by induction, including arbitrary chunk boundaries. */
    return 1;
}

#endif
