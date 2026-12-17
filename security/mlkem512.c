/*
 * NIST FIPS 203 ML-KEM-512 (k=2, n=256, q=3329, eta1=3, eta2=2, du=10, dv=4)
 * Clean educational reference C11 implementation (NOT constant-time audited).
 */
#include "security.h"
#include <string.h>

#define KEM_Q 3329
#define KEM_N 256
#define KEM_K 2
#define KEM_INV_128 3303 /* 128^-1 mod 3329 */

typedef struct { int16_t c[KEM_N]; } poly_t;

static int16_t modq(int32_t x) {
    int32_t r = x % KEM_Q;
    return (int16_t)(r < 0 ? r + KEM_Q : r);
}

static uint8_t bitrev7(uint8_t x) {
    uint8_t r = 0;
    for (int i = 0; i < 7; i++) r = (uint8_t)((r << 1) | ((x >> i) & 1));
    return r;
}

static int16_t pow_modq(int16_t base, int exp) {
    int32_t res = 1, b = modq(base);
    while (exp > 0) {
        if (exp & 1) res = (res * b) % KEM_Q;
        b = (b * b) % KEM_Q;
        exp >>= 1;
    }
    return (int16_t)res;
}

static void poly_ntt(poly_t *f) {
    int i = 1;
    for (int len = 128; len >= 2; len >>= 1) {
        for (int start = 0; start < 256; start += 2 * len) {
            int16_t zeta = pow_modq(17, bitrev7((uint8_t)i++));
            for (int j = start; j < start + len; j++) {
                int16_t t = modq((int32_t)zeta * f->c[j + len]);
                f->c[j + len] = modq(f->c[j] - t);
                f->c[j]       = modq(f->c[j] + t);
            }
        }
    }
}

static void poly_intt(poly_t *f) {
    int i = 127;
    for (int len = 2; len <= 128; len <<= 1) {
        for (int start = 0; start < 256; start += 2 * len) {
            int16_t zeta = pow_modq(17, bitrev7((uint8_t)i--));
            for (int j = start; j < start + len; j++) {
                int16_t t = f->c[j];
                f->c[j]       = modq(t + f->c[j + len]);
                f->c[j + len] = modq((int32_t)zeta * (f->c[j + len] - t));
            }
        }
    }
    for (int j = 0; j < 256; j++) f->c[j] = modq((int32_t)f->c[j] * KEM_INV_128);
}

static void poly_mul_ntt(const poly_t *a, const poly_t *b, poly_t *out) {
    for (int i = 0; i < 128; i++) {
        int16_t g = pow_modq(17, 2 * bitrev7((uint8_t)i) + 1);
        int32_t a0 = a->c[2 * i], a1 = a->c[2 * i + 1];
        int32_t b0 = b->c[2 * i], b1 = b->c[2 * i + 1];
        out->c[2 * i]     = modq(a0 * b0 + modq(a1 * b1) * g);
        out->c[2 * i + 1] = modq(a0 * b1 + a1 * b0);
    }
}

static void poly_add(const poly_t *a, const poly_t *b, poly_t *out) {
    for (int i = 0; i < KEM_N; i++) out->c[i] = modq(a->c[i] + b->c[i]);
}
static void poly_sub(const poly_t *a, const poly_t *b, poly_t *out) {
    for (int i = 0; i < KEM_N; i++) out->c[i] = modq(a->c[i] - b->c[i]);
}

static void sample_ntt(const uint8_t rho[32], uint8_t i_b, uint8_t j_b, poly_t *a) {
    uint8_t seed[34], xof[840];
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
}

static void sample_cbd(const uint8_t sigma[32], uint8_t nonce, int eta, poly_t *f) {
    uint8_t seed[33], buf[64 * 3];
    memcpy(seed, sigma, 32); seed[32] = nonce;
    shake256(seed, 33, buf, (size_t)(64 * eta));
    for (int i = 0; i < KEM_N; i++) {
        int x = 0, y = 0;
        for (int j = 0; j < eta; j++) {
            int bi1 = 2 * i * eta + j;
            int bi2 = 2 * i * eta + eta + j;
            x += (buf[bi1 >> 3] >> (bi1 & 7)) & 1;
            y += (buf[bi2 >> 3] >> (bi2 & 7)) & 1;
        }
        f->c[i] = modq(x - y);
    }
}

static uint16_t compress_d(int16_t x, int d) {
    uint32_t ux = (uint32_t)modq(x);
    uint32_t t = ((ux << d) + (KEM_Q / 2)) / KEM_Q;
    return (uint16_t)(t & ((1u << d) - 1u));
}

static int16_t decompress_d(uint16_t y, int d) {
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
    for (int i = 0; i < KEM_N; i++) {
        uint16_t v = 0;
        for (int j = 0; j < d; j++) {
            int bit = i * d + j;
            v |= (uint16_t)(((in[bit >> 3] >> (bit & 7)) & 1u) << j);
        }
        f[i] = (d == 12) ? (uint16_t)modq(v) : v;
    }
}

static void kpke_keygen(const uint8_t d[32], uint8_t ek[800], uint8_t dk_pke[768]) {
    uint8_t in[33], g[64];
    memcpy(in, d, 32); in[32] = KEM_K;
    sha3_512(in, 33, g);
    const uint8_t *rho = g, *sigma = g + 32;
    poly_t A[KEM_K][KEM_K], s[KEM_K], e[KEM_K], t[KEM_K];
    uint8_t nonce = 0;
    for (int i = 0; i < KEM_K; i++)
        for (int j = 0; j < KEM_K; j++) sample_ntt(rho, (uint8_t)j, (uint8_t)i, &A[i][j]);
    for (int i = 0; i < KEM_K; i++) { sample_cbd(sigma, nonce++, 3, &s[i]); poly_ntt(&s[i]); }
    for (int i = 0; i < KEM_K; i++) { sample_cbd(sigma, nonce++, 3, &e[i]); poly_ntt(&e[i]); }
    for (int i = 0; i < KEM_K; i++) {
        memset(&t[i], 0, sizeof(poly_t));
        for (int j = 0; j < KEM_K; j++) {
            poly_t prod; poly_mul_ntt(&A[i][j], &s[j], &prod); poly_add(&t[i], &prod, &t[i]);
        }
        poly_add(&t[i], &e[i], &t[i]);
        uint16_t tmp[KEM_N];
        for (int n = 0; n < KEM_N; n++) tmp[n] = (uint16_t)modq(t[i].c[n]);
        byte_encode(tmp, 12, ek + i * 384);
        for (int n = 0; n < KEM_N; n++) tmp[n] = (uint16_t)modq(s[i].c[n]);
        byte_encode(tmp, 12, dk_pke + i * 384);
    }
    memcpy(ek + 768, rho, 32);
}

static void kpke_encrypt(const uint8_t ek[800], const uint8_t m[32], const uint8_t r[32], uint8_t ct[768]) {
    poly_t t[KEM_K], A[KEM_K][KEM_K], y[KEM_K], e1[KEM_K], e2, u[KEM_K], v, mu;
    for (int i = 0; i < KEM_K; i++) {
        uint16_t tmp[KEM_N]; byte_decode(ek + i * 384, 12, tmp);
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
        }
        poly_intt(&u[i]); poly_add(&u[i], &e1[i], &u[i]);
        uint16_t tmp[KEM_N];
        for (int n = 0; n < KEM_N; n++) tmp[n] = compress_d(u[i].c[n], 10);
        byte_encode(tmp, 10, ct + i * 320);
    }
    memset(&v, 0, sizeof(poly_t));
    for (int i = 0; i < KEM_K; i++) {
        poly_t prod; poly_mul_ntt(&t[i], &y[i], &prod); poly_add(&v, &prod, &v);
    }
    poly_intt(&v);
    uint16_t mb[KEM_N]; byte_decode(m, 1, mb);
    for (int n = 0; n < KEM_N; n++) mu.c[n] = decompress_d(mb[n], 1);
    poly_add(&v, &e2, &v); poly_add(&v, &mu, &v);
    uint16_t vc[KEM_N];
    for (int n = 0; n < KEM_N; n++) vc[n] = compress_d(v.c[n], 4);
    byte_encode(vc, 4, ct + 640);
}

static void kpke_decrypt(const uint8_t dk_pke[768], const uint8_t ct[768], uint8_t m[32]) {
    poly_t u[KEM_K], s[KEM_K], v, acc, w;
    for (int i = 0; i < KEM_K; i++) {
        uint16_t tmp[KEM_N];
        byte_decode(ct + i * 320, 10, tmp);
        for (int n = 0; n < KEM_N; n++) u[i].c[n] = decompress_d(tmp[n], 10);
        poly_ntt(&u[i]);
        byte_decode(dk_pke + i * 384, 12, tmp);
        for (int n = 0; n < KEM_N; n++) s[i].c[n] = (int16_t)tmp[n];
    }
    uint16_t vc[KEM_N]; byte_decode(ct + 640, 4, vc);
    for (int n = 0; n < KEM_N; n++) v.c[n] = decompress_d(vc[n], 4);
    memset(&acc, 0, sizeof(poly_t));
    for (int i = 0; i < KEM_K; i++) {
        poly_t prod; poly_mul_ntt(&s[i], &u[i], &prod); poly_add(&acc, &prod, &acc);
    }
    poly_intt(&acc);
    poly_sub(&v, &acc, &w);
    uint16_t mb[KEM_N];
    for (int n = 0; n < KEM_N; n++) mb[n] = compress_d(w.c[n], 1);
    byte_encode(mb, 1, m);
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
    uint8_t diff = 0;
    for (int i = 0; i < 768; i++) diff |= (uint8_t)(ct[i] ^ ct2[i]);
    uint8_t mask = (uint8_t)(0u - (uint8_t)(diff != 0));
    for (int i = 0; i < 32; i++) ss[i] = (uint8_t)((kr[i] & ~mask) | (kbar[i] & mask));
}
