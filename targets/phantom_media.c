#include "phantom_reality.h"
#include "../ai_train/ai_train.h"
#include "../compression/compression.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define VN_MEDIA_MOTION_RADIUS 2
#define VN_MEDIA_FUSION_SAD_MAX (8u * 8u * 34u)
#define VN_MEDIA_DEBLOCK_STRENGTH 0.72f
#define VN_BWE_FFT_N 128
#define VN_BWE_HOP 64

static int rect_intersects(int ax, int ay, int aw, int ah,
                           int bx, int by, int bw, int bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static int privacy_patch_clear(int x, int y, int w, int h,
                               const vn_media_privacy_t *privacy) {
    if (!privacy) return 1;
    for (size_t i = 0; i < privacy->rect_count; i++) {
        const vn_privacy_rect_t *r = &privacy->rects[i];
        if (r->flags != 0 && rect_intersects(x, y, w, h, r->x, r->y, r->width, r->height)) return 0;
    }
    return 1;
}

static ph_mv_t find_motion(const uint8_t *reference, const uint8_t current_block[64],
                           int width, int height, int bx, int by,
                           const vn_media_privacy_t *privacy, uint64_t *read_bytes) {
    ph_mv_t best;
    best.bx = bx;
    best.by = by;
    best.dx = 0;
    best.dy = 0;
    best.sad = UINT32_MAX;
    if (!reference) return best;

    uint32_t best_sad = UINT32_MAX;
    int best_x = bx, best_y = by;
    for (int dy = -VN_MEDIA_MOTION_RADIUS; dy <= VN_MEDIA_MOTION_RADIUS; dy++) {
        int cy = by + dy;
        if (cy < 0 || cy + VN_MEDIA_BLOCK > height) continue;
        for (int dx = -VN_MEDIA_MOTION_RADIUS; dx <= VN_MEDIA_MOTION_RADIUS; dx++) {
            int cx = bx + dx;
            if (cx < 0 || cx + VN_MEDIA_BLOCK > width ||
                !privacy_patch_clear(cx, cy, VN_MEDIA_BLOCK, VN_MEDIA_BLOCK, privacy)) continue;
            uint32_t sad = 0;
            for (int y = 0; y < VN_MEDIA_BLOCK; y++) {
                size_t row = (size_t)(cy + y) * (size_t)width + (size_t)cx;
                for (int x = 0; x < VN_MEDIA_BLOCK; x++) {
                    int d = (int)reference[row + (size_t)x] - (int)current_block[y * VN_MEDIA_BLOCK + x];
                    sad += (uint32_t)(d < 0 ? -d : d);
                }
            }
            if (read_bytes) *read_bytes += (uint64_t)(VN_MEDIA_BLOCK * VN_MEDIA_BLOCK);
            if (sad < best_sad) {
                best_sad = sad;
                best_x = cx;
                best_y = cy;
                if (sad == 0) goto done;
            }
        }
    }
done:
    if (best_sad <= VN_MEDIA_FUSION_SAD_MAX) {
        best.dx = (int8_t)(best_x - bx);
        best.dy = (int8_t)(best_y - by);
        best.sad = best_sad;
    }
    return best;
}

static float temporal_weight(const ph_mv_t *mv) {
    if (!mv || mv->sad == UINT32_MAX || mv->sad > VN_MEDIA_FUSION_SAD_MAX) return 0.0f;
    float mean_sad = (float)mv->sad / (float)(VN_MEDIA_BLOCK * VN_MEDIA_BLOCK);
    float w = 0.34f * (1.0f - mean_sad / 48.0f);
    return w < 0.0f ? 0.0f : w;
}

int vn_media_restore_gray(const uint8_t *previous, const uint8_t *current,
                          const uint8_t *next, int width, int height,
                          const vn_media_privacy_t *privacy,
                          const mfotl_mon_t *monitor, uint64_t now_ms,
                          uint8_t *output, vn_media_restore_workspace_t *workspace,
                          vn_media_restore_report_t *report) {
    if (report) memset(report, 0, sizeof(*report));
    if (!current || !output || !workspace || width <= 0 || height <= 0 ||
        width > VN_MEDIA_MAX_WIDTH || height > VN_MEDIA_MAX_HEIGHT || !monitor) return -1;
    if (privacy && ((privacy->rect_count > 0 && !privacy->rects) ||
                    privacy->rect_count > VN_MEDIA_MAX_PRIVACY_RECTS)) return -1;
    if (privacy) {
        for (size_t i = 0; i < privacy->rect_count; i++) {
            const vn_privacy_rect_t *r = &privacy->rects[i];
            if (r->width == 0 || r->height == 0 ||
                (uint32_t)r->x + (uint32_t)r->width > (uint32_t)width ||
                (uint32_t)r->y + (uint32_t)r->height > (uint32_t)height) return -1;
        }
        if ((privacy->global_flags & ~MFOTL_MEDIA_FORBIDDEN_MASK) != 0) {
            if (report) report->excluded_by_mfotl = 1;
            return -2;
        }
    }
    uint32_t global_flags = privacy ? privacy->global_flags : 0u;
    if (!mfotl_media_restore_allowed(monitor, now_ms, global_flags)) {
        if (report) report->excluded_by_mfotl = 1;
        return -2;
    }

    int cols = (width + VN_MEDIA_BLOCK - 1) / VN_MEDIA_BLOCK;
    int rows = (height + VN_MEDIA_BLOCK - 1) / VN_MEDIA_BLOCK;
    size_t block_count = (size_t)cols * (size_t)rows;
    memset(workspace->previous, 0, block_count * sizeof(workspace->previous[0]));
    memset(workspace->next, 0, block_count * sizeof(workspace->next[0]));

    uint64_t input_bytes = 0;
    uint64_t delta_sum = 0;
    uint64_t eligible_pixels = 0;
    uint32_t fused_blocks = 0, pino_blocks = 0, protected_blocks = 0, protected_pixels = 0;
    for (int by = 0; by < height; by += VN_MEDIA_BLOCK) {
        int bh = height - by;
        if (bh > VN_MEDIA_BLOCK) bh = VN_MEDIA_BLOCK;
        for (int bx = 0; bx < width; bx += VN_MEDIA_BLOCK) {
            int bw = width - bx;
            if (bw > VN_MEDIA_BLOCK) bw = VN_MEDIA_BLOCK;
            size_t bi = (size_t)(by / VN_MEDIA_BLOCK) * (size_t)cols + (size_t)(bx / VN_MEDIA_BLOCK);
            if (!privacy_patch_clear(bx, by, bw, bh, privacy)) {
                protected_blocks++;
                protected_pixels += (uint32_t)(bw * bh);
                continue;
            }

            uint8_t fused[VN_MEDIA_BLOCK * VN_MEDIA_BLOCK];
            memset(fused, 0, sizeof(fused));
            for (int y = 0; y < bh; y++) {
                size_t src_row = (size_t)(by + y) * (size_t)width + (size_t)bx;
                for (int x = 0; x < bw; x++) fused[y * VN_MEDIA_BLOCK + x] = current[src_row + (size_t)x];
            }
            input_bytes += (uint64_t)(bw * bh);

            ph_mv_t pmv, nmv;
            memset(&pmv, 0, sizeof(pmv));
            memset(&nmv, 0, sizeof(nmv));
            pmv.bx = nmv.bx = bx;
            pmv.by = nmv.by = by;
            pmv.sad = nmv.sad = UINT32_MAX;
            if (bw == VN_MEDIA_BLOCK && bh == VN_MEDIA_BLOCK) {
                pmv = find_motion(previous, fused, width, height, bx, by, privacy, &input_bytes);
                nmv = find_motion(next, fused, width, height, bx, by, privacy, &input_bytes);
            }
            workspace->previous[bi] = pmv;
            workspace->next[bi] = nmv;
            float wp = temporal_weight(&pmv);
            float wn = temporal_weight(&nmv);
            if (wp > 0.0f || wn > 0.0f) fused_blocks++;
            for (int y = 0; y < bh; y++) {
                size_t dst_row = (size_t)(by + y) * (size_t)width + (size_t)bx;
                for (int x = 0; x < bw; x++) {
                    uint8_t c = current[dst_row + (size_t)x];
                    float sum = (float)c;
                    float norm = 1.0f;
                    if (wp > 0.0f && previous) {
                        int sx = bx + x + pmv.dx, sy = by + y + pmv.dy;
                        sum += wp * (float)previous[(size_t)sy * (size_t)width + (size_t)sx];
                        norm += wp;
                        input_bytes++;
                    }
                    if (wn > 0.0f && next) {
                        int sx = bx + x + nmv.dx, sy = by + y + nmv.dy;
                        sum += wn * (float)next[(size_t)sy * (size_t)width + (size_t)sx];
                        norm += wn;
                        input_bytes++;
                    }
                    long q = lrintf(sum / norm);
                    if (q < 0) q = 0;
                    if (q > 255) q = 255;
                    fused[y * VN_MEDIA_BLOCK + x] = (uint8_t)q;
                    workspace->temporal[dst_row + (size_t)x] = (uint8_t)q;
                    int d = (int)q - (int)c;
                    delta_sum += (uint64_t)(d < 0 ? -d : d);
                    eligible_pixels++;
                }
            }

            uint8_t block[VN_MEDIA_BLOCK * VN_MEDIA_BLOCK];
            uint8_t filtered[VN_MEDIA_BLOCK * VN_MEDIA_BLOCK];
            for (int y = 0; y < VN_MEDIA_BLOCK; y++) {
                int sy = y < bh ? y : bh - 1;
                for (int x = 0; x < VN_MEDIA_BLOCK; x++) {
                    int sx = x < bw ? x : bw - 1;
                    block[y * VN_MEDIA_BLOCK + x] = fused[sy * VN_MEDIA_BLOCK + sx];
                }
            }
            if (pino_deblock_8x8(block, VN_MEDIA_BLOCK, filtered, VN_MEDIA_BLOCK,
                                 VN_MEDIA_DEBLOCK_STRENGTH) != 0) return -3;
            pino_blocks++;
            for (int y = 0; y < bh; y++) {
                size_t dst_row = (size_t)(by + y) * (size_t)width + (size_t)bx;
                for (int x = 0; x < bw; x++) output[dst_row + (size_t)x] = filtered[y * VN_MEDIA_BLOCK + x];
            }
        }
    }
    if (report) {
        report->blocks_fused = fused_blocks;
        report->pino_blocks = pino_blocks;
        report->protected_blocks = protected_blocks;
        report->protected_pixels = protected_pixels;
        report->input_bytes = input_bytes;
        report->temporal_mean_delta = eligible_pixels ? (float)((double)delta_sum / (double)eligible_pixels) : 0.0f;
        report->excluded_by_mfotl = 0;
    }
    return 0;
}

static float clamp_float(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static float sigmoid_approx(float x) {
    if (x < -8.0f) return 0.0003f;
    if (x > 8.0f) return 0.9997f;
    return 1.0f / (1.0f + expf(-x));
}

size_t vn_audio_bandwidth_enhance_bitnet(const int16_t *input, int16_t *output,
                                         size_t samples, uint32_t sample_rate,
                                         float *high_band_gain_db_out) {
    if (high_band_gain_db_out) *high_band_gain_db_out = 0.0f;
    if (!input || !output || samples == 0 || sample_rate < 8000u || sample_rate > 48000u) return 0;

    /* Fixed compact ternary BitNet controller: [spectral energy, tilt, voicing] -> [gain, speech gate]. */
    static const float controller_weights[16] = {
         1.0f,  1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  1.0f,  1.0f,
         1.0f,  0.0f,  1.0f, -1.0f,  1.0f,  1.0f,  0.0f,  1.0f
    };
    uint8_t controller_packed[(16u + 4u) / 5u] = { 0 };
    bitnet_mat_t controller;
    bitnet_quantize(controller_weights, 2u, 8u, controller_packed, &controller);

    double overlap[VN_BWE_FFT_N] = { 0.0 };
    double weights[VN_BWE_FFT_N] = { 0.0 };
    double total_high_before = 0.0, total_high_after = 0.0;
    float previous_rms = 0.0f;
    for (size_t start = 0; start < samples; start += VN_BWE_HOP) {
        double re[VN_BWE_FFT_N], im[VN_BWE_FFT_N] = { 0.0 };
        double window[VN_BWE_FFT_N];
        double time_energy = 0.0, zero_cross = 0.0;
        for (int i = 0; i < VN_BWE_FFT_N; i++) {
            double win = sqrt(0.5 - 0.5 * cos(2.0 * M_PI * ((double)i + 0.5) / (double)VN_BWE_FFT_N));
            window[i] = win;
            size_t pos = start + (size_t)i;
            double x = pos < samples ? (double)input[pos] / 32768.0 : 0.0;
            re[i] = x * win;
            time_energy += x * x;
            if (i > 0 && ((re[i] < 0.0 && re[i - 1] >= 0.0) || (re[i] >= 0.0 && re[i - 1] < 0.0))) zero_cross += 1.0;
        }
        float frame_rms = (float)sqrt(time_energy / (double)VN_BWE_FFT_N);
        fft_radix2(re, im, VN_BWE_FFT_N, 0);
        double low_energy = 1.0e-12, source_energy = 1.0e-12, high_energy = 1.0e-12;
        for (int k = 2; k < 16; k++) low_energy += re[k] * re[k] + im[k] * im[k];
        for (int k = 16; k < 32; k++) source_energy += re[k] * re[k] + im[k] * im[k];
        for (int k = 32; k <= VN_BWE_FFT_N / 2; k++) high_energy += re[k] * re[k] + im[k] * im[k];
        total_high_before += high_energy;
        float high_ratio = clamp_float((float)sqrt(high_energy / (low_energy + source_energy)), 0.0f, 1.0f);
        float tilt = clamp_float((float)sqrt(source_energy / low_energy), 0.0f, 1.0f);
        float level = clamp_float(frame_rms * 3.0f, 0.0f, 1.0f);
        float zcr = clamp_float((float)(zero_cross / 127.0), 0.0f, 1.0f);
        float energy_delta = clamp_float((frame_rms - previous_rms) * 8.0f, -1.0f, 1.0f);
        previous_rms = frame_rms;
        float features[8] = { level, high_ratio, tilt, zcr, energy_delta,
                              clamp_float(level - high_ratio, -1.0f, 1.0f),
                              clamp_float(tilt - zcr, -1.0f, 1.0f), 1.0f };
        float control[2] = { 0.0f, 0.0f };
        bitnet_gemv(&controller, features, control);
        float voice_gate = sigmoid_approx(0.35f * control[1] + 1.8f * level - 0.55f * zcr);
        float gain = clamp_float((0.16f + 0.42f * sigmoid_approx(0.30f * control[0])) * voice_gate, 0.0f, 0.68f);

        for (int k = 16; k < 32; k++) {
            int target = 2 * k;
            if (target >= VN_BWE_FFT_N / 2) continue;
            double mag = hypot(re[k], im[k]);
            double phase = atan2(im[k], re[k]);
            double harmonic_mag = (double)gain * mag;
            re[target] += harmonic_mag * cos(2.0 * phase);
            im[target] += harmonic_mag * sin(2.0 * phase);
        }
        for (int k = 1; k < VN_BWE_FFT_N / 2; k++) {
            re[VN_BWE_FFT_N - k] = re[k];
            im[VN_BWE_FFT_N - k] = -im[k];
        }
        for (int k = 32; k <= VN_BWE_FFT_N / 2; k++) total_high_after += re[k] * re[k] + im[k] * im[k];
        fft_radix2(re, im, VN_BWE_FFT_N, 1);
        for (int i = 0; i < VN_BWE_FFT_N; i++) {
            overlap[i] += re[i] * window[i];
            weights[i] += window[i] * window[i];
        }
        size_t write_n = samples - start < VN_BWE_HOP ? samples - start : VN_BWE_HOP;
        for (size_t i = 0; i < write_n; i++) {
            double value;
            if (weights[i] > 1.0e-9) value = overlap[i] / weights[i];
            else value = (double)input[start + i] / 32768.0;
            long q = lrint(value * 32768.0);
            if (q < -32768) q = -32768;
            if (q > 32767) q = 32767;
            output[start + i] = (int16_t)q;
        }
        for (int i = 0; i < VN_BWE_HOP; i++) {
            overlap[i] = overlap[i + VN_BWE_HOP];
            weights[i] = weights[i + VN_BWE_HOP];
        }
        for (int i = VN_BWE_HOP; i < VN_BWE_FFT_N; i++) {
            overlap[i] = 0.0;
            weights[i] = 0.0;
        }
    }
    if (high_band_gain_db_out) {
        double ratio = total_high_after / total_high_before;
        double db = 10.0 * log10(ratio > 1.0e-12 ? ratio : 1.0e-12);
        if (db > 24.0) db = 24.0;
        if (db < -24.0) db = -24.0;
        *high_band_gain_db_out = (float)db;
    }
    return samples;
}

static uint32_t wallpaper_flags(const vn_wallpaper_t *wallpaper) {
    return atomic_load_explicit(&wallpaper->runtime_flags, memory_order_acquire);
}

static void wallpaper_refresh_audio(vn_wallpaper_t *wallpaper, uint32_t *flags) {
    uint32_t f = *flags;
    if (!wallpaper->installed || !(f & VN_WALLPAPER_AUDIO_REQUESTED) ||
        !(f & VN_WALLPAPER_APP_VISIBLE) || !(f & VN_WALLPAPER_SCREEN_ON) ||
        (f & VN_WALLPAPER_FROZEN)) f |= VN_WALLPAPER_AUDIO_MUTED;
    else f &= ~VN_WALLPAPER_AUDIO_MUTED;
    *flags = f;
}

int vn_wallpaper_add(vn_wallpaper_t *wallpaper, const uint8_t rgba[NTC_TEX * NTC_TEX * 4],
                     uint16_t audio_track_id, int audio_enabled, int is_live) {
    if (!wallpaper || !rgba) return -1;
    ntc_rgba_tile_t packed;
    if (ntc_pack_rgba_tile(rgba, &packed) != 0) return -2;
    wallpaper->ntc = packed;
    wallpaper->source_crc32 = crc32_ieee(rgba, NTC_TEX * NTC_TEX * 4u);
    wallpaper->generation = 1u;
    wallpaper->audio_track_id = audio_track_id;
    wallpaper->is_live = (uint8_t)(is_live != 0);
    wallpaper->installed = 1u;
    uint32_t flags = VN_WALLPAPER_APP_VISIBLE | VN_WALLPAPER_SCREEN_ON;
    if (audio_enabled) flags |= VN_WALLPAPER_AUDIO_REQUESTED;
    else flags |= VN_WALLPAPER_AUDIO_MUTED;
    wallpaper_refresh_audio(wallpaper, &flags);
    atomic_init(&wallpaper->runtime_flags, flags);
    return 0;
}

int vn_wallpaper_toggle_audio(vn_wallpaper_t *wallpaper, int enabled) {
    if (!wallpaper || !wallpaper->installed) return -1;
    uint32_t flags = wallpaper_flags(wallpaper);
    if (enabled) flags |= VN_WALLPAPER_AUDIO_REQUESTED;
    else flags = (flags & ~VN_WALLPAPER_AUDIO_REQUESTED) | VN_WALLPAPER_AUDIO_MUTED;
    wallpaper_refresh_audio(wallpaper, &flags);
    atomic_store_explicit(&wallpaper->runtime_flags, flags, memory_order_release);
    wallpaper->generation++;
    if (wallpaper->generation == 0) wallpaper->generation = 1;
    return 0;
}

int vn_wallpaper_lifecycle(vn_wallpaper_t *wallpaper, vn_wallpaper_event_t event) {
    if (!wallpaper || !wallpaper->installed ||
        event < VN_WALLPAPER_APP_SWITCH || event > VN_WALLPAPER_RESUME) return -1;
    uint32_t flags = wallpaper_flags(wallpaper);
    if (event == VN_WALLPAPER_APP_SWITCH) {
        flags &= ~VN_WALLPAPER_APP_VISIBLE;
        flags |= VN_WALLPAPER_FROZEN | VN_WALLPAPER_AUDIO_MUTED;
    } else if (event == VN_WALLPAPER_SCREEN_OFF) {
        flags &= ~VN_WALLPAPER_SCREEN_ON;
        flags |= VN_WALLPAPER_FROZEN | VN_WALLPAPER_AUDIO_MUTED;
    } else {
        flags |= VN_WALLPAPER_APP_VISIBLE | VN_WALLPAPER_SCREEN_ON;
        flags &= ~VN_WALLPAPER_FROZEN;
    }
    wallpaper_refresh_audio(wallpaper, &flags);
    atomic_store_explicit(&wallpaper->runtime_flags, flags, memory_order_release);
    wallpaper->generation++;
    if (wallpaper->generation == 0) wallpaper->generation = 1;
    return 0;
}

int vn_wallpaper_decode(const vn_wallpaper_t *wallpaper, uint8_t rgba[NTC_TEX * NTC_TEX * 4]) {
    if (!wallpaper || !rgba || !wallpaper->installed) return -1;
    return ntc_unpack_rgba_tile(&wallpaper->ntc, rgba);
}

int vn_wallpaper_is_frozen(const vn_wallpaper_t *wallpaper) {
    if (!wallpaper || !wallpaper->installed) return 1;
    return (wallpaper_flags(wallpaper) & VN_WALLPAPER_FROZEN) != 0;
}

int vn_wallpaper_audio_is_muted(const vn_wallpaper_t *wallpaper) {
    if (!wallpaper || !wallpaper->installed) return 1;
    uint32_t flags = wallpaper_flags(wallpaper);
    return (flags & VN_WALLPAPER_AUDIO_MUTED) != 0 ||
           !(flags & VN_WALLPAPER_AUDIO_REQUESTED) ||
           !(flags & VN_WALLPAPER_APP_VISIBLE) ||
           !(flags & VN_WALLPAPER_SCREEN_ON) ||
           (flags & VN_WALLPAPER_FROZEN) != 0;
}

size_t vn_wallpaper_vram_reduction_pct(const vn_wallpaper_t *wallpaper,
                                       size_t *raw_bytes_out, size_t *packed_bytes_out) {
    size_t raw = (size_t)NTC_TEX * NTC_TEX * 4u;
    size_t packed = sizeof(ntc_rgba_tile_t);
    if (raw_bytes_out) *raw_bytes_out = raw;
    if (packed_bytes_out) *packed_bytes_out = wallpaper && wallpaper->installed ? packed : 0u;
    if (!wallpaper || !wallpaper->installed || raw == 0 || packed >= raw) return 0;
    return (size_t)(((raw - packed) * 100u) / raw);
}
