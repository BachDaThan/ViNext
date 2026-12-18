#ifndef GENESIS_COMPRESSION_H
#define GENESIS_COMPRESSION_H

#include <stddef.h>
#include <stdint.h>

/* Pillar 9a: BitNet b1.58 ternary quantization (5 trits/byte = 1.6 bits/weight) */
typedef struct {
    size_t   rows;
    size_t   cols;
    float    scale;        /* absmean gamma */
    size_t   packed_bytes;
    uint8_t *packed;       /* caller-allocated: (rows*cols + 4) / 5 bytes */
} bitnet_mat_t;

void   bitnet_quantize(const float *w, size_t rows, size_t cols, uint8_t *packed_buf, bitnet_mat_t *out);
void   bitnet_dequantize(const bitnet_mat_t *m, float *out_w);
void   bitnet_gemv(const bitnet_mat_t *m, const float *x, float *y); /* mul-free inner loop */

/* Pillar 9b: Sub-1-bit structured codebook quantization (16 floats -> 1 byte = 0.5 bits/weight) */
#define VQ_BLOCK 16
#define VQ_K     16 /* 4-bit (stored in 1 byte for simplicity, 0.5 bpw with 256 codebook) */
size_t vq_compress_sub1bit(const float *w, size_t n_floats, uint8_t *out_idx,
                           float codebook[256][VQ_BLOCK], int num_codes, int iters);
void   vq_decompress_sub1bit(const uint8_t *idx, size_t n_blocks,
                             const float codebook[256][VQ_BLOCK], float *out_w);

/* Pillar 9c: Lossless LZ77 + rANS (respects Shannon source coding bound) */
size_t rans_compress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap);
size_t rans_decompress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap);
size_t lz77_compress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap);
size_t lz77_decompress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap);
/* ViNext v6.0: Adaptive lossless codec picking smallest of RAW, LZ77, rANS, LZ77+rANS (1-byte tag) */
size_t lz77_rans_compress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap, uint8_t *mode_out);
size_t lz77_rans_decompress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap);
double shannon_entropy_bpb(const uint8_t *data, size_t len);

/* Pillar 10: Tensor Network Contraction & Truncated SVD + O(sqrt(T)) Time Folding */
int      svd_lowrank_approx(const double *A, int m, int n, int rank, double *A_approx);
uint64_t tensor_chain_greedy_flops(const int *dims, int n_mats, int *order_out);
/* O(sqrt(T)) checkpointed reverse replay: returns reverse step count & max checkpoints stored */
typedef int64_t (*step_fn)(int64_t state, int step);
int timefold_reverse_verify(int64_t init_state, int T, step_fn f, int *checkpoints_used);

#endif
