#ifndef VINEXT_HOLO_ENGINE_H
#define VINEXT_HOLO_ENGINE_H

#include "gp.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — Holographic Shader & Procedural Resource Pack Engine
 *
 * 1. Procedural PBR Resource Pack + NTC Neural Compression:
 *    Synthesizes 32x32 PBR material maps (RGB albedo + tangent-space RGB normal
 *    via Sobel gradients + scalar roughness) from a compact 32-byte mathematical
 *    seed (fBM value noise + Voronoi/checker blend), then compresses the height/
 *    roughness/albedo channels via NTC (8x8x4 int8 grid + compact MLP) to cut
 *    VRAM/storage dramatically (>= 90% vs uncompressed RGBA+RGB+R PBR stack!).
 *
 * 2. Spatial-Hash Radiance Cache + Differential Light Update:
 *    Caches direct+ambient irradiance across a 3D quantized cell grid. When a
 *    point light moves or changes intensity, ONLY cells inside the affected
 *    bounding sphere are invalidated and recomputed (avoiding full-scene GI).
 *
 * 3. Temporal Reprojection (60 FPS weak-GPU helper):
 *    Warps the previous frame using per-pixel motion vectors, applies 3x3
 *    neighborhood variance/min-max clamping to eliminate ghosting, and blends
 *    with the current frame via exponential moving average (EMA).
 *
 * 4. E-Graph-Backed WGSL/GLSL Shader Optimizer & Pipeline Cache Key:
 *    Runs algebraic simplification through `core/egraph.c` (e.g., x*2 -> x+x,
 *    (a+0)*1 -> a, fma fusion), emits architecture-tuned workgroup sizes
 *    (Adreno=128, Mali=64, Apple=32, Desktop=256), and emits a SHA3-256
 *    precompiled pipeline-cache key to prevent shader-compile stutter.
 */

#define HOLO_TEX        NTC_TEX /* 32x32 */
#define HOLO_RAW_PBR_B  (HOLO_TEX * HOLO_TEX * 8) /* RGBA8 albedo + RGB8 normal + R8 rough = 8192 B */
#define HOLO_RC_CELLS   256
#define HOLO_MAX_LIGHTS 8

typedef struct {
    uint32_t seed;
    float    freq;
    float    roughness_base;
    float    roughness_var;
    float    bump_strength;
    float    base_rgb[3];
    float    accent_rgb[3];
} holo_pbr_seed_t;

typedef struct {
    uint8_t albedo_rgba[HOLO_TEX * HOLO_TEX * 4];
    uint8_t normal_rgb[HOLO_TEX * HOLO_TEX * 3];
    uint8_t roughness[HOLO_TEX * HOLO_TEX];
} holo_pbr_maps_t;

typedef struct {
    holo_pbr_seed_t seed;          /* 44 B compact procedural equation descriptor */
    int8_t          ntc_grid[NTC_GRID * NTC_GRID * NTC_CH]; /* 256 B quantized neural grid */
    float           ntc_scale;
    float           ntc_psnr_db;
    size_t          raw_bytes;     /* HOLO_RAW_PBR_B = 8192 B */
    size_t          packed_bytes;  /* seed + ntc_grid + scale = 304 B (~96.3% reduction) */
} holo_pbr_pack_t;

typedef struct {
    float x, y, z;
    float r, g, b;
    float radius;
    int   active;
} holo_light_t;

typedef struct {
    float r[HOLO_RC_CELLS];
    float g[HOLO_RC_CELLS];
    float b[HOLO_RC_CELLS];
    uint8_t dirty[HOLO_RC_CELLS];
    int   grid_n; /* 8x8x4 = 256 */
    uint32_t total_updates;
    uint32_t last_diff_updates;
} holo_radiance_cache_t;

typedef enum {
    GPU_ARCH_DESKTOP = 0, /* workgroup 256 */
    GPU_ARCH_ADRENO  = 1, /* workgroup 128 (Qualcomm Adreno wavefront 64/128) */
    GPU_ARCH_MALI    = 2, /* workgroup 64  (ARM Mali Valhall warp 16x4) */
    GPU_ARCH_APPLE   = 3  /* workgroup 32  (Apple GPU SIMD-group 32) */
} holo_gpu_arch_t;

typedef struct {
    int  workgroup_size;
    int  egraph_cost_before;
    int  egraph_cost_after;
    int  egraph_merges;
    char cache_key_hex[65];
    char simplified_expr[96];
} holo_shader_report_t;

void holo_generate_pbr(const holo_pbr_seed_t *seed, holo_pbr_maps_t *out);
int  holo_pack_pbr_ntc(const holo_pbr_seed_t *seed, const holo_pbr_maps_t *maps,
                       holo_pbr_pack_t *pack, float *recon_luma_out);
void holo_unpack_pbr_ntc(const holo_pbr_pack_t *pack, float recon_luma[HOLO_TEX * HOLO_TEX]);

void holo_rc_init(holo_radiance_cache_t *rc);
uint32_t holo_rc_update_all(holo_radiance_cache_t *rc, const holo_light_t *lights, int nlights);
uint32_t holo_rc_update_diff(holo_radiance_cache_t *rc, const holo_light_t *lights, int nlights,
                             float old_x, float old_y, float old_z, float old_radius,
                             const holo_light_t *new_light);

/* Temporal reprojection on grayscale float frames [w*h] with per-pixel motion (mvx, mvy) */
void holo_temporal_reproject(const float *cur, const float *prev,
                             const float *mvx, const float *mvy,
                             int w, int h, float alpha, float *out);

/* E-Graph shader optimizer targeting WGSL or GLSL ES 3.10 for given mobile/desktop GPU arch */
int holo_optimize_shader(const char *kernel_name, int is_glsl, holo_gpu_arch_t arch,
                         char *out_src, size_t cap, holo_shader_report_t *rep);

#endif
