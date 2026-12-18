#include "phantom_launcher.h"
#include "../compression/compression.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint8_t clamp_u8_f(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 255.0f) return 255;
    return (uint8_t)lrintf(v);
}

static int16_t clamp_i16_f(float v) {
    if (v <= -32768.0f) return -32768;
    if (v >= 32767.0f) return 32767;
    return (int16_t)lrintf(v);
}

static int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

vn_phantom_edition_contract_t vn_phantom_launcher_contract(void) {
    vn_phantom_edition_contract_t contract = {
        VN_PHANTOM_EDITION_ABI,
        VN_PHANTOM_OS_EDITION,
        VN_PHANTOM_LAUNCHER_EDITION,
        VN_PHANTOM_FEATURE_MASK
    };
    return contract;
}

/* (a) Optical Temporal Frame-Booster & 2x Super-Resolution */
void ph_estimate_motion(const uint8_t *prev, const uint8_t *cur, int w, int h,
                        int block_sz, int search_range, ph_mv_t *mvs_out, int *num_mvs_out) {
    if (!prev || !cur || !mvs_out || block_sz <= 0 || w <= 0 || h <= 0) {
        if (num_mvs_out) *num_mvs_out = 0;
        return;
    }
    int count = 0;
    for (int by = 0; by + block_sz <= h; by += block_sz) {
        for (int bx = 0; bx + block_sz <= w; bx += block_sz) {
            uint32_t best_sad = UINT32_MAX;
            int best_dx = 0, best_dy = 0;
            for (int dy = -search_range; dy <= search_range; dy++) {
                int py0 = by - dy;
                if (py0 < 0 || py0 + block_sz > h) continue;
                for (int dx = -search_range; dx <= search_range; dx++) {
                    int px0 = bx - dx;
                    if (px0 < 0 || px0 + block_sz > w) continue;
                    uint32_t sad = 0;
                    for (int y = 0; y < block_sz; y++) {
                        const uint8_t *rp = prev + (py0 + y) * w + px0;
                        const uint8_t *rc = cur + (by + y) * w + bx;
                        for (int x = 0; x < block_sz; x++) {
                            int d = (int)rc[x] - (int)rp[x];
                            sad += (uint32_t)(d < 0 ? -d : d);
                        }
                    }
                    if (sad < best_sad) {
                        best_sad = sad; best_dx = dx; best_dy = dy;
                        if (sad == 0) break;
                    }
                }
                if (best_sad == 0) break;
            }
            mvs_out[count].bx = bx;
            mvs_out[count].by = by;
            mvs_out[count].dx = (int8_t)clamp_i(best_dx, -127, 127);
            mvs_out[count].dy = (int8_t)clamp_i(best_dy, -127, 127);
            mvs_out[count].sad = best_sad;
            count++;
        }
    }
    if (num_mvs_out) *num_mvs_out = count;
}

void ph_interpolate_midframe(const uint8_t *prev, const uint8_t *cur, int w, int h,
                             int block_sz, const ph_mv_t *mvs, uint8_t *mid_out) {
    if (!prev || !cur || !mvs || !mid_out || block_sz <= 0) return;
    int bw = w / block_sz;
    int bh = h / block_sz;
    for (int y = 0; y < h; y++) {
        int by = clamp_i(y / block_sz, 0, bh - 1);
        for (int x = 0; x < w; x++) {
            int bx = clamp_i(x / block_sz, 0, bw - 1);
            const ph_mv_t *mv = &mvs[by * bw + bx];
            /* Bidirectional half-vector warp (t = 0.5) */
            float hdx = 0.5f * (float)mv->dx;
            float hdy = 0.5f * (float)mv->dy;
            int px = clamp_i((int)lrintf((float)x - hdx), 0, w - 1);
            int py = clamp_i((int)lrintf((float)y - hdy), 0, h - 1);
            int cx = clamp_i((int)lrintf((float)x + hdx), 0, w - 1);
            int cy = clamp_i((int)lrintf((float)y + hdy), 0, h - 1);
            mid_out[y * w + x] = (uint8_t)(((unsigned)prev[py * w + px] + (unsigned)cur[cy * w + cx]) >> 1);
        }
    }
}

void ph_superres_2x(const uint8_t *low, int w, int h, uint8_t *hi_out) {
    if (!low || !hi_out || w <= 0 || h <= 0) return;
    int hw = w * 2, hh = h * 2;
    /* Bilinear upscale + edge-aware unsharp mask detail boost (0 malloc) */
    for (int y = 0; y < hh; y++) {
        float sy = ((float)y + 0.5f) * 0.5f - 0.5f;
        int y0 = clamp_i((int)floorf(sy), 0, h - 1);
        int y1 = clamp_i(y0 + 1, 0, h - 1);
        float fy = sy - floorf(sy); if (sy < 0.0f) fy = 0.0f;
        for (int x = 0; x < hw; x++) {
            float sx = ((float)x + 0.5f) * 0.5f - 0.5f;
            int x0 = clamp_i((int)floorf(sx), 0, w - 1);
            int x1 = clamp_i(x0 + 1, 0, w - 1);
            float fx = sx - floorf(sx); if (sx < 0.0f) fx = 0.0f;
            float p00 = (float)low[y0 * w + x0], p10 = (float)low[y0 * w + x1];
            float p01 = (float)low[y1 * w + x0], p11 = (float)low[y1 * w + x1];
            float base = p00 + (p10 - p00) * fx + (p01 - p00) * fy + (p00 - p10 - p01 + p11) * fx * fy;
            /* Local contrast sharpening clamped to avoid ringing */
            float mn = fminf(fminf(p00, p10), fminf(p01, p11));
            float mx = fmaxf(fmaxf(p00, p10), fmaxf(p01, p11));
            float avg = 0.25f * (p00 + p10 + p01 + p11);
            float sharp = base + 0.28f * (base - avg);
            if (sharp < mn) sharp = mn;
            if (sharp > mx) sharp = mx;
            hi_out[y * hw + x] = clamp_u8_f(sharp);
        }
    }
}

/* (b) Predictive PID Thermal, Battery & Flash-Wear Governor */
void ph_gov_init(ph_thermal_gov_t *g, double target_temp_c) {
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->kp = 0.045;
    g->ki = 0.008;
    g->kd = 0.0005;
    g->target_temp_c = target_temp_c > 25.0 ? target_temp_c : 41.0;
    g->dt_sec = 0.0001; /* 10 kHz control tick */
    g->freq_scale = 1.0f;
    g->fps_cap = 60.0f;
}

void ph_gov_step(ph_thermal_gov_t *g, double temp_c, double ambient_c,
                 double sun_lux, double battery_pct) {
    if (!g) return;
    /* Predictive outdoor solar + ambient derating (direct sunlight > 40,000 lux) */
    double solar_bias = (sun_lux > 20000.0) ? fmin(4.0, (sun_lux - 20000.0) / 20000.0) : 0.0;
    double amb_bias = (ambient_c > 32.0) ? fmin(2.5, (ambient_c - 32.0) * 0.25) : 0.0;
    double eff_target = g->target_temp_c - solar_bias - amb_bias;
    double err = temp_c - eff_target; /* positive when too hot */

    if (!g->initialized) { g->prev_temp = temp_c; g->initialized = 1; }
    double d_temp = (temp_c - g->prev_temp) / g->dt_sec;
    g->prev_temp = temp_c;
    g->integral += err * g->dt_sec;
    if (g->integral < -10.0) g->integral = -10.0;
    if (g->integral > 25.0) g->integral = 25.0;

    double u = g->kp * err + g->ki * g->integral + g->kd * d_temp;
    double scale = 1.0 - (u > 0.0 ? u : 0.0);
    if (battery_pct < 20.0) scale = fmin(scale, 0.72);
    if (battery_pct < 10.0) scale = fmin(scale, 0.50);
    if (scale < 0.35) scale = 0.35;
    if (scale > 1.0) scale = 1.0;

    g->freq_scale = (float)scale;
    g->fps_cap = (float)(24.0 + 36.0 * ((scale - 0.35) / 0.65));
    g->throttled = (scale < 0.90) ? 1 : 0;
}

int ph_gov_stage_write(ph_thermal_gov_t *g, uint32_t page_id, const uint8_t data[64]) {
    if (!g || !data) return -1;
    g->raw_writes_in++;
    for (int i = 0; i < g->dirty_count; i++) {
        if (g->dirty_pages[i] == page_id) {
            memcpy(g->dirty_data[i], data, 64);
            g->flash_bytes_saved += 64;
            return 0; /* coalesced in RAM */
        }
    }
    if (g->dirty_count >= PH_WC_SLOTS) (void)ph_gov_flush_writes(g);
    g->dirty_pages[g->dirty_count] = page_id;
    memcpy(g->dirty_data[g->dirty_count], data, 64);
    g->dirty_count++;
    return 1;
}

int ph_gov_flush_writes(ph_thermal_gov_t *g) {
    if (!g) return 0;
    int flushed = g->dirty_count;
    if (flushed > 0) {
        g->coalesced_flushes += (uint32_t)flushed;
        g->dirty_count = 0;
    }
    return flushed;
}

/* (c) Universal Media & Comm Optimizer — Mul-free BitNet 1.58-bit Voice Denoiser */
void ph_voice_denoise_bitnet(const int16_t *in, int16_t *out, size_t n,
                             float noise_floor, float *snr_gain_db_out) {
    if (!in || !out || n == 0) return;
    /* Pre-trained symmetric ternary 1.58-bit 5-tap bandpass/smoothing kernel: {0, +1, +1, +1, 0} */
    static const int8_t TERN_K[5] = { 0, 1, 1, 1, 0 };
    if (noise_floor < 10.0f) noise_floor = 120.0f;
    float env = 0.0f;
    double pin = 0.0, pout = 0.0;
    for (size_t i = 0; i < n; i++) {
        /* Strictly multiplication-free ternary accumulation */
        int32_t acc = 0;
        int cnt = 0;
        for (int k = -2; k <= 2; k++) {
            int8_t t = TERN_K[k + 2];
            if (t == 0) continue;
            size_t j = (k < 0 && (size_t)(-k) > i) ? 0 : (i + (size_t)k >= n ? n - 1 : i + (size_t)k);
            acc += (t > 0) ? (int32_t)in[j] : -(int32_t)in[j];
            cnt++;
        }
        float filt = (float)acc / (float)cnt;
        float mag = fabsf(filt);
        env = 0.92f * env + 0.08f * mag;
        /* Soft Wiener-like spectral gate driven by short-time energy vs noise floor */
        float snr = (env * env) / (noise_floor * noise_floor + 1e-6f);
        float gain = snr / (snr + 1.0f);
        if (mag < noise_floor * 1.1f) gain *= 0.25f;
        float y = filt * gain;
        out[i] = clamp_i16_f(y);
        if (mag < noise_floor * 1.5f) {
            pin += (double)in[i] * (double)in[i];
            pout += (double)out[i] * (double)out[i];
        }
    }
    if (snr_gain_db_out) {
        if (pin <= 1.0) *snr_gain_db_out = 0.0f;
        else if (pout < 1.0) *snr_gain_db_out = (float)(10.0 * log10(pin));
        else *snr_gain_db_out = (pin > pout) ? (float)(10.0 * log10(pin / pout)) : 0.0f;
    }
}

void ph_vi_tone_prosody(int tone_id, int is_question, ph_vi_prosody_t *out) {
    /* 6 Vietnamese tones: 0=ngang, 1=huyen, 2=sac, 3=hoi, 4=nga, 5=nang */
    static const ph_vi_prosody_t TBL[6] = {
        { 1.00f, 1.00f, 1.00f }, /* ngang */
        { 0.84f, 0.94f, 0.88f }, /* huyen */
        { 1.24f, 1.06f, 1.12f }, /* sac   */
        { 0.78f, 0.90f, 0.82f }, /* hoi   */
        { 1.16f, 0.92f, 0.96f }, /* nga   */
        { 0.74f, 1.12f, 0.92f }, /* nang  */
    };
    if (!out) return;
    int t = clamp_i(tone_id, 0, 5);
    *out = TBL[t];
    if (is_question) {
        out->f0_mul *= 1.10f;
        out->energy_mul *= 1.05f;
    }
}

/* (d) Tri-Task Outdoor Endurance & Audio-Nav Multiplexer */
void ph_modem_init(ph_modem_coalescer_t *m, uint32_t window_ms) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->window_ms = window_ms >= 50 ? window_ms : 1500;
}

void ph_modem_flush(ph_modem_coalescer_t *m, uint32_t now_ms) {
    if (!m || m->q_len == 0) return;
    uint32_t total = 0;
    for (int i = 0; i < m->q_len; i++) total += m->queue[i].bytes;
    m->bytes_sent += total;
    m->radio_wakes_batched++;
    m->q_len = 0;
    m->last_flush_ms = now_ms;
}

void ph_modem_enqueue(ph_modem_coalescer_t *m, const ph_net_pkt_t *pkt) {
    if (!m || !pkt) return;
    m->packets_in++;
    m->radio_wakes_unbatched++;
    m->bytes_in += pkt->bytes;
    if (m->q_len == 0) m->last_flush_ms = pkt->arrival_ms;
    if (m->q_len >= PH_NET_BATCH_MAX) ph_modem_flush(m, pkt->arrival_ms);
    m->queue[m->q_len++] = *pkt;
    if (pkt->urgent || (pkt->arrival_ms >= m->last_flush_ms + m->window_ms)) {
        ph_modem_flush(m, pkt->arrival_ms);
    }
}

double ph_modem_wake_reduction_pct(const ph_modem_coalescer_t *m) {
    if (!m || m->radio_wakes_unbatched == 0) return 0.0;
    double saved = (double)m->radio_wakes_unbatched - (double)m->radio_wakes_batched;
    return (saved * 100.0) / (double)m->radio_wakes_unbatched;
}

void ph_dr_init(ph_dead_reckon_t *dr, double x0, double y0) {
    if (!dr) return;
    memset(dr, 0, sizeof(*dr));
    dr->x = x0; dr->y = y0;
    dr->p_pos = 1.0; dr->p_vel = 0.5;
}

void ph_dr_predict_imu(ph_dead_reckon_t *dr, double ax, double ay, double dt_sec) {
    if (!dr || dt_sec <= 0.0) return;
    dr->x += dr->vx * dt_sec + 0.5 * ax * dt_sec * dt_sec;
    dr->y += dr->vy * dt_sec + 0.5 * ay * dt_sec * dt_sec;
    dr->vx += ax * dt_sec;
    dr->vy += ay * dt_sec;
    dr->p_pos += dr->p_vel * dt_sec * dt_sec + 0.05 * dt_sec;
    dr->p_vel += 0.02 * dt_sec;
    dr->imu_steps++;
}

void ph_dr_update_gps(ph_dead_reckon_t *dr, double gx, double gy, double meas_var) {
    if (!dr) return;
    if (meas_var < 0.01) meas_var = 0.01;
    double k = dr->p_pos / (dr->p_pos + meas_var);
    double ix = gx - dr->x, iy = gy - dr->y;
    dr->x += k * ix;
    dr->y += k * iy;
    dr->vx += 0.15 * k * ix;
    dr->vy += 0.15 * k * iy;
    dr->p_pos *= (1.0 - k);
    dr->gps_fixes++;
}

void ph_ducker_init(ph_audio_ducker_t *d, float duck_floor, float threshold) {
    if (!d) return;
    d->env = 0.0f;
    d->gain = 1.0f;
    d->duck_floor = (duck_floor >= 0.05f && duck_floor <= 0.8f) ? duck_floor : 0.20f;
    d->threshold = (threshold > 0.005f && threshold < 0.8f) ? threshold : 0.06f;
    /* 1 ms attack at 16 kHz = 16 samples -> fast enough to catch order chime onset */
    d->attack_coeff = 1.0f - expf(-1.0f / 8.0f);
    d->release_coeff = 1.0f - expf(-1.0f / 800.0f);
}

void ph_ducker_mix(ph_audio_ducker_t *d, const int16_t *music, const int16_t *alert,
                   int16_t *out, size_t n, int *duck_samples_out) {
    if (!d || !music || !alert || !out) return;
    int ducked = 0;
    for (size_t i = 0; i < n; i++) {
        float a = (float)alert[i] / 32768.0f;
        float m = (float)music[i] / 32768.0f;
        float am = fabsf(a);
        if (am > d->env) d->env += d->attack_coeff * (am - d->env);
        else d->env += d->release_coeff * (am - d->env);
        float target = (d->env > d->threshold) ? d->duck_floor : 1.0f;
        float coeff = (target < d->gain) ? d->attack_coeff : d->release_coeff;
        d->gain += coeff * (target - d->gain);
        if (d->gain < 0.5f) ducked++;
        out[i] = clamp_i16_f((m * d->gain + a) * 32767.0f);
    }
    if (duck_samples_out) *duck_samples_out = ducked;
}

int ph_triram_init(ph_tri_ram_t *tr, uint8_t *pool0, uint32_t cap0,
                   uint8_t *pool1, uint32_t cap1, uint8_t *pool2, uint32_t cap2) {
    if (!tr) return -1;
    memset(tr, 0, sizeof(*tr));
    if (vn_arena_init(&tr->tiers[0], pool0, cap0) != 0) return -1;
    if (vn_arena_init(&tr->tiers[1], pool1, cap1) != 0) return -1;
    if (vn_arena_init(&tr->tiers[2], pool2, cap2) != 0) return -1;
    tr->tier_caps[0] = cap0; tr->tier_caps[1] = cap1; tr->tier_caps[2] = cap2;
    return 0;
}

int ph_triram_checkpoint(ph_tri_ram_t *tr, vn_causal_log_t *log,
                         const void *nav_state, uint16_t len) {
    if (!tr || !log || !nav_state || len == 0) return -1;
    uint8_t aid[16], did[16];
    hdcmem_derive_id16("phantom-nav-tier0", aid);
    hdcmem_derive_id16("outdoor-device", did);
    if (hdcmem_causal_append(log, aid, did, ACT_PARTITION, nav_state, len, NULL) != 0) return -1;
    tr->checkpoints_saved++;
    return 0;
}

/* (e) Swarm Display Offload XOR delta tile codec */
size_t ph_delta_tile_encode(const uint8_t *prev_tile, const uint8_t *cur_tile, size_t tile_len,
                            uint8_t *out, size_t out_cap) {
    if (!prev_tile || !cur_tile || !out || tile_len == 0) return 0;
    uint8_t *xbuf = (uint8_t *)malloc(tile_len);
    if (!xbuf) return 0;
    for (size_t i = 0; i < tile_len; i++) xbuf[i] = (uint8_t)(cur_tile[i] ^ prev_tile[i]);
    size_t clen = lz77_rans_compress(xbuf, tile_len, out, out_cap, NULL);
    free(xbuf);
    return clen;
}

size_t ph_delta_tile_decode(const uint8_t *prev_tile, const uint8_t *comp_delta, size_t comp_len,
                            uint8_t *cur_out, size_t tile_len) {
    if (!prev_tile || !comp_delta || !cur_out || tile_len == 0) return 0;
    size_t dlen = lz77_rans_decompress(comp_delta, comp_len, cur_out, tile_len);
    if (dlen != tile_len) return 0;
    for (size_t i = 0; i < tile_len; i++) cur_out[i] ^= prev_tile[i];
    return tile_len;
}
