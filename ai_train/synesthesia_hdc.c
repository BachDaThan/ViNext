#define _POSIX_C_SOURCE 200809L
#include "synesthesia_hdc.h"
#include <math.h>
#include <string.h>

#define SYN_PI 3.14159265358979323846
#define SYN_SNN_STEPS 24
#define SYN_SNN_DT_LEAK 0.90f
#define SYN_SNN_BIAS   0.15f   /* resting current: spontaneous firing */
#define SYN_SNN_THRESHOLD 1.0f
#define SYN_SNN_LTP 0.06f
#define SYN_SNN_LTD 0.01f

/* ---------------------------------------------------------------------------
 * Shared slab-KDF: 32 quantized features -> 2048-bit vector, one 64-bit
 * splitmix64 slab per feature (same construction as dgm_behavior_signature
 * in core/dgm_archive.c, kept local so this module stays link-light for
 * embedded builds). Distance ~ 32 bits per differing feature.
 * ------------------------------------------------------------------------ */
static uint64_t syn_mix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static void syn_hash_features(const float *feat, int nfeat, hdc_vec_t *out) {
    memset(out, 0, sizeof(*out));
    if (!feat || nfeat <= 0) return;
    if (nfeat > 32) nfeat = 32;
    const uint64_t base = 0x51ce5e11ULL ^ (uint64_t)nfeat;
    for (int i = 0; i < nfeat; i++) {
        double q = floor((double)feat[i] * 64.0);
        int64_t qi = (int64_t)(q < -1e15 ? -1e15 : (q > 1e15 ? 1e15 : q));
        uint64_t h = syn_mix64(base ^ (uint64_t)qi * 0x9e3779b97f4a7c15ULL ^
                               ((uint64_t)(unsigned)i << 32));
        for (int b = 0; b < 64; b++) {
            if ((h >> b) & 1u) {
                unsigned bit = (unsigned)((i * 64 + b) & 2047);
                out->w[bit >> 6] ^= 1ULL << (bit & 63u);
            }
        }
    }
}

/* --- vision: sphere-traced SDF rays ------------------------------------- */

void syn_vision_hdc(float cx, float cy, float cz, hdc_vec_t *out) {
    if (!out) return;
    /* camera basis: look at the origin, up = +Y */
    float fx = -cx, fy = -cy, fz = -cz;
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    if (fl < 1e-6f) { fx = 0.0f; fy = 0.0f; fz = -1.0f; fl = 1.0f; }
    fx /= fl; fy /= fl; fz /= fl;
    /* right = normalize(cross(forward, world_up)) with world_up = (0,1,0)
     * => cross(f, up) = (-f.z, 0, f.x) */
    float rx = -fz, ry = 0.0f, rz = fx;
    float rl = sqrtf(rx * rx + rz * rz);
    if (rl < 1e-6f) { rx = 1.0f; ry = 0.0f; rz = 0.0f; rl = 1.0f; }
    rx /= rl; rz /= rl;
    /* up' = cross(right, forward) */
    float ux = ry * fz - rz * fy;
    float uy = rz * fx - rx * fz;
    float uz = rx * fy - ry * fx;

    /* Feature budget: 6 rays x (depth, nx, ny, nz) = 24 retina features
     * plus 8 egocentric pose features (camera position + view axes).
     * Measured failure of the earlier variants on this scene: depth-only
     * collapses on radially-symmetric geometry, and depth+normal collapses
     * on planar geometry (mirrored cameras are physically equivalent for an
     * infinite plane) — the eye's own pose is the missing signal. */
    float feat[32];
    for (int i = 0; i < 6; i++) {
        float u = ((float)(i % 3) - 1.0f) * 0.45f;
        float v = (i / 3) ? 0.35f : -0.35f;
        float dx = fx + rx * u + ux * v;
        float dy = fy + ry * u + uy * v;
        float dz = fz + rz * u + uz * v;
        float dl = sqrtf(dx * dx + dy * dy + dz * dz);
        dx /= dl; dy /= dl; dz /= dl;
        /* sphere tracing: adaptive steps from the SDF distance bound */
        float t = 0.6f, depth = 99.0f;
        vec3_t hit = { 0.0f, 0.0f, 0.0f };
        for (int s = 0; s < 28; s++) {
            vec3_t p = { cx + dx * t, cy + dy * t, cz + dz * t };
            float sd = sdf_scene(p);
            if (sd < 0.01f) { depth = t; hit = p; break; }
            t += sd > 0.03f ? sd : 0.03f;
            if (t > 16.0f) break;
        }
        feat[i * 4 + 0] = depth / 16.0f;
        if (depth < 99.0f) {
            const float e = 0.02f;
            float nx = sdf_scene((vec3_t){ hit.x + e, hit.y, hit.z }) -
                       sdf_scene((vec3_t){ hit.x - e, hit.y, hit.z });
            float ny = sdf_scene((vec3_t){ hit.x, hit.y + e, hit.z }) -
                       sdf_scene((vec3_t){ hit.x, hit.y - e, hit.z });
            float nz = sdf_scene((vec3_t){ hit.x, hit.y, hit.z + e }) -
                       sdf_scene((vec3_t){ hit.x, hit.y, hit.z - e });
            float nl = sqrtf(nx * nx + ny * ny + nz * nz);
            if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }
            feat[i * 4 + 1] = nx;
            feat[i * 4 + 2] = ny;
            feat[i * 4 + 3] = nz;
        } else {
            feat[i * 4 + 1] = feat[i * 4 + 2] = feat[i * 4 + 3] = 0.0f;
        }
    }
    feat[24] = cx / 10.0f;
    feat[25] = cy / 10.0f;
    feat[26] = cz / 10.0f;
    feat[27] = fx;
    feat[28] = fy;
    feat[29] = fz;
    feat[30] = rx;
    feat[31] = rz;
    syn_hash_features(feat, 32, out);
}

/* --- audition: 32-band Goertzel spectrum --------------------------------- */

static double syn_goertzel(const int16_t *x, size_t n, double freq, double sr) {
    double w = 2.0 * SYN_PI * freq / sr;
    double coeff = 2.0 * cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (size_t i = 0; i < n; i++) {
        double s0 = (double)x[i] + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return s1 * s1 + s2 * s2 - coeff * s1 * s2;
}

void syn_audio_hdc(const int16_t *pcm, size_t n, uint32_t sample_rate,
                   hdc_vec_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!pcm || n == 0) return;
    if (sample_rate == 0) sample_rate = 16000;
    double sr = (double)sample_rate;
    float feat[32];
    for (int k = 0; k < 32; k++) {
        double freq = ((double)k + 0.5) * (sr * 0.5) / 32.0;
        double e = syn_goertzel(pcm, n, freq, sr);
        if (e < 1.0) e = 1.0;
        feat[k] = (float)(log2(e) / 40.0); /* log-compressed band energy */
    }
    syn_hash_features(feat, 32, out);
}

/* --- touch: TSDF probes + IMU tilt --------------------------------------- */

void syn_touch_hdc(const evla_tsdf_t *tsdf, const evla_pose_t *pose,
                   float px, float py, float pz, hdc_vec_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!tsdf) return;
    /* golden-spiral probe directions on the unit sphere */
    const float ga = 2.39996323f; /* golden angle */
    float feat[32];
    for (int i = 0; i < 32; i++) {
        float z = 1.0f - 2.0f * ((float)i + 0.5f) / 32.0f;
        float r = sqrtf(z > 0.0f ? 1.0f - z * z : 1.0f - z * z);
        float th = ga * (float)i;
        float qx = r * cosf(th), qy = r * sinf(th), qz = z;
        feat[i] = evla_tsdf_query(tsdf,
                                  (vec3_t){ px + qx * 0.18f,
                                            py + qy * 0.18f,
                                            pz + qz * 0.18f });
    }
    /* IMU tilt folded into the last probes: roll/pitch from quaternion */
    if (pose) {
        float roll = atan2f(2.0f * (pose->qw * pose->qx + pose->qy * pose->qz),
                            1.0f - 2.0f * (pose->qx * pose->qx + pose->qy * pose->qy));
        float pitch = asinf(2.0f * (pose->qw * pose->qy - pose->qz * pose->qx));
        /* gain 1/0.4: a 0.1 rad tilt moves ~16 hash buckets (>=1 slab) */
        feat[30] = roll / 0.4f;
        feat[31] = pitch / 0.4f;
    }
    syn_hash_features(feat, 32, out);
}

/* --- SNN LIF + STDP cross-sense binding ---------------------------------- */

void syn_snn_init(syn_snn_t *snn) {
    if (!snn) return;
    memset(snn, 0, sizeof(*snn));
    for (int i = 0; i < 32; i++) {
        snn->w_a[i] = 0.25f;
        snn->w_b[i] = 0.25f;
    }
}

static float syn_clamp01(float x) {
    if (x < 0.0f) return 0.0f;
    if (x > 1.0f) return 1.0f;
    return x;
}

void syn_bind_snn(const hdc_vec_t *a, const hdc_vec_t *b, hdc_vec_t *out,
                  syn_snn_t *snn_out) {
    if (!a || !b || (!out && !snn_out)) return;
    syn_snn_t local;
    syn_snn_t *snn = snn_out ? snn_out : &local;
    syn_snn_init(snn);

    for (int t = 0; t < SYN_SNN_STEPS; t++) {
        for (int i = 0; i < 32; i++) {
            int sa = ((a->w[i >> 6] >> (i & 63)) & 1u) &&
                     (((t + i) % 6) == 0);   /* sense A phase code */
            int sb = ((b->w[i >> 6] >> (i & 63)) & 1u) &&
                     (((t + i) % 6) == 3);   /* sense B phase code (anti-phase) */
            float drive = SYN_SNN_BIAS + (sa ? snn->w_a[i] : 0.0f) +
                          (sb ? snn->w_b[i] : 0.0f);
            snn->v[i] = snn->v[i] * SYN_SNN_DT_LEAK + drive;
            if (snn->v[i] >= SYN_SNN_THRESHOLD) {
                snn->v[i] = 0.0f;
                if (sa) {
                    snn->w_a[i] = syn_clamp01(snn->w_a[i] + SYN_SNN_LTP);
                    snn->spikes_a |= 1u << i;
                }
                if (sb) {
                    snn->w_b[i] = syn_clamp01(snn->w_b[i] + SYN_SNN_LTP);
                    snn->spikes_b |= 1u << i;
                }
                /* anti-correlated synapse depression (LTD) */
                if (!sa) snn->w_a[i] = syn_clamp01(snn->w_a[i] - SYN_SNN_LTD);
                if (!sb) snn->w_b[i] = syn_clamp01(snn->w_b[i] - SYN_SNN_LTD);
            }
        }
        snn->steps = (uint32_t)(t + 1);
    }

    if (!out) return; /* caller only wanted the trained SNN state */
    /* joint association code: the TRAINED weight pair, not the raw senses */
    float feat[32];
    for (int i = 0; i < 32; i++) {
        feat[i] = snn->w_a[i] + 2.0f * snn->w_b[i];
    }
    syn_hash_features(feat, 32, out);
}

void syn_bind(const hdc_vec_t *a, const hdc_vec_t *b, hdc_vec_t *out) {
    syn_bind_snn(a, b, out, NULL);
}
