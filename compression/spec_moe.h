#ifndef VINEXT_SPEC_MOE_H
#define VINEXT_SPEC_MOE_H

#include "compression.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — Sub-1-Bit Speculative Big-Little MoE (Zero-Alloc Buffer)
 *
 * Combines:
 *  - "Little" Resident Draft Brain: compact 1.60 bpw BitNet b1.58 ternary layer
 *    (always resident in tiny RAM, multiplication-free `bitnet_gemv`).
 *  - "Big" 8-Expert MoE: each expert matrix (MOE_OUT x MOE_DIM) is compressed using
 *    Sub-1-bit structured VQ (0.50 bpw, 16-float blocks, shared codebook) plus a
 *    compact truncated-SVD rank-2 residual (`svd_lowrank_approx`), stored cold in
 *    a compressed Skill Seed blob.
 *  - At inference time, the router picks strictly Top-2 experts, decompresses ONLY
 *    those 2 experts into a caller-supplied static scratch buffer (zero heap
 *    allocation!), and runs Leviathan-style speculative acceptance/rejection
 *    verification against the resident Little draft tokens.
 */

#define MOE_NUM_EXPERTS 8
#define MOE_DIM         16
#define MOE_OUT         16
#define MOE_MAT_N       (MOE_OUT * MOE_DIM)   /* 256 floats = 16 VQ blocks */
#define MOE_VQ_BLOCKS   (MOE_MAT_N / VQ_BLOCK) /* 16 bytes @ 0.50 bpw */
#define MOE_SVD_RANK    2
#define MOE_TOP_K       2
#define MOE_VQ_CODES    16

typedef struct {
    float   gate_proto[MOE_DIM];        /* normalized routing prototype */
    uint8_t vq_idx[MOE_VQ_BLOCKS];      /* 0.50 bpw indices (16 bytes for 256 floats) */
    float   res_scale;
    int8_t  res_u[MOE_OUT * MOE_SVD_RANK]; /* quantized low-rank residual U */
    int8_t  res_v[MOE_SVD_RANK * MOE_DIM]; /* quantized low-rank residual V */
    float   mse_vs_fp32;
} moe_expert_t;

typedef struct {
    /* Resident Little draft brain (1.60 bpw BitNet) */
    uint8_t      draft_packed[(MOE_MAT_N + 4) / 5];
    bitnet_mat_t draft_mat;
    /* Shared Sub-1-bit VQ codebook */
    float        codebook[256][VQ_BLOCK];
    int          num_codes;
    /* Cold compressed MoE experts (8 experts) */
    moe_expert_t experts[MOE_NUM_EXPERTS];
    /* Telemetry */
    uint64_t     draft_proposals;
    uint64_t     draft_accepted;
    uint64_t     experts_loaded;
} spec_moe_t;

/* Caller-supplied static zero-allocation scratch for strictly Top-2 active experts */
typedef struct {
    float active_w[MOE_TOP_K][MOE_MAT_N];
    float expert_out[MOE_TOP_K][MOE_OUT];
} spec_moe_scratch_t;

typedef struct {
    int   top_experts[MOE_TOP_K];
    float top_weights[MOE_TOP_K];
    int   draft_token;
    int   final_token;
    int   accepted;          /* 1 if draft matched/accepted by Big verifier */
    float accept_prob;       /* min(1, p_big(t) / p_draft(t)) */
    float big_logits[MOE_OUT];
    float draft_logits[MOE_OUT];
} spec_step_result_t;

/* Build & compress a deterministic Big-Little MoE (returns 0 on success) */
int  spec_moe_build_demo(spec_moe_t *m, uint64_t seed);

/* Select Top-2 experts by cosine similarity with gate prototypes (0 malloc) */
void spec_moe_route(const spec_moe_t *m, const float x[MOE_DIM],
                    int top_idx[MOE_TOP_K], float top_w[MOE_TOP_K]);

/* Materialize a single compressed expert into caller buffer (0 malloc) */
void spec_moe_decompress_expert(const spec_moe_t *m, int expert_id, float out_w[MOE_MAT_N]);

/* Execute one speculative decode/verify step using caller scratch (0 malloc) */
int  spec_moe_step(spec_moe_t *m, const float x[MOE_DIM], float rng_u01,
                   spec_moe_scratch_t *scratch, spec_step_result_t *res);

/* Effective compressed bits-per-weight of the Big MoE expert payload (excl. shared codebook) */
double spec_moe_vq_bpw(void);
size_t spec_moe_cold_bytes(void);
size_t spec_moe_fp32_bytes(void);

#endif
