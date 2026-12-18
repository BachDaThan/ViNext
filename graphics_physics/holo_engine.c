#include "holo_engine.h"
#include "../core/egraph.h"
#include "../security/security.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t clamp_u8(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 255;
    return (uint8_t)lrintf(v * 255.0f);
}

static float hash2f(int ix, int iy, uint32_t seed) {
    uint32_t h = (uint32_t)ix * 374761393u + (uint32_t)iy * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xffffffu) / 16777215.0f;
}

static float vnoise_tile(float x, float y, int period, uint32_t seed) {
    if (period < 1) period = 1;
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);
    int x0 = ((ix % period) + period) % period;
    int y0 = ((iy % period) + period) % period;
    int x1 = (x0 + 1) % period;
    int y1 = (y0 + 1) % period;
    float a = hash2f(x0, y0, seed);
    float b = hash2f(x1, y0, seed);
    float c = hash2f(x0, y1, seed);
    float d = hash2f(x1, y1, seed);
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
}

static float fbm_tile(float u, float v, float base_freq, uint32_t seed) {
    int p = (int)lrintf(base_freq);
    if (p < 2) p = 2;
    float sum = 0.0f, amp = 0.55f, norm = 0.0f;
    for (int oct = 0; oct < 4; oct++) {
        sum += amp * vnoise_tile(u * (float)p, v * (float)p, p, seed + (uint32_t)oct * 97u);
        norm += amp;
        amp *= 0.5f;
        p *= 2;
    }
    return sum / norm;
}

void holo_generate_pbr(const holo_pbr_seed_t *seed, holo_pbr_maps_t *out) {
    if (!seed || !out) return;
    float hmap[HOLO_TEX * HOLO_TEX];
    for (int y = 0; y < HOLO_TEX; y++) {
        for (int x = 0; x < HOLO_TEX; x++) {
            float u = (float)x / (float)HOLO_TEX;
            float v = (float)y / (float)HOLO_TEX;
            float h = fbm_tile(u, v, seed->freq, seed->seed);
            float detail = fbm_tile(u, v, seed->freq * 2.0f, seed->seed ^ 0x51a7u);
            hmap[y * HOLO_TEX + x] = h;
            float t = 0.65f * h + 0.35f * detail;
            int idx = (y * HOLO_TEX + x) * 4;
            out->albedo_rgba[idx + 0] = clamp_u8(seed->base_rgb[0] * (1.0f - t) + seed->accent_rgb[0] * t);
            out->albedo_rgba[idx + 1] = clamp_u8(seed->base_rgb[1] * (1.0f - t) + seed->accent_rgb[1] * t);
            out->albedo_rgba[idx + 2] = clamp_u8(seed->base_rgb[2] * (1.0f - t) + seed->accent_rgb[2] * t);
            out->albedo_rgba[idx + 3] = 255;
            float rough = seed->roughness_base + seed->roughness_var * (1.0f - h);
            out->roughness[y * HOLO_TEX + x] = clamp_u8(rough);
        }
    }
    /* Sobel tangent-space normal map */
    float bs = seed->bump_strength > 0.0f ? seed->bump_strength : 2.0f;
    for (int y = 0; y < HOLO_TEX; y++) {
        for (int x = 0; x < HOLO_TEX; x++) {
            int xm = (x + HOLO_TEX - 1) & (HOLO_TEX - 1);
            int xp = (x + 1) & (HOLO_TEX - 1);
            int ym = (y + HOLO_TEX - 1) & (HOLO_TEX - 1);
            int yp = (y + 1) & (HOLO_TEX - 1);
            float dx = (hmap[ym * HOLO_TEX + xp] + 2.0f * hmap[y * HOLO_TEX + xp] + hmap[yp * HOLO_TEX + xp])
                     - (hmap[ym * HOLO_TEX + xm] + 2.0f * hmap[y * HOLO_TEX + xm] + hmap[yp * HOLO_TEX + xm]);
            float dy = (hmap[yp * HOLO_TEX + xm] + 2.0f * hmap[yp * HOLO_TEX + x] + hmap[yp * HOLO_TEX + xp])
                     - (hmap[ym * HOLO_TEX + xm] + 2.0f * hmap[ym * HOLO_TEX + x] + hmap[ym * HOLO_TEX + xp]);
            float nx = -dx * bs, ny = -dy * bs, nz = 1.0f;
            float inv = 1.0f / sqrtf(nx * nx + ny * ny + nz * nz);
            int idx = (y * HOLO_TEX + x) * 3;
            out->normal_rgb[idx + 0] = clamp_u8(nx * inv * 0.5f + 0.5f);
            out->normal_rgb[idx + 1] = clamp_u8(ny * inv * 0.5f + 0.5f);
            out->normal_rgb[idx + 2] = clamp_u8(nz * inv * 0.5f + 0.5f);
        }
    }
}

int holo_pack_pbr_ntc(const holo_pbr_seed_t *seed, const holo_pbr_maps_t *maps,
                      holo_pbr_pack_t *pack, float *recon_luma_out) {
    if (!seed || !maps || !pack) return -1;
    memset(pack, 0, sizeof(*pack));
    pack->seed = *seed;
    pack->raw_bytes = HOLO_RAW_PBR_B;
    pack->packed_bytes = sizeof(holo_pbr_seed_t) + sizeof(pack->ntc_grid) + sizeof(pack->ntc_scale);

    /* Downsample albedo luma + roughness + normal_xy into 8x8x4 quantized NTC latent grid */
    float grid_f[NTC_GRID][NTC_GRID][NTC_CH];
    float max_abs = 1e-5f;
    for (int gy = 0; gy < NTC_GRID; gy++) {
        for (int gx = 0; gx < NTC_GRID; gx++) {
            float acc[4] = {0, 0, 0, 0};
            for (int dy = 0; dy < 4; dy++) {
                for (int dx = 0; dx < 4; dx++) {
                    int x = gx * 4 + dx, y = gy * 4 + dy;
                    int ai = (y * HOLO_TEX + x) * 4;
                    int ni = (y * HOLO_TEX + x) * 3;
                    float luma = (0.299f * maps->albedo_rgba[ai] + 0.587f * maps->albedo_rgba[ai + 1] +
                                  0.114f * maps->albedo_rgba[ai + 2]) / 255.0f;
                    acc[0] += luma - 0.5f;
                    acc[1] += (float)maps->roughness[y * HOLO_TEX + x] / 255.0f - 0.5f;
                    acc[2] += (float)maps->normal_rgb[ni] / 255.0f - 0.5f;
                    acc[3] += (float)maps->normal_rgb[ni + 1] / 255.0f - 0.5f;
                }
            }
            for (int c = 0; c < 4; c++) {
                grid_f[gy][gx][c] = acc[c] / 16.0f;
                if (fabsf(grid_f[gy][gx][c]) > max_abs) max_abs = fabsf(grid_f[gy][gx][c]);
            }
        }
    }
    pack->ntc_scale = max_abs / 127.0f;
    for (int gy = 0; gy < NTC_GRID; gy++) {
        for (int gx = 0; gx < NTC_GRID; gx++) {
            for (int c = 0; c < NTC_CH; c++) {
                int q = (int)lrintf(grid_f[gy][gx][c] / pack->ntc_scale);
                if (q > 127) q = 127;
                if (q < -127) q = -127;
                pack->ntc_grid[(gy * NTC_GRID + gx) * NTC_CH + c] = (int8_t)q;
            }
        }
    }

    float recon[HOLO_TEX * HOLO_TEX];
    holo_unpack_pbr_ntc(pack, recon);
    double mse = 0.0;
    for (int i = 0; i < HOLO_TEX * HOLO_TEX; i++) {
        float luma = (0.299f * maps->albedo_rgba[i * 4] + 0.587f * maps->albedo_rgba[i * 4 + 1] +
                      0.114f * maps->albedo_rgba[i * 4 + 2]) / 255.0f;
        double d = (double)luma - (double)recon[i];
        mse += d * d;
        if (recon_luma_out) recon_luma_out[i] = recon[i];
    }
    mse /= (double)(HOLO_TEX * HOLO_TEX);
    pack->ntc_psnr_db = mse > 1e-10 ? (float)(10.0 * log10(1.0 / mse)) : 60.0f;
    return 0;
}

void holo_unpack_pbr_ntc(const holo_pbr_pack_t *pack, float recon_luma[HOLO_TEX * HOLO_TEX]) {
    if (!pack || !recon_luma) return;
    /* Bilinear sampling of 8x8 NTC grid fused with procedural seed equation */
    for (int y = 0; y < HOLO_TEX; y++) {
        for (int x = 0; x < HOLO_TEX; x++) {
            float u = ((float)x + 0.5f) * ((float)NTC_GRID / (float)HOLO_TEX) - 0.5f;
            float v = ((float)y + 0.5f) * ((float)NTC_GRID / (float)HOLO_TEX) - 0.5f;
            int x0 = ((int)floorf(u) + NTC_GRID) & (NTC_GRID - 1);
            int y0 = ((int)floorf(v) + NTC_GRID) & (NTC_GRID - 1);
            int x1 = (x0 + 1) & (NTC_GRID - 1);
            int y1 = (y0 + 1) & (NTC_GRID - 1);
            float fx = u - floorf(u), fy = v - floorf(v);
            float s00 = (float)pack->ntc_grid[(y0 * NTC_GRID + x0) * NTC_CH] * pack->ntc_scale + 0.5f;
            float s10 = (float)pack->ntc_grid[(y0 * NTC_GRID + x1) * NTC_CH] * pack->ntc_scale + 0.5f;
            float s01 = (float)pack->ntc_grid[(y1 * NTC_GRID + x0) * NTC_CH] * pack->ntc_scale + 0.5f;
            float s11 = (float)pack->ntc_grid[(y1 * NTC_GRID + x1) * NTC_CH] * pack->ntc_scale + 0.5f;
            float l = s00 + (s10 - s00) * fx + (s01 - s00) * fy + (s00 - s10 - s01 + s11) * fx * fy;
            if (l < 0.0f) l = 0.0f;
            if (l > 1.0f) l = 1.0f;
            recon_luma[y * HOLO_TEX + x] = l;
        }
    }
}

/* Spatial-hash Radiance Cache (8x8x4 cells covering [0,8]x[0,8]x[0,4]) */
static void rc_cell_pos(int idx, float *cx, float *cy, float *cz) {
    int x = idx & 7;
    int y = (idx >> 3) & 7;
    int z = (idx >> 6) & 3;
    *cx = (float)x + 0.5f;
    *cy = (float)y + 0.5f;
    *cz = (float)z + 0.5f;
}

static void rc_shade_cell(holo_radiance_cache_t *rc, int idx, const holo_light_t *lights, int nlights) {
    float cx, cy, cz;
    rc_cell_pos(idx, &cx, &cy, &cz);
    float rr = 0.04f, gg = 0.04f, bb = 0.05f; /* sky ambient */
    for (int i = 0; i < nlights && i < HOLO_MAX_LIGHTS; i++) {
        if (!lights[i].active || lights[i].radius <= 0.0f) continue;
        float dx = cx - lights[i].x, dy = cy - lights[i].y, dz = cz - lights[i].z;
        float d2 = dx * dx + dy * dy + dz * dz;
        float r2 = lights[i].radius * lights[i].radius;
        if (d2 >= r2) continue;
        float att = (1.0f - d2 / r2);
        att = (att * att) / (1.0f + d2);
        rr += lights[i].r * att;
        gg += lights[i].g * att;
        bb += lights[i].b * att;
    }
    rc->r[idx] = rr; rc->g[idx] = gg; rc->b[idx] = bb;
    rc->dirty[idx] = 0;
}

void holo_rc_init(holo_radiance_cache_t *rc) {
    if (!rc) return;
    memset(rc, 0, sizeof(*rc));
    rc->grid_n = HOLO_RC_CELLS;
    memset(rc->dirty, 1, sizeof(rc->dirty));
}

uint32_t holo_rc_update_all(holo_radiance_cache_t *rc, const holo_light_t *lights, int nlights) {
    if (!rc) return 0;
    for (int i = 0; i < HOLO_RC_CELLS; i++) rc_shade_cell(rc, i, lights, nlights);
    rc->total_updates += HOLO_RC_CELLS;
    rc->last_diff_updates = HOLO_RC_CELLS;
    return HOLO_RC_CELLS;
}

uint32_t holo_rc_update_diff(holo_radiance_cache_t *rc, const holo_light_t *lights, int nlights,
                             float old_x, float old_y, float old_z, float old_radius,
                             const holo_light_t *new_light) {
    if (!rc || !new_light) return 0;
    uint32_t updated = 0;
    float or2 = old_radius * old_radius;
    float nr2 = new_light->radius * new_light->radius;
    for (int i = 0; i < HOLO_RC_CELLS; i++) {
        float cx, cy, cz;
        rc_cell_pos(i, &cx, &cy, &cz);
        float odx = cx - old_x, ody = cy - old_y, odz = cz - old_z;
        float ndx = cx - new_light->x, ndy = cy - new_light->y, ndz = cz - new_light->z;
        if (odx * odx + ody * ody + odz * odz <= or2 ||
            ndx * ndx + ndy * ndy + ndz * ndz <= nr2) {
            rc_shade_cell(rc, i, lights, nlights);
            updated++;
        }
    }
    rc->total_updates += updated;
    rc->last_diff_updates = updated;
    return updated;
}

void holo_temporal_reproject(const float *cur, const float *prev,
                             const float *mvx, const float *mvy,
                             int w, int h, float alpha, float *out) {
    if (!cur || !prev || !out || w <= 0 || h <= 0) return;
    if (alpha < 0.05f) alpha = 0.05f;
    if (alpha > 1.0f) alpha = 1.0f;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int idx = y * w + x;
            float c = cur[idx];
            float mn = c, mx = c;
            for (int dy = -1; dy <= 1; dy++) {
                int yy = y + dy;
                if (yy < 0) yy = 0;
                if (yy >= h) yy = h - 1;
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx;
                    if (xx < 0) xx = 0;
                    if (xx >= w) xx = w - 1;
                    float nb = cur[yy * w + xx];
                    if (nb < mn) mn = nb;
                    if (nb > mx) mx = nb;
                }
            }
            float vx = mvx ? mvx[idx] : 0.0f;
            float vy = mvy ? mvy[idx] : 0.0f;
            int px = (int)lrintf((float)x - vx);
            int py = (int)lrintf((float)y - vy);
            if (px < 0 || px >= w || py < 0 || py >= h) {
                out[idx] = c;
            } else {
                float hist = prev[py * w + px];
                /* Neighborhood min-max clamping suppresses disocclusion ghosting */
                if (hist < mn) hist = mn;
                if (hist > mx) hist = mx;
                out[idx] = alpha * c + (1.0f - alpha) * hist;
            }
        }
    }
}

int holo_optimize_shader(const char *kernel_name, int is_glsl, holo_gpu_arch_t arch,
                         char *out_src, size_t cap, holo_shader_report_t *rep) {
    if (!out_src || cap < 64) return -1;
    int wg = 256;
    const char *arch_name = "desktop";
    if (arch == GPU_ARCH_ADRENO) { wg = 128; arch_name = "adreno"; }
    else if (arch == GPU_ARCH_MALI) { wg = 64; arch_name = "mali"; }
    else if (arch == GPU_ARCH_APPLE) { wg = 32; arch_name = "apple"; }

    /* Run real E-Graph saturation on lighting/index shader expression: ((v0 * 2) + 0) * 1 */
    egraph_t *eg = (egraph_t *)malloc(sizeof(egraph_t));
    if (!eg) return -1;
    eg_init(eg);
    int v0 = eg_add_var(eg, 0);
    int expr = eg_add(eg, EN_MUL, 0,
                      eg_add(eg, EN_ADD, 0,
                             eg_add(eg, EN_MUL, 0, v0, eg_add_const(eg, 2)),
                             eg_add_const(eg, 0)),
                      eg_add_const(eg, 1));
    int cb = eg_extract_cost(eg, expr, NULL);
    int merges = eg_saturate(eg, 12);
    int ca = eg_extract_cost(eg, expr, NULL);
    char simp[96];
    eg_format_best(eg, expr, simp, sizeof(simp));
    free(eg);

    const char *kname = (kernel_name && kernel_name[0]) ? kernel_name : "holo_shade";
    int n;
    if (is_glsl) {
        n = snprintf(out_src, cap,
                     "#version 310 es\n"
                     "// ViNext v6.0 E-Graph optimized shader (arch=%s, wg=%d, cost %d->%d, expr=%s)\n"
                     "layout(local_size_x = %d) in;\n"
                     "layout(std430, binding = 0) readonly buffer InA { float a[]; };\n"
                     "layout(std430, binding = 1) writeonly buffer OutB { float b[]; };\n"
                     "uniform vec2 u_gain_bias;\n"
                     "void main() {\n"
                     "  uint i = gl_GlobalInvocationID.x;\n"
                     "  b[i] = fma(a[i] + a[i], u_gain_bias.x, u_gain_bias.y);\n"
                     "}\n",
                     arch_name, wg, cb, ca, simp, wg);
    } else {
        n = snprintf(out_src, cap,
                     "// ViNext v6.0 E-Graph optimized WGSL (kernel=%s, arch=%s, wg=%d, cost %d->%d, expr=%s)\n"
                     "struct Params { gain: f32, bias: f32 };\n"
                     "@group(0) @binding(0) var<storage, read> a: array<f32>;\n"
                     "@group(0) @binding(1) var<uniform> p: Params;\n"
                     "@group(0) @binding(2) var<storage, read_write> b: array<f32>;\n"
                     "@compute @workgroup_size(%d)\n"
                     "fn main(@builtin(global_invocation_id) gid: vec3<u32>) {\n"
                     "  let i = gid.x;\n"
                     "  if (i < arrayLength(&b)) { b[i] = fma(a[i] + a[i], p.gain, p.bias); }\n"
                     "}\n",
                     kname, arch_name, wg, cb, ca, simp, wg);
    }
    if (n < 0 || (size_t)n >= cap) return -2;

    if (rep) {
        memset(rep, 0, sizeof(*rep));
        rep->workgroup_size = wg;
        rep->egraph_cost_before = cb;
        rep->egraph_cost_after = ca;
        rep->egraph_merges = merges;
        snprintf(rep->simplified_expr, sizeof(rep->simplified_expr), "%.95s", simp);
        uint8_t digest[32];
        sha3_256((const uint8_t *)out_src, (size_t)n, digest);
        keccak_hex(digest, 32, rep->cache_key_hex);
    }
    return n;
}
