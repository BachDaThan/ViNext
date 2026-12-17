#include "compression.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int64_t toy_step(int64_t s, int t) {
    return (int64_t)(((uint64_t)s * 1103515245ULL + (uint64_t)(t * 12345 + 1)) & 0x7fffffffULL);
}

int main(void) {
    /* 1. BitNet b1.58 */
    const size_t R = 16, C = 32;
    float W[16 * 32], Wd[16 * 32], x[32], y_ref[16] = {0}, y_bn[16] = {0};
    for (size_t i = 0; i < R * C; i++) W[i] = sinf((float)i * 0.7f);
    for (size_t j = 0; j < C; j++) x[j] = cosf((float)j * 0.3f);
    uint8_t packed[16 * 32];
    bitnet_mat_t bm;
    bitnet_quantize(W, R, C, packed, &bm);
    assert(bm.packed_bytes == (R * C + 4) / 5);
    bitnet_dequantize(&bm, Wd);
    for (size_t r = 0; r < R; r++)
        for (size_t c = 0; c < C; c++) y_ref[r] += Wd[r * C + c] * x[c];
    bitnet_gemv(&bm, x, y_bn);
    for (size_t r = 0; r < R; r++) assert(fabsf(y_ref[r] - y_bn[r]) < 1e-4f);
    printf("[compression] BitNet b1.58 PASS (%zu floats -> %zu bytes, %.2f bpw, mul-free GEMV exact)\n",
           R * C, bm.packed_bytes, 8.0 * (double)bm.packed_bytes / (double)(R * C));

    /* 2. Sub-1-bit VQ */
    float vw[256 * VQ_BLOCK], vrec[256 * VQ_BLOCK];
    for (int b = 0; b < 256; b++) {
        float phase = (float)(b % 8) * 0.8f;
        for (int j = 0; j < VQ_BLOCK; j++) vw[b * VQ_BLOCK + j] = sinf(phase + (float)j * 0.4f);
    }
    uint8_t vidx[256];
    float cb[256][VQ_BLOCK];
    size_t nb = vq_compress_sub1bit(vw, 256 * VQ_BLOCK, vidx, cb, 8, 12);
    assert(nb == 256);
    vq_decompress_sub1bit(vidx, nb, cb, vrec);
    double mse = 0.0;
    for (int i = 0; i < 256 * VQ_BLOCK; i++) { double d = vw[i] - vrec[i]; mse += d * d; }
    mse /= (double)(256 * VQ_BLOCK);
    assert(mse < 0.05);
    printf("[compression] Sub-1-bit VQ PASS (0.50 bpw index stream, MSE=%.5f)\n", mse);

    /* 3. Lossless LZ77 + rANS */
    uint8_t text[4096], lz[8192], rc[8192], rdec[8192], out[4096];
    const char *sample = "ham fib(n) { neu (n <= 1) { tra_ve n; } tra_ve fib(n-1) + fib(n-2); }\n";
    size_t sl = strlen(sample);
    for (size_t i = 0; i < sizeof(text); i++) text[i] = (uint8_t)sample[i % sl];
    size_t lzl = lz77_compress(text, sizeof(text), lz, sizeof(lz));
    size_t rcl = rans_compress(lz, lzl, rc, sizeof(rc));
    assert(rcl > 0 && rcl < sizeof(text) / 4);
    size_t rdl = rans_decompress(rc, rcl, rdec, sizeof(rdec));
    assert(rdl == lzl && memcmp(rdec, lz, lzl) == 0);
    size_t odl = lz77_decompress(rdec, rdl, out, sizeof(out));
    assert(odl == sizeof(text) && memcmp(out, text, sizeof(text)) == 0);
    /* Incompressible random bytes -> graceful raw fallback, bit-exact */
    uint8_t rnd[512]; uint32_t st = 123456789u;
    for (size_t i = 0; i < sizeof(rnd); i++) { st = st * 1664525u + 1013904223u; rnd[i] = (uint8_t)(st >> 24); }
    size_t rr = rans_compress(rnd, sizeof(rnd), rc, sizeof(rc));
    assert(rans_decompress(rc, rr, out, sizeof(out)) == sizeof(rnd) && memcmp(out, rnd, sizeof(rnd)) == 0);
    printf("[compression] LZ77+rANS PASS (4096 -> %zu bytes, ratio=%.1fx, H=%.2f bpb; random raw fallback OK)\n",
           rcl, 4096.0 / (double)rcl, shannon_entropy_bpb(text, sizeof(text)));

    /* 4. Tensor Network & Time Folding */
    double A[64], Ap[64];
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++) A[i * 8 + j] = (double)(i + 1) * (double)(j + 2) + 2.0 * sin((double)i) * cos((double)j);
    assert(svd_lowrank_approx(A, 8, 8, 2, Ap) == 0);
    double ferr = 0.0;
    for (int i = 0; i < 64; i++) { double d = A[i] - Ap[i]; ferr += d * d; }
    assert(sqrt(ferr) < 1e-6);
    int dims[] = { 10, 100, 5, 50 };
    uint64_t flops = tensor_chain_greedy_flops(dims, 3, NULL);
    uint64_t naive = 10ULL*100*5 + 10ULL*5*50;
    assert(flops <= naive);
    int cp = 0;
    assert(timefold_reverse_verify(42, 400, toy_step, &cp) == 1);
    assert(cp <= 25); /* O(sqrt(400)) = 20 */
    printf("[compression] SVD+TensorNet+TimeFold PASS (rank-2 err=%.2e, greedy=%llu flops, T=400 cp=%d)\n",
           sqrt(ferr), (unsigned long long)flops, cp);
    return 0;
}
