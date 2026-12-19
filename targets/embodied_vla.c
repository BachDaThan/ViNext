/*
 * ViNext v8.0 Genesis-Reality — Programmable Matter & Embodied Physical World Interface
 *   - 128-catom Claytronics swarm assembler (SDF surface projection + 2-opt assignment
 *     + 10 kHz PID control + collision repulsion + PINO thermal budget + PG_MATTER_PLAN=8)
 *   - 6-DOF IMU complementary quaternion filter + 24^3 Curless-Levoy TSDF + VLA reflex guard
 */
#include "embodied_vla.h"
#include "evla_snapshot.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline vec3_t v3(float x, float y, float z) { vec3_t r = {x, y, z}; return r; }
static inline vec3_t v3_add(vec3_t a, vec3_t b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline vec3_t v3_sub(vec3_t a, vec3_t b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline vec3_t v3_mul(vec3_t a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float  v3_dot(vec3_t a, vec3_t b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline float  v3_len(vec3_t a) { return sqrtf(v3_dot(a, a)); }
static inline vec3_t v3_norm(vec3_t a) {
    float l = v3_len(a);
    return (l > 1e-7f) ? v3_mul(a, 1.0f / l) : v3(0, 0, 0);
}
static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

static uint64_t ev_rng(uint64_t *st) {
    uint64_t x = *st;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    *st = x;
    return x * 0x2545F4914F6CDD1DULL;
}
static float ev_randf(uint64_t *st) {
    return (float)((ev_rng(st) >> 40) * (1.0 / 16777216.0));
}

float evla_eval_shape_sdf(evla_shape_t shape, vec3_t p) {
    switch (shape) {
    case EVLA_SHAPE_SPHERE:
        return v3_len(p) - 0.80f;
    case EVLA_SHAPE_TORUS: {
        float qx = hypotf(p.x, p.z) - 0.70f;
        return hypotf(qx, p.y) - 0.25f;
    }
    case EVLA_SHAPE_BOX: {
        float dx = fabsf(p.x) - 0.60f;
        float dy = fabsf(p.y) - 0.60f;
        float dz = fabsf(p.z) - 0.60f;
        float out = v3_len(v3(fmaxf(dx, 0), fmaxf(dy, 0), fmaxf(dz, 0)));
        float in = fminf(fmaxf(dx, fmaxf(dy, dz)), 0.0f);
        return out + in;
    }
    case EVLA_SHAPE_SCENE:
    default:
        return sdf_scene(p);
    }
}

static vec3_t sdf_grad(evla_shape_t shape, vec3_t p) {
    const float e = 1e-3f;
    float gx = evla_eval_shape_sdf(shape, v3(p.x + e, p.y, p.z)) - evla_eval_shape_sdf(shape, v3(p.x - e, p.y, p.z));
    float gy = evla_eval_shape_sdf(shape, v3(p.x, p.y + e, p.z)) - evla_eval_shape_sdf(shape, v3(p.x, p.y - e, p.z));
    float gz = evla_eval_shape_sdf(shape, v3(p.x, p.y, p.z + e)) - evla_eval_shape_sdf(shape, v3(p.x, p.y, p.z - e));
    return v3_norm(v3(gx, gy, gz));
}

int evla_matter_assemble(evla_shape_t shape, int catom_count, int steps, uint64_t seed,
                         pg_shard_t *shard_out, evla_matter_report_t *rep) {
    return evla_matter_assemble_gated(shape, catom_count, steps, seed, shard_out, rep,
                                     NULL, NULL, NULL, 0, NULL, 0, NULL);
}

int evla_matter_assemble_gated(evla_shape_t shape, int catom_count, int steps, uint64_t seed,
                              pg_shard_t *shard_out, evla_matter_report_t *rep,
                              evla_power_gate_fn gate, void *context,
                              const uint8_t *resume, size_t resume_size,
                              uint8_t *checkpoint, size_t checkpoint_cap, size_t *checkpoint_size) {
    if (!rep || catom_count < 4 || catom_count > EVLA_MAX_CATOMS || steps < 20 ||
        (unsigned)shape > EVLA_SHAPE_SCENE || (!resume && resume_size) ||
        (gate && (!checkpoint || !checkpoint_size))) return -1;
    if (checkpoint_size) *checkpoint_size = 0;
    memset(rep, 0, sizeof(*rep));
    rep->shape = shape;
    rep->catom_count = catom_count;
    rep->steps = steps;

    evla_catom_t cats[EVLA_MAX_CATOMS];
    vec3_t targets[EVLA_MAX_CATOMS];
    memset(cats, 0, sizeof(cats));
    uint64_t rng = seed ? seed : 0x88881234ABCDEF01ULL;

    /* 1. Generate Fibonacci-sphere target seeds and snap onto SDF zero-level-set */
    const float ga = (float)(M_PI * (3.0 - sqrt(5.0)));
    for (int i = 0; i < catom_count; i++) {
        float y = 1.0f - (2.0f * ((float)i + 0.5f)) / (float)catom_count;
        float rad = sqrtf(fmaxf(0.0f, 1.0f - y * y));
        float th = ga * (float)i;
        vec3_t p = v3(cosf(th) * rad * 1.15f, y * 1.15f, sinf(th) * rad * 1.15f);
        for (int it = 0; it < 20; it++) {
            float d = evla_eval_shape_sdf(shape, p);
            if (fabsf(d) < 1e-4f) break;
            p = v3_sub(p, v3_mul(sdf_grad(shape, p), d * 0.85f));
        }
        targets[i] = p;
        /* Initial catoms placed on a jittered ground staging slab (y = -1.6) */
        int gx = i % 12, gz = i / 12;
        cats[i].pos = v3(-1.1f + 0.2f * gx + 0.03f * (ev_randf(&rng) - 0.5f),
                         -1.6f,
                         -1.1f + 0.2f * gz + 0.03f * (ev_randf(&rng) - 0.5f));
    }

    /* 2. 2-opt swap refinement minimizing total squared travel distance (assignment) */
    for (int pass = 0; pass < 6; pass++) {
        int improved = 0;
        for (int i = 0; i < catom_count; i++) {
            for (int j = i + 1; j < catom_count; j++) {
                float d_cur = v3_dot(v3_sub(cats[i].pos, targets[i]), v3_sub(cats[i].pos, targets[i])) +
                              v3_dot(v3_sub(cats[j].pos, targets[j]), v3_sub(cats[j].pos, targets[j]));
                float d_swp = v3_dot(v3_sub(cats[i].pos, targets[j]), v3_sub(cats[i].pos, targets[j])) +
                              v3_dot(v3_sub(cats[j].pos, targets[i]), v3_sub(cats[j].pos, targets[i]));
                if (d_swp + 1e-6f < d_cur) {
                    vec3_t tmp = targets[i]; targets[i] = targets[j]; targets[j] = tmp;
                    improved = 1;
                }
            }
        }
        if (!improved) break;
    }
    double init_err = 0.0;
    for (int i = 0; i < catom_count; i++) {
        cats[i].target = targets[i];
        init_err += (double)v3_len(v3_sub(cats[i].target, cats[i].pos));
    }
    rep->init_mean_err_m = init_err / (double)catom_count;

    /* 3. PINO spectral thermal budget check (1D heat equation dissipation operator) */
    double pde_err = 0.0;
    double l2_err = pino_heat_solve_and_verify(64, 0.08, 0.10, &pde_err);
    rep->pino_pde_err = pde_err;
    rep->pino_l2_err = l2_err;
    rep->thermal_throttle = (l2_err < 1e-3 && catom_count <= 96) ? 1.0 : 0.90;

    /* 4. 10 kHz-style critically damped PID loop (dt_eff = 0.02 s = 200 x 100 us sub-ticks)
     *    + pairwise repulsion collision avoidance (d_min = 0.08 m) */
    const float dt = 0.02f;
    const float kp = 14.0f, ki = 0.4f, kd = 7.5f;
    const float d_min = 0.08f, k_rep = 28.0f, max_acc = 24.0f * (float)rep->thermal_throttle;
    int col_prevented = 0;

    uint32_t completed = 0;
    if (resume) {
        unsigned saved_count;
        evla_shape_t saved_shape;
        if (evla_rehydrate(cats, EVLA_MAX_CATOMS, &saved_count, &saved_shape, &completed, resume, resume_size) ||
            saved_count != (unsigned)catom_count || saved_shape != shape || completed > (uint32_t)steps) return -1;
        for (unsigned i = 0; i < saved_count; ++i)
            if (cats[i].target.x != targets[i].x || cats[i].target.y != targets[i].y ||
                cats[i].target.z != targets[i].z) return -1;
    }
    for (int s = (int)completed; s < steps; s++) {
        if (gate) {
            int power = gate(context, (uint32_t)s);
            if (power < 0) return -1;
            if (!power) {
                *checkpoint_size = evla_dehydrate(cats, (unsigned)catom_count, shape, (uint32_t)s,
                                                  checkpoint, checkpoint_cap);
                return *checkpoint_size ? 1 : -1;
            }
        }
        for (int i = 0; i < catom_count; i++) {
            vec3_t e = v3_sub(cats[i].target, cats[i].pos);
            cats[i].err_int = v3_add(cats[i].err_int, v3_mul(e, dt));
            cats[i].err_int.x = clampf(cats[i].err_int.x, -1.0f, 1.0f);
            cats[i].err_int.y = clampf(cats[i].err_int.y, -1.0f, 1.0f);
            cats[i].err_int.z = clampf(cats[i].err_int.z, -1.0f, 1.0f);
            vec3_t de = (s == 0) ? v3(0, 0, 0) : v3_mul(v3_sub(e, cats[i].err_prev), 1.0f / dt);
            cats[i].err_prev = e;
            vec3_t acc = v3_add(v3_add(v3_mul(e, kp), v3_mul(cats[i].err_int, ki)), v3_mul(de, kd));

            /* Repulsion from neighbors closer than d_min */
            for (int j = 0; j < catom_count; j++) {
                if (i == j) continue;
                vec3_t diff = v3_sub(cats[i].pos, cats[j].pos);
                float dist = v3_len(diff);
                if (dist > 1e-5f && dist < d_min) {
                    acc = v3_add(acc, v3_mul(diff, k_rep * (d_min - dist) / dist));
                    if (j > i) col_prevented++;
                }
            }
            float al = v3_len(acc);
            if (al > max_acc) acc = v3_mul(acc, max_acc / al);
            cats[i].vel = v3_add(cats[i].vel, v3_mul(acc, dt));
            cats[i].pos = v3_add(cats[i].pos, v3_mul(cats[i].vel, dt));
        }
    }

    double fin_err = 0.0, max_sdf = 0.0, min_pair = 1e9;
    int16_t xyz_mm[EVLA_MAX_CATOMS * 3];
    for (int i = 0; i < catom_count; i++) {
        fin_err += (double)v3_len(v3_sub(cats[i].target, cats[i].pos));
        double sd = fabs((double)evla_eval_shape_sdf(shape, cats[i].pos));
        if (sd > max_sdf) max_sdf = sd;
        xyz_mm[i * 3 + 0] = (int16_t)clampf(cats[i].pos.x * 1000.0f, -32000.0f, 32000.0f);
        xyz_mm[i * 3 + 1] = (int16_t)clampf(cats[i].pos.y * 1000.0f, -32000.0f, 32000.0f);
        xyz_mm[i * 3 + 2] = (int16_t)clampf(cats[i].pos.z * 1000.0f, -32000.0f, 32000.0f);
        for (int j = i + 1; j < catom_count; j++) {
            double pd = (double)v3_len(v3_sub(cats[i].pos, cats[j].pos));
            if (pd < min_pair) min_pair = pd;
        }
    }
    rep->final_mean_err_m = fin_err / (double)catom_count;
    rep->final_max_sdf_m = max_sdf;
    rep->min_pair_dist_m = min_pair;
    rep->collisions_prevented = col_prevented;

    /* 5. Package & verify PG_MATTER_PLAN (kind=8) ProofGrid shard with SLH-DSA */
    pg_shard_t local_shard = {0};
    uint32_t err_um = (uint32_t)(rep->final_mean_err_m * 1e6);
    uint32_t th_q16 = (uint32_t)(rep->thermal_throttle * 65536.0);
    if (pg_make_matter_plan_shard(&local_shard, 8001u, (uint32_t)shape,
                                  (uint16_t)catom_count, (uint16_t)shape,
                                  err_um, th_q16, xyz_mm, (size_t)(catom_count * 3)) == 0) {
        uint8_t s48[48], h1[32], h2[32];
        const char *lbl = "vinext-matter-swarm-v8";
        sha3_256((const uint8_t *)lbl, strlen(lbl), h1);
        sha3_256(h1, 32, h2);
        memcpy(s48, h1, 32); memcpy(s48 + 32, h2, 16);
        slh_pk_t pk; slh_sk_t sk;
        slh_keygen(s48, &pk, &sk);
        pg_receipt_t rcpt;
        pg_trustlist_t tl;
        pg_trust_init(&tl);
        pg_trust_add(&tl, &pk);
        if (pg_solve_shard(&local_shard, &sk, &rcpt) == PG_OK &&
            pg_verify_receipt(&local_shard, &rcpt, &tl) == PG_OK) {
            rep->shard_verified = 1;
        }
        if (shard_out) *shard_out = local_shard;
    }
    return 0;
}

/* ==========================================================================
 * 6-DOF IMU Quaternion Filter + 24^3 TSDF Fusion + VLA Reflex Guard
 * ========================================================================== */
void evla_pose_init(evla_pose_t *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->qw = 1.0f;
}

void evla_imu_update(evla_pose_t *p, vec3_t g, vec3_t a, float dt) {
    if (!p || dt <= 0.0f) return;
    float qw = p->qw, qx = p->qx, qy = p->qy, qz = p->qz;
    /* Normalize accelerometer and compute Mahony gravity-alignment feedback */
    float an = v3_len(a);
    float ex = 0, ey = 0, ez = 0;
    if (an > 0.1f) {
        float ax = a.x / an, ay = a.y / an, az = a.z / an;
        /* Estimated gravity direction from quaternion (world +Z up) */
        float vx = 2.0f * (qx * qz - qw * qy);
        float vy = 2.0f * (qw * qx + qy * qz);
        float vz = qw * qw - qx * qx - qy * qy + qz * qz;
        /* Cross product a x v */
        ex = ay * vz - az * vy;
        ey = az * vx - ax * vz;
        ez = ax * vy - ay * vx;
    }
    const float kp_imu = 4.0f;
    float gx = g.x + kp_imu * ex;
    float gy = g.y + kp_imu * ey;
    float gz = g.z + kp_imu * ez;

    float dq0 = 0.5f * (-qx * gx - qy * gy - qz * gz);
    float dq1 = 0.5f * ( qw * gx + qy * gz - qz * gy);
    float dq2 = 0.5f * ( qw * gy - qx * gz + qz * gx);
    float dq3 = 0.5f * ( qw * gz + qx * gy - qy * gx);
    qw += dq0 * dt; qx += dq1 * dt; qy += dq2 * dt; qz += dq3 * dt;
    float inv = 1.0f / fmaxf(1e-7f, sqrtf(qw * qw + qx * qx + qy * qy + qz * qz));
    p->qw = qw * inv; p->qx = qx * inv; p->qy = qy * inv; p->qz = qz * inv;
}

void evla_tsdf_init(evla_tsdf_t *g, vec3_t origin, float voxel_size, float trunc_dist) {
    if (!g) return;
    g->origin = origin;
    g->voxel_size = voxel_size > 0 ? voxel_size : 0.1f;
    g->trunc_dist = trunc_dist > 0 ? trunc_dist : 0.3f;
    g->rays_integrated = 0;
    for (int i = 0; i < EVLA_TSDF_VOX; i++) { g->tsdf[i] = 1.0f; g->weight[i] = 0.0f; }
}

static inline int tsdf_idx(int x, int y, int z) {
    return (z * EVLA_TSDF_N + y) * EVLA_TSDF_N + x;
}

void evla_tsdf_integrate_ray(evla_tsdf_t *g, vec3_t sp, vec3_t dir, float depth_m) {
    if (!g || depth_m <= 0.05f) return;
    /* Exact Curless-Levoy projective update evaluated at each traversed voxel center */
    float step = g->voxel_size * 0.4f;
    float max_t = depth_m + g->trunc_dist;
    int prev_idx = -1;
    for (float t = 0.0f; t <= max_t; t += step) {
        vec3_t wp = v3_add(sp, v3_mul(dir, t));
        int ix = (int)floorf((wp.x - g->origin.x) / g->voxel_size);
        int iy = (int)floorf((wp.y - g->origin.y) / g->voxel_size);
        int iz = (int)floorf((wp.z - g->origin.z) / g->voxel_size);
        if (ix < 0 || ix >= EVLA_TSDF_N || iy < 0 || iy >= EVLA_TSDF_N || iz < 0 || iz >= EVLA_TSDF_N) continue;
        int idx = tsdf_idx(ix, iy, iz);
        if (idx == prev_idx) continue;
        prev_idx = idx;
        vec3_t vc = v3(g->origin.x + ((float)ix + 0.5f) * g->voxel_size,
                       g->origin.y + ((float)iy + 0.5f) * g->voxel_size,
                       g->origin.z + ((float)iz + 0.5f) * g->voxel_size);
        float t_proj = v3_dot(v3_sub(vc, sp), dir);
        float sdf = depth_m - t_proj;
        if (sdf < -g->trunc_dist) continue;
        float val = clampf(sdf / g->trunc_dist, -1.0f, 1.0f);
        /* Near-surface hits receive full weight; far free-space carves receive gentle weight */
        float w_obs = (fabsf(sdf) <= g->trunc_dist) ? 1.0f : 0.15f;
        float w_old = g->weight[idx];
        float w_new = fminf(64.0f, w_old + w_obs);
        g->tsdf[idx] = (w_old * g->tsdf[idx] + w_obs * val) / w_new;
        g->weight[idx] = w_new;
    }
    g->rays_integrated++;
}

float evla_tsdf_query(const evla_tsdf_t *g, vec3_t p) {
    if (!g) return 10.0f;
    float fx = (p.x - g->origin.x) / g->voxel_size - 0.5f;
    float fy = (p.y - g->origin.y) / g->voxel_size - 0.5f;
    float fz = (p.z - g->origin.z) / g->voxel_size - 0.5f;
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy), z0 = (int)floorf(fz);
    if (x0 < 0 || x0 >= EVLA_TSDF_N - 1 || y0 < 0 || y0 >= EVLA_TSDF_N - 1 || z0 < 0 || z0 >= EVLA_TSDF_N - 1) {
        return g->trunc_dist;
    }
    float tx = fx - x0, ty = fy - y0, tz = fz - z0;
    float c000 = g->tsdf[tsdf_idx(x0, y0, z0)],     c100 = g->tsdf[tsdf_idx(x0 + 1, y0, z0)];
    float c010 = g->tsdf[tsdf_idx(x0, y0 + 1, z0)], c110 = g->tsdf[tsdf_idx(x0 + 1, y0 + 1, z0)];
    float c001 = g->tsdf[tsdf_idx(x0, y0, z0 + 1)], c101 = g->tsdf[tsdf_idx(x0 + 1, y0, z0 + 1)];
    float c011 = g->tsdf[tsdf_idx(x0, y0 + 1, z0 + 1)], c111 = g->tsdf[tsdf_idx(x0 + 1, y0 + 1, z0 + 1)];
    float c00 = c000 * (1 - tx) + c100 * tx, c10 = c010 * (1 - tx) + c110 * tx;
    float c01 = c001 * (1 - tx) + c101 * tx, c11 = c011 * (1 - tx) + c111 * tx;
    float c0 = c00 * (1 - ty) + c10 * ty, c1 = c01 * (1 - ty) + c11 * ty;
    return (c0 * (1 - tz) + c1 * tz) * g->trunc_dist;
}

void evla_vla_reflex(const evla_tsdf_t *g, const evla_pose_t *pose, vec3_t cmd_vel,
                     float min_clearance_m, evla_reflex_t *out) {
    if (!g || !pose || !out) return;
    memset(out, 0, sizeof(*out));
    out->safe_vel = cmd_vel;
    /* Check IMU tilt: body Z dot world Z = qw^2 - qx^2 - qy^2 + qz^2 */
    float up_z = pose->qw * pose->qw - pose->qx * pose->qx - pose->qy * pose->qy + pose->qz * pose->qz;
    if (up_z < 0.7071f) { /* > 45 deg tilt */
        out->safe_vel = v3(0, 0, 0);
        out->estop_triggered = 1;
        out->clearance_m = 0.0f;
        snprintf(out->reason, sizeof(out->reason), "estop_excessive_tilt");
        return;
    }
    vec3_t probe = v3_add(pose->pos, v3_mul(v3_norm(cmd_vel), min_clearance_m));
    float clr = evla_tsdf_query(g, probe);
    out->clearance_m = clr;
    if (clr < min_clearance_m * 0.5f) {
        /* Compute TSDF gradient for repulsive escape */
        const float e = g->voxel_size;
        vec3_t grad = v3_norm(v3(
            evla_tsdf_query(g, v3(probe.x + e, probe.y, probe.z)) - evla_tsdf_query(g, v3(probe.x - e, probe.y, probe.z)),
            evla_tsdf_query(g, v3(probe.x, probe.y + e, probe.z)) - evla_tsdf_query(g, v3(probe.x, probe.y - e, probe.z)),
            evla_tsdf_query(g, v3(probe.x, probe.y, probe.z + e)) - evla_tsdf_query(g, v3(probe.x, probe.y, probe.z - e))));
        out->safe_vel = v3_mul(grad, 0.25f);
        out->avoidance_active = 1;
        snprintf(out->reason, sizeof(out->reason), "reflex_obstacle_avoidance");
        return;
    }
    snprintf(out->reason, sizeof(out->reason), "clear_path");
}

int evla_sensor_fusion_selftest(evla_fusion_report_t *rep) {
    if (!rep) return -1;
    memset(rep, 0, sizeof(*rep));

    /* 1. IMU convergence from 20 deg roll perturbation toward level gravity (0, 0, 9.81) */
    evla_pose_t pose;
    evla_pose_init(&pose);
    float ang = 20.0f * (float)(M_PI / 180.0);
    pose.qw = cosf(ang * 0.5f); pose.qx = sinf(ang * 0.5f);
    for (int i = 0; i < 400; i++) {
        evla_imu_update(&pose, v3(0, 0, 0), v3(0, 0, 9.81f), 0.01f);
    }
    rep->quat_norm = sqrt((double)pose.qw * pose.qw + pose.qx * pose.qx + pose.qy * pose.qy + pose.qz * pose.qz);
    double up_z = clampf(pose.qw * pose.qw - pose.qx * pose.qx - pose.qy * pose.qy + pose.qz * pose.qz, -1.0f, 1.0f);
    rep->tilt_err_deg = acos(up_z) * (180.0 / M_PI);

    /* 2. Scan a ground-truth sphere (center=(0,0,0), r=0.45 m) from 4 orbital LiDAR poses */
    evla_tsdf_t *grid = (evla_tsdf_t *)calloc(1, sizeof(evla_tsdf_t));
    if (!grid) return -2;
    evla_tsdf_init(grid, v3(-1.2f, -1.2f, -1.2f), 0.1f, 0.25f);
    const vec3_t sc = v3(0, 0, 0);
    const float sr = 0.45f;
    vec3_t cams[6] = {
        v3(1.1f, 0, 0), v3(-1.1f, 0, 0), v3(0, 1.1f, 0),
        v3(0, -1.1f, 0), v3(0, 0, 1.1f), v3(0, 0, -1.1f)
    };
    for (int c = 0; c < 6; c++) {
        for (int iy = -10; iy <= 10; iy++) {
            for (int ix = -10; ix <= 10; ix++) {
                vec3_t fwd = v3_norm(v3_sub(sc, cams[c]));
                vec3_t up = (fabsf(fwd.y) < 0.9f) ? v3(0, 1, 0) : v3(1, 0, 0);
                vec3_t right = v3_norm(v3(fwd.y * up.z - fwd.z * up.y,
                                          fwd.z * up.x - fwd.x * up.z,
                                          fwd.x * up.y - fwd.y * up.x));
                vec3_t real_up = v3(right.y * fwd.z - right.z * fwd.y,
                                    right.z * fwd.x - right.x * fwd.z,
                                    right.x * fwd.y - right.y * fwd.x);
                vec3_t dir = v3_norm(v3_add(fwd, v3_add(v3_mul(right, 0.055f * ix), v3_mul(real_up, 0.055f * iy))));
                /* Ray-sphere intersection */
                vec3_t oc = v3_sub(cams[c], sc);
                float b = v3_dot(oc, dir);
                float cc = v3_dot(oc, oc) - sr * sr;
                float disc = b * b - cc;
                if (disc >= 0.0f) {
                    float t = -b - sqrtf(disc);
                    if (t > 0.05f) evla_tsdf_integrate_ray(grid, cams[c], dir, t);
                } else {
                    evla_tsdf_integrate_ray(grid, cams[c], dir, 2.2f);
                }
            }
        }
    }
    int obs = 0;
    for (int i = 0; i < EVLA_TSDF_VOX; i++) if (grid->weight[i] > 0.0f) obs++;
    rep->rays_integrated = grid->rays_integrated;
    rep->observed_voxels = obs;

    /* Evaluate surface RMSE on 6 cardinal points of sphere surface */
    double se2 = 0.0;
    for (int k = 0; k < 6; k++) {
        vec3_t sp = v3_mul(v3_norm(cams[k]), sr);
        double d = (double)evla_tsdf_query(grid, sp);
        se2 += d * d;
    }
    rep->surface_rmse_m = sqrt(se2 / 6.0);

    /* 3. VLA reflex checks: driving into sphere vs driving away into free space */
    pose.pos = v3(0.60f, 0.0f, 0.0f);
    evla_reflex_t r_obs, r_clr;
    evla_vla_reflex(grid, &pose, v3(-0.5f, 0, 0), 0.25f, &r_obs);
    evla_vla_reflex(grid, &pose, v3( 0.5f, 0, 0), 0.25f, &r_clr);
    rep->reflex_blocked_obs = r_obs.avoidance_active ? 1 : 0;
    rep->reflex_clear_ok = (!r_clr.avoidance_active && !r_clr.estop_triggered) ? 1 : 0;

    free(grid);
    return 0;
}
