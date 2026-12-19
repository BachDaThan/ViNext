#ifndef VN_AEON_MSPD_H
#define VN_AEON_MSPD_H
#include "world_sim.h"
#include "../ai_train/hdc_memory.h"

enum { AEON_PROBES = 9, AEON_SCALES = 3, AEON_MAX_STAGES = 32 };
typedef struct { uint8_t point[AEON_SCALES][AEON_PROBES]; } aeon_path_t;
typedef struct { uint8_t ops[WS_CODEC_MAX]; unsigned len; } aeon_stage_t;

static inline uint8_t aeon_step(unsigned family, unsigned i, uint8_t acc, uint8_t x, uint8_t y, uint8_t op) {
    if (family == WS_DYN_HASH && (i & 1u)) y ^= (uint8_t)((x & 15u) ^ (x >> 4));
    return ws_codec_step(acc, y, op, 0);
}

static inline void aeon_path(unsigned family, const uint8_t *ops, unsigned len, aeon_path_t *trace) {
    for (unsigned p = 0; p < AEON_PROBES; ++p) {
        uint8_t x = (uint8_t)(193u * p + 7u), y = (uint8_t)(109u * p + 41u);
        uint8_t acc = x;
        if (family == WS_DYN_HASH) { acc = (uint8_t)((x & 15u) + (x >> 4)); y &= 15u; }
        unsigned end = 0;
        for (unsigned scale = 0; scale < AEON_SCALES; ++scale) {
            unsigned cutoff = (len * (1u << scale) + 3u) / 4u;
            for (; end < cutoff; ++end) acc = aeon_step(family, end, acc, x, y, ops[end]);
            trace->point[scale][p] = acc;
        }
    }
}

/* L1 distance between normalized path checkpoints, in [0,13770]. */
static inline unsigned aeon_divergence(const aeon_path_t *a, const aeon_path_t *b) {
    unsigned distance = 0;
    for (unsigned k = 0; k < AEON_SCALES; ++k) for (unsigned i = 0; i < AEON_PROBES; ++i) {
        int delta = (int)a->point[k][i] - b->point[k][i];
        distance += (k + 1u) * (unsigned)(delta < 0 ? -delta : delta);
    }
    return distance;
}

static inline void aeon_descriptor(unsigned family, const aeon_path_t *path, hdc_vec_t *descriptor) {
    hdc_vec_t samples[AEON_SCALES * AEON_PROBES];
    for (unsigned k = 0; k < AEON_SCALES; ++k) for (unsigned i = 0; i < AEON_PROBES; ++i)
        hdc_random(&samples[k * AEON_PROBES + i], UINT64_C(0x4d53504400000000) |
                   ((uint64_t)family << 24) | ((uint64_t)k << 16) | ((uint64_t)i << 8) | path->point[k][i]);
    hdc_bundle(samples, AEON_SCALES * AEON_PROBES, descriptor);
}

/* Serial composition of byte transforms. Stage keys are domain-separated by
 * position. Observe every stage so compensating errors cannot pass. */
static inline int aeon_grade(const aeon_stage_t *spec, const aeon_stage_t *candidate, unsigned depth) {
    if (!spec || !candidate || !depth || depth > AEON_MAX_STAGES) return 0;
    for (unsigned stage = 0; stage < depth; ++stage) {
        const aeon_stage_t *a = &spec[stage], *b = &candidate[stage];
        if (!a->len || a->len > WS_CODEC_MAX || !b->len || b->len > WS_CODEC_MAX) return 0;
        for (unsigned i = 0; i < a->len; ++i) if (a->ops[i] >= WS_CODEC_OPS) return 0;
        for (unsigned i = 0; i < b->len; ++i) if (b->ops[i] >= WS_CODEC_OPS) return 0;
    }
    for (unsigned key = 0; key < 256; ++key) for (unsigned input = 0; input < 256; ++input) {
        uint8_t a = (uint8_t)input, b = a;
        for (unsigned stage = 0; stage < depth; ++stage) {
            uint8_t k = (uint8_t)(key + stage * 157u), prev = b;
            a = ws_codec_run(spec[stage].ops, spec[stage].len, a, k, 0);
            b = ws_codec_run(candidate[stage].ops, candidate[stage].len, b, k, 0);
            if (a != b || ws_codec_run(candidate[stage].ops, candidate[stage].len, b, k, 1) != prev) return 0;
        }
    }
    return 1;
}
#endif
