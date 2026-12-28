/*
 * ViNext v12.0 — vinext_v12_tool: CLI front-end for the six Omega cores.
 *
 *   qdice           [--sides N] [--count K] [--seed48 HEX96]
 *                   Physical-jitter dice with NIST health gate, SHAKE-256
 *                   conditioning, anti-reroll hash chain and an
 *                   SLH-DSA-SHAKE-128f signed VNM1 receipt. Fail-closed:
 *                   a frozen/ cloned clock yields QE_E_FROZEN and exit 3.
 *   vacuum-sea      ZX bitset rewriting + fixed-point MPS observables.
 *   hyper-space     Octonion / CGA / HDC-2048 NUM-8 integer demos.
 *   world-tree      Persistent CoW Merkle-HDC world branching demo.
 *   causal-weaver   Bi-temporal what-if / do-calculus demo.
 *   multiverse-law  [file.vn]  World-law parse, dual-theory verify,
 *                   CRC gate and GWP-1.0 signed packet self-check.
 *   selftest        Compact cross-module assertion run (exit != 0 on fail).
 *
 * Every demo prints machine-readable KEY=VALUE lines prefixed with the
 * tool tag so the MCP server and the node test-suite can consume them.
 */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../security/q_entropy.h"
#include "../security/security.h"
#include "vacuum_sea.h"
#include "hyper_space.h"
#include "world_tree.h"
#include "causal_weaver.h"
#include "multiverse_law.h"

static void hex_encode(const uint8_t *in, size_t len, char *out) {
    static const char digs[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[2 * i] = digs[in[i] >> 4];
        out[2 * i + 1] = digs[in[i] & 15u];
    }
    out[2 * len] = '\0';
}

static int hex_decode(const char *hex, uint8_t *out, size_t out_len) {
    if (strlen(hex) != out_len * 2u) return -1;
    for (size_t i = 0; i < out_len; i++) {
        unsigned v = 0;
        for (int k = 0; k < 2; k++) {
            char ch = hex[2 * i + (size_t)k];
            v <<= 4;
            if (ch >= '0' && ch <= '9') v |= (unsigned)(ch - '0');
            else if (ch >= 'a' && ch <= 'f') v |= (unsigned)(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') v |= (unsigned)(ch - 'A' + 10);
            else return -1;
        }
        out[i] = (uint8_t)v;
    }
    return 0;
}

/* Print a Q15 fixed-point value as [-]I.FFF without libm. */
static void print_q15(const char *key, int32_t v) {
    int neg = v < 0;
    int64_t a = neg ? -(int64_t)v : v;
    int64_t ip = a >> 15;
    int64_t fp = ((a & 32767) * 1000) >> 15;
    printf("%s=%s%lld.%03lld\n", key, neg ? "-" : "",
           (long long)ip, (long long)fp);
}

/* ---------------------------------------------------------------- qdice */
static int cmd_qdice(int argc, char **argv) {
    uint32_t sides = 6, count = 1;
    const char *seed_hex = NULL;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--sides") == 0 && i + 1 < argc) sides = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--count") == 0 && i + 1 < argc) count = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--seed48") == 0 && i + 1 < argc) seed_hex = argv[++i];
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("usage: qdice [--sides 2..1000] [--count 1..64] [--seed48 HEX96]\n");
            return 0;
        } else {
            fprintf(stderr, "qdice: unknown argument %s\n", argv[i]);
            return 2;
        }
    }
    if (sides < QE_DICE_MIN || sides > QE_DICE_MAX || count == 0 || count > 64u) {
        fprintf(stderr, "qdice: sides must be 2..1000, count 1..64\n");
        return 2;
    }
    uint32_t faces[64];
    uint8_t digest[32];
    int rc = qe_roll(sides, faces, count, digest);
    if (rc != QE_OK) {
        fprintf(stderr, "qdice: %s (fail-closed, no entropy emitted)\n",
                rc == QE_E_FROZEN ? "QE_E_FROZEN" :
                rc == QE_E_UNSUPPORTED ? "QE_E_UNSUPPORTED" : "QE_E");
        printf("status=FAIL_CLOSED code=%d\n", rc);
        return 3;
    }
    /* Anti-reroll chain over the faces. */
    qe_chain_t ch;
    qe_chain_init(&ch, digest);
    qe_receipt_t receipt;
    memset(&receipt, 0, sizeof(receipt));
    for (uint32_t i = 0; i < count; i++) {
        uint8_t payload[8];
        payload[0] = (uint8_t)(sides & 0xffu);
        payload[1] = (uint8_t)(sides >> 8);
        payload[2] = (uint8_t)faces[i];
        payload[3] = (uint8_t)(faces[i] >> 8);
        payload[4] = (uint8_t)(faces[i] >> 16);
        payload[5] = (uint8_t)(faces[i] >> 24);
        payload[6] = 0; payload[7] = 0;
        uint64_t seq_before = ch.seq;
        qe_chain_append(&ch, payload, sizeof(payload));
        memset(&receipt, 0, sizeof(receipt));
        memcpy(receipt.magic, QE_RECEIPT_MAGIC, 4);
        receipt.seq = seq_before;
        receipt.sides = sides;
        receipt.result = faces[i];
        qe_chain_tip(&ch, receipt.chain_tip);
        memcpy(receipt.entropy_digest, digest, 32);
        printf("face[%u]=%u\n", i, faces[i]);
    }
    /* Signing key: explicit seed, else fresh physical entropy. */
    uint8_t seed48[48];
    uint8_t kdig[32];
    if (seed_hex) {
        if (hex_decode(seed_hex, seed48, sizeof(seed48)) != 0) {
            fprintf(stderr, "qdice: --seed48 must be 96 hex chars\n");
            return 2;
        }
        memcpy(kdig, digest, 32);
    } else {
        rc = qe_seed48(seed48, kdig);
        if (rc != QE_OK) {
            fprintf(stderr, "qdice: key seed derivation %s (fail-closed)\n",
                    rc == QE_E_FROZEN ? "QE_E_FROZEN" : "QE_E_UNSUPPORTED");
            printf("status=FAIL_CLOSED code=%d\n", rc);
            return 3;
        }
    }
    slh_pk_t pk;
    slh_sk_t sk;
    qe_receipt_keygen(seed48, &pk, &sk);
    memset(seed48, 0, sizeof(seed48));
    slh_sig_t sig;
    rc = qe_receipt_sign(&sk, &receipt, &sig);
    if (rc != QE_OK) {
        fprintf(stderr, "qdice: receipt signing failed\n");
        return 4;
    }
    int vrc = qe_receipt_verify(&pk, &receipt, &sig);
    uint8_t sig_dig[32];
    sha3_256(sig.raw, sizeof(sig.raw), sig_dig);
    char hex[256];
    printf("sides=%u count=%u\n", sides, count);
    hex_encode(digest, 32, hex); printf("digest=%s\n", hex);
    hex_encode(receipt.chain_tip, 32, hex); printf("tip=%s\n", hex);
    hex_encode(pk.raw, 32, hex); printf("pk=%s\n", hex);
    printf("receipt_seq=%llu receipt_result=%u\n",
           (unsigned long long)receipt.seq, receipt.result);
    hex_encode(sig_dig, 32, hex); printf("sig_sha3=%s\n", hex);
    printf("verify=%s\n", vrc == QE_OK ? "OK" : "FAIL");
    printf("status=OK\n");
    return vrc == QE_OK ? 0 : 5;
}

/* ------------------------------------------------------------ vacuum-sea */
static vs_sea_t g_sea;
static vs_zx_t g_zx;

static int cmd_vacuum_sea(int argc, char **argv) {
    (void)argc; (void)argv;
    /* Bell pair */
    vs_init(&g_sea, 2);
    vs_apply_h(&g_sea, 0);
    vs_apply_cnot(&g_sea, 0, 1);
    printf("bell_z0_q15=%d\n", vs_expect_z(&g_sea, 0));
    printf("bell_zz_q15=%d\n", vs_expect_zz(&g_sea, 0, 1));
    uint32_t p[2];
    vs_marginal(&g_sea, 0, p);
    printf("bell_p0_q15=%u bell_p1_q15=%u\n", p[0], p[1]);
    /* GHZ-8 */
    vs_init(&g_sea, 8);
    vs_apply_h(&g_sea, 0);
    for (uint32_t i = 1; i < 8u; i++) vs_apply_cnot(&g_sea, 0, i);
    vs_sea_sync(&g_sea);
    printf("ghz8_zz07_q15=%d\n", vs_expect_zz(&g_sea, 0, 7));
    print_q15("ghz8_zz07_dec", vs_expect_zz(&g_sea, 0, 7));
    printf("ghz8_z0_q15=%d\n", vs_expect_z(&g_sea, 0));
    printf("ghz8_sea_popcount=%u\n", vs_sea_popcount(&g_sea));
    printf("ghz8_trunc_events=%u discarded_sigma2=%llu\n",
           g_sea.trunc_events, (unsigned long long)g_sea.discarded_sigma2);
    /* Non-adjacent CNOT (swap chain) */
    vs_init(&g_sea, 4);
    vs_apply_x(&g_sea, 0);
    vs_apply_cnot(&g_sea, 0, 3);
    printf("swapcnot_z3_q15=%d (expect -32767)\n", vs_expect_z(&g_sea, 3));
    printf("swapcnot_zz03_q15=%d (expect 32767: (-1)x(-1))\n", vs_expect_zz(&g_sea, 0, 3));
    /* Ry marginal: rotate by 60 degrees -> p1 = sin^2(30) = 0.25 */
    vs_init(&g_sea, 1);
    {
        uint16_t half = (uint16_t)(65536u / 12u);   /* 30 degrees in turns */
        vs_apply_ry(&g_sea, 0, vs_cos_q15(half), vs_sin_q15(half));
        vs_marginal(&g_sea, 0, p);
        printf("ry60_p1_q15=%u (expect ~8192)\n", p[1]);
    }
    /* ZX layer: HH cancellation + CNOT */
    {
        static const vs_zx_op_t ops[] = {
            {VS_G_H, 0, 0, 0},
            {VS_G_H, 0, 0, 0},
            {VS_G_CNOT, 0, 1, 0},
            {VS_G_H, 1, 0, 0},
            {VS_G_CZ, 0, 1, 0},
        };
        vs_zx_init(&g_zx, 2);
        int rc = vs_zx_build(&g_zx, ops, sizeof(ops) / sizeof(ops[0]));
        uint32_t after = vs_zx_simplify(&g_zx);
        printf("zx_build=%d zx_nodes_before=%u zx_nodes_after=%u fusions=%u hcancel=%u\n",
               rc, g_zx.nodes_before, after, g_zx.n_fuse, g_zx.n_hcancel);
    }
    printf("status=OK\n");
    return 0;
}

/* ------------------------------------------------------------ hyper-space */
static int cmd_hyper_space(int argc, char **argv) {
    (void)argc; (void)argv;
    /* Octonion: (e1 + 2 e2) * e4 = 2 e1 - e2 */
    hs_oct_t a, b, c;
    memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
    a.v[1] = HS_Q16_ONE; a.v[2] = 2 * HS_Q16_ONE;
    b.v[4] = HS_Q16_ONE;
    hs_oct_mul(&a, &b, &c);
    printf("oct_e1=%d oct_e2=%d (expect %d,%d)\n",
           c.v[1], c.v[2], 2 * HS_Q16_ONE, -HS_Q16_ONE);
    printf("oct_normsq_a=%lld oct_normsq_c=%lld (expect equal)\n",
           (long long)hs_oct_norm_sq(&a), (long long)hs_oct_norm_sq(&c));
    /* Quaternion 90 degrees about z maps x -> y */
    {
        hs_quat_t q;
        q.w = 46341; q.x = 0; q.y = 0; q.z = 46341;
        int32_t in[3] = {HS_Q16_ONE, 0, 0};
        int32_t outv[3] = {0, 0, 0};
        hs_quat_rotate_point(&q, in, outv);
        printf("quat_rot=%d,%d,%d (expect 0,%d,0)\n",
               outv[0], outv[1], outv[2], HS_Q16_ONE);
    }
    /* CGA: null point, sphere incidence, meet incidence */
    {
        hs_cga_t p1, p2, p3, p4, sph, meet;
        (void)meet;
        hs_cga_point(HS_Q16_ONE, 0, 0, &p1);
        hs_cga_point(0, HS_Q16_ONE, 0, &p2);
        hs_cga_point(-HS_Q16_ONE, 0, 0, &p3);
        hs_cga_point(0, 0, HS_Q16_ONE, &p4);
        printf("cga_point_inner_self=%d (expect ~0)\n", hs_cga_inner(&p1, &p1));
        hs_cga_t sc;
        int32_t ctr[3] = {0, 0, 0};
        hs_cga_sphere_center(ctr, HS_Q16_ONE, &sc);
        printf("cga_sphere_near=%d (expect ~0)\n", hs_cga_inner(&p1, &sc));
        hs_cga_t pfar;
        hs_cga_point(2 * HS_Q16_ONE, 0, 0, &pfar);
        printf("cga_sphere_far=%d (expect nonzero)\n", hs_cga_inner(&pfar, &sc));
        hs_cga_sphere_points(&p1, &p2, &p3, &p4, &sph);
        hs_cga_wedge(&p1, &sph, &meet);
        int32_t mx = 0;
        for (int i = 0; i < 32; i++) { int32_t v = meet.c[i] < 0 ? -meet.c[i] : meet.c[i]; if (v > mx) mx = v; }
        printf("cga_sphere_incidence_max=%d (expect 0)\n", mx);
        /* Meet of two genuinely intersecting spheres:
         * S1 centre origin r=1; S2 centre (0,0,3/4) r=5/4.
         * Their intersection circle is the unit circle in z=0,
         * so p1 and p2 lie on it and p4=(0,0,1) does not. */
        {
            hs_cga_t sv1, sv2, sb1, sb2, circ, w1;
            int32_t c_one[3] = {0, 0, 0};
            int32_t c_two[3] = {0, 0, 49152};
            hs_cga_sphere_center(c_one, HS_Q16_ONE, &sv1);
            hs_cga_sphere_center(c_two, 81920, &sv2);
            hs_cga_dual(&sv1, &sb1);
            hs_cga_dual(&sv2, &sb2);
            hs_cga_meet(&sb1, &sb2, &circ);
            hs_cga_wedge(&p1, &circ, &w1);
            int32_t mx1 = 0;
            for (int i = 0; i < 32; i++) { int32_t v = w1.c[i] < 0 ? -w1.c[i] : w1.c[i]; if (v > mx1) mx1 = v; }
            printf("cga_meet_incidence_max=%d (expect 0)\n", mx1);
            int32_t circ_nz = 0;
            for (int i = 0; i < 32; i++) if (circ.c[i] != 0) circ_nz = 1;
            printf("cga_meet_nonzero=%d (expect 1)\n", circ_nz);
            hs_cga_wedge(&p4, &circ, &w1);
            int32_t mx2 = 0;
            for (int i = 0; i < 32; i++) { int32_t v = w1.c[i] < 0 ? -w1.c[i] : w1.c[i]; if (v > mx2) mx2 = v; }
            printf("cga_meet_offcircle_max=%d (expect nonzero)\n", mx2);
        }
    }
    /* Motor rotation: rotate point (1,0,0) by 90 degrees about e1^e2 */
    {
        hs_cga_t p, pr;
        int32_t xyz[3];
        hs_cga_point(HS_Q16_ONE, 0, 0, &p);
        hs_cga_rotate_point(&p, 0, 1, (uint16_t)(65536u / 4u), &pr);
        hs_cga_point_coords(&pr, xyz);
        printf("cga_motor_rot=%d,%d,%d (expect ~0,%d,~0)\n",
               xyz[0], xyz[1], xyz[2], HS_Q16_ONE);
    }
    /* HDC-2048 NUM-8 */
    {
        hs_hv_t h0, h1, h200, h255;
        hs_hdc_encode_num8(0, &h0);
        hs_hdc_encode_num8(1, &h1);
        hs_hdc_encode_num8(200, &h200);
        hs_hdc_encode_num8(255, &h255);
        printf("hdc_ham_0_1=%u hdc_ham_0_255=%u decode200=%u\n",
               hs_hdc_hamming(&h0, &h1), hs_hdc_hamming(&h0, &h255),
               hs_hdc_decode_num8(&h200));
        hs_hv_t bound, unbound;
        hs_hdc_bind(&h200, &h1, &bound);
        hs_hdc_bind(&bound, &h1, &unbound);
        printf("hdc_unbind_ham=%u (expect 0)\n", hs_hdc_hamming(&unbound, &h200));
    }
    printf("status=OK\n");
    return 0;
}

/* ------------------------------------------------------------ world-tree */
static wt_tree_t g_tree;

static int cmd_world_tree(int argc, char **argv) {
    (void)argc; (void)argv;
    wt_init(&g_tree);
    uint32_t alpha = 0, beta = 0, node = 0;
    wt_world_create(&g_tree, "alpha", (const uint8_t *)"genesis", 7, &alpha);
    wt_world_advance(&g_tree, alpha, (const uint8_t *)"ember", 5, WT_NONE, &node);
    wt_world_advance(&g_tree, alpha, (const uint8_t *)"river", 5, WT_NONE, &node);
    wt_fork(&g_tree, alpha, "beta", &beta);
    wt_world_advance(&g_tree, beta, (const uint8_t *)"storm", 5, WT_NONE, &node);
    printf("nodes=%u worlds=%u\n", g_tree.n_nodes, g_tree.n_worlds);
    printf("alpha_reachable=%u beta_reachable=%u\n",
           wt_reachable_count(&g_tree, g_tree.worlds[alpha].head),
           wt_reachable_count(&g_tree, g_tree.worlds[beta].head));
    /* CoW update of the root inside alpha, then propagate. */
    uint8_t before[32];
    memcpy(before, g_tree.nodes[0].digest, 32);
    uint32_t updated = 0;
    int rc = wt_propagate(&g_tree, alpha, 0, (const uint8_t *)"genesis-II", 10, &updated);
    printf("propagate_rc=%d updated=%u root_intact=%d verify_bad=%u\n",
           rc, updated, memcmp(before, g_tree.nodes[0].digest, 32) == 0,
           wt_verify_all(&g_tree));
    printf("beta_head_unchanged=%d\n",
           g_tree.worlds[beta].head != g_tree.worlds[alpha].head);
    uint32_t near_id = 0, near_ham = 0;
    wt_nearest(&g_tree, (const uint8_t *)"genesis-II", 10, &near_id, &near_ham);
    printf("nearest_hamming=%u nearest_is_new_root=%d\n", near_ham,
           g_tree.nodes[near_id].parent_a == WT_NONE);
    /* Lens laws */
    wt_lens_t lens;
    lens.field_mask = 0x5u;   /* fields 0 and 2 */
    wt_record_t ra = {{10, 20, 30, 40}};
    wt_record_t rb = {{99, 88, 77, 66}};
    printf("lens_laws_mask=%u (expect 7)\n", wt_lens_check_laws(&lens, &ra, &rb));
    char hex[64];
    hex_encode(g_tree.nodes[g_tree.worlds[alpha].head].digest, 8, hex);
    printf("alpha_head_digest8=%s\n", hex);
    printf("status=OK\n");
    return 0;
}

/* --------------------------------------------------------- causal-weaver */
static cw_engine_t g_cw;

static uint64_t demo_clock(void *ctx) {
    uint64_t *ctr = (uint64_t *)ctx;
    *ctr += 1000u;
    return *ctr + qe_physical_ns() % 997u;
}

static int cmd_causal_weaver(int argc, char **argv) {
    (void)argc; (void)argv;
    cw_init(&g_cw, 6);
    uint64_t ctr = 1700000000000000ull;
    cw_set_clock(&g_cw, demo_clock, &ctr);
    uint32_t c0[2] = {0, 1};
    int e0 = cw_add(&g_cw, 100, CW_EV_SET, 0, 10, 0, -1, -1, NULL, 0);
    int e1 = cw_add(&g_cw, 100, CW_EV_SET, 1, 3, 0, -1, -1, NULL, 0);
    int e2 = cw_add(&g_cw, 101, CW_EV_COMPUTE, 2, 0, CW_OP_ADD, 0, 1, c0, 2);
    uint32_t c2[1] = {(uint32_t)e2};
    int e3 = cw_add(&g_cw, 102, CW_EV_COMPUTE, 3, 0, CW_OP_MUL, 2, 1, c2, 1);
    int e4 = cw_add(&g_cw, 103, CW_EV_SET, 4, 7, 0, -1, -1, NULL, 0);
    uint32_t c3[2] = {(uint32_t)e3, (uint32_t)e4};
    int e5 = cw_add(&g_cw, 104, CW_EV_COMPUTE, 5, 0, CW_OP_ADD, 3, 4, c3, 2);
    printf("events=%d,%d,%d,%d,%d,%d causality_violations=%u fallbacks=%llu\n",
           e0, e1, e2, e3, e4, e5, cw_check_causality(&g_cw),
           (unsigned long long)g_cw.phys_fallbacks);
    int64_t st[CW_MAX_VARS];
    cw_state_now(&g_cw, st);
    printf("now_x=%lld now_y=%lld now_z=%lld now_v=%lld (expect 10,13,39,46)\n",
           (long long)st[0], (long long)st[2], (long long)st[3], (long long)st[5]);
    cw_state_at(&g_cw, 100, UINT64_MAX, st);
    printf("valid100_x=%lld valid100_y=%lld (expect 10,0 bi-temporal)\n",
           (long long)st[0], (long long)st[2]);
    uint32_t recomp = 0;
    int rc = cw_whatif(&g_cw, (uint32_t)e0, 20, st, &recomp);
    printf("whatif_rc=%d recomp=%u y=%lld z=%lld v=%lld (expect 23,69,76)\n",
           rc, recomp, (long long)st[2], (long long)st[3], (long long)st[5]);
    rc = cw_do(&g_cw, 1, 5, st, &recomp);
    printf("do_rc=%d recomp=%u y=%lld z=%lld (expect 15,75)\n",
           rc, recomp, (long long)st[2], (long long)st[3]);
    printf("affected_mask_e0=0x%x\n", cw_affected_mask(&g_cw, (uint32_t)e0));
    printf("status=OK\n");
    return 0;
}

/* ------------------------------------------------------- multiverse-law */
static const char ML_DEMO_LAW[] =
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

static char *read_file(const char *path, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > (1 << 20)) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)n + 1u);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = '\0';
    if (len_out) *len_out = got;
    return buf;
}

static int cmd_multiverse_law(int argc, char **argv) {
    const char *text = ML_DEMO_LAW;
    char *owned = NULL;
    if (argc > 2) {
        owned = read_file(argv[2], NULL);
        if (!owned) {
            fprintf(stderr, "multiverse-law: cannot read %s\n", argv[2]);
            return 2;
        }
        text = owned;
    }
    ml_world_t w;
    size_t err_off = 0;
    int prc = ml_parse_world(text, &w, &err_off);
    if (prc != ML_PARSE_OK) {
        printf("parse=FAIL code=%d off=%zu\n", prc, err_off);
        free(owned);
        return 4;
    }
    char hex[80];
    hex_encode(w.law_digest, 16, hex);
    printf("world=%s nvars=%u nrules=%u digest16=%s\n",
           w.name, w.n_vars, w.n_rules, hex);
    ml_verdict_t v = ml_verify_world(&w);
    printf("require_sat=%d ensure_ok=%d ensure_failed=%d\n",
           v.require_sat, v.ensure_ok, v.n_ensure_failed);
    /* Proposals: [energy, temp, pressure] */
    int64_t good[3] = {300, 350, 700};
    int64_t bad[3] = {950, 100, 950};
    uint32_t viol = 0;
    int32_t sg = ml_risk_score(&w, good, &viol);
    int32_t sb = ml_risk_score(&w, bad, &viol);
    printf("risk_good_q15=%d risk_bad_q15=%d\n", sg, sb);
    int32_t scores[16];
    for (int i = 0; i < 16; i++) scores[i] = (i % 5) * 2000;
    int32_t thr = ml_crc_calibrate(scores, 16, 327);   /* alpha ~= 0.01 */
    printf("crc_threshold_q15=%d\n", thr);
    int32_t sc = 0;
    int gate_good = ml_gate(&w, good, thr, &sc);
    int gate_bad = ml_gate(&w, bad, thr, &sc);
    printf("gate_good=%d gate_bad=%d (0=allow)\n", gate_good, gate_bad);
    /* Trace semantics */
    int64_t ticks[6] = {300, 350, 700, 250, 380, 840};
    printf("trace_ok=%d\n", ml_check_trace(&w, ticks, 2));
    /* GWP-1.0 packet + SLH-DSA sign/verify (deterministic demo key). */
    uint8_t seed_material[64];
    {
        uint8_t seed_in[24];
        memcpy(seed_in, "multiverse-law-demo-seed", 24);
        shake256(seed_in, sizeof(seed_in), seed_material, sizeof(seed_material));
    }
    slh_pk_t pk;
    slh_sk_t sk;
    slh_keygen(seed_material, &pk, &sk);
    uint8_t pkt[128];
    size_t plen = ml_gwp_encode(&w, (const uint8_t *)"hello-world", 11, 7,
                                pkt, sizeof(pkt));
    slh_sig_t sig;
    int src = ml_gwp_sign(&sk, pkt, plen, &sig);
    int vrc = ml_gwp_verify(&pk, pkt, plen, &sig);
    int hrc = ml_gwp_check_header(&w, pkt, plen);
    printf("gwp_len=%zu sign_rc=%d verify_rc=%d header_rc=%d (verify 1=valid)\n",
           plen, src, vrc, hrc);
    pkt[55] ^= 0xffu;   /* tamper one payload byte (len is 60) */
    int trc = ml_gwp_verify(&pk, pkt, plen, &sig);
    printf("gwp_tamper_verify_rc=%d (expect 0=invalid)\n", trc);
    free(owned);
    printf("status=OK\n");
    return (v.require_sat && v.ensure_ok && vrc == 1 && trc != 1) ? 0 : 6;
}

/* --------------------------------------------------------------- selftest */
static int st_failures = 0;
#define ST_CHECK(cond, label) do { \
    if (!(cond)) { printf("FAIL %s\n", label); st_failures++; } \
} while (0)

static int cmd_selftest(void) {
    /* q_entropy lemire vectors (deterministic). */
    {
        uint32_t face = 99;
        ST_CHECK(qe_lemire32_try(0u, 6u, &face) == 0, "lemire reject r=0 b=6");
        ST_CHECK(qe_lemire32_try(0xffffffffu, 6u, &face) == 1 && face == 5u,
                 "lemire accept max");
        uint32_t words[4] = {0xffffffffu, 0u, 305419896u, 7u};
        uint32_t out[3] = {0, 0, 0};
        size_t consumed = 0;
        ST_CHECK(qe_roll_words(words, 4, 6, out, 3, &consumed) == QE_OK,
                 "roll_words ok");
        ST_CHECK(out[0] >= 1u && out[0] <= 6u, "roll_words range");
        /* Frozen synthetic stream must trip the stuck test. */
        uint64_t frozen[64];
        for (int i = 0; i < 64; i++) frozen[i] = 424242ull;
        ST_CHECK(qe_health_stuck(frozen, 64) == 0, "stuck frozen");
        /* RCT works on the byte stream: a constant-byte word trips it. */
        uint64_t stuck_byte[64];
        for (int i = 0; i < 64; i++) stuck_byte[i] = 0xababababababababull;
        ST_CHECK(qe_health_rct(stuck_byte, 64, NULL) == 0, "rct frozen");
        uint64_t stuck256[256];
        for (int i = 0; i < 256; i++) stuck256[i] = 0xababababababababull;
        ST_CHECK(qe_health_apt(stuck256, 256) == 0, "apt frozen");
        ST_CHECK((qe_health_all(frozen, 64) & QE_HF_STUCK) != 0, "health mask");
        /* Hash chain tamper detection. */
        uint8_t sd[32] = {0};
        qe_chain_t ch;
        qe_chain_init(&ch, sd);
        uint8_t pl[4] = {6, 0, 3, 0};
        qe_chain_append(&ch, pl, 4);
        uint8_t tip1[32];
        qe_chain_tip(&ch, tip1);
        qe_chain_append(&ch, pl, 4);
        uint8_t tip2[32];
        qe_chain_tip(&ch, tip2);
        ST_CHECK(memcmp(tip1, tip2, 32) != 0, "chain advances");
        ST_CHECK(ch.seq == 2u, "chain seq");
        /* Receipt sign/verify roundtrip with a fixed seed. */
        uint8_t seed48[48];
        for (int i = 0; i < 48; i++) seed48[i] = (uint8_t)(i * 7 + 1);
        slh_pk_t pk; slh_sk_t sk;
        qe_receipt_keygen(seed48, &pk, &sk);
        qe_receipt_t rec;
        memset(&rec, 0, sizeof(rec));
        memcpy(rec.magic, QE_RECEIPT_MAGIC, 4);
        rec.seq = 0; rec.sides = 6; rec.result = 4;
        memcpy(rec.chain_tip, tip1, 32);
        memcpy(rec.entropy_digest, tip2, 32);
        slh_sig_t sg;
        ST_CHECK(qe_receipt_sign(&sk, &rec, &sg) == QE_OK, "receipt sign");
        ST_CHECK(qe_receipt_verify(&pk, &rec, &sg) == QE_OK, "receipt verify");
        rec.result = 5;
        ST_CHECK(qe_receipt_verify(&pk, &rec, &sg) != QE_OK, "receipt tamper");
    }
    /* vacuum_sea Bell/GHZ via the same queries as the demo. */
    {
        vs_sea_t sea;
        vs_init(&sea, 2);
        vs_apply_h(&sea, 0);
        vs_apply_cnot(&sea, 0, 1);
        int32_t zz = vs_expect_zz(&sea, 0, 1);
        ST_CHECK(zz > 30000, "bell zz");
        ST_CHECK(VS_MPS_BYTES == 8192u, "mps pool 8KiB");
        ST_CHECK(sizeof(sea.t) == 8192u, "mps storage 8KiB");
        vs_zx_t zx;
        static const vs_zx_op_t ops[] = {
            {VS_G_H, 0, 0, 0}, {VS_G_H, 0, 0, 0},
        };
        vs_zx_init(&zx, 1);
        ST_CHECK(vs_zx_build(&zx, ops, 2) == VS_OK, "zx build HH");
        uint32_t after = vs_zx_simplify(&zx);
        ST_CHECK(zx.nodes_before == 3u && after == 1u, "zx HH cancel");
    }
    /* hyper_space: basis product + null point + HDC distance law. */
    {
        int sign = 0; uint32_t idx = 0;
        hs_oct_basis_mul(1, 2, &sign, &idx);
        ST_CHECK(sign == 1 && idx == 4u, "oct e1*e2=e4");
        hs_oct_basis_mul(2, 1, &sign, &idx);
        ST_CHECK(sign == -1 && idx == 4u, "oct e2*e1=-e4");
        hs_cga_t p;
        hs_cga_point(HS_Q16_ONE, HS_Q16_ONE, 0, &p);
        int32_t inn = hs_cga_inner(&p, &p);
        ST_CHECK(inn > -300 && inn < 300, "cga point null");
        hs_hv_t h0, h7;
        hs_hdc_encode_num8(0, &h0);
        hs_hdc_encode_num8(7, &h7);
        ST_CHECK(hs_hdc_hamming(&h0, &h7) == 56u, "hdc num8 slope");
        ST_CHECK(hs_hdc_decode_num8(&h7) == 7u, "hdc num8 decode");
    }
    /* world_tree + causal + multiverse smoke invariants. */
    {
        wt_tree_t t;
        wt_init(&t);
        uint32_t w0 = 0;
        wt_world_create(&t, "w", (const uint8_t *)"a", 1, &w0);
        wt_world_advance(&t, w0, (const uint8_t *)"b", 1, WT_NONE, NULL);
        uint32_t upd = 0;
        ST_CHECK(wt_propagate(&t, w0, 0, (const uint8_t *)"A", 1, &upd) == WT_OK,
                 "wt propagate");
        ST_CHECK(upd == 2u && wt_verify_all(&t) == 0u, "wt verify");
        ST_CHECK((long long)sizeof(wt_tree_t) > 0, "wt size sane");
    }
    {
        cw_engine_t e;
        cw_init(&e, 3);
        int a = cw_add(&e, 10, CW_EV_SET, 0, 4, 0, -1, -1, NULL, 0);
        int b = cw_add(&e, 11, CW_EV_SET, 1, 6, 0, -1, -1, NULL, 0);
        uint32_t ca[2] = {(uint32_t)a, (uint32_t)b};
        int cidx = cw_add(&e, 12, CW_EV_COMPUTE, 2, 0, CW_OP_MUL, 0, 1, ca, 2);
        ST_CHECK(a == 0 && b == 1 && cidx == 2, "cw indexes");
        int64_t st[CW_MAX_VARS];
        uint32_t recomp = 0;
        ST_CHECK(cw_whatif(&e, 0, 5, st, &recomp) == CW_OK && st[2] == 30 && recomp == 1u,
                 "cw whatif");
        /* brute-force oracle: clone engine, change the SET, full replay */
        cw_engine_t copy = e;
        copy.events[0].value = 5;
        int64_t bst[CW_MAX_VARS];
        cw_state_now(&copy, bst);
        ST_CHECK(memcmp(st, bst, sizeof(st)) == 0, "cw whatif == brute");
        ST_CHECK(cw_check_causality(&e) == 0u, "cw causality");
    }
    {
        ml_world_t w;
        int prc = ml_parse_world(ML_DEMO_LAW, &w, NULL);
        ST_CHECK(prc == ML_PARSE_OK, "ml parse demo");
        ml_verdict_t v = ml_verify_world(&w);
        ST_CHECK(v.require_sat == 1 && v.ensure_ok == 1, "ml verify demo");
    }
    printf("V12-SELFTEST failures=%d\n", st_failures);
    return st_failures == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr,
            "usage: vinext_v12_tool <qdice|vacuum-sea|hyper-space|world-tree|"
            "causal-weaver|multiverse-law|selftest> [args]\n");
        return 2;
    }
    if (strcmp(argv[1], "qdice") == 0) return cmd_qdice(argc, argv);
    if (strcmp(argv[1], "vacuum-sea") == 0) return cmd_vacuum_sea(argc, argv);
    if (strcmp(argv[1], "hyper-space") == 0) return cmd_hyper_space(argc, argv);
    if (strcmp(argv[1], "world-tree") == 0) return cmd_world_tree(argc, argv);
    if (strcmp(argv[1], "causal-weaver") == 0) return cmd_causal_weaver(argc, argv);
    if (strcmp(argv[1], "multiverse-law") == 0) return cmd_multiverse_law(argc, argv);
    if (strcmp(argv[1], "selftest") == 0) return cmd_selftest();
    fprintf(stderr, "vinext_v12_tool: unknown command %s\n", argv[1]);
    return 2;
}
