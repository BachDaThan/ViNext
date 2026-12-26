/*
 * ViNext v11.0 — voice SDK verification: MiniMalloc L1 overlay, branchless
 * SIMD helpers, dead-band elision, single-gate FFI, @budget contracts,
 * stream<T, lookahead>, archetype SoA, @specialize and Two-Stage ApproxHDC.
 */
#include "targets/voice_sdk/vxs_minimalloc.h"
#include "targets/voice_sdk/vxs_branchless.h"
#include "targets/voice_sdk/vxs_deadband.h"
#include "targets/voice_sdk/vxs_gate.h"
#include "targets/voice_sdk/vxs_budget.h"
#include "targets/voice_sdk/vxs_stream.h"
#include "targets/voice_sdk/vxs_archetype.h"
#include "targets/voice_sdk/vxs_specialize.h"
#include "targets/voice_sdk/vxs_hdc_two_stage.h"
#include "targets/targets.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
static int failures;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

static void test_minimalloc(void) {
    static uint8_t storage[VXS_L1_SLICE_BYTES];
    vxs_minimalloc_t m;
    vxs_minimalloc_init(&m, storage, sizeof(storage));
    CHECK(vxs_minimalloc_declare(&m, 1, 1024) == 0);
    CHECK(vxs_minimalloc_declare(&m, 2, 1024) == 0);
    CHECK(vxs_minimalloc_declare(&m, 3, 512) == 0);
    CHECK(vxs_minimalloc_begin(&m, 1) == 0);
    CHECK(vxs_minimalloc_begin(&m, 3) == 0);
    CHECK(vxs_minimalloc_end(&m, 1) == 0);
    CHECK(vxs_minimalloc_end(&m, 3) == 0);
    CHECK(vxs_minimalloc_begin(&m, 2) == 0);
    CHECK(vxs_minimalloc_end(&m, 2) == 0);
    CHECK(vxs_minimalloc_plan(&m) == 0);
    /* 1 and 2 are sequential: they share the first 1024 bytes; 3 overlaps
     * both and is placed after them. */
    CHECK(vxs_minimalloc_total(&m) == 1536);
    vn_genspan_t a = vxs_minimalloc_alloc(&m, 1, 100, 8);
    vn_genspan_t b = vxs_minimalloc_alloc(&m, 2, 100, 8);
    vn_genspan_t c = vxs_minimalloc_alloc(&m, 3, 100, 8);
    CHECK(vn_genspan_valid(a) && vn_genspan_valid(b) && vn_genspan_valid(c));
    CHECK(vn_genspan_base(a) == 0);
    CHECK(vn_genspan_base(b) == 0);   /* overlay: non-overlapping lifetimes */
    CHECK(vn_genspan_base(c) == 1024);
    CHECK(vxs_minimalloc_alloc(&m, 1, 2000, 8) == VN_GENSPAN_NULL);
    CHECK(vxs_minimalloc_oom(&m) == 1);

    uint8_t gen = m.gen;
    vxs_minimalloc_reset(&m);
    CHECK(m.gen == (uint8_t)(gen + 1));
    CHECK(vn_genspan_gen(a) != m.gen);

    /* overflow is fail-closed */
    vxs_minimalloc_init(&m, storage, sizeof(storage));
    CHECK(vxs_minimalloc_declare(&m, 9, VXS_L1_SLICE_BYTES) == 0);
    CHECK(vxs_minimalloc_begin(&m, 9) == 0);
    CHECK(vxs_minimalloc_declare(&m, 10, 1) == 0);
    CHECK(vxs_minimalloc_begin(&m, 10) == 0);
    CHECK(vxs_minimalloc_end(&m, 9) == 0);
    CHECK(vxs_minimalloc_end(&m, 10) == 0);
    CHECK(vxs_minimalloc_plan(&m) == -1);
}

static void test_branchless(void) {
    CHECK(vxs_mask_u32(0) == 0u);
    CHECK(vxs_mask_u32(1) == 0xffffffffu);
    CHECK(vxs_select_u32(10, 20, 0) == 20);
    CHECK(vxs_select_u32(10, 20, 1) == 10);
    CHECK(vxs_select_int(-1, 2, 0) == 2);
    CHECK(vxs_select_f32(1.5f, -2.5f, 0) == -2.5f);
    CHECK(vxs_select_f32(1.5f, -2.5f, 1) == 1.5f);
    CHECK(vxs_abs_f32(-3.5f) == 3.5f);
    CHECK(vxs_min_f32(3.0f, 2.0f) == 2.0f);
    CHECK(vxs_max_f32(3.0f, 2.0f) == 3.0f);
    CHECK(vxs_clamp_f32(-1.0f, 0.0f, 1.0f) == 0.0f);
    CHECK(vxs_clamp_f32(2.0f, 0.0f, 1.0f) == 1.0f);
    CHECK(vxs_clamp_f32(0.5f, 0.0f, 1.0f) == 0.5f);
    CHECK(vxs_unroll_factor(0, 16384) == 1);
    CHECK(vxs_unroll_factor(64, 16384) == 8);
    CHECK(vxs_unroll_factor(4096, 16384) == 4);
    CHECK(vxs_unroll_factor(20000, 16384) == 1);
    CHECK(vxs_bytes_touched(4, 64) == 256);
    CHECK(VXS_GATED_UNROLL(64) == 8);
    CHECK(VXS_HAVE_NEON == 0 || VXS_HAVE_NEON == 1);
}

static void test_deadband(void) {
    const float in[10] = { 0.0f, 0.0f, 0.01f, 0.5f, -0.7f, 0.2f, 0.01f, 0.0f, 0.0f, 0.0f };
    size_t start = 99, end = 99;
    size_t len = vxs_deadband_clip(in, 10, 0.005f, &start, &end);
    CHECK(len == 5);
    CHECK(start == 2 && end == 7);
    float out[10];
    CHECK(vxs_deadband_apply(in, 10, 0.005f, out, 10) == 5);
    CHECK(out[0] == 0.01f && out[1] == 0.5f && out[2] == -0.7f && out[3] == 0.2f && out[4] == 0.01f);
    CHECK(vxs_deadband_apply(in, 10, 0.005f, out, 2) == 0); /* fail-closed */
    const float silence[4] = { 0, 0, 0, 0 };
    CHECK(vxs_deadband_clip(silence, 4, 0.05f, &start, &end) == 0);
    const int16_t pcm[6] = { 0, 1, -300, 200, 0, 0 };
    CHECK(vxs_deadband_clip_i16(pcm, 6, 100, &start, &end) == 2);
    CHECK(start == 2 && end == 4);
}

static void test_gate(void) {
    vxs_gate_stats_t stats;
    vxs_gate_stats_init(&stats);
    int v = 7;
    CHECK(vxs_gate_enter(&v, sizeof(v), 5, 5, &stats) == 0);
    CHECK(stats.accepted == 1 && stats.rejected == 0);
    CHECK(vxs_gate_enter(NULL, sizeof(v), 5, 5, &stats) == -1);
    CHECK(vxs_gate_enter(&v, 0, 5, 5, &stats) == -1);
    CHECK(vxs_gate_enter(&v, sizeof(v), 5, 6, &stats) == -1);
    CHECK(stats.rejected == 3);

    uint8_t storage[64];
    vn_genspan_t span = vn_genspan_pack(8, 16, 3);
    void *p = vxs_gate_enter_span(storage, span, 3, &stats);
    CHECK(p == storage + 8);
    CHECK(vxs_gate_enter_span(storage, span, 4, &stats) == NULL);
    CHECK(vxs_gate_enter_span(storage, VN_GENSPAN_NULL, 3, &stats) == NULL);
}

static void test_budget(void) {
    VXS_BUDGET_DECLARE(b, 1000, 45);
    CHECK(vxs_budget_remaining(&b) == 1000);
    CHECK(vxs_budget_reserve(&b, 400) == 0);
    CHECK(vxs_budget_remaining(&b) == 600);
    CHECK(vxs_budget_degraded(&b) == 0);
    CHECK(vxs_budget_reserve(&b, 400) == 0);
    CHECK(vxs_budget_degraded(&b) == 1); /* below 25% */
    CHECK(vxs_budget_reserve(&b, 300) == -1);
    CHECK(vxs_budget_fail_closed(&b) == 1);
    vxs_budget_release(&b, 400);
    CHECK(vxs_budget_remaining(&b) == 600);

    vxs_thermal_decision_t dec = { 1, 100, 1, 0.5f };
    CHECK(vxs_budget_thermal(&b, 40.0, &dec) == 1);
    CHECK(vxs_budget_degraded(&b) == 1);
    CHECK(vxs_budget_thermal(&b, 45.0, &dec) == 0);
    CHECK(vxs_budget_fail_closed(&b) == 1);
    CHECK(vxs_budget_thermal(&b, NAN, &dec) == 0);
}

static void test_stream(void) {
    const uint8_t bytes[5] = { 10, 20, 30, 40, 50 };
    vxs_stream_t s;
    vxs_stream_init(&s, bytes, 5, 4);
    CHECK(vxs_stream_remaining(&s) == 5);
    uint8_t out = 0;
    CHECK(vxs_stream_step(&s, &out) == 1 && out == 10);
    CHECK(vxs_stream_peek(&s, &out, 0) == 1 && out == 20);
    CHECK(vxs_stream_step(&s, &out) == 1 && out == 20);
    CHECK(vxs_stream_step(&s, &out) == 1 && out == 30);
    CHECK(vxs_stream_step(&s, &out) == 1 && out == 40);
    CHECK(vxs_stream_step(&s, &out) == 1 && out == 50);
    CHECK(vxs_stream_step(&s, &out) == 0);
    CHECK(vxs_stream_at_end(&s));
    CHECK(vxs_stream_remaining(&s) == 0);

    float fbuf[3] = { 1.0f, 2.0f, 3.0f };
    VXS_STREAM_BYTES(fs, fbuf, 3, 2);
    CHECK(vxs_stream_remaining(&fs) == 3 * sizeof(float));
}

static void test_archetype(void) {
    vxs_archetype_xyz_t a;
    float x[4] = { 1, 2, 3, 4 };
    float y[4] = { 0, 1, 0, 1 };
    float z[4] = { 5, 5, 5, 5 };
    vxs_archetype_pack_xyz(&a, x, y, z, 4);
    CHECK(a.count == 4);
    CHECK(vxs_archetype_dot_xyz(&a, 2, 1.0f, 2.0f, 3.0f) == 3.0f + 0.0f + 15.0f);
    CHECK(vxs_archetype_bytes_touched(4) == 48);
    CHECK(vxs_archetype_l1_fit(1024, 16384) == 1);
    CHECK(vxs_archetype_l1_fit(100, 16384) == 1);
    CHECK(vxs_archetype_l1_fit(2000, 16384) == 0);
}

static void test_specialize(void) {
    CHECK(vxs_gain_24000(2.0f) == vxs_gain_generic(0.25f, 2.0f));
    CHECK(vxs_gain_16000(2.0f) == vxs_gain_generic(0.5f, 2.0f));
    float x[256];
    for (int i = 0; i < 256; i++) x[i] = (float)i;
    double a = vxs_energy_block256(x);
    double b = vxs_energy_generic(256, x);
    CHECK(fabs(a - b) < 1e-9);
}

static void test_hdc_two_stage(void) {
    hdc_vec_t base, item0, item1, query;
    hdc_random(&base, 12345);
    item0 = base;
    item1 = base;
    item1.w[8] ^= 0x1234567890abcdefULL; /* differs only in stage 2 */

    /* stage 1: exact match is resolved from the first 512 bits */
    hdc_vec_t items[2] = { item0, item1 };
    vxs_hdc_route_result_t r;
    int rc = vxs_hdc_two_stage_route(&item0, items, 2, 0, 777, &r);
    CHECK(rc == 1);
    CHECK(r.stage == 1);
    CHECK(r.best == 0);
    CHECK(r.distance == 0);

    /* stage 2: ambiguous first 512 bits force the remaining 1536 bits */
    query = base;
    for (int i = 0; i < 100; i++) {
        int word = i / 13;
        int bit = i % 13;
        query.w[word] ^= (1ULL << bit);
    }
    rc = vxs_hdc_two_stage_route(&query, items, 2, 64, 777, &r);
    CHECK(rc == 2);
    CHECK(r.stage == 2);
    CHECK(r.best == 0);
    CHECK(r.full_distance == 100);

    hdc_vec_t rot1, rot2, rot3;
    vxs_hdc_rotate_seed(&rot1, 42);
    vxs_hdc_rotate_seed(&rot2, 42);
    vxs_hdc_rotate_seed(&rot3, 43);
    CHECK(memcmp(&rot1, &rot2, sizeof(rot1)) == 0);
    CHECK(memcmp(&rot1, &rot3, sizeof(rot1)) != 0);
}

static void test_wasm_backend(void) {
    uint8_t buf[1024];
    size_t n = emit_wasm_kernel_v11(buf, sizeof(buf));
    CHECK(n > 32);
    CHECK(buf[0] == 0x00 && buf[1] == 'a' && buf[2] == 's' && buf[3] == 'm');
    FILE *f = fopen("build/emitted_kernel_v11.wasm", "wb");
    CHECK(f != NULL);
    if (f) {
        fwrite(buf, 1, n, f);
        fclose(f);
    }
}

int main(void) {
    test_minimalloc();
    test_branchless();
    test_deadband();
    test_gate();
    test_budget();
    test_stream();
    test_archetype();
    test_specialize();
    test_hdc_two_stage();
    test_wasm_backend();
    printf("v11 voice: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
