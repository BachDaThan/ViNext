/*
 * ViNext v12.0 — unit/ASan test-suite for the six Omega cores:
 *   security/q_entropy, core/vacuum_sea, core/hyper_space,
 *   core/world_tree, core/causal_weaver, core/multiverse_law.
 *
 * Deterministic throughout (fixed vectors / splitmix streams), except
 * one explicitly tolerant live-clock probe in q_entropy. The frozen-
 * clock fail-closed path is covered by synthetic degenerate streams
 * fed straight into the SP 800-90B health gate (constant, constant-
 * byte, and linear-ramp counterfeit clocks).
 */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../security/q_entropy.h"
#include "../core/vacuum_sea.h"
#include "../core/hyper_space.h"
#include "../core/world_tree.h"
#include "../core/causal_weaver.h"
#include "../core/multiverse_law.h"

static int g_checks = 0, g_fails = 0;
#define CHECK(cond, label) do { \
    g_checks++; \
    if (!(cond)) { printf("  FAIL: %s (line %d)\n", label, __LINE__); g_fails++; } \
} while (0)

static uint64_t t_splitmix(uint64_t *st) {
    uint64_t z = (*st += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

static int32_t iabs32(int32_t v) { return v < 0 ? -v : v; }

/* ------------------------------------------------------------- q_entropy */
static void test_q_entropy(void) {
    printf("[q_entropy]\n");
    uint32_t face = 99;
    /* Lemire: r=0,b=6 -> m=0, l=0 < t(2^32 mod 6 = 4) -> reject */
    CHECK(qe_lemire32_try(0u, 6u, &face) == 0, "lemire rejects 0 mod 6");
    CHECK(qe_lemire32_try(0xffffffffu, 6u, &face) == 1 && face == 5u,
          "lemire max -> 5");
    /* r=2^31, b=1000: m = 2^31*1000, l = 0 < 296 -> reject */
    CHECK(qe_lemire32_try(0x80000000u, 1000u, &face) == 0,
          "lemire rejects 2^31 mod 1000");
    CHECK(qe_lemire32_try(1u, 1000u, &face) == 1 && face == 0u,
          "lemire 1 mod 1000 -> 0");
    /* deterministic roll stream */
    uint32_t words[4] = {0xffffffffu, 0u, 305419896u, 7u};
    uint32_t out[3] = {0, 0, 0};
    size_t consumed = 0;
    CHECK(qe_roll_words(words, 4, 6, out, 3, &consumed) == QE_OK, "roll ok");
    CHECK(out[0] == 6u && out[1] == 1u && out[2] == 1u, "roll faces exact");
    CHECK(consumed == 4u, "roll consumed incl. rejection");
    uint32_t one[1] = {0u}, bad_out[1] = {77u};
    CHECK(qe_roll_words(one, 1, 6, bad_out, 1, NULL) == QE_E_EXHAUSTED,
          "roll exhausted");
    CHECK(bad_out[0] == 0u, "roll exhausted zeroed (fail-closed)");
    CHECK(qe_roll_words(words, 4, 1, out, 1, NULL) == QE_E_ARG, "sides<2 arg");
    CHECK(qe_roll_words(words, 4, 1001, out, 1, NULL) == QE_E_ARG, "sides>1000 arg");
    /* health gate on good synthetic jitter */
    uint64_t good[256];
    uint64_t st = 0x123456789ull;
    for (int i = 0; i < 256; i++) good[i] = t_splitmix(&st);
    CHECK(qe_health_all(good, 256) == 0u, "health passes splitmix stream");
    /* frozen clock (constant) */
    uint64_t frozen[256];
    for (int i = 0; i < 256; i++) frozen[i] = 424242ull;
    CHECK(qe_health_stuck(frozen, 256) == 0, "stuck: constant clock");
    CHECK((qe_health_all(frozen, 256) & QE_HF_STUCK) != 0, "mask: stuck bit");
    /* linear ramp counterfeit (VM snapshot replay) */
    uint64_t ramp[256];
    for (int i = 0; i < 256; i++) ramp[i] = (uint64_t)i * 1000ull + 77ull;
    CHECK(qe_health_stuck(ramp, 256) == 0, "stuck: linear ramp");
    /* constant-byte stream trips RCT and APT */
    uint64_t cbyte[256];
    for (int i = 0; i < 256; i++) cbyte[i] = 0xababababababababull;
    uint32_t maxrun = 0;
    CHECK(qe_health_rct(cbyte, 256, &maxrun) == 0 && maxrun >= QE_RCT_CUTOFF,
          "rct: constant byte");
    CHECK(qe_health_apt(cbyte, 256) == 0, "apt: constant byte");
    /* hash chain */
    uint8_t sd[32] = {0};
    qe_chain_t ch;
    qe_chain_init(&ch, sd);
    uint8_t tip0[32];
    qe_chain_tip(&ch, tip0);
    uint8_t pl[8] = {6, 0, 4, 0, 0, 0, 0, 0};
    qe_chain_append(&ch, pl, sizeof(pl));
    uint8_t tip1[32];
    qe_chain_tip(&ch, tip1);
    qe_chain_append(&ch, pl, sizeof(pl));
    uint8_t tip2[32];
    qe_chain_tip(&ch, tip2);
    CHECK(memcmp(tip0, tip1, 32) != 0 && memcmp(tip1, tip2, 32) != 0,
          "chain advances");
    CHECK(ch.seq == 2u, "chain seq monotone");
    /* receipt serialize roundtrip + sign/verify + tamper */
    uint8_t seed48[48];
    for (int i = 0; i < 48; i++) seed48[i] = (uint8_t)(i * 7 + 1);
    slh_pk_t pk; slh_sk_t sk;
    qe_receipt_keygen(seed48, &pk, &sk);
    qe_receipt_t rec;
    memset(&rec, 0, sizeof(rec));
    memcpy(rec.magic, QE_RECEIPT_MAGIC, 4);
    rec.seq = 1; rec.sides = 6; rec.result = 4;
    memcpy(rec.chain_tip, tip1, 32);
    memcpy(rec.entropy_digest, tip2, 32);
    uint8_t ser[QE_RECEIPT_SER_BYTES];
    CHECK(qe_receipt_serialize(&rec, ser, sizeof(ser)) == QE_RECEIPT_SER_BYTES,
          "receipt serialize len");
    qe_receipt_t de;
    CHECK(qe_receipt_deserialize(ser, QE_RECEIPT_SER_BYTES, &de) == QE_OK &&
          de.seq == 1u && de.sides == 6u && de.result == 4u &&
          memcmp(de.chain_tip, tip1, 32) == 0, "receipt roundtrip");
    slh_sig_t sg;
    CHECK(qe_receipt_sign(&sk, &rec, &sg) == QE_OK, "receipt sign (SLH-128f)");
    CHECK(qe_receipt_verify(&pk, &rec, &sg) == QE_OK, "receipt verify");
    rec.result = 5;
    CHECK(qe_receipt_verify(&pk, &rec, &sg) != QE_OK, "receipt tamper detected");
    /* live probe: either healthy faces or clean fail-closed, never garbage */
    uint32_t live = 0;
    int rc = qe_roll(6, &live, 1, NULL);
    if (rc == QE_OK) {
        CHECK(live >= 1u && live <= 6u, "live roll in range");
        printf("  live sandbox roll: OK face=%u\n", live);
    } else {
        CHECK(rc == QE_E_FROZEN || rc == QE_E_UNSUPPORTED, "live fail-closed code");
        printf("  live sandbox roll: fail-closed rc=%d (acceptable)\n", rc);
    }
}

/* ------------------------------------------------------------ vacuum_sea */
static void test_vacuum_sea(void) {
    printf("[vacuum_sea]\n");
    CHECK(VS_MPS_BYTES == 8192u, "mps pool exactly 8 KiB");
    vs_sea_t sea;
    /* Bell */
    vs_init(&sea, 2);
    CHECK(vs_apply_h(&sea, 0) == VS_OK, "apply H");
    CHECK(vs_apply_cnot(&sea, 0, 1) == VS_OK, "apply CNOT");
    CHECK(vs_expect_zz(&sea, 0, 1) > 30000, "bell zz=+1");
    CHECK(iabs32(vs_expect_z(&sea, 0)) < 2000, "bell z0=0");
    uint32_t p[2];
    vs_marginal(&sea, 0, p);
    CHECK(p[0] > 15000u && p[0] < 17500u && p[1] > 15000u, "bell marginals 1/2");
    /* |10> -> CNOT -> |11> */
    vs_init(&sea, 2);
    vs_apply_x(&sea, 0);
    vs_apply_cnot(&sea, 0, 1);
    CHECK(vs_expect_z(&sea, 0) < -30000 && vs_expect_z(&sea, 1) < -30000,
          "|10> CNOT -> |11>");
    /* GHZ-8 through non-adjacent CNOTs (swap chains) */
    vs_init(&sea, 8);
    vs_apply_h(&sea, 0);
    for (uint32_t i = 1; i < 8u; i++) vs_apply_cnot(&sea, 0, i);
    CHECK(vs_expect_zz(&sea, 0, 7) > 30000, "ghz8 zz(0,7)=+1");
    CHECK(iabs32(vs_expect_z(&sea, 0)) < 2000, "ghz8 z0=0");
    vs_sea_sync(&sea);
    /* X0 + CNOT(0,3) on 4 qubits */
    vs_init(&sea, 4);
    vs_apply_x(&sea, 0);
    vs_apply_cnot(&sea, 0, 3);
    CHECK(vs_expect_z(&sea, 3) < -30000, "swap-cnot z3=-1");
    CHECK(vs_expect_zz(&sea, 0, 3) > 30000, "swap-cnot zz03=+1");
    /* CZ on |++>: z0=z1=zz=0 */
    vs_init(&sea, 2);
    vs_apply_h(&sea, 0); vs_apply_h(&sea, 1);
    vs_apply_cz(&sea, 0, 1);
    CHECK(iabs32(vs_expect_z(&sea, 0)) < 2000 && iabs32(vs_expect_z(&sea, 1)) < 2000,
          "cz z0=z1=0");
    CHECK(iabs32(vs_expect_zz(&sea, 0, 1)) < 2000, "cz zz=0");
    /* Ry(60deg): p1 = sin^2(30) = 1/4 */
    vs_init(&sea, 1);
    {
        uint16_t half = (uint16_t)(65536u / 12u);
        vs_apply_ry(&sea, 0, vs_cos_q15(half), vs_sin_q15(half));
        vs_marginal(&sea, 0, p);
        CHECK(p[1] > 7800u && p[1] < 8600u, "ry60 p1=1/4");
    }
    /* 128-qubit sea smoke: Bell across the whole register */
    vs_init(&sea, 128);
    vs_apply_h(&sea, 0);
    vs_apply_cnot(&sea, 0, 127);
    CHECK(vs_expect_zz(&sea, 0, 127) > 29000, "128q zz(0,127)=+1");
    CHECK(sea.bond[127] == 2u, "128q bond[127]==2");
    /* sin/cos anchors */
    CHECK(iabs32(vs_sin_q15(16384) - 32767) < 20, "sin(90deg)=1");
    CHECK(iabs32(vs_cos_q15(0) - 32767) < 20, "cos(0)=1");
    CHECK(iabs32(vs_sin_q15(0)) < 20, "sin(0)=0");
    CHECK(iabs32(vs_cos_q15(32768) + 32767) < 20, "cos(180deg)=-1");
    CHECK(iabs32(vs_sin_q15(8192) - 23170) < 40, "sin(45deg)");
    /* ZX layer */
    {
        vs_zx_t zx;
        static const vs_zx_op_t hh[] = {
            {VS_G_H, 0, 0, 0}, {VS_G_H, 0, 0, 0},
        };
        vs_zx_init(&zx, 1);
        CHECK(vs_zx_build(&zx, hh, 2) == VS_OK, "zx build HH");
        CHECK(zx.nodes_before == 3u, "zx HH nodes before=3");
        CHECK(vs_zx_simplify(&zx) == 1u, "zx HH cancels to 1");
        CHECK(zx.n_hcancel == 1u, "zx h-cancel counted");
    }
    {
        vs_zx_t zx;
        static const vs_zx_op_t cc[] = {
            {VS_G_CNOT, 0, 1, 0}, {VS_G_CNOT, 0, 1, 0},
        };
        vs_zx_init(&zx, 2);
        CHECK(vs_zx_build(&zx, cc, 2) == VS_OK, "zx build CNOT CNOT");
        CHECK(zx.nodes_before == 6u, "zx cn2 nodes before=6");
        uint32_t after = vs_zx_simplify(&zx);
        CHECK(after == 3u, "zx cn2 fuses to 3");
        CHECK(zx.n_fuse >= 3u, "zx fusions counted");
    }
    {
        /* Rz phases add under fusion */
        vs_zx_t zx;
        static const vs_zx_op_t rz[] = {
            {VS_G_RZ, 0, 0, 16384}, {VS_G_RZ, 0, 0, 16384},
            {VS_G_H, 0, 0, 0}, {VS_G_H, 0, 0, 0},
        };
        vs_zx_init(&zx, 1);
        CHECK(vs_zx_build(&zx, rz, 4) == VS_OK, "zx build RZ RZ H H");
        uint32_t after = vs_zx_simplify(&zx);
        CHECK(after == 1u, "zx rz+hh -> 1 spider");
        CHECK(zx.node[zx.head[0]].phase == 32768u, "zx phase adds to pi");
    }
}

/* ------------------------------------------------------------ hyper_space */
static int32_t cga_max_abs(const hs_cga_t *m) {
    int32_t mx = 0;
    for (int i = 0; i < 32; i++) { int32_t v = m->c[i] < 0 ? -m->c[i] : m->c[i]; if (v > mx) mx = v; }
    return mx;
}

static void test_hyper_space(void) {
    printf("[hyper_space]\n");
    int sign = 0;
    uint32_t idx = 0;
    hs_oct_basis_mul(1, 2, &sign, &idx);
    CHECK(sign == 1 && idx == 4u, "e1*e2=+e4");
    hs_oct_basis_mul(2, 1, &sign, &idx);
    CHECK(sign == -1 && idx == 4u, "e2*e1=-e4");
    hs_oct_basis_mul(4, 4, &sign, &idx);
    CHECK(sign == -1 && idx == 0u, "e4*e4=-1");
    hs_oct_basis_mul(1, 4, &sign, &idx);
    CHECK(sign == -1 && idx == 2u, "e1*e4=-e2");
    hs_oct_basis_mul(0, 7, &sign, &idx);
    CHECK(sign == 1 && idx == 7u, "1*e7=e7");
    /* norm multiplicativity on deterministic pseudo-random vectors */
    {
        uint64_t st = 0xabcdef1234567ull;
        for (int trial = 0; trial < 8; trial++) {
            hs_oct_t a, b, c;
            for (int i = 0; i < 8; i++) {
                a.v[i] = (int32_t)(t_splitmix(&st) % 200001u) - 100000;
                b.v[i] = (int32_t)(t_splitmix(&st) % 200001u) - 100000;
            }
            hs_oct_mul(&a, &b, &c);
            __int128 lhs = (__int128)hs_oct_norm_sq(&c) * HS_Q16_ONE * HS_Q16_ONE;
            __int128 rhs = (__int128)hs_oct_norm_sq(&a) * hs_oct_norm_sq(&b);
            __int128 diff = lhs > rhs ? lhs - rhs : rhs - lhs;
            CHECK(diff * 50 < rhs, "octonion |ab|=|a||b| (2%)");
        }
    }
    /* inverse: a * a^-1 = 1 */
    {
        hs_oct_t a, ai, prod;
        int32_t v[8] = {3 * 16384, 16384, 2 * 16384, 0, 16384, 0, 0, 16384};
        hs_oct_set(&a, v);
        hs_oct_t an;
        hs_oct_normalize(&a, &an);
        CHECK(hs_oct_inv(&an, &ai) == HS_OK, "oct inv exists");
        hs_oct_mul(&an, &ai, &prod);
        CHECK(iabs32(prod.v[0] - HS_Q16_ONE) < 3000, "a*a^-1 scalar=1");
        int ok = 1;
        for (int i = 1; i < 8; i++) if (iabs32(prod.v[i]) > 3000) ok = 0;
        CHECK(ok, "a*a^-1 imag=0");
        hs_oct_t z;
        hs_oct_zero(&z);
        CHECK(hs_oct_inv(&z, &ai) == HS_E_ARG, "inv(0) rejected");
    }
    /* quaternion rotation: 90 deg about z */
    {
        hs_quat_t q;
        q.w = 46341; q.x = 0; q.y = 0; q.z = 46341;
        int32_t in[3] = {HS_Q16_ONE, 0, 0};
        int32_t outv[3] = {0, 0, 0};
        hs_quat_rotate_point(&q, in, outv);
        CHECK(iabs32(outv[0]) < 2000 && outv[1] > 60000 && iabs32(outv[2]) < 2000,
              "quat x->y");
    }
    /* CGA: null points, sphere incidence, meet, motor */
    {
        hs_cga_t p1, p2, p3, p4;
        hs_cga_point(HS_Q16_ONE, 0, 0, &p1);
        hs_cga_point(0, HS_Q16_ONE, 0, &p2);
        hs_cga_point(-HS_Q16_ONE, 0, 0, &p3);
        hs_cga_point(0, 0, HS_Q16_ONE, &p4);
        CHECK(iabs32(hs_cga_inner(&p1, &p1)) < 500, "point(1,0,0) null");
        hs_cga_t pd;
        hs_cga_point(HS_Q16_ONE, HS_Q16_ONE, HS_Q16_ONE, &pd);
        CHECK(iabs32(hs_cga_inner(&pd, &pd)) < 500, "point(1,1,1) null");
        /* centre sphere */
        int32_t ctr[3] = {0, 0, 0};
        hs_cga_t sc;
        hs_cga_sphere_center(ctr, HS_Q16_ONE, &sc);
        CHECK(iabs32(hs_cga_inner(&p1, &sc)) < 500, "p1 on unit sphere");
        hs_cga_t pfar;
        hs_cga_point(2 * HS_Q16_ONE, 0, 0, &pfar);
        CHECK(iabs32(hs_cga_inner(&pfar, &sc)) > 10000, "far point off sphere");
        /* sphere from 4 points: wedge incidence exact */
        hs_cga_t sph, w;
        hs_cga_sphere_points(&p1, &p2, &p3, &p4, &sph);
        CHECK(cga_max_abs(&sph) > 0, "sphere blade nonzero");
        hs_cga_wedge(&p1, &sph, &w);
        CHECK(cga_max_abs(&w) == 0, "p1 on points-sphere (exact)");
        hs_cga_wedge(&p3, &sph, &w);
        CHECK(cga_max_abs(&w) == 0, "p3 on points-sphere (exact)");
        /* meet of two intersecting spheres */
        hs_cga_t sv1, sv2, sb1, sb2, circ;
        int32_t c2v[3] = {0, 0, 49152};
        hs_cga_sphere_center(ctr, HS_Q16_ONE, &sv1);
        hs_cga_sphere_center(c2v, 81920, &sv2);
        hs_cga_dual(&sv1, &sb1);
        hs_cga_dual(&sv2, &sb2);
        hs_cga_meet(&sb1, &sb2, &circ);
        CHECK(cga_max_abs(&circ) > 0, "meet circle nonzero");
        hs_cga_wedge(&p1, &circ, &w);
        CHECK(cga_max_abs(&w) == 0, "p1 on meet circle (exact)");
        hs_cga_wedge(&p2, &circ, &w);
        CHECK(cga_max_abs(&w) == 0, "p2 on meet circle (exact)");
        hs_cga_wedge(&p4, &circ, &w);
        CHECK(cga_max_abs(&w) > 0, "p4 off meet circle");
        /* motor rotation e1 -> e2 */
        hs_cga_t pr;
        int32_t xyz[3] = {0, 0, 0};
        hs_cga_rotate_point(&p1, 0, 1, (uint16_t)(65536u / 4u), &pr);
        hs_cga_point_coords(&pr, xyz);
        CHECK(iabs32(xyz[0]) < 3000 && xyz[1] > 60000 && iabs32(xyz[2]) < 3000,
              "motor e1->e2");
        /* rotated point stays null */
        CHECK(iabs32(hs_cga_inner(&pr, &pr)) < 1000, "rotated point null");
    }
    /* HDC-2048 NUM-8 */
    {
        hs_hv_t h0, h1, h7, h200, h255;
        hs_hdc_encode_num8(0, &h0);
        hs_hdc_encode_num8(1, &h1);
        hs_hdc_encode_num8(7, &h7);
        hs_hdc_encode_num8(200, &h200);
        hs_hdc_encode_num8(255, &h255);
        CHECK(hs_hdc_hamming(&h0, &h1) == 8u, "hdc slope 8/level");
        CHECK(hs_hdc_hamming(&h0, &h7) == 56u, "hdc ham(0,7)=56");
        CHECK(hs_hdc_hamming(&h0, &h255) == 2040u, "hdc ham(0,255)=2040");
        CHECK(hs_hdc_decode_num8(&h200) == 200u, "hdc decode 200");
        CHECK(hs_hdc_decode_num8(&h0) == 0u, "hdc decode 0");
        CHECK(hs_hdc_decode_num8(&h255) == 255u, "hdc decode 255");
        hs_hv_t bound, unbound, bundled;
        hs_hdc_bind(&h200, &h1, &bound);
        hs_hdc_bind(&bound, &h1, &unbound);
        CHECK(hs_hdc_hamming(&unbound, &h200) == 0u, "hdc bind/unbind");
        /* Bundle of two close levels must stay close to both ingredients
         * and far from an unrelated level (majority bundle property). */
        hs_hv_t h16, h128;
        hs_hdc_encode_num8(16, &h16);
        hs_hdc_encode_num8(128, &h128);
        hs_hdc_bundle2(&h0, &h16, &bundled);
        CHECK(hs_hdc_hamming(&bundled, &h0) + 200u < hs_hdc_hamming(&bundled, &h128),
              "hdc bundle recalls component");
        CHECK(hs_hdc_hamming(&bundled, &h16) + 200u < hs_hdc_hamming(&bundled, &h128),
              "hdc bundle recalls second component");
        hs_hv_t rot, back;
        hs_hdc_permute(&h200, 100, &rot);
        hs_hdc_permute(&rot, 2048u - 100u, &back);
        CHECK(hs_hdc_hamming(&back, &h200) == 0u, "hdc permute inverse");
        CHECK(hs_hdc_similarity_q15(&h200, &h200) == 32767, "hdc sim self=1");
    }
}

/* ------------------------------------------------------------ world_tree */
static wt_tree_t g_wt;

static void test_world_tree(void) {
    printf("[world_tree]\n");
    wt_init(&g_wt);
    uint32_t alpha = 0, beta = 0, n1 = 0, n2 = 0, n3 = 0;
    CHECK(wt_world_create(&g_wt, "alpha", (const uint8_t *)"genesis", 7, &alpha) == WT_OK,
          "wt create");
    CHECK(wt_world_advance(&g_wt, alpha, (const uint8_t *)"ember", 5, WT_NONE, &n1) == WT_OK,
          "wt advance 1");
    CHECK(wt_world_advance(&g_wt, alpha, (const uint8_t *)"river", 5, WT_NONE, &n2) == WT_OK,
          "wt advance 2");
    CHECK(g_wt.nodes[n2].depth == 2u, "wt depth chain");
    CHECK(wt_fork(&g_wt, alpha, "beta", &beta) == WT_OK, "wt fork O(1)");
    CHECK(g_wt.worlds[beta].head == g_wt.worlds[alpha].head, "fork shares head");
    CHECK(wt_reachable_count(&g_wt, g_wt.worlds[beta].head) == 3u, "reachable=3");
    CHECK(wt_contains(&g_wt, g_wt.worlds[alpha].head, 0u) == 1, "contains root");
    /* merge: beta advances merging alpha's head as second parent */
    CHECK(wt_world_advance(&g_wt, beta, (const uint8_t *)"storm", 5,
                           g_wt.worlds[alpha].head, &n3) == WT_OK, "wt merge advance");
    CHECK(wt_contains(&g_wt, n3, n2) == 1, "merge reaches both parents");
    /* CoW: old node digest intact after update */
    uint8_t before[32];
    memcpy(before, g_wt.nodes[0].digest, 32);
    uint32_t cow = 0;
    CHECK(wt_cow_update(&g_wt, 0, (const uint8_t *)"genesis-II", 10, &cow) == WT_OK,
          "wt cow update");
    CHECK(memcmp(before, g_wt.nodes[0].digest, 32) == 0, "cow leaves old node intact");
    CHECK(memcmp(g_wt.nodes[cow].digest, before, 32) != 0, "cow new digest differs");
    /* Propagate root change inside alpha */
    uint32_t updated = 0;
    uint32_t alpha_head_before = g_wt.worlds[alpha].head;
    CHECK(wt_propagate(&g_wt, alpha, 0, (const uint8_t *)"genesis-II", 10, &updated) == WT_OK,
          "wt propagate");
    CHECK(updated == 4u, "propagate rebuilds cone of 4 (root+ember+river+storm)");
    CHECK(wt_verify_all(&g_wt) == 0u, "wt verify after propagate");
    /* persistence: new alpha head does NOT reach the old root */
    CHECK(wt_contains(&g_wt, g_wt.worlds[alpha].head, 0u) == 0,
          "new head detached from old root");
    {
        /* walk parents from the new head to its (new) root */
        uint32_t cur = g_wt.worlds[alpha].head;
        while (g_wt.nodes[cur].parent_a != WT_NONE) cur = g_wt.nodes[cur].parent_a;
        CHECK(cur != 0u && g_wt.nodes[cur].parent_b == WT_NONE,
              "new head reaches a fresh root");
        uint8_t expect_pd[32];
        sha3_256((const uint8_t *)"genesis-II", 10, expect_pd);
        CHECK(memcmp(g_wt.nodes[cur].payload_digest, expect_pd, 32) == 0,
              "fresh root carries new payload");
    }
    /* beta untouched by alpha's propagate */
    CHECK(g_wt.worlds[beta].head == n3, "beta head untouched");
    CHECK(wt_contains(&g_wt, g_wt.worlds[beta].head, 0u) == 1, "beta keeps old root");
    (void)alpha_head_before;
    /* tamper detection */
    uint8_t saved = g_wt.nodes[1].digest[0];
    g_wt.nodes[1].digest[0] ^= 0xffu;
    CHECK(wt_verify_all(&g_wt) >= 1u, "tamper detected by verify");
    g_wt.nodes[1].digest[0] = saved;
    CHECK(wt_verify_all(&g_wt) == 0u, "verify clean after restore");
    /* nearest fingerprint */
    uint32_t near_id = 0, near_ham = 999;
    CHECK(wt_nearest(&g_wt, (const uint8_t *)"genesis-II", 10, &near_id, &near_ham) == WT_OK,
          "wt nearest");
    CHECK(near_ham == 0u, "nearest exact payload ham=0");
    /* lenses */
    wt_record_t ra = {{10, 20, 30, 40}};
    wt_record_t rb = {{99, 88, 77, 66}};
    wt_lens_t lens;
    lens.field_mask = 0x5u;
    CHECK(wt_lens_check_laws(&lens, &ra, &rb) == 7u, "lens laws all hold (0x5)");
    lens.field_mask = 0xfu;
    CHECK(wt_lens_check_laws(&lens, &ra, &rb) == 7u, "lens laws all hold (0xf)");
    lens.field_mask = 0u;
    CHECK(wt_lens_check_laws(&lens, &ra, &rb) == 7u, "lens laws all hold (0x0)");
    /* get/put concrete */
    wt_record_t view, merged;
    lens.field_mask = 0x2u;   /* field 1 only */
    wt_lens_get(&lens, &ra, &view);
    CHECK(view.f[0] == 0 && view.f[1] == 20 && view.f[2] == 0 && view.f[3] == 0,
          "lens get projects");
    wt_record_t vb = {{1, 2, 3, 4}};
    wt_lens_put(&lens, &vb, &ra, &merged);
    CHECK(merged.f[0] == 10 && merged.f[1] == 2 && merged.f[2] == 30 && merged.f[3] == 40,
          "lens put merges");
}

/* --------------------------------------------------------- causal_weaver */
static uint64_t zero_clock(void *ctx) {
    (void)ctx;
    return 0;
}

static void test_causal_weaver(void) {
    printf("[causal_weaver]\n");
    cw_engine_t e;
    cw_init(&e, 6);
    uint32_t c01[2] = {0, 1};
    int e0 = cw_add(&e, 100, CW_EV_SET, 0, 10, 0, -1, -1, NULL, 0);
    int e1 = cw_add(&e, 100, CW_EV_SET, 1, 3, 0, -1, -1, NULL, 0);
    int e2 = cw_add(&e, 101, CW_EV_COMPUTE, 2, 0, CW_OP_ADD, 0, 1, c01, 2);
    uint32_t ce2[1] = {(uint32_t)e2};
    int e3 = cw_add(&e, 102, CW_EV_COMPUTE, 3, 0, CW_OP_MUL, 2, 1, ce2, 1);
    int e4 = cw_add(&e, 103, CW_EV_SET, 4, 7, 0, -1, -1, NULL, 0);
    uint32_t c34[2] = {(uint32_t)e3, (uint32_t)e4};
    int e5 = cw_add(&e, 104, CW_EV_COMPUTE, 5, 0, CW_OP_ADD, 3, 4, c34, 2);
    CHECK(e0 == 0 && e1 == 1 && e2 == 2 && e3 == 3 && e4 == 4 && e5 == 5, "cw indexes");
    CHECK(cw_check_causality(&e) == 0u, "cw causality clean");
    int64_t st[CW_MAX_VARS];
    cw_state_now(&e, st);
    CHECK(st[0] == 10 && st[1] == 3 && st[2] == 13 && st[3] == 39 && st[4] == 7 && st[5] == 46,
          "cw state_now exact");
    /* bi-temporal: as of valid=100 the compute (valid 101) has not happened */
    cw_state_at(&e, 100, UINT64_MAX, st);
    CHECK(st[0] == 10 && st[2] == 0 && st[5] == 0, "cw valid-time view");
    /* as of tx of e1: e2 not yet transacted */
    cw_state_at(&e, UINT64_MAX, e.events[1].tx_time, st);
    CHECK(st[0] == 10 && st[1] == 3 && st[2] == 0, "cw tx-time view");
    /* what-if */
    uint32_t recomp = 0;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    CHECK(cw_whatif(&e, 0, 20, st, &recomp) == CW_OK, "whatif rc");
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0
              + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("  whatif wall time: %.3f ms (recomputed=%u)\n", ms, recomp);
    CHECK(st[2] == 23 && st[3] == 69 && st[5] == 76, "whatif values exact");
    CHECK(recomp == 3u, "whatif recomputes only cone (3)");
    CHECK(ms < 5.0, "whatif < 5ms (target 1ms)");
    /* do-calculus */
    CHECK(cw_do(&e, 1, 5, st, &recomp) == CW_OK, "do rc");
    CHECK(st[2] == 15 && st[3] == 75 && st[5] == 82, "do values exact");
    /* future cause rejected */
    uint32_t fut[1] = {99u};
    CHECK(cw_add(&e, 200, CW_EV_SET, 0, 1, 0, -1, -1, fut, 1) == CW_E_CAUSE,
          "future cause rejected");
    /* dead clock provider: logical fallback keeps tx strictly monotone */
    {
        cw_engine_t e2x;
        cw_init(&e2x, 2);
        cw_set_clock(&e2x, zero_clock, NULL);
        cw_add(&e2x, 1, CW_EV_SET, 0, 1, 0, -1, -1, NULL, 0);
        cw_add(&e2x, 2, CW_EV_SET, 1, 2, 0, -1, -1, NULL, 0);
        CHECK(e2x.events[1].tx_time > e2x.events[0].tx_time, "fallback monotone");
        CHECK(e2x.phys_fallbacks >= 2u, "fallback counted");
    }
    /* Property test: what-if == brute-force replay on a generated DAG. */
    {
        cw_engine_t g;
        cw_init(&g, 8);
        uint64_t rs = 0x777ull;
        int32_t set_idx[64];
        uint32_t n_sets = 0;
        for (int i = 0; i < 48; i++) {
            uint8_t var = (uint8_t)(i % 8);
            int kind = i % 3;
            if (kind == 0) {
                int id = cw_add(&g, (uint64_t)(100 + i), CW_EV_SET, var,
                                (int64_t)(t_splitmix(&rs) % 21u) - 10, 0, -1, -1, NULL, 0);
                if (id >= 0 && n_sets < 64u) set_idx[n_sets++] = id;
            } else if (kind == 1) {
                cw_add(&g, (uint64_t)(100 + i), CW_EV_ADD, var,
                       (int64_t)(t_splitmix(&rs) % 7u) - 3, 0, -1, -1, NULL, 0);
            } else {
                uint32_t cause = (uint32_t)(i - 1);
                cw_add(&g, (uint64_t)(100 + i), CW_EV_COMPUTE, var, 0,
                       (uint8_t)(i % 5), (int8_t)((i - 1) % 8),
                       (int8_t)((i + 2) % 8), &cause, 1);
            }
        }
        CHECK(cw_check_causality(&g) == 0u, "generated DAG causality");
        int all_ok = 1;
        for (uint32_t s = 0; s < n_sets; s++) {
            int64_t hyp[CW_MAX_VARS], brute[CW_MAX_VARS];
            uint32_t rcnt = 0;
            if (cw_whatif(&g, (uint32_t)set_idx[s], 1000 + (int64_t)s, hyp, &rcnt) != CW_OK) {
                all_ok = 0;
                break;
            }
            cw_engine_t clone = g;
            clone.events[set_idx[s]].value = 1000 + (int64_t)s;
            cw_state_now(&clone, brute);
            if (memcmp(hyp, brute, sizeof(hyp)) != 0) all_ok = 0;
        }
        CHECK(all_ok, "whatif == brute force on generated DAG (all SETs)");
    }
}

/* ------------------------------------------------------- multiverse_law */
static const char *LAW_DEMO =
    "world Alpha {\n"
    "  var energy : [0, 1000]\n"
    "  var temp : [200, 400]\n"
    "  var pressure : [0, 900]\n"
    "  @require energy <= 800\n"
    "  @require temp >= energy\n"
    "  @require temp <= 380\n"
    "  @require_once pressure <= 850\n"
    "  @ensure temp <= energy + 600\n"
    "}\n";

static void test_multiverse_law(void) {
    printf("[multiverse_law]\n");
    ml_world_t w;
    size_t off = 0;
    CHECK(ml_parse_world(LAW_DEMO, &w, &off) == ML_PARSE_OK, "ml parse demo");
    CHECK(w.n_vars == 3u && w.n_rules == 5u, "ml shape");
    ml_verdict_t v = ml_verify_world(&w);
    CHECK(v.require_sat == 1, "ml require SAT");
    CHECK(v.ensure_ok == 1 && v.n_ensure_failed == 0, "ml ensure entailed (dual)");
    /* digest stable + sensitive */
    uint8_t d1[32];
    ml_world_digest(&w, d1);
    CHECK(memcmp(d1, w.law_digest, 32) == 0, "ml digest canonical");
    /* parse errors */
    ml_world_t tmp;
    CHECK(ml_parse_world("world X { var a : [0, 1] @require b <= 2 }", &tmp, &off) == ML_PARSE_VAR,
          "parse unknown var");
    CHECK(ml_parse_world("world X { var a : [0, 1] var a : [0, 2] }", &tmp, &off) == ML_PARSE_VAR,
          "parse duplicate var");
    CHECK(ml_parse_world("world X { var a : [0, 1] ", &tmp, &off) == ML_PARSE_SYNTAX,
          "parse unterminated");
    CHECK(ml_parse_world("world X { var a : [5, 1] }", &tmp, &off) == ML_PARSE_SYNTAX,
          "parse empty bound");
    CHECK(ml_parse_world("nonsense", &tmp, &off) == ML_PARSE_SYNTAX, "parse garbage");
    /* inconsistent requires */
    {
        ml_world_t iw;
        const char *txt =
            "world Bad { var x : [0, 1000] @require x <= 100 @require x >= 500 }";
        CHECK(ml_parse_world(txt, &iw, NULL) == ML_PARSE_OK, "parse bad world");
        CHECK(ml_check_require(&iw) == 0, "inconsistent require UNSAT");
        int64_t prop[1] = {50};
        int32_t sc = 0;
        CHECK(ml_gate(&iw, prop, 32767, &sc) == ML_GATE_DENY_INCONSISTENT,
              "gate denies inconsistent world");
    }
    /* unentailed ensure */
    {
        ml_world_t uw;
        const char *txt =
            "world Weak { var x : [0, 1000] var y : [200, 380] "
            "@require y <= 380 @ensure y <= x + 10 }";
        CHECK(ml_parse_world(txt, &uw, NULL) == ML_PARSE_OK, "parse weak world");
        ml_verdict_t uv = ml_verify_world(&uw);
        CHECK(uv.require_sat == 1 && uv.ensure_ok == 0 && uv.n_ensure_failed >= 1,
              "unentailed ensure withheld");
    }
    /* strict ops convert correctly: x < 5 with x >= 5 in bounds+require -> UNSAT */
    {
        ml_world_t sw;
        const char *txt =
            "world Strict { var x : [0, 100] @require x < 5 @require x >= 5 }";
        CHECK(ml_parse_world(txt, &sw, NULL) == ML_PARSE_OK, "parse strict");
        CHECK(ml_check_require(&sw) == 0, "strict conversion UNSAT");
    }
    /* equality ensure entailed by equality require */
    {
        ml_world_t ew;
        const char *txt =
            "world Eq { var x : [0, 100] var y : [0, 100] "
            "@require x == y @ensure x <= y @ensure y <= x }";
        CHECK(ml_parse_world(txt, &ew, NULL) == ML_PARSE_OK, "parse eq world");
        ml_verdict_t ev2 = ml_verify_world(&ew);
        CHECK(ev2.require_sat == 1 && ev2.ensure_ok == 1, "eq ensure entailed");
    }
    /* risk score exactness on a 1-var toy */
    {
        ml_world_t tw;
        const char *txt = "world T { var x : [0, 10] @require x <= 5 }";
        CHECK(ml_parse_world(txt, &tw, NULL) == ML_PARSE_OK, "parse toy");
        int64_t pgood[1] = {5};
        int64_t pbad[1] = {7};
        uint32_t viol = 99;
        CHECK(ml_risk_score(&tw, pgood, &viol) == 0 && viol == 0u, "risk good = 0");
        CHECK(ml_risk_score(&tw, pbad, &viol) == 16383 && viol == 1u, "risk bad = 1/2");
    }
    /* CRC conformal quantile exactness */
    {
        int32_t scores[16];
        for (int i = 0; i < 16; i++) scores[i] = (i % 5) * 2000;
        /* alpha~0.01: k=ceil(17*32440/32767)=17 -> clamp 16 -> max 8000 */
        CHECK(ml_crc_calibrate(scores, 16, 327) == 8000, "crc alpha .01 -> max");
        /* alpha=0.5: k=9 -> 9th smallest = 4000 */
        CHECK(ml_crc_calibrate(scores, 16, 16384) == 4000, "crc alpha .5 -> median-ish");
        /* alpha=0: k=17 -> clamp 16 -> max */
        CHECK(ml_crc_calibrate(scores, 16, 0) == 8000, "crc alpha 0 -> max");
    }
    /* gate allow/deny-risk on demo world */
    {
        int64_t good[3] = {300, 350, 700};
        int64_t bad[3] = {950, 100, 950};
        int32_t sc = -1;
        CHECK(ml_gate(&w, good, 8000, &sc) == ML_GATE_ALLOW && sc == 0,
              "gate allows good proposal");
        CHECK(ml_gate(&w, bad, 8000, &sc) == ML_GATE_DENY_RISK,
              "gate denies risky proposal");
    }
    /* trace semantics: require every tick, require_once somewhere */
    {
        int64_t ok_ticks[6] = {300, 350, 700, 250, 380, 840};
        int64_t bad_ticks[6] = {300, 350, 900, 250, 380, 900};   /* once never holds (900>850) */
        int64_t bad2[6] = {300, 350, 700, 900, 380, 840};        /* energy<=800 violated tick2 */
        CHECK(ml_check_trace(&w, ok_ticks, 2) == 1, "trace ok");
        CHECK(ml_check_trace(&w, bad_ticks, 2) == 0, "trace once-rule enforced");
        CHECK(ml_check_trace(&w, bad2, 2) == 0, "trace always-rule enforced");
    }
    /* GWP-1.0 roundtrip + binding + tamper */
    {
        uint8_t seed_in[24], seedmat[64];
        memcpy(seed_in, "multiverse-law-demo-seed", 24);
        shake256(seed_in, sizeof(seed_in), seedmat, sizeof(seedmat));
        slh_pk_t pk; slh_sk_t sk;
        slh_keygen(seedmat, &pk, &sk);
        uint8_t pkt[128];
        size_t plen = ml_gwp_encode(&w, (const uint8_t *)"hello-world", 11, 7,
                                    pkt, sizeof(pkt));
        CHECK(plen == ML_GWP_HDR_BYTES + 11u, "gwp len");
        CHECK(ml_gwp_check_header(&w, pkt, plen) == 0, "gwp header binds law");
        slh_sig_t sig;
        CHECK(ml_gwp_sign(&sk, pkt, plen, &sig) == 0, "gwp sign");
        CHECK(ml_gwp_verify(&pk, pkt, plen, &sig) == 1, "gwp verify (1=valid)");
        uint8_t tampered[128];
        memcpy(tampered, pkt, plen);
        tampered[55] ^= 0xffu;
        CHECK(ml_gwp_verify(&pk, tampered, plen, &sig) == 0, "gwp tamper invalid");
        /* header binding to a DIFFERENT world must fail */
        ml_world_t other;
        const char *otxt = "world Beta { var x : [0, 10] @require x <= 5 }";
        CHECK(ml_parse_world(otxt, &other, NULL) == ML_PARSE_OK, "parse other world");
        CHECK(ml_gwp_check_header(&other, pkt, plen) != 0, "gwp header law-bound");
    }
}

int main(void) {
    test_q_entropy();
    test_vacuum_sea();
    test_hyper_space();
    test_world_tree();
    test_causal_weaver();
    test_multiverse_law();
    printf("V12-CORE checks=%d failures=%d\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
