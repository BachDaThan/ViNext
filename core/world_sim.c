/*
 * build/world_sim — Adversarial World Architect + Autonomous Metamorphic Tester (v3.1)
 */
#define _POSIX_C_SOURCE 200809L
#include "world_sim.h"
#include "../targets/targets.h"
#include "../targets/net_tls.h"
#include "../targets/json_gemini.h"
#include "../targets/audio_codec.h"
#include "../targets/tts_formant.h"
#include "../ai_train/hdc_memory.h"
#include "../graphics_physics/gp.h"
#include "../compression/compression.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint64_t rng_next(uint64_t *s) {
    uint64_t z = (*s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
static double rng_f01(uint64_t *s) { return (double)(rng_next(s) >> 11) * (1.0 / 9007199254740992.0); }
static uint32_t rng_u32(uint64_t *s, uint32_t hi) { return hi ? (uint32_t)(rng_next(s) % hi) : 0u; }

static void record_loss(ws_domain_stats_t *st, double loss, int hard_fail, const char *desc) {
    if (!(loss >= 0.0)) loss = 1.0;
    if (loss > 1.0) loss = 1.0;
    st->episodes++;
    if (hard_fail) { st->hard_failures++; loss = 1.0; }
    st->loss_sum += loss;
    if (loss >= st->max_loss) {
        st->max_loss = loss;
        if (desc) snprintf(st->worst_desc, sizeof(st->worst_desc), "%s", desc);
    }
}

/* ============================================================================
 * 1. Adversarial World Architect — Robotics / SPSC + PID Catastrophe Genome
 * ============================================================================ */
typedef struct {
    double setpoint;
    double impulse;
    int    impulse_tick;
    double noise_std;
    int    drop_burst;
    int    drop_tick;
    int    prefill;
    double mass_scale;
} robo_genome_t;

static double eval_robotics(const robo_genome_t *g, uint64_t *rng, int *hard_fail, char *desc, size_t dcap) {
    *hard_fail = 0;
    rt_spsc_t q;
    rt_spsc_init(&q);
    uint64_t seq = 0, expect_seq = 0;
    /* Stress ring-buffer prefill & backpressure */
    int pf = g->prefill % (RT_RING_CAP - 4);
    for (int i = 0; i < pf; i++) {
        rt_frame_t f = { seq++, g->setpoint, 0.0 };
        if (!rt_spsc_push(&q, &f)) { *hard_fail = 1; break; }
    }
    /* Verify FIFO ordering when draining prefill */
    for (int i = 0; i < pf && !*hard_fail; i++) {
        rt_frame_t f;
        if (!rt_spsc_pop(&q, &f) || f.seq != expect_seq++) { *hard_fail = 1; break; }
    }
    /* Closed-loop 10 kHz PID under mutated physical disturbances */
    double pos = 0.0, vel = 0.0, prev_err = 0.0, max_abs = 0.0;
    const double dt = 0.0005, kp = 110.0, kd = 24.0;
    double last_cmd = g->setpoint;
    for (int t = 0; t < 2000 && !*hard_fail; t++) {
        int dropped = (t >= g->drop_tick && t < g->drop_tick + g->drop_burst);
        if (!dropped) {
            rt_frame_t f = { seq++, g->setpoint, 0.0 };
            if (!rt_spsc_push(&q, &f)) { *hard_fail = 1; break; }
        }
        rt_frame_t rx;
        if (rt_spsc_pop(&q, &rx)) {
            if (rx.seq != expect_seq++) { *hard_fail = 1; break; }
            last_cmd = rx.setpoint;
        }
        double noise = (rng_f01(rng) * 2.0 - 1.0) * g->noise_std;
        double err = last_cmd - (pos + noise);
        double u = kp * err + kd * (err - prev_err) / dt;
        if (u > 5000.0) u = 5000.0;
        if (u < -5000.0) u = -5000.0;
        if (t >= g->impulse_tick && t < g->impulse_tick + 10) u += g->impulse;
        vel += (u / g->mass_scale) * dt;
        pos += vel * dt;
        prev_err = err;
        if (!isfinite(pos) || !isfinite(vel) || fabs(pos) > 1e6) { *hard_fail = 1; break; }
        if (fabs(pos) > max_abs) max_abs = fabs(pos);
    }
    double final_err = fabs(g->setpoint - pos);
    snprintf(desc, dcap, "sp=%.1f imp=%.0f noise=%.2f drop=%d mass=%.2f err=%.3f",
             g->setpoint, g->impulse, g->noise_std, g->drop_burst, g->mass_scale, final_err);
    /* Graded bounded loss: 0 if converged cleanly within tolerance */
    if (*hard_fail) return 1.0;
    if (final_err > 12.0) { *hard_fail = 1; return 1.0; }
    double excess = final_err - 2.5;
    return excess > 0.0 ? fmin(0.05, excess * 0.002) : 0.0;
}

static void run_robotics_architect(int n, uint64_t *rng, ws_domain_stats_t *st) {
    robo_genome_t elite = { 10.0, 200.0, 300, 0.08, 12, 500, 200, 1.0 };
    double elite_loss = -1.0;
    for (int i = 0; i < n; i++) {
        robo_genome_t g;
        if (i % 2 == 0) {
            /* Fresh exploratory disaster */
            g.setpoint = -20.0 + rng_f01(rng) * 40.0;
            g.impulse = -400.0 + rng_f01(rng) * 800.0;
            g.impulse_tick = (int)rng_u32(rng, 1200);
            g.noise_std = rng_f01(rng) * 0.15;
            g.drop_burst = (int)rng_u32(rng, 25);
            g.drop_tick = (int)rng_u32(rng, 1200);
            g.prefill = (int)rng_u32(rng, RT_RING_CAP);
            g.mass_scale = 0.7 + rng_f01(rng) * 1.1;
        } else {
            /* Adversarial mutation around worst-case elite */
            g = elite;
            g.impulse *= (0.85 + rng_f01(rng) * 0.35);
            if (g.impulse > 500.0) g.impulse = 500.0;
            if (g.impulse < -500.0) g.impulse = -500.0;
            g.drop_burst = (g.drop_burst + (int)rng_u32(rng, 7) - 3);
            if (g.drop_burst < 0) g.drop_burst = 0;
            if (g.drop_burst > 30) g.drop_burst = 30;
            g.mass_scale = fmax(0.6, fmin(2.0, g.mass_scale + (rng_f01(rng) - 0.5) * 0.25));
            g.prefill = (int)rng_u32(rng, RT_RING_CAP);
        }
        int hf = 0; char desc[160];
        double l = eval_robotics(&g, rng, &hf, desc, sizeof(desc));
        if (l >= elite_loss) { elite_loss = l; elite = g; }
        record_loss(st, l, hf, desc);
    }
}

/* ============================================================================
 * 2. Adversarial World Architect — FlashDB v2 Power-Fail & Bit-Flip
 * ============================================================================ */
static void run_flashdb_architect(int n, uint64_t *rng, ws_domain_stats_t *st) {
    char path[128];
    snprintf(path, sizeof(path), "/tmp/vinext_ws_fdb_%d.fdb", (int)getpid());
    static const char *const SAMPLES[] = {
        "Xin chào Việt Nam 3.1", "Nhớ tắt đèn phòng khách lúc 22h",
        "Tokyo weather 18C clear", "안녕하세요 바이넥스트",
        "Phicomm R1 ARMv7 audio pipeline", "CRC32 brownout integrity test"
    };
    for (int i = 0; i < n; i++) {
        unlink(path);
        hdcmem_db_t db;
        int hf = 0;
        int nrecs = 3 + (int)rng_u32(rng, 10);
        int do_trunc = (int)rng_u32(rng, 2);
        int do_flip = (int)rng_u32(rng, 2);
        int trunc_bytes = 1 + (int)rng_u32(rng, 28);
        if (hdcmem_open(&db, path) != 0) {
            record_loss(st, 1.0, 1, "open failed");
            continue;
        }
        uint32_t ids[16];
        for (int r = 0; r < nrecs; r++) {
            char msg[128];
            snprintf(msg, sizeof(msg), "%s #%d-%u", SAMPLES[r % 6], r, rng_u32(rng, 9999));
            if (hdcmem_remember(&db, 1, msg, &ids[r]) != 0) hf = 1;
        }
        if (nrecs > 4) hdcmem_forget(&db, ids[0]);
        hdcmem_close(&db);

        /* Inject power-fail tail truncation or tail bit-flip */
        FILE *f = fopen(path, "r+b");
        if (f) {
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            if (sz > 64) {
                if (do_flip) {
                    long pos = sz - 1 - (long)rng_u32(rng, 20);
                    fseek(f, pos, SEEK_SET);
                    int c = fgetc(f);
                    if (c >= 0) { fseek(f, pos, SEEK_SET); fputc(c ^ 0x5A, f); }
                }
                if (do_trunc && sz > trunc_bytes + 32) {
                    fclose(f); f = NULL;
                    if (truncate(path, (off_t)(sz - trunc_bytes)) != 0) hf = 1;
                }
            }
            if (f) fclose(f);
        }

        /* Reopen: must NOT crash, must reject corrupt tail & preserve earlier valid records */
        hdcmem_db_t db2;
        if (hdcmem_open(&db2, path) != 0) {
            hf = 1;
        } else {
            size_t min_expected = (size_t)(nrecs > 4 ? nrecs - 3 : 1);
            if (db2.count < min_expected) hf = 1;
            if ((do_trunc || do_flip) && db2.corrupt_tail_skipped == 0 && db2.count >= (size_t)nrecs) hf = 1;
            if (hdcmem_compact(&db2) != 0) hf = 1;
            hdcmem_hit_t hits[2];
            (void)hdcmem_recall(&db2, "Việt Nam đèn", 2, hits);
            hdcmem_close(&db2);
        }
        char desc[160];
        snprintf(desc, sizeof(desc), "recs=%d trunc=%d(%dB) flip=%d", nrecs, do_trunc, trunc_bytes, do_flip);
        record_loss(st, 0.0, hf, desc);
    }
    unlink(path);
}

/* ============================================================================
 * 3. Adversarial World Architect — Network / SSE / Streaming JSON Hostility
 * ============================================================================ */
typedef struct { size_t count; uint32_t hash; } acc_ctx_t;
static int sse_cb(const char *ev, const char *data, size_t len, void *ctx) {
    (void)ev;
    acc_ctx_t *a = (acc_ctx_t *)ctx;
    a->count++;
    for (size_t i = 0; i < len; i++) a->hash = a->hash * 131u + (unsigned char)data[i];
    return 0;
}
static int sjson_cb(const char *path, sjson_type_t t, const char *val, size_t len, void *ctx) {
    acc_ctx_t *a = (acc_ctx_t *)ctx;
    (void)t;
    a->count++;
    for (const char *p = path; *p; p++) a->hash = a->hash * 131u + (unsigned char)*p;
    for (size_t i = 0; i < len; i++) a->hash = a->hash * 131u + (unsigned char)val[i];
    return 0;
}

static void run_network_architect(int n, uint64_t *rng, ws_domain_stats_t *st) {
    const char *sse_sample =
        "event: chunk\ndata: {\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"Xin chao\"}]}}]}\r\n\r\n"
        "data: {\"candidates\":[{\"content\":{\"parts\":[{\"text\":\" \\u2605 \\uD83D\\uDE00\"}]}}]}\n\n"
        "data: [DONE]\n\n";
    size_t sse_len = strlen(sse_sample);
    net_sse_t ref_s; acc_ctx_t ref_a = {0, 0};
    net_sse_init(&ref_s, sse_cb, &ref_a);
    net_sse_feed(&ref_s, (const uint8_t *)sse_sample, sse_len);
    net_sse_flush(&ref_s);

    const char *js_sample = "{\"a\":123,\"b\":\"hello \\\"world\\\"\",\"c\":[true,null,-4.5,{\"k\":\"v\\u00e9\"}]}";
    size_t js_len = strlen(js_sample);
    sjson_t ref_j; acc_ctx_t ref_ja = {0, 0};
    sjson_init(&ref_j, sjson_cb, &ref_ja);
    sjson_feed(&ref_j, js_sample, js_len);
    sjson_finish(&ref_j);

    for (int i = 0; i < n; i++) {
        int hf = 0;
        /* Metamorphic fragmentation invariance: arbitrary random chunk splits == single feed */
        net_sse_t s; acc_ctx_t a = {0, 0};
        net_sse_init(&s, sse_cb, &a);
        for (size_t off = 0; off < sse_len;) {
            size_t ch = 1u + (size_t)rng_u32(rng, 19);
            if (off + ch > sse_len) ch = sse_len - off;
            net_sse_feed(&s, (const uint8_t *)sse_sample + off, ch);
            off += ch;
        }
        net_sse_flush(&s);
        if (a.count != ref_a.count || a.hash != ref_a.hash) hf = 1;

        sjson_t j; acc_ctx_t ja = {0, 0};
        sjson_init(&j, sjson_cb, &ja);
        for (size_t off = 0; off < js_len;) {
            size_t ch = 1u + (size_t)rng_u32(rng, 11);
            if (off + ch > js_len) ch = js_len - off;
            sjson_feed(&j, js_sample + off, ch);
            off += ch;
        }
        sjson_finish(&j);
        if (ja.count != ref_ja.count || ja.hash != ref_ja.hash) hf = 1;

        /* Adversarial fuzz bytes into URL parser & streaming JSON (must never crash/UB) */
        char fbuf[256];
        size_t fl = 1u + (size_t)rng_u32(rng, 200);
        for (size_t k = 0; k < fl; k++) fbuf[k] = (char)(1 + rng_u32(rng, 126));
        fbuf[fl] = '\0';
        net_url_t u;
        (void)net_parse_url(fbuf, &u);
        sjson_t fj; acc_ctx_t fja = {0, 0};
        sjson_init(&fj, sjson_cb, &fja);
        (void)sjson_feed(&fj, fbuf, fl);
        (void)sjson_finish(&fj);

        /* Deeply nested JSON */
        char deep[160];
        size_t d = 16u + (size_t)rng_u32(rng, 100);
        memset(deep, '[', d);
        deep[d] = '\0';
        sjson_init(&fj, sjson_cb, &fja);
        (void)sjson_feed(&fj, deep, d);

        char desc[160];
        snprintf(desc, sizeof(desc), "frag_iter=%d fuzz_len=%zu deep=%zu", i, fl, d);
        record_loss(st, 0.0, hf, desc);
    }
}

/* ============================================================================
 * 4. Adversarial World Architect — Audio Codec / Header Corruption
 * ============================================================================ */
static void run_audio_architect(int n, uint64_t *rng, ws_domain_stats_t *st) {
    for (int i = 0; i < n; i++) {
        int hf = 0;
        uint8_t buf[128];
        size_t bl = 4u + (size_t)rng_u32(rng, sizeof(buf) - 4u);
        for (size_t k = 0; k < bl; k++) buf[k] = (uint8_t)rng_u32(rng, 256);
        int kind = (int)rng_u32(rng, 3);
        if (kind == 0 && bl >= 12) { memcpy(buf, "RIFF", 4); memcpy(buf + 8, "WAVE", 4); }
        else if (kind == 1 && bl >= 8) { memcpy(buf, ".snd", 4); }
        else if (kind == 2 && bl >= 4) { buf[0] = 0xFF; buf[1] = 0xFB; }
        (void)audio_probe_magic(buf, bl);
        audio_info_t info;
        (void)audio_parse_wav(buf, bl, &info);
        (void)audio_parse_au(buf, bl, &info);
        size_t fb = 0;
        (void)audio_parse_mp3_header(buf, bl, &info, &fb);
        int16_t *pcm = NULL; size_t frames = 0;
        if (audio_decode_buffer(buf, bl, &info, &pcm, &frames) == 0) free(pcm);

        /* Corrupted IMA ADPCM nibbles must keep state clamped in [0..88] */
        ima_adpcm_t dec;
        ima_adpcm_init(&dec, 0, 0);
        int16_t out[256];
        size_t ns = ima_adpcm_decode(&dec, buf, bl > 64 ? 64 : bl, out, 256);
        if (dec.index < 0 || dec.index > 88 || dec.predictor < -32768 || dec.predictor > 32767) hf = 1;
        if (ns == 0) hf = 1;
        char desc[160];
        snprintf(desc, sizeof(desc), "kind=%d len=%zu adpcm_idx=%d", kind, bl, dec.index);
        record_loss(st, 0.0, hf, desc);
    }
}

/* ============================================================================
 * 5. Autonomous Metamorphic Testing — 3D SDF Graphics (zero human eyes!)
 * ============================================================================ */
static void run_mr_sdf(int n, uint64_t *rng, ws_domain_stats_t *st) {
    const int W = 32, H = 24;
    uint8_t a[32 * 24 * 4], b[32 * 24 * 4], c[32 * 24 * 4];
    for (int i = 0; i < n; i++) {
        int hf = 0;
        float yaw = (float)(rng_f01(rng) * 6.2831853);
        float pitch = (float)(-0.5 + rng_f01(rng) * 1.0);
        float dist = (float)(2.4 + rng_f01(rng) * 1.8);
        float morph = (float)rng_f01(rng);

        /* MR-G1: Determinism */
        sdf_render_rgba(a, W, H, yaw, pitch, dist, morph);
        sdf_render_rgba(b, W, H, yaw, pitch, dist, morph);
        if (memcmp(a, b, sizeof(a)) != 0) hf = 1;

        /* MR-G2: 2*pi azimuthal periodicity */
        sdf_render_rgba(c, W, H, yaw + 6.28318530718f, pitch, dist, morph);
        int max_diff = 0, over4_px = 0;
        long long diff_sum = 0;
        for (int p = 0; p < W * H; p++) {
            int px_over = 0;
            for (int ch = 0; ch < 4; ch++) {
                size_t k = (size_t)p * 4u + (size_t)ch;
                int d = abs((int)a[k] - (int)c[k]);
                if (d > max_diff) max_diff = d;
                if (d > 4) px_over = 1;
                diff_sum += d;
            }
            over4_px += px_over;
        }
        /* yaw+2pi is not bit-identical in float, so a pixel that sits exactly
         * on a raymarch hit/miss boundary can flip state and jump by ~200 in
         * one channel while the rest of the frame is identical. A single-slot
         * max_diff test turns that into a false "periodicity broken" verdict
         * (seen with seed 1435121: mean abs diff 0.05, one pixel of 768).
         * Require BOTH a low mean per-channel error AND that at most a couple
         * of pixels differ structurally, so a real break in periodicity (whole
         * frame shifts) still fails hard. */
        double mean_abs = (double)diff_sum / (double)(W * H * 4 * 3);
        if (over4_px > 4 || mean_abs > 0.25) hf = 1;

        /* MR-G3: Smoothness / continuity under tiny yaw perturbation */
        sdf_render_rgba(b, W, H, yaw + 0.008f, pitch, dist, morph);
        double sad = 0.0, mean = 0.0;
        for (size_t k = 0; k < sizeof(a); k += 4) {
            sad += abs((int)a[k] - (int)b[k]) + abs((int)a[k + 1] - (int)b[k + 1]) + abs((int)a[k + 2] - (int)b[k + 2]);
            mean += a[k] + a[k + 1] + a[k + 2];
        }
        double mad = sad / (double)(W * H * 3);
        mean /= (double)(W * H * 3);
        double var = 0.0;
        for (size_t k = 0; k < sizeof(a); k += 4) {
            double dv = (a[k] + a[k + 1] + a[k + 2]) / 3.0 - mean;
            var += dv * dv;
        }
        var /= (double)(W * H);
        /* Alpha channel must remain fully opaque 255 and scene must not be blank */
        for (size_t k = 3; k < sizeof(a); k += 4) if (a[k] != 255) { hf = 1; break; }
        if (mad > 18.0 || var < 1.0) hf = 1;

        /* MR-G4: Zoom coverage monotonicity (closer camera => >= foreground pixels) */
        sdf_render_rgba(b, W, H, yaw, 0.1f, 2.2f, morph);
        sdf_render_rgba(c, W, H, yaw, 0.1f, 4.6f, morph);
        int fg_near = 0, fg_far = 0;
        for (size_t k = 0; k < sizeof(a); k += 4) {
            int ln = (int)b[k] + (int)b[k + 1] + (int)b[k + 2];
            int lf = (int)c[k] + (int)c[k + 1] + (int)c[k + 2];
            if (abs(ln - ((int)b[0] + (int)b[1] + (int)b[2])) > 24) fg_near++;
            if (abs(lf - ((int)c[0] + (int)c[1] + (int)c[2])) > 24) fg_far++;
        }
        if (fg_near + 8 < fg_far) hf = 1;

        /* MR-G5: SDF field finiteness */
        vec3_t pt = { yaw - 3.0f, pitch, dist - 3.0f };
        if (!isfinite(sdf_scene(pt))) hf = 1;

        char desc[160];
        snprintf(desc, sizeof(desc), "yaw=%.2f dist=%.2f max2pi=%d mad=%.2f fg=%d/%d",
                 yaw, dist, max_diff, mad, fg_near, fg_far);
        double loss = (max_diff > 1) ? fmin(0.01, (max_diff - 1) * 0.002) : 0.0;
        record_loss(st, loss, hf, desc);
    }
}

/* ============================================================================
 * 6. Autonomous Metamorphic Testing — TTS Formant Audio (zero human ears!)
 * ============================================================================ */
static double pcm_rms(const int16_t *p, size_t n) {
    if (!p || n == 0) return 0.0;
    double s = 0.0;
    for (size_t i = 0; i < n; i++) s += (double)p[i] * (double)p[i];
    return sqrt(s / (double)n);
}

static void run_mr_tts(int n, uint64_t *rng, ws_domain_stats_t *st) {
    static const char *const PHRASES[] = {
        "xin chao viet nam", "hello world test", "hom nay troi dep",
        "ba ma ta la", "toi la vinext", "mot hai ba bon"
    };
    for (int i = 0; i < n; i++) {
        int hf = 0;
        const char *txt = PHRASES[rng_u32(rng, 6)];
        tts_cfg_t c1; tts_default_cfg(&c1);
        c1.base_f0_hz = 100.0f + (float)(rng_f01(rng) * 140.0);
        c1.speed = 0.85f + (float)(rng_f01(rng) * 0.3);
        c1.volume = 0.75f;

        int16_t *p1 = NULL, *p2 = NULL, *pfast = NULL, *pquiet = NULL, *plong = NULL;
        size_t n1 = 0, n2 = 0, nfast = 0, nquiet = 0, nlong = 0;

        /* MR-A1: Determinism */
        if (tts_synthesize_buf(txt, &c1, &p1, &n1) != 0 || n1 < 200) hf = 1;
        if (tts_synthesize_buf(txt, &c1, &p2, &n2) != 0 || n1 != n2 ||
            (n1 > 0 && memcmp(p1, p2, n1 * sizeof(int16_t)) != 0)) hf = 1;

        /* MR-A2: Speed monotonicity */
        tts_cfg_t cf = c1; cf.speed = c1.speed * 1.45f;
        if (tts_synthesize_buf(txt, &cf, &pfast, &nfast) != 0 || nfast >= n1) hf = 1;

        /* MR-A3: Volume scaling monotonicity */
        tts_cfg_t cq = c1; cq.volume = 0.25f;
        if (tts_synthesize_buf(txt, &cq, &pquiet, &nquiet) != 0) hf = 1;
        double r_hi = pcm_rms(p1, n1), r_lo = pcm_rms(pquiet, nquiet);
        if (r_hi < 50.0 || r_lo >= r_hi * 0.85) hf = 1;

        /* MR-A4: Length monotonicity */
        char longer[128];
        snprintf(longer, sizeof(longer), "%s %s", txt, txt);
        if (tts_synthesize_buf(longer, &c1, &plong, &nlong) != 0 || nlong <= n1) hf = 1;

        free(p1); free(p2); free(pfast); free(pquiet); free(plong);
        char desc[160];
        snprintf(desc, sizeof(desc), "f0=%.0f n1=%zu nfast=%zu nlong=%zu rms=%.0f/%.0f",
                 c1.base_f0_hz, n1, nfast, nlong, r_hi, r_lo);
        record_loss(st, 0.0, hf, desc);
    }
}

/* ============================================================================
 * 7. Autonomous Metamorphic Testing — Compression (LZ77, rANS, BitNet b1.58)
 * ============================================================================ */
static void run_mr_compress(int n, uint64_t *rng, ws_domain_stats_t *st) {
    uint8_t src[512], rep[2048], c1[4096], c2[4096], dec[2048];
    for (int i = 0; i < n; i++) {
        int hf = 0;
        size_t len = 32u + (size_t)rng_u32(rng, 256);
        int mode = (int)rng_u32(rng, 3);
        for (size_t k = 0; k < len; k++) {
            if (mode == 0) src[k] = (uint8_t)('A' + (k % 5));
            else if (mode == 1) src[k] = (uint8_t)rng_u32(rng, 256);
            else src[k] = (uint8_t)(k < len / 2 ? 'X' : ('a' + rng_u32(rng, 8)));
        }
        /* MR-C1: Exact lossless invertibility (LZ77 & rANS) */
        size_t clz = lz77_compress(src, len, c1, sizeof(c1));
        size_t dlz = clz ? lz77_decompress(c1, clz, dec, sizeof(dec)) : 0;
        if (dlz != len || memcmp(src, dec, len) != 0) hf = 1;

        size_t cr = rans_compress(src, len, c1, sizeof(c1));
        size_t dr = cr ? rans_decompress(c1, cr, dec, sizeof(dec)) : 0;
        if (dr != len || memcmp(src, dec, len) != 0) hf = 1;

        /* MR-C2: Repetition sub-additivity for structured LZ77 */
        if (mode == 0 && len >= 64) {
            for (int r = 0; r < 4; r++) memcpy(rep + r * len, src, len);
            size_t cr4 = lz77_compress(rep, len * 4u, c2, sizeof(c2));
            size_t dr4 = cr4 ? lz77_decompress(c2, cr4, dec, sizeof(dec)) : 0;
            if (dr4 != len * 4u || memcmp(rep, dec, len * 4u) != 0) hf = 1;
            if (cr4 >= clz * 3u + 64u) hf = 1;
        }

        /* MR-C3: Shannon entropy sanity */
        double ent = shannon_entropy_bpb(src, len);
        if (!isfinite(ent) || ent < -1e-9 || ent > 8.0001) hf = 1;

        /* MR-C4: BitNet b1.58 positive scale equivariance */
        float w[20], ws[20], dq[20], dqs[20];
        uint8_t pk[8], pks[8];
        float scale_k = 1.5f + (float)(rng_f01(rng) * 8.0);
        for (int k = 0; k < 20; k++) {
            w[k] = (float)(rng_f01(rng) * 4.0 - 2.0);
            ws[k] = w[k] * scale_k;
        }
        bitnet_mat_t m, ms;
        bitnet_quantize(w, 4, 5, pk, &m);
        bitnet_quantize(ws, 4, 5, pks, &ms);
        bitnet_dequantize(&m, dq);
        bitnet_dequantize(&ms, dqs);
        double max_eq = 0.0;
        for (int k = 0; k < 20; k++) {
            double e = fabs((double)dqs[k] - (double)dq[k] * (double)scale_k);
            if (e > max_eq) max_eq = e;
        }
        if (max_eq > 1e-3) hf = 1;

        char desc[160];
        snprintf(desc, sizeof(desc), "mode=%d len=%zu lz=%zu rans=%zu eq=%.5f",
                 mode, len, clz, cr, max_eq);
        record_loss(st, 0.0, hf, desc);
    }
}

/* ============================================================================
 * 8. ViNext v5.0 — OMNI-EPIC / POET Open-Ended Problem Forge
 *    Co-evolves (environment_genome, solver_genome) pairs across 4 families:
 *      0: pid_regime        (damping, disturbance, lag, mass)
 *      1: ring_hash_stress  (load, burst, skew, collisions)
 *      2: codec_adversarial (entropy, run_len, period, noise)
 *      3: sched_constraint  (tasks, slack, jitter, deps)
 *    Minimal Criterion (MC): score in [0.15, 0.90] (Goldilocks learnability).
 *    Interestingness Score: 0.35*novelty_knn + 0.35*learnability + 0.30*surprise.
 * ============================================================================ */
typedef struct {
    int    family;
    double p[4];   /* environment parameters in [0.05, 1.0] */
    double w[4];   /* paired solver policy parameters in [0.0, 1.0] */
    double init_score;
    double best_score;
    double novelty;
    double learnability;
    double surprise;
    double interestingness;
    int    active;
} poet_pair_t;

static const char *poet_family_name(int f) {
    switch (f & 3) {
    case 0: return "pid_regime";
    case 1: return "ring_hash_stress";
    case 2: return "codec_adversarial";
    default: return "sched_constraint";
    }
}

static double clamp01(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }

/* Smooth coupled evaluation in [0, 1]: tests how well solver w adapts to env p */
static double poet_eval(const double p[4], int family, const double w[4]) {
    double err = 0.0;
    for (int i = 0; i < 4; i++) {
        /* Optimal solver depends nonlinearly on cross-coupled env parameters */
        double target = clamp01(0.65 * p[i] + 0.25 * (1.0 - p[(i + 1) & 3]) +
                                0.10 * sin(3.14159 * p[(i + family) & 3]));
        double d = w[i] - target;
        err += d * d;
    }
    double diff = 0.25 * (p[0] + p[1] + p[2] + p[3]);
    double score = exp(-(2.2 + 2.5 * diff) * err);
    return clamp01(score);
}

static double poet_env_dist(const poet_pair_t *a, const poet_pair_t *b) {
    double s = (a->family == b->family) ? 0.0 : 0.6;
    for (int i = 0; i < 4; i++) { double d = a->p[i] - b->p[i]; s += d * d; }
    return sqrt(s);
}

static double poet_optimize_solver(const double p[4], int family, double w[4], int steps, uint64_t *rng) {
    double best = poet_eval(p, family, w);
    double step_sz = 0.16;
    for (int st = 0; st < steps; st++) {
        double cand[4];
        for (int i = 0; i < 4; i++) cand[i] = clamp01(w[i] + (rng_f01(rng) * 2.0 - 1.0) * step_sz);
        double sc = poet_eval(p, family, cand);
        if (sc > best) { best = sc; memcpy(w, cand, sizeof(cand)); }
        step_sz *= 0.94;
    }
    return best;
}

static void run_poet_forge(int gens, uint64_t *rng, ws_poet_stats_t *out) {
    memset(out, 0, sizeof(*out));
    out->generations = gens;
    enum { MAX_ACTIVE = 8, MAX_ARCH = 64 };
    poet_pair_t active[MAX_ACTIVE];
    poet_pair_t arch[MAX_ARCH];
    int na = 0, narch = 0;

    /* Seed 4 initial niches (one per family) */
    for (int f = 0; f < 4; f++) {
        poet_pair_t *x = &active[na++];
        memset(x, 0, sizeof(*x));
        x->family = f; x->active = 1;
        for (int i = 0; i < 4; i++) { x->p[i] = 0.25 + 0.15 * rng_f01(rng); x->w[i] = 0.5; }
        x->init_score = poet_eval(x->p, x->family, x->w);
        x->best_score = poet_optimize_solver(x->p, x->family, x->w, 10, rng);
        x->learnability = clamp01(x->best_score - x->init_score);
        out->niches_created++;
        if (narch < MAX_ARCH) arch[narch++] = *x;
    }

    for (int g = 0; g < gens; g++) {
        /* 1. Local co-evolution optimization step on every active niche */
        for (int i = 0; i < na; i++) {
            double sc = poet_optimize_solver(active[i].p, active[i].family, active[i].w, 8, rng);
            if (!(sc >= 0.0 && sc <= 1.0)) out->safety_violations++;
            active[i].best_score = sc;
        }
        /* 2. Propose mutated child environments & filter by Minimal Criterion + novelty */
        int best_ci = -1;
        double best_nov = -1.0;
        poet_pair_t cands[6];
        for (int c = 0; c < 6; c++) {
            const poet_pair_t *par = &active[rng_u32(rng, (uint32_t)na)];
            cands[c] = *par;
            if (rng_f01(rng) < 0.25) cands[c].family = (int)rng_u32(rng, 4);
            for (int i = 0; i < 4; i++)
                cands[c].p[i] = clamp01(par->p[i] + (rng_f01(rng) * 2.0 - 1.0) * 0.28);
            double pre = poet_eval(cands[c].p, cands[c].family, cands[c].w);
            out->candidates_eval++;
            if (pre < 0.12 || pre > 0.92) continue; /* Minimal Criterion (MC) */
            /* 3-NN novelty against archive */
            double dmin[3] = { 9.0, 9.0, 9.0 };
            for (int a = 0; a < narch; a++) {
                double dd = poet_env_dist(&cands[c], &arch[a]);
                if (dd < dmin[2]) {
                    dmin[2] = dd;
                    if (dmin[2] < dmin[1]) { double t = dmin[1]; dmin[1] = dmin[2]; dmin[2] = t; }
                    if (dmin[1] < dmin[0]) { double t = dmin[0]; dmin[0] = dmin[1]; dmin[1] = t; }
                }
            }
            int kk = narch < 3 ? narch : 3;
            double nov = 0.0; for (int k = 0; k < kk; k++) nov += dmin[k];
            nov = clamp01((kk > 0 ? nov / (double)kk : 0.0) / 1.1);
            cands[c].novelty = nov;
            cands[c].init_score = pre;
            if (nov > best_nov) { best_nov = nov; best_ci = c; }
        }
        if (best_ci >= 0) {
            poet_pair_t child = cands[best_ci];
            child.best_score = poet_optimize_solver(child.p, child.family, child.w, 12, rng);
            child.learnability = clamp01((child.best_score - child.init_score) * 2.2);
            /* Transfer surprise: spread of existing active solvers on child environment */
            double smin = 1.0, smax = 0.0;
            for (int i = 0; i < na; i++) {
                double ts = poet_eval(child.p, child.family, active[i].w);
                if (ts < smin) smin = ts;
                if (ts > smax) smax = ts;
            }
            child.surprise = clamp01(smax - smin);
            child.interestingness = 0.35 * child.novelty + 0.35 * child.learnability + 0.30 * child.surprise;
            if (na < MAX_ACTIVE) active[na++] = child;
            else active[g % MAX_ACTIVE] = child;
            if (narch < MAX_ARCH) arch[narch++] = child;
            out->niches_created++;
        }
        /* 3. Cross-niche solver transfer (POET stepping stones) */
        for (int i = 0; i < na; i++) {
            for (int j = 0; j < na; j++) {
                if (i == j) continue;
                double ts = poet_eval(active[j].p, active[j].family, active[i].w);
                if (ts > active[j].best_score + 0.01) {
                    memcpy(active[j].w, active[i].w, sizeof(active[j].w));
                    active[j].best_score = ts;
                    out->transfers_succeeded++;
                }
            }
        }
    }
    /* Refresh archive interestingness stats & select top problems */
    double isum = 0.0;
    for (int i = 0; i < narch; i++) {
        if (arch[i].interestingness <= 0.0) {
            arch[i].interestingness = 0.35 * arch[i].novelty + 0.35 * arch[i].learnability + 0.30 * arch[i].surprise;
        }
        isum += arch[i].interestingness;
        if (arch[i].interestingness > out->max_interestingness) out->max_interestingness = arch[i].interestingness;
    }
    out->niches_archived = narch;
    out->mean_interestingness = narch > 0 ? isum / (double)narch : 0.0;
    /* Sort archive descending by interestingness */
    for (int i = 0; i < narch; i++) {
        for (int j = i + 1; j < narch; j++) {
            if (arch[j].interestingness > arch[i].interestingness) {
                poet_pair_t t = arch[i]; arch[i] = arch[j]; arch[j] = t;
            }
        }
    }
    out->top_count = narch < WS_POET_MAX_TOP ? narch : WS_POET_MAX_TOP;
    for (int i = 0; i < out->top_count; i++) {
        snprintf(out->top[i].family, sizeof(out->top[i].family), "%s", poet_family_name(arch[i].family));
        memcpy(out->top[i].params, arch[i].p, sizeof(arch[i].p));
        out->top[i].difficulty = 0.25 * (arch[i].p[0] + arch[i].p[1] + arch[i].p[2] + arch[i].p[3]);
        out->top[i].novelty = arch[i].novelty;
        out->top[i].learnability = arch[i].learnability;
        out->top[i].transfer_surprise = arch[i].surprise;
        out->top[i].interestingness = arch[i].interestingness;
        out->top[i].best_score = arch[i].best_score;
    }
}

static void print_dom_json(FILE *f, const char *name, const ws_domain_stats_t *d, int comma) {
    fprintf(f, "    \"%s\": {\"episodes\": %d, \"hard_failures\": %d, \"loss_sum\": %.6f, "
               "\"max_loss\": %.6f, \"worst\": \"%s\"}%s\n",
            name, d->episodes, d->hard_failures, d->loss_sum, d->max_loss, d->worst_desc, comma ? "," : "");
}

int main(int argc, char **argv) {
    uint64_t seed = 20261217ULL;
    int episodes = 240;
    const char *out_path = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = strtoull(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--episodes") == 0 && i + 1 < argc) episodes = atoi(argv[++i]);
        else if (strcmp(argv[i], "--fast") == 0) episodes = 84;
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_path = argv[++i];
    }
    if (episodes < 28) episodes = 28;
    int per_dom = episodes / 4;
    int per_mr = episodes / 6;
    if (per_mr < 8) per_mr = 8;

    ws_report_t rep;
    memset(&rep, 0, sizeof(rep));
    rep.seed = seed;
    uint64_t rng = seed;

    run_robotics_architect(per_dom, &rng, &rep.robotics);
    run_flashdb_architect(per_dom, &rng, &rep.flashdb);
    run_network_architect(per_dom, &rng, &rep.network);
    run_audio_architect(per_dom, &rng, &rep.audio);
    run_mr_sdf(per_mr, &rng, &rep.mr_sdf);
    run_mr_tts(per_mr, &rng, &rep.mr_tts);
    run_mr_compress(per_mr, &rng, &rep.mr_compress);
    int poet_gens = episodes >= 200 ? 24 : 12;
    run_poet_forge(poet_gens, &rng, &rep.poet);
    rep.total_hard_failures += rep.poet.safety_violations;

    const ws_domain_stats_t *all[] = {
        &rep.robotics, &rep.flashdb, &rep.network, &rep.audio,
        &rep.mr_sdf, &rep.mr_tts, &rep.mr_compress
    };
    for (size_t i = 0; i < 7; i++) {
        rep.total_episodes += all[i]->episodes;
        rep.total_hard_failures += all[i]->hard_failures;
        rep.total_loss_sum += all[i]->loss_sum;
    }
    rep.crc_upper_bound = (rep.total_loss_sum + 1.0) / (double)(rep.total_episodes + 1);

    printf("[world_sim] seed=%llu total=%d hard_fail=%d loss_sum=%.5f crc_ub=%.6f\n",
           (unsigned long long)rep.seed, rep.total_episodes, rep.total_hard_failures,
           rep.total_loss_sum, rep.crc_upper_bound);
    printf("  adversarial: robotics=%d(hf=%d) flashdb=%d(hf=%d) network=%d(hf=%d) audio=%d(hf=%d)\n",
           rep.robotics.episodes, rep.robotics.hard_failures,
           rep.flashdb.episodes, rep.flashdb.hard_failures,
           rep.network.episodes, rep.network.hard_failures,
           rep.audio.episodes, rep.audio.hard_failures);
    printf("  metamorphic: sdf=%d(hf=%d) tts=%d(hf=%d) compress=%d(hf=%d)\n",
           rep.mr_sdf.episodes, rep.mr_sdf.hard_failures,
           rep.mr_tts.episodes, rep.mr_tts.hard_failures,
           rep.mr_compress.episodes, rep.mr_compress.hard_failures);
    printf("  poet_forge: gens=%d niches=%d archived=%d transfers=%d mean_I=%.4f max_I=%.4f safety_viol=%d\n",
           rep.poet.generations, rep.poet.niches_created, rep.poet.niches_archived,
           rep.poet.transfers_succeeded, rep.poet.mean_interestingness,
           rep.poet.max_interestingness, rep.poet.safety_violations);

    if (out_path) {
        FILE *f = fopen(out_path, "wb");
        if (!f) { perror("world_sim out"); return 1; }
        fprintf(f, "{\n  \"version\": \"9.0.0-vinext\",\n  \"seed\": %llu,\n"
                   "  \"total_episodes\": %d,\n  \"hard_failures\": %d,\n"
                   "  \"loss_sum\": %.6f,\n  \"loss_bound_B\": 1.0,\n"
                   "  \"crc_upper_bound\": %.8f,\n  \"domains\": {\n",
                (unsigned long long)rep.seed, rep.total_episodes, rep.total_hard_failures,
                rep.total_loss_sum, rep.crc_upper_bound);
        print_dom_json(f, "robotics", &rep.robotics, 1);
        print_dom_json(f, "flashdb", &rep.flashdb, 1);
        print_dom_json(f, "network", &rep.network, 1);
        print_dom_json(f, "audio", &rep.audio, 1);
        print_dom_json(f, "mr_sdf", &rep.mr_sdf, 1);
        print_dom_json(f, "mr_tts", &rep.mr_tts, 1);
        print_dom_json(f, "mr_compress", &rep.mr_compress, 0);
        fprintf(f, "  },\n  \"poet_forge\": {\n"
                   "    \"generations\": %d, \"candidates_eval\": %d,\n"
                   "    \"niches_created\": %d, \"niches_archived\": %d,\n"
                   "    \"transfers_succeeded\": %d, \"safety_violations\": %d,\n"
                   "    \"mean_interestingness\": %.5f, \"max_interestingness\": %.5f,\n"
                   "    \"top_problems\": [\n",
                rep.poet.generations, rep.poet.candidates_eval,
                rep.poet.niches_created, rep.poet.niches_archived,
                rep.poet.transfers_succeeded, rep.poet.safety_violations,
                rep.poet.mean_interestingness, rep.poet.max_interestingness);
        for (int i = 0; i < rep.poet.top_count; i++) {
            const ws_poet_niche_t *t = &rep.poet.top[i];
            fprintf(f, "      {\"family\":\"%s\",\"difficulty\":%.4f,\"novelty\":%.4f,"
                       "\"learnability\":%.4f,\"transfer_surprise\":%.4f,"
                       "\"interestingness\":%.4f,\"best_score\":%.4f}%s\n",
                    t->family, t->difficulty, t->novelty, t->learnability,
                    t->transfer_surprise, t->interestingness, t->best_score,
                    i + 1 < rep.poet.top_count ? "," : "");
        }
        fprintf(f, "    ]\n  }\n}\n");
        fclose(f);
    }
    return rep.total_hard_failures == 0 ? 0 : 1;
}
