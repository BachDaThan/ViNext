#include "gp.h"
#include "../ai_train/ai_train.h"
#include <math.h>
#include <string.h>

static void sample_grid(const float g[NTC_GRID][NTC_GRID][NTC_CH], float u, float v, float out[NTC_CH],
                        int *x0o, int *y0o, int *x1o, int *y1o, float *fxo, float *fyo) {
    float gx = u * (float)(NTC_GRID - 1), gy = v * (float)(NTC_GRID - 1);
    int x0 = (int)floorf(gx), y0 = (int)floorf(gy);
    if (x0 >= NTC_GRID - 1) x0 = NTC_GRID - 2;
    if (y0 >= NTC_GRID - 1) y0 = NTC_GRID - 2;
    int x1 = x0 + 1, y1 = y0 + 1;
    float fx = gx - (float)x0, fy = gy - (float)y0;
    for (int c = 0; c < NTC_CH; c++) {
        float a = g[y0][x0][c] * (1.0f - fx) + g[y0][x1][c] * fx;
        float b = g[y1][x0][c] * (1.0f - fx) + g[y1][x1][c] * fx;
        out[c] = a * (1.0f - fy) + b * fy;
    }
    *x0o = x0; *y0o = y0; *x1o = x1; *y1o = y1; *fxo = fx; *fyo = fy;
}

double ntc_compress_and_eval(const uint8_t rgb[NTC_TEX][NTC_TEX][3], ntc_model_t *m,
                             int epochs, double *ratio_out) {
    float fg[NTC_GRID][NTC_GRID][NTC_CH];
    uint32_t st = 99991u;
    for (int y = 0; y < NTC_GRID; y++)
        for (int x = 0; x < NTC_GRID; x++)
            for (int c = 0; c < NTC_CH; c++) {
                st = st * 1664525u + 1013904223u;
                fg[y][x][c] = ((float)(st >> 8) / 8388608.0f - 1.0f) * 0.25f;
            }
    for (int h = 0; h < NTC_HID; h++) {
        for (int c = 0; c < NTC_CH; c++) {
            st = st * 1664525u + 1013904223u;
            m->w1[h][c] = ((float)(st >> 8) / 8388608.0f - 1.0f) * 0.5f;
        }
        m->b1[h] = 0.0f;
        for (int o = 0; o < 3; o++) {
            st = st * 1664525u + 1013904223u;
            m->w2[o][h] = ((float)(st >> 8) / 8388608.0f - 1.0f) * 0.4f;
        }
    }
    m->b2[0] = m->b2[1] = m->b2[2] = 0.5f;

    const float lr = 0.015f;
    for (int ep = 0; ep < epochs; ep++) {
        for (int y = 0; y < NTC_TEX; y++) {
            float v = (float)y / (float)(NTC_TEX - 1);
            for (int x = 0; x < NTC_TEX; x++) {
                float u = (float)x / (float)(NTC_TEX - 1);
                float inp[NTC_CH], fx, fy; int x0, y0, x1, y1;
                sample_grid(fg, u, v, inp, &x0, &y0, &x1, &y1, &fx, &fy);
                float hid[NTC_HID], out[3];
                for (int h = 0; h < NTC_HID; h++) {
                    float s = m->b1[h];
                    for (int c = 0; c < NTC_CH; c++) s += m->w1[h][c] * inp[c];
                    hid[h] = tanhf(s);
                }
                float din[NTC_CH] = {0};
                for (int o = 0; o < 3; o++) {
                    float s = m->b2[o];
                    for (int h = 0; h < NTC_HID; h++) s += m->w2[o][h] * hid[h];
                    out[o] = s;
                    float err = out[o] - (float)rgb[y][x][o] / 255.0f;
                    m->b2[o] -= lr * err;
                    for (int h = 0; h < NTC_HID; h++) {
                        float dh = err * m->w2[o][h] * (1.0f - hid[h] * hid[h]);
                        m->w2[o][h] -= lr * err * hid[h];
                        m->b1[h] -= lr * dh * 0.5f;
                        for (int c = 0; c < NTC_CH; c++) {
                            din[c] += dh * m->w1[h][c];
                            m->w1[h][c] -= lr * dh * inp[c] * 0.5f;
                        }
                    }
                }
                for (int c = 0; c < NTC_CH; c++) {
                    float g = lr * din[c];
                    fg[y0][x0][c] -= g * (1.0f - fx) * (1.0f - fy);
                    fg[y0][x1][c] -= g * fx * (1.0f - fy);
                    fg[y1][x0][c] -= g * (1.0f - fx) * fy;
                    fg[y1][x1][c] -= g * fx * fy;
                }
            }
        }
    }
    /* Quantize latent grid to int8 */
    float amax = 1e-6f;
    for (int y = 0; y < NTC_GRID; y++)
        for (int x = 0; x < NTC_GRID; x++)
            for (int c = 0; c < NTC_CH; c++) amax = fmaxf(amax, fabsf(fg[y][x][c]));
    m->grid_scale = amax / 127.0f;
    float qg[NTC_GRID][NTC_GRID][NTC_CH];
    for (int y = 0; y < NTC_GRID; y++)
        for (int x = 0; x < NTC_GRID; x++)
            for (int c = 0; c < NTC_CH; c++) {
                int q = (int)lroundf(fg[y][x][c] / m->grid_scale);
                if (q < -127) q = -127; else if (q > 127) q = 127;
                m->grid[y][x][c] = (int8_t)q;
                qg[y][x][c] = (float)q * m->grid_scale;
            }
    double mse = 0.0;
    for (int y = 0; y < NTC_TEX; y++) {
        float v = (float)y / (float)(NTC_TEX - 1);
        for (int x = 0; x < NTC_TEX; x++) {
            float u = (float)x / (float)(NTC_TEX - 1);
            float inp[NTC_CH], fx, fy; int x0, y0, x1, y1;
            sample_grid(qg, u, v, inp, &x0, &y0, &x1, &y1, &fx, &fy);
            float hid[NTC_HID];
            for (int h = 0; h < NTC_HID; h++) {
                float s = m->b1[h];
                for (int c = 0; c < NTC_CH; c++) s += m->w1[h][c] * inp[c];
                hid[h] = tanhf(s);
            }
            for (int o = 0; o < 3; o++) {
                float s = m->b2[o];
                for (int h = 0; h < NTC_HID; h++) s += m->w2[o][h] * hid[h];
                if (s < 0.0f) s = 0.0f; else if (s > 1.0f) s = 1.0f;
                double d = (double)(s * 255.0f) - (double)rgb[y][x][o];
                mse += d * d;
            }
        }
    }
    mse /= (double)(NTC_TEX * NTC_TEX * 3);
    if (ratio_out) *ratio_out = (double)(NTC_TEX * NTC_TEX * 3) / (double)(NTC_GRID * NTC_GRID * NTC_CH);
    return mse > 1e-9 ? 10.0 * log10((255.0 * 255.0) / mse) : 99.0;
}

int ntc_pack_rgba_tile(const uint8_t rgba[NTC_TEX * NTC_TEX * 4], ntc_rgba_tile_t *packed) {
    if (!rgba || !packed) return -1;
    float pooled[NTC_GRID * NTC_GRID][NTC_CH];
    float max_abs[NTC_CH] = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (int gy = 0; gy < NTC_GRID; gy++) {
        for (int gx = 0; gx < NTC_GRID; gx++) {
            float sum[NTC_CH] = { 0.0f, 0.0f, 0.0f, 0.0f };
            for (int dy = 0; dy < NTC_TEX / NTC_GRID; dy++) {
                for (int dx = 0; dx < NTC_TEX / NTC_GRID; dx++) {
                    int x = gx * (NTC_TEX / NTC_GRID) + dx;
                    int y = gy * (NTC_TEX / NTC_GRID) + dy;
                    size_t i = ((size_t)y * NTC_TEX + (size_t)x) * 4u;
                    for (int c = 0; c < NTC_CH; c++) sum[c] += (float)rgba[i + (size_t)c];
                }
            }
            size_t gi = (size_t)gy * NTC_GRID + (size_t)gx;
            const float inv_area = 1.0f / (float)((NTC_TEX / NTC_GRID) * (NTC_TEX / NTC_GRID));
            for (int c = 0; c < NTC_CH; c++) {
                pooled[gi][c] = sum[c] * inv_area - 127.5f;
                if (fabsf(pooled[gi][c]) > max_abs[c]) max_abs[c] = fabsf(pooled[gi][c]);
            }
        }
    }

    for (int c = 0; c < NTC_CH; c++) {
        packed->scale[c] = max_abs[c] > 1.0e-8f ? max_abs[c] / 127.0f : (1.0f / 127.0f);
    }
    for (size_t i = 0; i < (size_t)NTC_GRID * NTC_GRID; i++) {
        for (int c = 0; c < NTC_CH; c++) {
            long q = lrintf(pooled[i][c] / packed->scale[c]);
            if (q < -127) q = -127;
            if (q > 127) q = 127;
            packed->latent[i * NTC_CH + (size_t)c] = (int8_t)q;
        }
    }
    packed->crc32 = crc32_ieee((const uint8_t *)packed,
                               offsetof(ntc_rgba_tile_t, crc32));
    return 0;
}

int ntc_unpack_rgba_tile(const ntc_rgba_tile_t *packed, uint8_t rgba[NTC_TEX * NTC_TEX * 4]) {
    if (!packed || !rgba) return -1;
    if (crc32_ieee((const uint8_t *)packed, offsetof(ntc_rgba_tile_t, crc32)) != packed->crc32) return -2;
    for (int c = 0; c < NTC_CH; c++) {
        if (!isfinite(packed->scale[c]) || packed->scale[c] <= 0.0f || packed->scale[c] > 4.0f) return -3;
    }
    for (int y = 0; y < NTC_TEX; y++) {
        float gy = ((float)y + 0.5f) * ((float)NTC_GRID / (float)NTC_TEX) - 0.5f;
        int y0 = (int)floorf(gy);
        float fy = gy - (float)y0;
        if (y0 < 0) { y0 = 0; fy = 0.0f; }
        if (y0 >= NTC_GRID - 1) { y0 = NTC_GRID - 2; fy = 1.0f; }
        int y1 = y0 + 1;
        for (int x = 0; x < NTC_TEX; x++) {
            float gx = ((float)x + 0.5f) * ((float)NTC_GRID / (float)NTC_TEX) - 0.5f;
            int x0 = (int)floorf(gx);
            float fx = gx - (float)x0;
            if (x0 < 0) { x0 = 0; fx = 0.0f; }
            if (x0 >= NTC_GRID - 1) { x0 = NTC_GRID - 2; fx = 1.0f; }
            int x1 = x0 + 1;
            size_t dst = ((size_t)y * NTC_TEX + (size_t)x) * 4u;
            for (int c = 0; c < NTC_CH; c++) {
                size_t i00 = ((size_t)y0 * NTC_GRID + (size_t)x0) * NTC_CH + (size_t)c;
                size_t i10 = ((size_t)y0 * NTC_GRID + (size_t)x1) * NTC_CH + (size_t)c;
                size_t i01 = ((size_t)y1 * NTC_GRID + (size_t)x0) * NTC_CH + (size_t)c;
                size_t i11 = ((size_t)y1 * NTC_GRID + (size_t)x1) * NTC_CH + (size_t)c;
                float a = (float)packed->latent[i00] * packed->scale[c] + 127.5f;
                float b = (float)packed->latent[i10] * packed->scale[c] + 127.5f;
                float d = (float)packed->latent[i01] * packed->scale[c] + 127.5f;
                float e = (float)packed->latent[i11] * packed->scale[c] + 127.5f;
                float v = (a + (b - a) * fx) * (1.0f - fy) + (d + (e - d) * fx) * fy;
                long q = lrintf(v);
                if (q < 0) q = 0;
                if (q > 255) q = 255;
                rgba[dst + (size_t)c] = (uint8_t)q;
            }
        }
    }
    return 0;
}
