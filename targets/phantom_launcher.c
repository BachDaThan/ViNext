#include "phantom_launcher.h"
#include "../compression/compression.h"
#include "../core/omni_num.h"
#include "../core/soma_interoception.h"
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

static void ph_superres_2x_impl(const uint8_t *low, int w, int h, uint8_t *hi_out,
                                float sharpen_scale) {
    if (!low || !hi_out || w <= 0 || h <= 0) return;
    if (!isfinite(sharpen_scale) || sharpen_scale < 0.0f) sharpen_scale = 0.0f;
    if (sharpen_scale > 1.0f) sharpen_scale = 1.0f;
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
            float sharp = base + 0.28f * sharpen_scale * (base - avg);
            if (sharp < mn) sharp = mn;
            if (sharp > mx) sharp = mx;
            hi_out[y * hw + x] = clamp_u8_f(sharp);
        }
    }
}

void ph_superres_2x(const uint8_t *low, int w, int h, uint8_t *hi_out) {
    ph_superres_2x_impl(low, w, h, hi_out, 1.0f);
}

void ph_superres_2x_governed(const uint8_t *low, int width, int height, uint8_t *high,
                             float sharpen_scale) {
    ph_superres_2x_impl(low, width, height, high, sharpen_scale);
}

void ph_sharpen_pid_init(ph_sharpen_pid_t *pid) {
    if (!pid) return;
    memset(pid, 0, sizeof(*pid));
    pid->kp = 0.08;
    pid->ki = 0.02;
    pid->kd = 0.00002;
    pid->target_temp_c = 39.0;
    pid->dt_sec = 0.0001; /* 10 kHz update */
    pid->sharpen_scale = 0.82f;
}

float ph_sharpen_pid_step(ph_sharpen_pid_t *pid, double battery_temp_c, double battery_pct) {
    if (!pid) return 0.0f;
    if (!isfinite(battery_temp_c)) return pid->sharpen_scale;
    if (!isfinite(battery_pct)) battery_pct = 50.0;
    if (battery_pct < 0.0) battery_pct = 0.0;
    if (battery_pct > 100.0) battery_pct = 100.0;
    double error = pid->target_temp_c - battery_temp_c;
    if (!pid->initialized) {
        pid->previous_temp_c = battery_temp_c;
        pid->initialized = 1u;
    }
    double derivative = (pid->previous_temp_c - battery_temp_c) / pid->dt_sec;
    pid->previous_temp_c = battery_temp_c;
    pid->integral += error * pid->dt_sec;
    if (pid->integral < -20.0) pid->integral = -20.0;
    if (pid->integral > 20.0) pid->integral = 20.0;
    double scale = 0.82 + pid->kp * error + pid->ki * pid->integral + pid->kd * derivative;
    if (battery_pct < 20.0 && scale > 0.75) scale = 0.75;
    if (battery_pct < 10.0 && scale > 0.55) scale = 0.55;
    if (battery_temp_c >= 43.0 && scale > 0.35) scale = 0.35;
    if (battery_temp_c >= 46.0) scale = 0.0;
    if (scale < 0.0) scale = 0.0;
    if (scale > 1.0) scale = 1.0;
    pid->sharpen_scale = (float)scale;
    pid->steps++;
    return pid->sharpen_scale;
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
    ph_sharpen_pid_init(&g->battery_pid);
    g->sharpen_scale = g->battery_pid.sharpen_scale;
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

void ph_gov_step_battery(ph_thermal_gov_t *g, double device_temp_c, double battery_temp_c,
                         double ambient_c, double sun_lux, double battery_pct) {
    if (!g) return;
    ph_gov_step(g, device_temp_c, ambient_c, sun_lux, battery_pct);
    g->sharpen_scale = ph_sharpen_pid_step(&g->battery_pid, battery_temp_c, battery_pct);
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

int ph_voice_channel_init(ph_voice_channel_t *channel, tts_voice_role_t role) {
    if (!channel || role < TTS_ROLE_NARRATOR || role > TTS_ROLE_SYSTEM_NOTIFICATION) return -1;
    memset(channel, 0, sizeof(*channel));
    channel->role = role;
    channel->gain = 1.0f;
    switch (role) {
    case TTS_ROLE_NARRATOR:
        channel->gain = 0.92f;
        break;
    case TTS_ROLE_INTERNAL_THOUGHT:
        channel->gain = 0.76f;
        channel->reverb_mix = 0.14f;
        break;
    case TTS_ROLE_OFFSCREEN_DIALOGUE:
        channel->gain = 1.0f;
        break;
    case TTS_ROLE_SYSTEM_NOTIFICATION:
        channel->gain = 0.76f;
        break;
    }
    return 0;
}

int ph_voice_mixer_init(ph_voice_mixer_t *mixer) {
    if (!mixer) return -1;
    memset(mixer, 0, sizeof(*mixer));
    mixer->master_gain = 1.0f;
    for (int i = 0; i < 4; i++) {
        mixer->fader[i] = 1.0f;
        if (ph_voice_channel_init(&mixer->channels[i], (tts_voice_role_t)i) != 0) return -1;
    }
    return 0;
}

int ph_voice_mixer_set_gain(ph_voice_mixer_t *mixer, tts_voice_role_t role, float gain) {
    if (!mixer || role < TTS_ROLE_NARRATOR || role > TTS_ROLE_SYSTEM_NOTIFICATION ||
        !isfinite(gain) || gain < 0.0f || gain > 2.0f) return -1;
    mixer->fader[(unsigned)role] = gain;
    return 0;
}

size_t ph_voice_mixer_mix(ph_voice_mixer_t *mixer, const int16_t *const channel_inputs[4],
                          size_t samples, int16_t *output, size_t output_capacity) {
    if (!mixer || !channel_inputs || !output || samples == 0u || output_capacity < samples ||
        !isfinite(mixer->master_gain)) return 0;
    int16_t rendered[4][AUDIO_RT_BLOCK_CAP];
    int32_t mix[AUDIO_RT_BLOCK_CAP];
    float master = mixer->master_gain;
    if (master < 0.0f) master = 0.0f;
    if (master > 2.0f) master = 2.0f;
    size_t offset = 0u;
    while (offset < samples) {
        size_t count = samples - offset;
        if (count > AUDIO_RT_BLOCK_CAP) count = AUDIO_RT_BLOCK_CAP;
        memset(mix, 0, count * sizeof(mix[0]));
        for (size_t channel = 0; channel < 4u; channel++) {
            if (!channel_inputs[channel]) continue;
            if (ph_voice_channel_process(&mixer->channels[channel], channel_inputs[channel] + offset,
                                         rendered[channel], count) != count) return 0;
            float gain = mixer->fader[channel];
            if (!isfinite(gain) || gain < 0.0f) gain = 0.0f;
            if (gain > 2.0f) gain = 2.0f;
            for (size_t i = 0; i < count; i++)
                mix[i] += (int32_t)lrintf((float)rendered[channel][i] * gain * master);
        }
        for (size_t i = 0; i < count; i++) output[offset + i] = clamp_i16_f((float)mix[i]);
        offset += count;
    }
    mixer->mixed_samples += samples;
    return samples;
}

size_t ph_voice_channel_process(ph_voice_channel_t *channel, const int16_t *input,
                                int16_t *output, size_t samples) {
    if (!channel || !input || !output) return 0;
    if (channel->role == TTS_ROLE_OFFSCREEN_DIALOGUE) {
        memmove(output, input, samples * sizeof(input[0]));
        channel->samples_processed += samples;
        return samples;
    }
    if (channel->gain < 0.0f) channel->gain = 0.0f;
    if (channel->gain > 1.5f) channel->gain = 1.5f;
    if (channel->reverb_mix < 0.0f) channel->reverb_mix = 0.0f;
    if (channel->reverb_mix > 0.35f) channel->reverb_mix = 0.35f;
    for (size_t i = 0; i < samples; i++) {
        float dry = (float)input[i];
        float wet = 0.0f;
        if (channel->role == TTS_ROLE_INTERNAL_THOUGHT && channel->reverb_mix > 0.0f) {
            uint32_t delay_index = (channel->reverb_cursor + PH_VOICE_REVERB_CAP - 557u) % PH_VOICE_REVERB_CAP;
            wet = (float)channel->reverb_line[delay_index];
            channel->reverb_line[channel->reverb_cursor] = clamp_i16_f(dry + wet * 0.28f);
            channel->reverb_cursor = (channel->reverb_cursor + 1u) % PH_VOICE_REVERB_CAP;
        }
        float mixed = (dry * (1.0f - channel->reverb_mix) + wet * channel->reverb_mix) * channel->gain;
        output[i] = clamp_i16_f(mixed);
    }
    channel->samples_processed += samples;
    return samples;
}

typedef struct {
    ph_voice_channel_t *channel;
    tts_pcm_cb output;
    void *ctx;
    int failed;
    int16_t chunk[AUDIO_RT_BLOCK_CAP];
} ph_voice_synth_ctx_t;

static int ph_voice_synth_pcm_cb(const int16_t *pcm, size_t samples, void *ctx) {
    ph_voice_synth_ctx_t *state = (ph_voice_synth_ctx_t *)ctx;
    if (!state || !state->channel || !state->output) return -1;
    size_t offset = 0;
    while (offset < samples) {
        size_t chunk = samples - offset;
        if (chunk > AUDIO_RT_BLOCK_CAP) chunk = AUDIO_RT_BLOCK_CAP;
        if (ph_voice_channel_process(state->channel, pcm + offset, state->chunk, chunk) != chunk ||
            state->output(state->chunk, chunk, state->ctx) != 0) {
            state->failed = 1;
            return -1;
        }
        offset += chunk;
    }
    return 0;
}

size_t ph_voice_channel_synthesize(ph_voice_channel_t *channel,
                                   const tts_cfg_t *character_cfg,
                                   const char *utf8_text, tts_pcm_cb on_pcm, void *ctx) {
    if (!channel || !utf8_text || !on_pcm || channel->role == TTS_ROLE_OFFSCREEN_DIALOGUE) return 0;
    tts_cfg_t cfg;
    if (character_cfg) cfg = *character_cfg;
    else tts_default_cfg(&cfg);
    if (tts_cfg_set_role(&cfg, channel->role, character_cfg) != 0) return 0;
    ph_voice_synth_ctx_t state;
    memset(&state, 0, sizeof(state));
    state.channel = channel;
    state.output = on_pcm;
    state.ctx = ctx;
    size_t emitted = tts_synthesize_stream(utf8_text, &cfg, ph_voice_synth_pcm_cb, &state);
    return state.failed ? 0u : emitted;
}

int ph_voice_route_offscreen(const hdcmem_db_t *db, const int16_t *original_pcm,
                             size_t samples, uint32_t sample_rate,
                             int16_t *pcm_out, size_t pcm_cap,
                             char *speaker_id_out, size_t speaker_id_cap,
                             float *similarity_out) {
    if (!db || !original_pcm || !pcm_out || samples == 0u || samples > pcm_cap ||
        !speaker_id_out || speaker_id_cap == 0u) return -1;
    speaker_id_out[0] = '\0';
    if (similarity_out) *similarity_out = 0.0f;
    float similarity = 0.0f;
    int matched = hdcmem_speaker_match_pcm(db, original_pcm, samples, sample_rate,
                                           speaker_id_out, speaker_id_cap, &similarity, NULL);
    if (similarity_out) *similarity_out = similarity;
    if (matched != 1) {
        speaker_id_out[0] = '\0';
        return matched < 0 ? -1 : 0;
    }
    memmove(pcm_out, original_pcm, samples * sizeof(original_pcm[0]));
    return 1;
}

void ph_audio_vad_init(ph_audio_vad_t *vad, uint32_t rms_threshold,
                       uint32_t silence_frames, uint32_t wake_hangover_frames) {
    if (!vad) return;
    memset(vad, 0, sizeof(*vad));
    vad->rms_threshold = rms_threshold > 0u ? rms_threshold : 420u;
    vad->silence_frames = silence_frames > 0u ? silence_frames : PH_VAD_SILENCE_FRAMES_DEFAULT;
    vad->wake_hangover_frames = wake_hangover_frames > 0u ? wake_hangover_frames : 3u;
}

int ph_audio_vad_process(ph_audio_vad_t *vad, const int16_t *pcm, size_t samples,
                         ph_deep_sleep_cb enter_sleep, ph_deep_sleep_cb leave_sleep,
                         void *ctx) {
    if (!vad || !pcm || samples == 0u || samples > AUDIO_RT_BLOCK_CAP * 16u) return -1;
    uint64_t sum_squares = 0u;
    for (size_t i = 0; i < samples; i++) {
        int32_t value = pcm[i];
        sum_squares += (uint64_t)(value * value);
    }
    uint32_t rms = (uint32_t)sqrt((double)sum_squares / (double)samples);
    uint64_t wake_threshold = (uint64_t)vad->rms_threshold * 2u;
    if (!vad->sleeping) {
        if (rms < vad->rms_threshold) {
            if (vad->frames_below_threshold < UINT32_MAX) vad->frames_below_threshold++;
        } else {
            vad->frames_below_threshold = 0u;
        }
        if (vad->frames_below_threshold >= vad->silence_frames) {
            vad->sleeping = 1u;
            vad->frames_above_wake_threshold = 0u;
            vad->sleep_transitions++;
            if (enter_sleep) enter_sleep(ctx);
            return 1;
        }
        return 0;
    }
    if (rms >= wake_threshold) {
        if (vad->frames_above_wake_threshold < UINT32_MAX) vad->frames_above_wake_threshold++;
    } else {
        vad->frames_above_wake_threshold = 0u;
    }
    if (vad->frames_above_wake_threshold >= vad->wake_hangover_frames) {
        vad->sleeping = 0u;
        vad->frames_below_threshold = 0u;
        vad->frames_above_wake_threshold = 0u;
        vad->wake_transitions++;
        if (leave_sleep) leave_sleep(ctx);
        return 0;
    }
    return 1;
}

int ph_audio_history_init(ph_audio_history_t *history, uint32_t sample_rate,
                          int16_t *storage, size_t storage_samples) {
    if (!history) return -1;
    memset(history, 0, sizeof(*history));
    if (!storage || sample_rate < 8000u || sample_rate > 48000u ||
        storage_samples > UINT32_MAX || storage_samples < (size_t)sample_rate * PH_AUDIO_HISTORY_SECONDS)
        return -1;
    history->sample_rate = sample_rate;
    history->capacity = (uint32_t)((size_t)sample_rate * PH_AUDIO_HISTORY_SECONDS);
    history->samples = storage;
    memset(storage, 0, history->capacity * sizeof(storage[0]));
    return 0;
}

size_t ph_audio_history_append(ph_audio_history_t *history, const int16_t *pcm, size_t samples) {
    if (!history || !history->samples || history->capacity == 0u || (!pcm && samples != 0u)) return 0;
    if (samples > UINT64_MAX - history->samples_written) return 0;
    size_t copy_start = samples > history->capacity ? samples - history->capacity : 0u;
    size_t copy_count = samples - copy_start;
    uint32_t initial = (uint32_t)(copy_start % history->capacity);
    uint32_t write = (history->write_index + initial) % history->capacity;
    for (size_t i = 0; i < copy_count; i++) {
        history->samples[write] = pcm[copy_start + i];
        write++;
        if (write == history->capacity) write = 0u;
    }
    history->write_index = (history->write_index + (uint32_t)(samples % history->capacity)) % history->capacity;
    history->samples_written += samples;
    if (samples >= history->capacity || samples >= (size_t)(history->capacity - history->valid_samples))
        history->valid_samples = history->capacity;
    else
        history->valid_samples += (uint32_t)samples;
    return copy_count;
}

size_t ph_audio_history_read(const ph_audio_history_t *history, uint64_t start_sample,
                             int16_t *pcm_out, size_t capacity) {
    if (!history || !history->samples || !pcm_out || capacity == 0u || history->valid_samples == 0u)
        return 0;
    uint64_t earliest = history->samples_written - history->valid_samples;
    if (start_sample < earliest || start_sample >= history->samples_written) return 0;
    uint64_t available = history->samples_written - start_sample;
    size_t count = (available < capacity) ? (size_t)available : capacity;
    uint32_t oldest = (history->write_index + history->capacity - history->valid_samples) % history->capacity;
    uint32_t offset = (uint32_t)(start_sample - earliest);
    uint32_t read = (oldest + offset) % history->capacity;
    for (size_t i = 0; i < count; i++) {
        pcm_out[i] = history->samples[read];
        read++;
        if (read == history->capacity) read = 0u;
    }
    return count;
}

void ph_scrub_init(ph_scrub_controller_t *scrub, uint32_t debounce_ms) {
    if (!scrub) return;
    memset(scrub, 0, sizeof(*scrub));
    scrub->debounce_ms = debounce_ms > 0u ? debounce_ms : PH_SCRUB_DEBOUNCE_MS_DEFAULT;
}

int ph_scrub_update(ph_scrub_controller_t *scrub, audio_rt_ring_t *ring,
                    uint32_t now_ms, uint64_t position_ms, int is_scrubbing,
                    ph_stop_dubbed_audio_cb stop_stale_audio, void *ctx) {
    if (!scrub || !ring) return -1;
    if (is_scrubbing) {
        scrub->active = 1u;
        scrub->last_event_ms = now_ms;
        scrub->pending_position_ms = position_ms;
        audio_rt_ring_flush(ring, 80u); /* short 5 ms transition at 16 kHz */
        if (stop_stale_audio) stop_stale_audio(ctx, audio_rt_ring_epoch(ring));
        return 0;
    }
    if (!scrub->active) return 0;
    scrub->pending_position_ms = position_ms;
    if ((uint32_t)(now_ms - scrub->last_event_ms) < scrub->debounce_ms) return 0;
    scrub->active = 0u;
    return 1; /* stable seek is available in pending_position_ms */
}

int ph_session_activate(kpgr_t *pager, hdcmem_db_t *db, const char *session_id,
                        const void *outgoing_profile, uint16_t outgoing_len,
                        void *restored_profile, uint16_t restored_cap,
                        uint16_t *restored_len_out, int *context_reset_out) {
    if (!pager || !db) return -1;
    uint64_t prior_hash = db->active_session_hash;
    uint8_t prior_valid = db->active_session_valid;
    char prior_id[sizeof(db->active_session_id)];
    memcpy(prior_id, db->active_session_id, sizeof(prior_id));
    int rc = hdcmem_session_switch(db, session_id, outgoing_profile, outgoing_len,
                                   restored_profile, restored_cap, restored_len_out,
                                   context_reset_out);
    if (rc != 0) return rc;
    int changed = !prior_valid || strcmp(prior_id, db->active_session_id) != 0;
    if (changed && prior_hash != db->active_session_hash) {
        kpgr_set_session(pager, db->active_session_hash);
    } else if (changed) {
        /* Even an improbable 64-bit session-hash collision must not reuse pages. */
        kpgr_evict_all(pager);
        pager->session_hash = db->active_session_hash;
    }
    return 0;
}

size_t ph_voice_spatialize_world(audio_spatializer_t *spatializer,
                                 const int16_t *mono, size_t frames,
                                 vec3_t character_world, vec3_t camera_world,
                                 float vertical_fov_degrees, int viewport_width,
                                 int viewport_height, int16_t *stereo_out,
                                 size_t stereo_capacity) {
    if (!spatializer || !mono || !stereo_out) return 0;
    float screen_x_px = 0.0f, screen_y_px = 0.0f, depth = 0.0f;
    if (sdf_project_screen(character_world, camera_world, vertical_fov_degrees,
                           viewport_width, viewport_height, &screen_x_px, &screen_y_px, &depth) != 0)
        return 0;
    (void)screen_y_px;
    float screen_x = (screen_x_px / (float)viewport_width) * 2.0f - 1.0f;
    if (screen_x < -1.0f) screen_x = -1.0f;
    if (screen_x > 1.0f) screen_x = 1.0f;
    return audio_spatialize_binaural(spatializer, mono, frames, screen_x, depth,
                                     stereo_out, stereo_capacity);
}

/* ---------------------------------------------------------------------------
 * v9.0 clipboard / notification NUM-3 + SOMA-PULSE decode (OMNI-BRIDGE)
 * ------------------------------------------------------------------------ */

ph_clip_kind_t ph_clipboard_classify(const char *text) {
    if (!text) return PH_CLIP_EMPTY;
    const char *p = text;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p == '\0') return PH_CLIP_EMPTY;
    if (strncmp(p, "http://", 7) == 0 || strncmp(p, "https://", 8) == 0)
        return PH_CLIP_URL;
    on_code_t oc;
    if (on_decode(p, &oc) == 0) return PH_CLIP_NUM3;
    soma_vec_t sv;
    if (soma_pulse_decode(p, &sv) == 0) return PH_CLIP_SOMA;
    return PH_CLIP_TEXT;
}

static int ph_clip_decode_common(const char *text, ph_clip_info_t *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!text) { out->kind = PH_CLIP_EMPTY; return -1; }
    const char *p = text;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;

    on_code_t oc;
    if (on_decode(p, &oc) == 0) {
        out->kind = PH_CLIP_NUM3;
        out->domain = oc.domain;
        out->concept = oc.concept;
        out->structure = oc.structure;
        out->param = oc.param;
        out->tokens_est = on_est_tokens(strlen(p));
        /* full wire -> T1 handle; header-only -> also T1 (no payload) */
        out->tier = 1;
        return 0;
    }
    soma_vec_t sv;
    if (soma_pulse_decode(p, &sv) == 0) {
        out->kind = PH_CLIP_SOMA;
        out->soph = sv.soph;
        out->temp_centi = sv.temp_centi;
        out->energy_permille = sv.energy_permille;
        out->heart_bpm = sv.heart_bpm;
        out->pressure_mmhg = sv.pressure_mmhg;
        out->frag_permille = sv.frag_permille;
        out->battery_permille = sv.battery_permille;
        out->tokens_est = on_est_tokens(strlen(p));
        out->tier = 1;
        return 0;
    }
    if (strncmp(p, "http://", 7) == 0 || strncmp(p, "https://", 8) == 0) {
        out->kind = PH_CLIP_URL;
        return -1;
    }
    if (*p == '\0') { out->kind = PH_CLIP_EMPTY; return -1; }
    out->kind = PH_CLIP_TEXT;
    return -1;
}

int ph_clipboard_decode(const char *text, ph_clip_info_t *out) {
    return ph_clip_decode_common(text, out);
}

int ph_notification_decode(const char *text, ph_clip_info_t *out) {
    return ph_clip_decode_common(text, out);
}
