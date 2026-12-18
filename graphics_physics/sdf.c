#include "gp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float vlen(vec3_t v) { return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z); }
static vec3_t vnorm(vec3_t v) {
    float l = vlen(v);
    return l > 1e-8f ? (vec3_t){ v.x / l, v.y / l, v.z / l } : (vec3_t){ 0, 1, 0 };
}
static float vdot(vec3_t a, vec3_t b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

static float sd_sphere(vec3_t p, float r) { return vlen(p) - r; }
static float sd_box(vec3_t p, vec3_t b) {
    vec3_t q = { fabsf(p.x) - b.x, fabsf(p.y) - b.y, fabsf(p.z) - b.z };
    vec3_t m = { fmaxf(q.x, 0.0f), fmaxf(q.y, 0.0f), fmaxf(q.z, 0.0f) };
    return vlen(m) + fminf(fmaxf(q.x, fmaxf(q.y, q.z)), 0.0f);
}
static float sd_torus(vec3_t p, float R, float r) {
    float qx = sqrtf(p.x * p.x + p.z * p.z) - R;
    return sqrtf(qx * qx + p.y * p.y) - r;
}
static float smin(float a, float b, float k) {
    float h = clampf(0.5f + 0.5f * (b - a) / k, 0.0f, 1.0f);
    return b * (1.0f - h) + a * h - k * h * (1.0f - h);
}

float sdf_scene(vec3_t p) {
    float sp = sd_sphere((vec3_t){ p.x - 0.35f, p.y, p.z }, 0.65f);
    float bx = sd_box((vec3_t){ p.x + 0.45f, p.y, p.z }, (vec3_t){ 0.45f, 0.45f, 0.45f });
    float tr = sd_torus((vec3_t){ p.x, p.y + 0.1f, p.z }, 0.95f, 0.16f);
    float pl = p.y + 0.9f;
    return fminf(pl, smin(smin(sp, bx, 0.28f), tr, 0.18f));
}

int sdf_project_screen(vec3_t world_position, vec3_t camera_position,
                       float vertical_fov_degrees, int width, int height,
                       float *screen_x_out, float *screen_y_out, float *depth_out) {
    if (!screen_x_out || !screen_y_out || !depth_out || width <= 0 || height <= 0 ||
        !isfinite(vertical_fov_degrees) || vertical_fov_degrees < 10.0f ||
        vertical_fov_degrees > 150.0f) return -1;
    float depth = camera_position.z - world_position.z; /* camera looks down -Z */
    if (!isfinite(depth) || depth <= 1.0e-4f) return -2;
    float half_fov = vertical_fov_degrees * (float)M_PI / 360.0f;
    float tan_half = tanf(half_fov);
    if (!isfinite(tan_half) || tan_half <= 0.0f) return -1;
    float dx = world_position.x - camera_position.x;
    float dy = world_position.y - camera_position.y;
    float aspect = (float)width / (float)height;
    float x_ndc = dx / (depth * tan_half * aspect);
    float y_ndc = dy / (depth * tan_half);
    *screen_x_out = (x_ndc + 1.0f) * 0.5f * (float)width;
    *screen_y_out = (1.0f - y_ndc) * 0.5f * (float)height;
    *depth_out = depth;
    return (isfinite(*screen_x_out) && isfinite(*screen_y_out)) ? 0 : -1;
}

static vec3_t calc_normal(vec3_t p) {
    const float e = 1e-3f;
    return vnorm((vec3_t){
        sdf_scene((vec3_t){ p.x + e, p.y, p.z }) - sdf_scene((vec3_t){ p.x - e, p.y, p.z }),
        sdf_scene((vec3_t){ p.x, p.y + e, p.z }) - sdf_scene((vec3_t){ p.x, p.y - e, p.z }),
        sdf_scene((vec3_t){ p.x, p.y, p.z + e }) - sdf_scene((vec3_t){ p.x, p.y, p.z - e })
    });
}

static float soft_shadow(vec3_t ro, vec3_t rd) {
    float res = 1.0f, t = 0.04f;
    for (int i = 0; i < 24 && t < 8.0f; i++) {
        float h = sdf_scene((vec3_t){ ro.x + rd.x * t, ro.y + rd.y * t, ro.z + rd.z * t });
        if (h < 1e-3f) return 0.0f;
        res = fminf(res, 8.0f * h / t);
        t += clampf(h, 0.02f, 0.4f);
    }
    return clampf(res, 0.0f, 1.0f);
}

#define RC_SIZE 4096
typedef struct { uint64_t key; float irrad; uint8_t valid; } rc_entry_t;

static uint64_t rc_hash(vec3_t p, vec3_t n) {
    int32_t px = (int32_t)floorf(p.x * 16.0f), py = (int32_t)floorf(p.y * 16.0f), pz = (int32_t)floorf(p.z * 16.0f);
    int32_t nx = (int32_t)floorf(n.x * 4.0f),  ny = (int32_t)floorf(n.y * 4.0f),  nz = (int32_t)floorf(n.z * 4.0f);
    uint64_t h = (uint64_t)(uint32_t)px * 73856093ULL ^ (uint64_t)(uint32_t)py * 19349663ULL ^
                 (uint64_t)(uint32_t)pz * 83492791ULL ^ ((uint64_t)(uint32_t)nx << 17) ^
                 ((uint64_t)(uint32_t)ny << 29) ^ ((uint64_t)(uint32_t)nz << 41);
    return h ^ (h >> 33);
}

int sdf_render_ppm(const char *path, int width, int height, uint64_t *cache_hits, uint64_t *cache_misses) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", width, height);
    rc_entry_t *rc = (rc_entry_t *)calloc(RC_SIZE, sizeof(rc_entry_t));
    if (!rc) { fclose(f); return -1; }
    uint64_t hits = 0, misses = 0;
    vec3_t ro = { 0.0f, 0.8f, 3.4f };
    vec3_t ld = vnorm((vec3_t){ 0.7f, 1.0f, 0.6f });

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float u = (2.0f * ((float)x + 0.5f) / (float)width - 1.0f) * ((float)width / (float)height);
            float v = 1.0f - 2.0f * ((float)y + 0.5f) / (float)height;
            vec3_t rd = vnorm((vec3_t){ u, v - 0.18f, -1.8f });
            float t = 0.0f; int hit = 0;
            for (int s = 0; s < 64 && t < 16.0f; s++) {
                float d = sdf_scene((vec3_t){ ro.x + rd.x * t, ro.y + rd.y * t, ro.z + rd.z * t });
                if (d < 1e-3f) { hit = 1; break; }
                t += d;
            }
            float r = 0.04f, g = 0.08f + 0.08f * (1.0f - (float)y / (float)height), b = 0.18f;
            if (hit) {
                vec3_t p = { ro.x + rd.x * t, ro.y + rd.y * t, ro.z + rd.z * t };
                vec3_t n = calc_normal(p);
                uint64_t k = rc_hash(p, n);
                rc_entry_t *e = &rc[k & (RC_SIZE - 1)];
                float diff;
                if (e->valid && e->key == k) { diff = e->irrad; hits++; }
                else {
                    diff = fmaxf(vdot(n, ld), 0.0f) * (0.25f + 0.75f * soft_shadow(p, ld)) + 0.12f;
                    e->key = k; e->irrad = diff; e->valid = 1; misses++;
                }
                r = (0.25f + 0.55f * (0.5f + 0.5f * n.x)) * diff;
                g = (0.45f + 0.40f * (0.5f + 0.5f * n.y)) * diff;
                b = (0.85f + 0.15f * (0.5f + 0.5f * n.z)) * diff;
            }
            uint8_t px[3] = {
                (uint8_t)(clampf(sqrtf(r), 0.0f, 1.0f) * 255.0f),
                (uint8_t)(clampf(sqrtf(g), 0.0f, 1.0f) * 255.0f),
                (uint8_t)(clampf(sqrtf(b), 0.0f, 1.0f) * 255.0f)
            };
            fwrite(px, 1, 3, f);
        }
    }
    free(rc);
    fclose(f);
    if (cache_hits) *cache_hits = hits;
    if (cache_misses) *cache_misses = misses;
    return 0;
}

/* Tiny SIREN Neural SDF */
static uint32_t srng = 42u;
static float srandf(void) {
    srng = srng * 1664525u + 1013904223u;
    return ((float)(srng >> 8) / 8388608.0f) - 1.0f;
}

void siren_init(siren_sdf_t *net, float omega) {
    srng = 1337u;
    net->omega = omega;
    for (int h = 0; h < SIREN_H; h++) {
        for (int i = 0; i < 3; i++) net->w1[h][i] = srandf() * 0.6f;
        net->b1[h] = srandf() * 0.2f;
        net->w2[h] = srandf() * 0.4f;
    }
    net->b2 = 0.0f;
}

float siren_eval(const siren_sdf_t *net, vec3_t p) {
    float out = net->b2;
    for (int h = 0; h < SIREN_H; h++) {
        float z = net->omega * (net->w1[h][0] * p.x + net->w1[h][1] * p.y + net->w1[h][2] * p.z + net->b1[h]);
        out += net->w2[h] * sinf(z);
    }
    return out;
}

float siren_train_sphere(siren_sdf_t *net, float radius, int steps, float lr) {
    float last_loss = 0.0f;
    for (int s = 0; s < steps; s++) {
        vec3_t p = { srandf(), srandf(), srandf() };
        float tgt = vlen(p) - radius;
        float z[SIREN_H], a[SIREN_H];
        float pred = net->b2;
        for (int h = 0; h < SIREN_H; h++) {
            z[h] = net->omega * (net->w1[h][0] * p.x + net->w1[h][1] * p.y + net->w1[h][2] * p.z + net->b1[h]);
            a[h] = sinf(z[h]);
            pred += net->w2[h] * a[h];
        }
        float err = pred - tgt;
        last_loss = err * err;
        net->b2 -= lr * err;
        for (int h = 0; h < SIREN_H; h++) {
            float dz = err * net->w2[h] * cosf(z[h]) * net->omega;
            net->w2[h] -= lr * err * a[h];
            net->w1[h][0] -= lr * dz * p.x;
            net->w1[h][1] -= lr * dz * p.y;
            net->w1[h][2] -= lr * dz * p.z;
            net->b1[h] -= lr * dz;
        }
    }
    /* Eval MAE over fixed grid */
    double mse = 0.0; int cnt = 0;
    for (int ix = -2; ix <= 2; ix++)
        for (int iy = -2; iy <= 2; iy++)
            for (int iz = -2; iz <= 2; iz++) {
                vec3_t p = { ix * 0.35f, iy * 0.35f, iz * 0.35f };
                float d = siren_eval(net, p) - (vlen(p) - radius);
                mse += (double)(d * d); cnt++;
            }
    (void)last_loss;
    return (float)sqrt(mse / (double)cnt);
}
