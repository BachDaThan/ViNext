#include "compression.h"
#include <math.h>
#include <string.h>

void bitnet_quantize(const float *w, size_t rows, size_t cols, uint8_t *packed_buf, bitnet_mat_t *out) {
    size_t n = rows * cols;
    double sum = 0.0;
    for (size_t i = 0; i < n; i++) sum += fabs((double)w[i]);
    float gamma = (n > 0 && sum > 1e-12) ? (float)(sum / (double)n) : 1.0f;
    size_t nb = (n + 4) / 5;
    memset(packed_buf, 0, nb);
    for (size_t i = 0; i < n; i += 5) {
        uint8_t byte = 0;
        uint8_t pow3 = 1;
        for (size_t k = 0; k < 5 && i + k < n; k++) {
            float v = w[i + k] / gamma;
            int q = (v > 0.5f) ? 2 : ((v < -0.5f) ? 0 : 1); /* maps {-1,0,+1} -> {0,1,2} */
            byte = (uint8_t)(byte + q * pow3);
            pow3 = (uint8_t)(pow3 * 3);
        }
        packed_buf[i / 5] = byte;
    }
    out->rows = rows; out->cols = cols; out->scale = gamma;
    out->packed_bytes = nb; out->packed = packed_buf;
}

void bitnet_dequantize(const bitnet_mat_t *m, float *out_w) {
    size_t n = m->rows * m->cols;
    for (size_t i = 0; i < n; i += 5) {
        uint8_t byte = m->packed[i / 5];
        for (size_t k = 0; k < 5 && i + k < n; k++) {
            int t = (byte % 3) - 1;
            byte /= 3;
            out_w[i + k] = (float)t * m->scale;
        }
    }
}

void bitnet_gemv(const bitnet_mat_t *m, const float *x, float *y) {
    size_t n = m->rows * m->cols;
    for (size_t r = 0; r < m->rows; r++) y[r] = 0.0f;
    for (size_t i = 0; i < n; i += 5) {
        uint8_t byte = m->packed[i / 5];
        for (size_t k = 0; k < 5 && i + k < n; k++) {
            int t = (byte % 3) - 1;
            byte /= 3;
            size_t idx = i + k;
            size_t r = idx / m->cols, c = idx % m->cols;
            if (t == 1) y[r] += x[c];
            else if (t == -1) y[r] -= x[c];
        }
    }
    for (size_t r = 0; r < m->rows; r++) y[r] *= m->scale;
}

size_t vq_compress_sub1bit(const float *w, size_t n_floats, uint8_t *out_idx,
                           float codebook[256][VQ_BLOCK], int num_codes, int iters) {
    if (num_codes < 1) num_codes = 1;
    if (num_codes > 256) num_codes = 256;
    size_t nb = n_floats / VQ_BLOCK;
    if (nb == 0) return 0;
    /* Deterministic farthest-first (k-means++-style) initialization */
    memcpy(codebook[0], w, VQ_BLOCK * sizeof(float));
    for (int k = 1; k < num_codes; k++) {
        size_t best_b = 0;
        float max_min_d = -1.0f;
        for (size_t b = 0; b < nb; b++) {
            const float *vec = w + b * VQ_BLOCK;
            float min_d = 1e30f;
            for (int c = 0; c < k; c++) {
                float d = 0.0f;
                for (int j = 0; j < VQ_BLOCK; j++) {
                    float diff = vec[j] - codebook[c][j];
                    d += diff * diff;
                }
                if (d < min_d) min_d = d;
            }
            if (min_d > max_min_d) { max_min_d = min_d; best_b = b; }
        }
        memcpy(codebook[k], w + best_b * VQ_BLOCK, VQ_BLOCK * sizeof(float));
    }
    float sums[256][VQ_BLOCK];
    size_t cnts[256];
    for (int it = 0; it < iters; it++) {
        memset(sums, 0, (size_t)num_codes * VQ_BLOCK * sizeof(float));
        memset(cnts, 0, (size_t)num_codes * sizeof(size_t));
        for (size_t b = 0; b < nb; b++) {
            const float *vec = w + b * VQ_BLOCK;
            int best_k = 0;
            float best_d = 1e30f;
            for (int k = 0; k < num_codes; k++) {
                float d = 0.0f;
                for (int j = 0; j < VQ_BLOCK; j++) {
                    float diff = vec[j] - codebook[k][j];
                    d += diff * diff;
                }
                if (d < best_d) { best_d = d; best_k = k; }
            }
            out_idx[b] = (uint8_t)best_k;
            cnts[best_k]++;
            for (int j = 0; j < VQ_BLOCK; j++) sums[best_k][j] += vec[j];
        }
        for (int k = 0; k < num_codes; k++) {
            if (cnts[k] > 0) {
                float inv = 1.0f / (float)cnts[k];
                for (int j = 0; j < VQ_BLOCK; j++) codebook[k][j] = sums[k][j] * inv;
            }
        }
    }
    return nb;
}

void vq_decompress_sub1bit(const uint8_t *idx, size_t n_blocks,
                             const float codebook[256][VQ_BLOCK], float *out_w) {
    for (size_t b = 0; b < n_blocks; b++) {
        memcpy(out_w + b * VQ_BLOCK, codebook[idx[b]], VQ_BLOCK * sizeof(float));
    }
}
