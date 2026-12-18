#ifndef VINEXT_LIQUID_GPU_H
#define VINEXT_LIQUID_GPU_H

#include "../core/type_effects.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v4.0 — Liquid CPU / Wasm 1.0 / WebGPU (WGSL) Execution Engine
 *
 * Extends Algebraic Effects (EFF_PAR_MAP, EFF_PAR_REDUCE, EFF_MATMUL, EFF_SDF_BATCH)
 * to emit valid WGSL compute shaders and minimal Wasm 1.0 kernel modules for
 * parallel array/matrix workloads while keeping sequential/small control flow on CPU.
 * On hosts without a WebGPU driver (e.g., headless CI), honestly selects "cpu-fallback"
 * (while still generating & validating real WGSL + Wasm 1.0 artifacts).
 */
typedef enum {
    LIQ_OP_VEC_ADD    = 1, /* out[i] = a[i] + b[i] */
    LIQ_OP_VEC_MUL    = 2, /* out[i] = a[i] * b[i] */
    LIQ_OP_MAP_FMA    = 3, /* out[i] = a[i] * alpha + beta */
    LIQ_OP_REDUCE_SUM = 4, /* out[0] = sum(a[0..n-1]) */
    LIQ_OP_MATMUL     = 5  /* out[r*k+c] = sum_t a[r*m+t]*b[t*k+c] (square dim=n) */
} liquid_op_t;

typedef enum {
    LIQ_TARGET_CPU        = 0,
    LIQ_TARGET_WASM1      = 1,
    LIQ_TARGET_WEBGPU     = 2
} liquid_target_t;

typedef struct {
    liquid_target_t chosen;
    uint32_t        effect_mask;
    size_t          elements;
    size_t          wgsl_bytes;
    size_t          wasm_bytes;
    int             webgpu_hw_available;
    const char     *reason;
} liquid_plan_t;

/* Honest hardware capability probe (0 on headless Linux without /dev/dri render node + WebGPU) */
int liquid_detect_webgpu(void);
/* Decide target using effect mask & workload threshold */
liquid_target_t liquid_choose_target(uint32_t effect_mask, size_t elements,
                                     size_t offload_threshold, const char **reason_out);
/* Emit valid WebGPU WGSL compute shader (@compute @workgroup_size(64)) */
int liquid_emit_wgsl(liquid_op_t op, char *out, size_t cap, size_t *len_out);
/* Emit minimal valid Wasm 1.0 binary module containing linear-memory kernel export */
int liquid_emit_wasm(liquid_op_t op, uint8_t *out, size_t cap, size_t *len_out);
/* Plan, optionally emit WGSL/Wasm, and execute exact f32 kernel on CPU fallback */
int liquid_dispatch_f32(liquid_op_t op, const float *a, const float *b,
                        float *out, size_t n, float alpha, float beta,
                        size_t offload_threshold, liquid_plan_t *plan_out);

#endif
