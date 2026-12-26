#include "vxs_hdc_two_stage.h"

#include <limits.h>
#include <string.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

static int popcount8(const hdc_vec_t *a, const hdc_vec_t *b) {
    int d = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    for (unsigned w = 0; w < VXS_HDC_STAGE1_WORDS; w += 2) {
        uint8x16_t va = vld1q_u8((const uint8_t *)&a->w[w]);
        uint8x16_t vb = vld1q_u8((const uint8_t *)&b->w[w]);
        uint8x16_t x = veorq_u8(va, vb);
        uint8x16_t c = vcntq_u8(x);
        d += vaddvq_u8(c);
    }
#else
    for (unsigned w = 0; w < VXS_HDC_STAGE1_WORDS; w++) {
        d += __builtin_popcountll(a->w[w] ^ b->w[w]);
    }
#endif
    return d;
}

static int popcount24(const hdc_vec_t *a, const hdc_vec_t *b) {
    int d = 0;
    for (unsigned w = VXS_HDC_STAGE1_WORDS; w < VXS_HDC_TOTAL_WORDS; w++) {
        d += __builtin_popcountll(a->w[w] ^ b->w[w]);
    }
    return d;
}

void vxs_hdc_rotate_seed(hdc_vec_t *out, uint64_t seed) {
    if (!out) return;
    hdc_vec_t base, rotated;
    hdc_random(&base, seed);
    int shift = (int)(seed % (uint64_t)(HDC_WORDS * 64));
    hdc_permute(&base, shift, &rotated);
    *out = rotated;
}

int vxs_hdc_two_stage_route(const hdc_vec_t *query, const hdc_vec_t *items,
                            int n, int threshold, uint64_t seed,
                            vxs_hdc_route_result_t *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    out->best = -1;
    out->seed = seed;
    if (!query || !items || n <= 0) {
        out->stage = 2;
        return 0;
    }
    int best = -1, second = -1, bd = INT_MAX, sd = INT_MAX;
    for (int i = 0; i < n; i++) {
        int d = popcount8(query, &items[i]);
        if (d < bd) {
            sd = bd; second = best;
            bd = d; best = i;
        } else if (d < sd) {
            sd = d; second = i;
        }
    }
    int margin = threshold > 0 ? threshold : 64;
    if (bd <= margin || (second >= 0 && sd - bd >= margin) || second < 0) {
        out->stage = 1;
        out->best = best;
        out->distance = bd;
        out->full_distance = bd;
        return 1;
    }
    int full_best = -1, full_d = INT_MAX;
    for (int i = 0; i < n; i++) {
        int d1 = popcount8(query, &items[i]);
        if (d1 > bd + margin) continue; /* unambiguous, already ranked */
        int d = d1 + popcount24(query, &items[i]);
        if (d < full_d) { full_d = d; full_best = i; }
    }
    if (full_best < 0) { full_best = best; full_d = bd; }
    out->stage = 2;
    out->best = full_best;
    out->distance = full_d;
    out->full_distance = full_d;
    return 2;
}
