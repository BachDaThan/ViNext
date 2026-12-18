/*
 * NIST FIPS 203 ML-KEM-512 (k=2, n=256, q=3329, eta1=3, eta2=2, du=10, dv=4)
 * Constant-time C11 implementation (ViNext v5.0):
 *  - Zero hardware division/modulo on secret data (64-bit Barrett modq +
 *    KyberSlash-immune Barrett compress_d exact for all x in [0,3328], d in [1,11]).
 *  - Precomputed NTT/INTT zeta & gamma tables indexed solely by public loop counters.
 *  - Compiler-barrier-protected ct_memeq & ct_cmov_bytes for implicit rejection.
 *  - Volatile ct_memzero of all secret stack intermediates.
 *  - sample_ntt rejection sampling runs exclusively on public seed rho (per FIPS 203).
 */
#include "security.h"
#include "ct.h"
#include <string.h>

#define KEM_Q 3329
#define KEM_N 256
#define KEM_K 2
#define KEM_INV_128 3303 /* 128^-1 mod 3329 */

/* Precomputed 17^(bitrev7(i)) mod 3329 */
static const int16_t KEM_ZETAS[128] = {
       1, 1729, 2580, 3289, 2642,  630, 1897,  848, 1062, 1919,  193,  797, 2786, 3260,  569, 1746,
     296, 2447, 1339, 1476, 3046,   56, 2240, 1333, 1426, 2094,  535, 2882, 2393, 2879, 1974,  821,
     289,  331, 3253, 1756, 1197, 2304, 2277, 2055,  650, 1977, 2513,  632, 2865,   33, 1320, 1915,
    2319, 1435,  807,  452, 1438, 2868, 1534, 2402, 2647, 2617, 1481,  648, 2474, 3110, 1227,  910,
      17, 2761,  583, 2649, 1637,  723, 2288, 1100, 1409, 2662, 3281,  233,  756, 2156, 3015, 3050,
    1703, 1651, 2789, 1789, 1847,  952, 1461, 2687,  939, 2308, 2437, 2388,  733, 2337,  268,  641,
    1584, 2298, 2037, 3220,  375, 2549, 2090, 1645, 1063,  319, 2773,  757, 2099,  561, 2466, 2594,
    2804, 1092,  403, 1026, 1143, 2150, 2775,  886, 1722, 1212, 1874, 1029, 2110, 2935,  885, 2154
};

/* Precomputed 17^(2*bitrev7(i)+1) mod 3329 */
static const int16_t KEM_GAMMAS[128] = {
      17, 3312, 2761,  568,  583, 2746, 2649,  680, 1637, 1692,  723, 2606, 2288, 1041, 1100, 2229,
    1409, 1920, 2662,  667, 3281,   48,  233, 3096,  756, 2573, 2156, 1173, 3015,  314, 3050,  279,
    1703, 1626, 1651, 1678, 2789,  540, 1789, 1540, 1847, 1482,  952, 2377, 1461, 1868, 2687,  642,
     939, 2390, 2308, 1021, 2437,  892, 2388,  941,  733, 2596, 2337,  992,  268, 3061,  641, 2688,
    1584, 1745, 2298, 1031, 2037, 1292, 3220,  109,  375, 2954, 2549,  780, 2090, 1239, 1645, 1684,
    1063, 2266,  319, 3010, 2773,  556,  757, 2572, 2099, 1230,  561, 2768, 2466,  863, 2594,  735,
    2804,  525, 1092, 2237,  403, 2926, 1026, 2303, 1143, 2186, 2150, 1179, 2775,  554,  886, 2443,
    1722, 1607, 1212, 2117, 1874, 1455, 1029, 2300, 2110, 1219, 2935,  394,  885, 2444, 2154, 1175
};

typedef struct { int16_t c[KEM_N]; } poly_t;

/* Branchless, division-free canonical reduction to [0, q-1] for any int32_t.
 * Uses 64-bit Barrett constant M36 = floor(2^36 / 3329) = 20642678; quotient
 * error is at most 1 for the entire int32_t range, fixed by two barrier-masked
 * conditional additions/subtractions. */
static inline int16_t ct_modq(int32_t x) {
    uint32_t neg = ct_i32_neg_mask(x);
    uint64_t ux = (uint64_t)(((uint32_t)x ^ neg) - neg); /* |x| without UB */
    uint64_t q = (ux * 20642678ULL) >> 36;
    uint32_t r = (uint32_t)(ux - q * (uint64_t)KEM_Q);
    /* r is in [0, 2*KEM_Q] */
    r -= (uint32_t)KEM_Q & ct_u32_ge_mask(r, (uint32_t)KEM_Q);
    r -= (uint32_t)KEM_Q & ct_u32_ge_mask(r, (uint32_t)KEM_Q);
    /* If x < 0 and r != 0, canonical mod is KEM_Q - r. */
    uint32_t flip = neg & ct_u32_nz_mask(r);
    uint32_t res = ((uint32_t)KEM_Q - r) & flip;
    res |= r & ~flip;
    return (int16_t)res;
}

static void poly_ntt(poly_t *f) {
    int i = 1;
    for (int len = 128; len >= 2; len >>= 1) {
        for (int start = 0; start < 256; start += 2 * len) {
            int16_t zeta = KEM_ZETAS[i++];
            for (int j = start; j < start + len; j++) {
                int16_t t = ct_modq((int32_t)zeta * f->c[j + len]);
                f->c[j + len] = ct_modq((int32_t)f->c[j] - (int32_t)t);
                f->c[j]       = ct_modq((int32_t)f->c[j] + (int32_t)t);
            }
        }
    }
}

static void poly_intt(poly_t *f) {
    int i = 127;
    for (int len = 2; len <= 128; len <<= 1) {
        for (int start = 0; start < 256; start += 2 * len) {
            int16_t zeta = KEM_ZETAS[i--];
            for (int j = start; j < start + len; j++) {
                int16_t t = f->c[j];
                f->c[j]       = ct_modq((int32_t)t + (int32_t)f->c[j + len]);
                f->c[j + len] = ct_modq((int32_t)zeta * ((int32_t)f->c[j + len] - (int32_t)t));
            }
        }
    }
    for (int j = 0; j < 256; j++) f->c[j] = ct_modq((int32_t)f->c[j] * KEM_INV_128);
}

static void poly_mul_ntt(const poly_t *a, const poly_t *b, poly_t *out) {
    for (int i = 0; i < 128; i++) {
        int16_t g = KEM_GAMMAS[i];
        int32_t a0 = a->c[2 * i], a1 = a->c[2 * i + 1];
        int32_t b0 = b->c[2 * i], b1 = b->c[2 * i + 1];
        out->c[2 * i]     = ct_modq(a0 * b0 + (int32_t)ct_modq(a1 * b1) * (int32_t)g);
        out->c[2 * i + 1] = ct_modq(a0 * b1 + a1 * b0);
    }
}

static void poly_add(const poly_t *a, const poly_t *b, poly_t *out) {
    for (int i = 0; i < KEM_N; i++) out->c[i] = ct_modq((int32_t)a->c[i] + (int32_t)b->c[i]);
}
static void poly_sub(const poly_t *a, const poly_t *b, poly_t *out) {
    for (int i = 0; i < KEM_N; i++) out->c[i] = ct_modq((int32_t)a->c[i] - (int32_t)b->c[i]);
}

/* Public-input rejection sampling (FIPS 203 Algorithm 7). rho is part of ek. */
static void sample_ntt(const uint8_t rho[32], uint8_t i_b, uint8_t j_b, poly_t *a) {
    uint8_t seed[34], xof[1008]; /* 6 SHAKE128 blocks; P(short) < 10^-60 */
    memcpy(seed, rho, 32); seed[32] = i_b; seed[33] = j_b;
    shake128(seed, 34, xof, sizeof(xof));
    int pos = 0, cnt = 0;
    while (cnt < KEM_N && pos + 2 < (int)sizeof(xof)) {
        uint16_t d1 = (uint16_t)(xof[pos] | ((xof[pos + 1] & 0x0f) << 8));
        uint16_t d2 = (uint16_t)((xof[pos + 1] >> 4) | (xof[pos + 2] << 4));
        pos += 3;
        if (d1 < KEM_Q) a->c[cnt++] = (int16_t)d1;
        if (d2 < KEM_Q && cnt < KEM_N) a->c[cnt++] = (int16_t)d2;
    }
    while (cnt < KEM_N) a->c[cnt++] = 0;
}

static void sample_cbd(const uint8_t sigma[32], uint8_t nonce, int eta, poly_t *f) {
    uint8_t seed[33], buf[64 * 3];
    memcpy(seed, sigma, 32); seed[32] = nonce;
    shake256(seed, 33, buf, (size_t)(64 * eta));
    for (int i = 0; i < KEM_N; i++) {
        int32_t x = 0, y = 0;
        for (int j = 0; j < eta; j++) {
            int bi1 = 2 * i * eta + j;
            int bi2 = 2 * i * eta + eta + j;
            x += (buf[bi1 >> 3] >> (bi1 & 7)) & 1;
            y += (buf[bi2 >> 3] >> (bi2 & 7)) & 1;
        }
        f->c[i] = ct_modq(x - y);
    }
    ct_memzero(seed, sizeof(seed));
    ct_memzero(buf, sizeof(buf));
}

/* KyberSlash-immune division-free Compress_d:
 * floor(((ux << d) + 1664) / 3329) = ((ux << d) + 1664) * 10321340 >> 35.
 * Exact for all ux in [0, 3328] and all d in [1, 11] (36,619/36,619 pairs). */
uint16_t mlkem512_compress_d_ct(int16_t x, int d) {
    uint64_t ux = (uint64_t)(uint16_t)ct_modq((int32_t)x);
    uint64_t t = (ux << d) + (KEM_Q / 2);
    uint64_t q = (t * 10321340ULL) >> 35;
    return (uint16_t)(q & ((1ULL << d) - 1ULL));
}

static inline int16_t decompress_d(uint16_t y, int d) {
    return (int16_t)(((uint32_t)y * KEM_Q + (1u << (d - 1))) >> d);
}

static void byte_encode(const uint16_t f[KEM_N], int d, uint8_t *out) {
    size_t nbytes = (size_t)(32 * d);
    memset(out, 0, nbytes);
    for (int i = 0; i < KEM_N; i++) {
        uint16_t a = f[i];
        for (int j = 0; j < d; j++) {
            int bit = i * d + j;
            out[bit >> 3] |= (uint8_t)(((a >> j) & 1u) << (bit & 7));
        }
    }
}

static void byte_decode(const uint8_t *in, int d, uint16_t f[KEM_N]) {
    uint32_t red_mask = ct_u32_eq_mask((uint32_t)d, 12u);
    for (int i = 0; i < KEM_N; i++) {
        uint16_t v = 0;
        for (int j = 0; j < d; j++) {
            int bit = i * d + j;
            v |= (uint16_t)(((in[bit >> 3] >> (bit & 7)) & 1u) << j);
        }
        uint32_t r = (uint32_t)(uint16_t)ct_modq((int32_t)v);
        f[i] = (uint16_t)((r & red_mask) | ((uint32_t)v & ~red_mask));
    }
}

static void kpke_keygen(const uint8_t d[32], uint8_t ek[800], uint8_t dk_pke[768]) {
    uint8_t in[33], g[64];
    memcpy(in, d, 32); in[32] = KEM_K;
    sha3_512(in, 33, g);
    const uint8_t *rho = g, *sigma = g + 32;
    poly_t A[KEM_K][KEM_K], s[KEM_K], e[KEM_K], t[KEM_K];
    uint16_t tmp[KEM_N];
    uint8_t nonce = 0;
    for (int i = 0; i < KEM_K; i++)
        for (int j = 0; j < KEM_K; j++) sample_ntt(rho, (uint8_t)j, (uint8_t)i, &A[i][j]);
    for (int i = 0; i < KEM_K; i++) { sample_cbd(sigma, nonce++, 3, &s[i]); poly_ntt(&s[i]); }
    for (int i = 0; i < KEM_K; i++) { sample_cbd(sigma, nonce++, 3, &e[i]); poly_ntt(&e[i]); }
    for (int i = 0; i < KEM_K; i++) {
        memset(&t[i], 0, sizeof(poly_t));
        for (int j = 0; j < KEM_K; j++) {
            poly_t prod; poly_mul_ntt(&A[i][j], &s[j], &prod); poly_add(&t[i], &prod, &t[i]);
            ct_memzero(&prod, sizeof(prod));
        }
        poly_add(&t[i], &e[i], &t[i]);
        for (int n = 0; n < KEM_N; n++) tmp[n] = (uint16_t)ct_modq(t[i].c[n]);
        byte_encode(tmp, 12, ek + i * 384);
        for (int n = 0; n < KEM_N; n++) tmp[n] = (uint16_t)ct_modq(s[i].c[n]);
        byte_encode(tmp, 12, dk_pke + i * 384);
    }
    memcpy(ek + 768, rho, 32);
    ct_memzero(in, sizeof(in)); ct_memzero(g, sizeof(g));
    ct_memzero(s, sizeof(s));   ct_memzero(e, sizeof(e));
    ct_memzero(tmp, sizeof(tmp));
}

static void kpke_encrypt(const uint8_t ek[800], const uint8_t m[32], const uint8_t r[32], uint8_t ct[768]) {
    poly_t t[KEM_K], A[KEM_K][KEM_K], y[KEM_K], e1[KEM_K], e2, u[KEM_K], v, mu;
    uint16_t tmp[KEM_N], mb[KEM_N], vc[KEM_N];
    for (int i = 0; i < KEM_K; i++) {
        byte_decode(ek + i * 384, 12, tmp);
        for (int n = 0; n < KEM_N; n++) t[i].c[n] = (int16_t)tmp[n];
    }
    const uint8_t *rho = ek + 768;
    for (int i = 0; i < KEM_K; i++)
        for (int j = 0; j < KEM_K; j++) sample_ntt(rho, (uint8_t)j, (uint8_t)i, &A[i][j]);
    uint8_t nonce = 0;
    for (int i = 0; i < KEM_K; i++) { sample_cbd(r, nonce++, 3, &y[i]); poly_ntt(&y[i]); }
    for (int i = 0; i < KEM_K; i++) sample_cbd(r, nonce++, 2, &e1[i]);
    sample_cbd(r, nonce++, 2, &e2);
    for (int i = 0; i < KEM_K; i++) {
        memset(&u[i], 0, sizeof(poly_t));
        for (int j = 0; j < KEM_K; j++) {
            poly_t prod; poly_mul_ntt(&A[j][i], &y[j], &prod); poly_add(&u[i], &prod, &u[i]);
            ct_memzero(&prod, sizeof(prod));
        }
        poly_intt(&u[i]); poly_add(&u[i], &e1[i], &u[i]);
        for (int n = 0; n < KEM_N; n++) tmp[n] = mlkem512_compress_d_ct(u[i].c[n], 10);
        byte_encode(tmp, 10, ct + i * 320);
    }
    memset(&v, 0, sizeof(poly_t));
    for (int i = 0; i < KEM_K; i++) {
        poly_t prod; poly_mul_ntt(&t[i], &y[i], &prod); poly_add(&v, &prod, &v);
        ct_memzero(&prod, sizeof(prod));
    }
    poly_intt(&v);
    byte_decode(m, 1, mb);
    for (int n = 0; n < KEM_N; n++) mu.c[n] = decompress_d(mb[n], 1);
    poly_add(&v, &e2, &v); poly_add(&v, &mu, &v);
    for (int n = 0; n < KEM_N; n++) vc[n] = mlkem512_compress_d_ct(v.c[n], 4);
    byte_encode(vc, 4, ct + 640);
    ct_memzero(y, sizeof(y)); ct_memzero(e1, sizeof(e1)); ct_memzero(&e2, sizeof(e2));
    ct_memzero(&mu, sizeof(mu)); ct_memzero(&v, sizeof(v)); ct_memzero(mb, sizeof(mb));
    ct_memzero(tmp, sizeof(tmp)); ct_memzero(vc, sizeof(vc));
}

static void kpke_decrypt(const uint8_t dk_pke[768], const uint8_t ct[768], uint8_t m[32]) {
    poly_t u[KEM_K], s[KEM_K], v, acc, w;
    uint16_t tmp[KEM_N], vc[KEM_N], mb[KEM_N];
    for (int i = 0; i < KEM_K; i++) {
        byte_decode(ct + i * 320, 10, tmp);
        for (int n = 0; n < KEM_N; n++) u[i].c[n] = decompress_d(tmp[n], 10);
        poly_ntt(&u[i]);
        byte_decode(dk_pke + i * 384, 12, tmp);
        for (int n = 0; n < KEM_N; n++) s[i].c[n] = (int16_t)tmp[n];
    }
    byte_decode(ct + 640, 4, vc);
    for (int n = 0; n < KEM_N; n++) v.c[n] = decompress_d(vc[n], 4);
    memset(&acc, 0, sizeof(poly_t));
    for (int i = 0; i < KEM_K; i++) {
        poly_t prod; poly_mul_ntt(&s[i], &u[i], &prod); poly_add(&acc, &prod, &acc);
        ct_memzero(&prod, sizeof(prod));
    }
    poly_intt(&acc);
    poly_sub(&v, &acc, &w);
    for (int n = 0; n < KEM_N; n++) mb[n] = mlkem512_compress_d_ct(w.c[n], 1);
    byte_encode(mb, 1, m);
    ct_memzero(s, sizeof(s)); ct_memzero(&acc, sizeof(acc)); ct_memzero(&w, sizeof(w));
    ct_memzero(tmp, sizeof(tmp)); ct_memzero(mb, sizeof(mb));
}

void mlkem512_keygen(const uint8_t d[32], const uint8_t z[32],
                     uint8_t ek[MLKEM512_EK_BYTES], uint8_t dk[MLKEM512_DK_BYTES]) {
    kpke_keygen(d, ek, dk);
    memcpy(dk + 768, ek, 800);
    sha3_256(ek, 800, dk + 1568);
    memcpy(dk + 1600, z, 32);
}

void mlkem512_encaps(const uint8_t ek[MLKEM512_EK_BYTES], const uint8_t m[32],
                     uint8_t ct[MLKEM512_CT_BYTES], uint8_t ss[MLKEM512_SS_BYTES]) {
    uint8_t buf[64], kr[64];
    memcpy(buf, m, 32);
    sha3_256(ek, 800, buf + 32);
    sha3_512(buf, 64, kr);
    kpke_encrypt(ek, m, kr + 32, ct);
    memcpy(ss, kr, 32);
    ct_memzero(buf, sizeof(buf));
    ct_memzero(kr, sizeof(kr));
}

void mlkem512_decaps(const uint8_t dk[MLKEM512_DK_BYTES], const uint8_t ct[MLKEM512_CT_BYTES],
                     uint8_t ss[MLKEM512_SS_BYTES]) {
    const uint8_t *dk_pke = dk, *ek = dk + 768, *h = dk + 1568, *z = dk + 1600;
    uint8_t m2[32], buf[64], kr[64], ct2[768], kbar[32], jbuf[32 + 768];
    kpke_decrypt(dk_pke, ct, m2);
    memcpy(buf, m2, 32); memcpy(buf + 32, h, 32);
    sha3_512(buf, 64, kr);
    memcpy(jbuf, z, 32); memcpy(jbuf + 32, ct, 768);
    shake256(jbuf, sizeof(jbuf), kbar, 32);
    kpke_encrypt(ek, m2, kr + 32, ct2);
    uint32_t eq = (uint32_t)ct_memeq(ct, ct2, 768);
    uint8_t rej_mask = (uint8_t)ct_u32_eq_mask(eq, 0u);
    memcpy(ss, kr, 32);
    ct_cmov_bytes(ss, kbar, 32, rej_mask);
    ct_memzero(m2, sizeof(m2)); ct_memzero(buf, sizeof(buf)); ct_memzero(kr, sizeof(kr));
    ct_memzero(ct2, sizeof(ct2)); ct_memzero(kbar, sizeof(kbar)); ct_memzero(jbuf, sizeof(jbuf));
}
