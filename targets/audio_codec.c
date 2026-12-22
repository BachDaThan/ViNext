/*
 * ViNext v2.0 — Audio Stream Extraction (HLS/M3U/PLS/ICY) & Multi-Format Decoder
 * Native pure C11: WAV (PCM 8/16/24, IEEE float32, IMA ADPCM, u-law, A-law),
 * Sun AU, IMA ADPCM stream, MP3 ID3v2/frame-header sync, and linear resampler.
 */
#define _POSIX_C_SOURCE 200809L
#include "audio_codec.h"
#include "targets.h"
#ifndef ESP_PLATFORM
#include "net_tls.h"
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif
#endif
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd16le(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint32_t rd32be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static void wr16le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static int16_t clamp16(int32_t v) { return v > 32767 ? 32767 : (v < -32768 ? -32768 : (int16_t)v); }

audio_fmt_t audio_probe_magic(const uint8_t *buf, size_t len) {
    if (!buf || len < 4) return AUDIO_FMT_UNKNOWN;
    if (len >= 12 && memcmp(buf, "RIFF", 4) == 0 && memcmp(buf + 8, "WAVE", 4) == 0) return AUDIO_FMT_WAV_PCM;
    if (memcmp(buf, ".snd", 4) == 0) return AUDIO_FMT_AU;
    if (memcmp(buf, "OggS", 4) == 0) return AUDIO_FMT_OGG;
    if (memcmp(buf, "fLaC", 4) == 0) return AUDIO_FMT_FLAC;
    if (memcmp(buf, "ID3", 3) == 0 || (buf[0] == 0xff && (buf[1] & 0xe0) == 0xe0)) return AUDIO_FMT_MP3;
    return AUDIO_FMT_UNKNOWN;
}

int audio_parse_wav(const uint8_t *buf, size_t len, audio_info_t *info) {
    if (!buf || !info || len < 44) return -1;
    if (memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) return -1;
    memset(info, 0, sizeof(*info));
    size_t pos = 12;
    int got_fmt = 0, got_data = 0;
    while (pos + 8 <= len) {
        uint32_t csz = rd32le(buf + pos + 4);
        size_t cdata = pos + 8;
        if (memcmp(buf + pos, "fmt ", 4) == 0 && csz >= 16 && cdata + 16 <= len) {
            uint16_t tag = rd16le(buf + cdata);
            info->channels = rd16le(buf + cdata + 2);
            info->sample_rate = rd32le(buf + cdata + 4);
            info->bitrate_kbps = (rd32le(buf + cdata + 8) * 8u) / 1000u;
            info->block_align = rd16le(buf + cdata + 12);
            info->bits_per_sample = rd16le(buf + cdata + 14);
            if (tag == 1) info->fmt = AUDIO_FMT_WAV_PCM;
            else if (tag == 3) info->fmt = AUDIO_FMT_WAV_FLOAT;
            else if (tag == 6) info->fmt = AUDIO_FMT_WAV_ALAW;
            else if (tag == 7) info->fmt = AUDIO_FMT_WAV_ULAW;
            else if (tag == 0x11) info->fmt = AUDIO_FMT_WAV_ADPCM;
            else return -1;
            got_fmt = 1;
        } else if (memcmp(buf + pos, "data", 4) == 0) {
            info->data_offset = cdata;
            info->data_size = (cdata + csz <= len) ? csz : (len - cdata);
            got_data = 1;
            if (got_fmt) break;
        }
        size_t step = (size_t)csz + (csz & 1u);
        if (cdata + step < pos || cdata + step > len) break;
        pos = cdata + step;
    }
    return (got_fmt && got_data && info->channels > 0 && info->sample_rate > 0) ? 0 : -1;
}

int audio_parse_au(const uint8_t *buf, size_t len, audio_info_t *info) {
    if (!buf || !info || len < 24 || memcmp(buf, ".snd", 4) != 0) return -1;
    memset(info, 0, sizeof(*info));
    uint32_t off = rd32be(buf + 4), dsz = rd32be(buf + 8), enc = rd32be(buf + 12);
    if (off > len || off < 24) return -1;
    info->sample_rate = rd32be(buf + 16);
    info->channels = (uint16_t)rd32be(buf + 20);
    info->data_offset = off;
    info->data_size = (dsz == 0xffffffffu || off + dsz > len) ? (len - off) : dsz;
    if (enc == 1) { info->fmt = AUDIO_FMT_WAV_ULAW; info->bits_per_sample = 8; }
    else if (enc == 27) { info->fmt = AUDIO_FMT_WAV_ALAW; info->bits_per_sample = 8; }
    else if (enc == 3) { info->fmt = AUDIO_FMT_AU; info->bits_per_sample = 16; }
    else return -1;
    return (info->channels > 0 && info->sample_rate > 0) ? 0 : -1;
}

int audio_parse_mp3_header(const uint8_t *buf, size_t len, audio_info_t *info, size_t *frame_bytes) {
    if (!buf || !info || len < 4) return -1;
    size_t pos = 0;
    if (len >= 10 && memcmp(buf, "ID3", 3) == 0) {
        size_t id3 = ((size_t)(buf[6] & 0x7f) << 21) | ((size_t)(buf[7] & 0x7f) << 14) |
                     ((size_t)(buf[8] & 0x7f) << 7)  |  (size_t)(buf[9] & 0x7f);
        pos = 10 + id3;
    }
    static const uint16_t br_m1l3[16] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
    static const uint16_t br_m2l3[16] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
    static const uint32_t sr_m1[4] = {44100, 48000, 32000, 0};
    static const uint32_t sr_m2[4] = {22050, 24000, 16000, 0};
    while (pos + 4 <= len) {
        if (buf[pos] == 0xff && (buf[pos + 1] & 0xe0) == 0xe0) {
            int ver = (buf[pos + 1] >> 3) & 3;
            int layer = (buf[pos + 1] >> 1) & 3;
            int bi = (buf[pos + 2] >> 4) & 0xf;
            int si = (buf[pos + 2] >> 2) & 3;
            int pad = (buf[pos + 2] >> 1) & 1;
            int mode = (buf[pos + 3] >> 6) & 3;
            if ((ver == 3 || ver == 2) && layer == 1 && bi > 0 && bi < 15 && si < 3) {
                memset(info, 0, sizeof(*info));
                info->fmt = AUDIO_FMT_MP3;
                info->bitrate_kbps = (ver == 3) ? br_m1l3[bi] : br_m2l3[bi];
                info->sample_rate = (ver == 3) ? sr_m1[si] : sr_m2[si];
                info->channels = (mode == 3) ? 1 : 2;
                info->data_offset = pos;
                info->data_size = len - pos;
                size_t coef = (ver == 3) ? 144u : 72u;
                if (frame_bytes) *frame_bytes = (coef * info->bitrate_kbps * 1000u) / info->sample_rate + (size_t)pad;
                return 0;
            }
        }
        pos++;
    }
    return -1;
}

/* ---- ITU-T G.711 A-law ---- */
uint8_t alaw_encode(int16_t pcm) {
    int sign = (~pcm >> 8) & 0x80;
    int mag = sign ? pcm : -pcm;
    if (mag > 32635) mag = 32635;
    uint8_t out;
    if (mag >= 256) {
        int exp = 7;
        for (int mask = 0x4000; (mag & mask) == 0 && exp > 1; exp--, mask >>= 1) {}
        int mant = (mag >> (exp + 3)) & 0x0f;
        out = (uint8_t)((exp << 4) | mant);
    } else {
        out = (uint8_t)(mag >> 4);
    }
    return (uint8_t)(out ^ (sign ^ 0x55));
}

int16_t alaw_decode(uint8_t a) {
    a ^= 0x55;
    int t = (a & 0x0f) << 4;
    int seg = (a & 0x70) >> 4;
    if (seg == 0) t += 8;
    else if (seg == 1) t += 0x108;
    else t = (t + 0x108) << (seg - 1);
    return (int16_t)((a & 0x80) ? t : -t);
}

/* ---- IMA ADPCM (DVI4) ---- */
static const int8_t IMA_IDX_TAB[16] = { -1,-1,-1,-1, 2,4,6,8, -1,-1,-1,-1, 2,4,6,8 };
static const int16_t IMA_STEP_TAB[89] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,
    50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,
    337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,
    2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,
    15289,16818,18500,20350,22385,24623,27086,29794,32767
};

void ima_adpcm_init(ima_adpcm_t *st, int16_t predictor, int index) {
    st->predictor = predictor;
    st->index = index < 0 ? 0 : (index > 88 ? 88 : index);
}

static uint8_t ima_enc_nib(ima_adpcm_t *st, int16_t sample) {
    int32_t step = IMA_STEP_TAB[st->index];
    int32_t diff = sample - st->predictor;
    uint8_t nib = 0;
    if (diff < 0) { nib = 8; diff = -diff; }
    int32_t vpdiff = step >> 3;
    if (diff >= step) { nib |= 4; diff -= step; vpdiff += step; }
    step >>= 1;
    if (diff >= step) { nib |= 2; diff -= step; vpdiff += step; }
    step >>= 1;
    if (diff >= step) { nib |= 1; vpdiff += step; }
    st->predictor = clamp16(st->predictor + ((nib & 8) ? -vpdiff : vpdiff));
    st->index += IMA_IDX_TAB[nib];
    if (st->index < 0) st->index = 0;
    if (st->index > 88) st->index = 88;
    return nib;
}

static int16_t ima_dec_nib(ima_adpcm_t *st, uint8_t nib) {
    nib &= 0x0f;
    int32_t step = IMA_STEP_TAB[st->index];
    int32_t vpdiff = step >> 3;
    if (nib & 4) vpdiff += step;
    if (nib & 2) vpdiff += step >> 1;
    if (nib & 1) vpdiff += step >> 2;
    st->predictor = clamp16(st->predictor + ((nib & 8) ? -vpdiff : vpdiff));
    st->index += IMA_IDX_TAB[nib];
    if (st->index < 0) st->index = 0;
    if (st->index > 88) st->index = 88;
    return (int16_t)st->predictor;
}

size_t ima_adpcm_encode(ima_adpcm_t *st, const int16_t *pcm, size_t n_samples, uint8_t *out, size_t cap) {
    size_t w = 0;
    for (size_t i = 0; i < n_samples && w < cap; i += 2) {
        uint8_t lo = ima_enc_nib(st, pcm[i]);
        uint8_t hi = (i + 1 < n_samples) ? ima_enc_nib(st, pcm[i + 1]) : 0;
        out[w++] = (uint8_t)(lo | (hi << 4));
    }
    return w;
}

size_t ima_adpcm_decode(ima_adpcm_t *st, const uint8_t *in, size_t n_bytes, int16_t *pcm, size_t cap_samples) {
    size_t w = 0;
    for (size_t i = 0; i < n_bytes && w < cap_samples; i++) {
        pcm[w++] = ima_dec_nib(st, in[i] & 0x0f);
        if (w < cap_samples) pcm[w++] = ima_dec_nib(st, in[i] >> 4);
    }
    return w;
}

int audio_decode_buffer(const uint8_t *in, size_t in_len, audio_info_t *info,
                        int16_t **pcm_out, size_t *frames_out) {
    if (!in || !info || !pcm_out || !frames_out) return -1;
    *pcm_out = NULL; *frames_out = 0;
    if (audio_parse_wav(in, in_len, info) != 0 && audio_parse_au(in, in_len, info) != 0) return -1;
    const uint8_t *d = in + info->data_offset;
    size_t dsz = info->data_size;
    size_t ch = info->channels;
    if (info->fmt == AUDIO_FMT_WAV_ADPCM && ch == 1 && info->block_align >= 4) {
        size_t nblk = dsz / info->block_align;
        size_t spb = 1 + (info->block_align - 4) * 2;
        int16_t *out = (int16_t *)malloc(nblk * spb * sizeof(int16_t));
        if (!out) return -1;
        size_t w = 0;
        for (size_t b = 0; b < nblk; b++) {
            const uint8_t *bp = d + b * info->block_align;
            int16_t pred = (int16_t)rd16le(bp);
            ima_adpcm_t st; ima_adpcm_init(&st, pred, bp[2]);
            out[w++] = pred;
            w += ima_adpcm_decode(&st, bp + 4, info->block_align - 4, out + w, nblk * spb - w);
        }
        *pcm_out = out; *frames_out = w;
        return 0;
    }
    size_t bps_bytes = (info->fmt == AUDIO_FMT_WAV_ULAW || info->fmt == AUDIO_FMT_WAV_ALAW)
                     ? 1u : (size_t)(info->bits_per_sample / 8u);
    if (bps_bytes == 0 || ch == 0) return -1;
    size_t total_samples = dsz / bps_bytes;
    size_t frames = total_samples / ch;
    int16_t *out = (int16_t *)malloc(frames * ch * sizeof(int16_t));
    if (!out) return -1;
    for (size_t i = 0; i < frames * ch; i++) {
        if (info->fmt == AUDIO_FMT_WAV_ULAW) out[i] = ulaw_decode(d[i]);
        else if (info->fmt == AUDIO_FMT_WAV_ALAW) out[i] = alaw_decode(d[i]);
        else if (info->fmt == AUDIO_FMT_AU && info->bits_per_sample == 16)
            out[i] = (int16_t)((d[i * 2] << 8) | d[i * 2 + 1]);
        else if (info->fmt == AUDIO_FMT_WAV_PCM && info->bits_per_sample == 8)
            out[i] = (int16_t)(((int)d[i] - 128) << 8);
        else if (info->fmt == AUDIO_FMT_WAV_PCM && info->bits_per_sample == 16)
            out[i] = (int16_t)rd16le(d + i * 2);
        else if (info->fmt == AUDIO_FMT_WAV_PCM && info->bits_per_sample == 24) {
            int32_t v = (int32_t)(d[i * 3] | ((uint32_t)d[i * 3 + 1] << 8) | ((uint32_t)d[i * 3 + 2] << 16));
            if (v & 0x800000) v |= (int32_t)0xff000000u;
            out[i] = clamp16(v >> 8);
        } else if (info->fmt == AUDIO_FMT_WAV_FLOAT && info->bits_per_sample == 32) {
            float fv = 0.0f; memcpy(&fv, d + i * 4, 4);
            if (fv > 1.0f) fv = 1.0f;
            if (fv < -1.0f) fv = -1.0f;
            out[i] = clamp16((int32_t)lrintf(fv * 32767.0f));
        } else {
            free(out); return -1;
        }
    }
    *pcm_out = out; *frames_out = frames;
    return 0;
}

int audio_write_wav(const char *path, const int16_t *pcm, size_t frames, uint32_t sample_rate, uint16_t channels) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    uint32_t dsz = (uint32_t)(frames * channels * 2u);
    uint8_t h[44];
    memcpy(h, "RIFF", 4); wr32le(h + 4, 36 + dsz); memcpy(h + 8, "WAVE", 4);
    memcpy(h + 12, "fmt ", 4); wr32le(h + 16, 16); wr16le(h + 20, 1);
    wr16le(h + 22, channels); wr32le(h + 24, sample_rate);
    wr32le(h + 28, sample_rate * channels * 2u); wr16le(h + 32, (uint16_t)(channels * 2u));
    wr16le(h + 34, 16); memcpy(h + 36, "data", 4); wr32le(h + 40, dsz);
    int ok = fwrite(h, 1, 44, f) == 44;
    if (ok && dsz > 0) ok = fwrite(pcm, 2, frames * channels, f) == frames * channels;
    fclose(f);
    return ok ? 0 : -1;
}

size_t audio_resample_mono(const int16_t *in, size_t in_frames, uint16_t in_ch,
                           uint32_t in_sr, int16_t *out, size_t out_cap, uint32_t out_sr) {
    if (!in || !out || in_frames == 0 || in_ch == 0 || in_sr == 0 || out_sr == 0) return 0;
    size_t out_n = (size_t)(((uint64_t)in_frames * out_sr + in_sr - 1) / in_sr);
    if (out_n > out_cap) out_n = out_cap;
    double step = (double)in_sr / (double)out_sr;
    for (size_t i = 0; i < out_n; i++) {
        double pos = (double)i * step;
        size_t i0 = (size_t)pos;
        if (i0 >= in_frames) i0 = in_frames - 1;
        size_t i1 = (i0 + 1 < in_frames) ? i0 + 1 : i0;
        double frac = pos - (double)i0;
        double s0 = 0.0, s1 = 0.0;
        for (uint16_t c = 0; c < in_ch; c++) { s0 += in[i0 * in_ch + c]; s1 += in[i1 * in_ch + c]; }
        s0 /= in_ch; s1 /= in_ch;
        out[i] = clamp16((int32_t)llround(s0 + (s1 - s0) * frac));
    }
    return out_n;
}

_Static_assert((AUDIO_RT_RING_CAP & (AUDIO_RT_RING_CAP - 1u)) == 0u,
               "audio RT ring capacity must be a power of two");

void audio_limiter_init(audio_limiter_t *limiter, float threshold, float knee, float ratio) {
    if (!limiter) return;
    memset(limiter, 0, sizeof(*limiter));
    if (!isfinite(threshold) || threshold < 0.5f || threshold > 0.99f) threshold = 0.88f;
    if (!isfinite(knee) || knee < 0.0f || knee > 0.5f) knee = 0.12f;
    if (!isfinite(ratio) || ratio < 1.0f || ratio > 100.0f) ratio = 4.0f;
    limiter->threshold = threshold;
    limiter->knee = knee;
    limiter->ratio = ratio;
    /* 1 ms attack and 50 ms release at the 16 kHz live-audio rate. */
    limiter->attack = 1.0f - expf(-1.0f / 16.0f);
    limiter->release = 1.0f - expf(-1.0f / 800.0f);
}

static float limiter_gain(const audio_limiter_t *limiter, float level) {
    float low = limiter->threshold - 0.5f * limiter->knee;
    float high = limiter->threshold + 0.5f * limiter->knee;
    if (level <= low || level <= 1.0e-8f) return 1.0f;
    float compressed = limiter->threshold + (level - limiter->threshold) / limiter->ratio;
    if (limiter->knee > 0.0f && level < high) {
        float t = (level - low) / limiter->knee;
        t = t * t * (3.0f - 2.0f * t);
        compressed = level + (compressed - level) * t;
    }
    if (compressed < 0.0f) compressed = 0.0f;
    if (compressed > level) compressed = level;
    return compressed / level;
}

size_t audio_limiter_process(audio_limiter_t *limiter, const int16_t *input,
                             int16_t *output, size_t samples) {
    if (!limiter || !input || !output) return 0;
    for (size_t i = 0; i < samples; i++) {
        float x = (float)input[i] / 32768.0f;
        float peak = fabsf(x);
        if (peak > limiter->envelope)
            limiter->envelope += limiter->attack * (peak - limiter->envelope);
        else
            limiter->envelope += limiter->release * (peak - limiter->envelope);
        /* Include the instantaneous peak so a single transient cannot clip while
         * the smoothed detector catches up. */
        float detector = peak > limiter->envelope ? peak : limiter->envelope;
        float gain = limiter_gain(limiter, detector);
        output[i] = clamp16((int32_t)lrintf(x * gain * 32768.0f));
    }
    return samples;
}

void audio_rt_pipeline_init(audio_rt_pipeline_t *pipeline) {
    if (!pipeline) return;
    memset(pipeline, 0, sizeof(*pipeline));
    audio_limiter_init(&pipeline->limiter, 0.88f, 0.12f, 4.0f);
}

size_t audio_rt_process_block(audio_rt_pipeline_t *pipeline, const int16_t *input,
                              int16_t *output, size_t samples) {
    if (!pipeline || !input || !output || samples == 0u || samples > AUDIO_RT_BLOCK_CAP) return 0;
    memcpy(pipeline->scratch, input, samples * sizeof(input[0]));
    size_t done = audio_limiter_process(&pipeline->limiter, pipeline->scratch, output, samples);
    if (done != samples) return 0;
    pipeline->blocks_processed++;
    pipeline->samples_processed += samples;
    return done;
}

void audio_rt_ring_init(audio_rt_ring_t *ring) {
    if (!ring) return;
    memset(ring, 0, sizeof(*ring));
    atomic_init(&ring->head, 0u);
    atomic_init(&ring->tail, 0u);
    atomic_init(&ring->epoch, 1u);
    atomic_init(&ring->fade_remaining, 0u);
    atomic_init(&ring->fade_total, 0u);
    atomic_init(&ring->fade_from, 0);
    atomic_init(&ring->last_output, 0);
    for (uint32_t i = 0; i < AUDIO_RT_RING_CAP; i++) {
        atomic_init(&ring->samples[i], 0);
        atomic_init(&ring->slot_epoch[i], 0u);
    }
}

size_t audio_rt_ring_push(audio_rt_ring_t *ring, const int16_t *samples, size_t count) {
    if (!ring || (!samples && count != 0u)) return 0;
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_acquire);
    uint32_t used = head - tail;
    if (used > AUDIO_RT_RING_CAP) return 0;
    size_t available = (size_t)(AUDIO_RT_RING_CAP - used);
    size_t n = count < available ? count : available;
    uint32_t epoch = atomic_load_explicit(&ring->epoch, memory_order_acquire);
    for (size_t i = 0; i < n; i++) {
        uint32_t slot = (head + (uint32_t)i) & (AUDIO_RT_RING_CAP - 1u);
        atomic_store_explicit(&ring->samples[slot], samples[i], memory_order_relaxed);
        atomic_store_explicit(&ring->slot_epoch[slot], epoch, memory_order_release);
    }
    atomic_store_explicit(&ring->head, head + (uint32_t)n, memory_order_release);
    return n;
}

static int16_t ring_crossfade_sample(audio_rt_ring_t *ring, int16_t sample) {
    uint32_t remaining = atomic_load_explicit(&ring->fade_remaining, memory_order_acquire);
    while (remaining > 0u) {
        uint32_t total = atomic_load_explicit(&ring->fade_total, memory_order_acquire);
        if (total == 0u) break;
        int32_t from = atomic_load_explicit(&ring->fade_from, memory_order_relaxed);
        float progress = (float)(total - remaining + 1u) / (float)total;
        if (progress > 1.0f) progress = 1.0f;
        int16_t mixed = clamp16((int32_t)lrintf((float)from * (1.0f - progress) +
                                                (float)sample * progress));
        if (atomic_compare_exchange_weak_explicit(&ring->fade_remaining, &remaining,
                                                   remaining - 1u, memory_order_acq_rel,
                                                   memory_order_acquire)) return mixed;
    }
    return sample;
}

size_t audio_rt_ring_pop(audio_rt_ring_t *ring, int16_t *samples, size_t capacity) {
    if (!ring || (!samples && capacity != 0u)) return 0;
    size_t produced = 0;
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    while (produced < capacity) {
        uint32_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
        if (tail == head) break;
        uint32_t epoch = atomic_load_explicit(&ring->epoch, memory_order_acquire);
        uint32_t slot = tail & (AUDIO_RT_RING_CAP - 1u);
        uint32_t slot_epoch = atomic_load_explicit(&ring->slot_epoch[slot], memory_order_acquire);
        int16_t sample = atomic_load_explicit(&ring->samples[slot], memory_order_relaxed);
        uint32_t next_tail = tail + 1u;
        if (!atomic_compare_exchange_weak_explicit(&ring->tail, &tail, next_tail,
                                                    memory_order_release,
                                                    memory_order_relaxed)) continue;
        tail = next_tail;
        if (slot_epoch != epoch || atomic_load_explicit(&ring->epoch, memory_order_acquire) != epoch)
            continue; /* discard data belonging to a canceled epoch */
        int16_t out = ring_crossfade_sample(ring, sample);
        samples[produced++] = out;
        atomic_store_explicit(&ring->last_output, out, memory_order_release);
    }
    return produced;
}

void audio_rt_ring_flush(audio_rt_ring_t *ring, uint32_t crossfade_samples) {
    if (!ring) return;
    if (crossfade_samples > AUDIO_RT_BLOCK_CAP) crossfade_samples = AUDIO_RT_BLOCK_CAP;
    int32_t last = atomic_load_explicit(&ring->last_output, memory_order_acquire);
    atomic_store_explicit(&ring->fade_from, last, memory_order_relaxed);
    atomic_store_explicit(&ring->fade_total, crossfade_samples, memory_order_relaxed);
    atomic_store_explicit(&ring->fade_remaining, crossfade_samples, memory_order_release);
    (void)atomic_fetch_add_explicit(&ring->epoch, 1u, memory_order_acq_rel);
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
    atomic_store_explicit(&ring->tail, head, memory_order_release);
}

uint32_t audio_rt_ring_epoch(const audio_rt_ring_t *ring) {
    return ring ? atomic_load_explicit(&ring->epoch, memory_order_acquire) : 0u;
}

void audio_bt_sync_init(audio_bt_sync_t *sync, uint32_t sample_rate) {
    if (!sync) return;
    memset(sync, 0, sizeof(*sync));
    sync->sample_rate = (sample_rate >= 8000u && sample_rate <= 48000u) ? sample_rate : 16000u;
}

uint32_t audio_bt_sync_observe_latency(audio_bt_sync_t *sync, uint32_t observed_ms) {
    if (!sync || sync->sample_rate == 0u) return 0u;
    uint32_t max_ms = (uint32_t)(((uint64_t)AUDIO_BT_DELAY_MAX_SAMPLES * 1000u) / sync->sample_rate);
    if (observed_ms > max_ms) observed_ms = max_ms;
    sync->latency_ms[sync->observation_pos] = observed_ms;
    sync->observation_pos = (sync->observation_pos + 1u) % 8u;
    if (sync->observation_count < 8u) sync->observation_count++;
    uint32_t sorted[8];
    for (uint32_t i = 0; i < sync->observation_count; i++) sorted[i] = sync->latency_ms[i];
    for (uint32_t i = 1; i < sync->observation_count; i++) {
        uint32_t key = sorted[i], j = i;
        while (j > 0u && sorted[j - 1u] > key) { sorted[j] = sorted[j - 1u]; j--; }
        sorted[j] = key;
    }
    uint32_t median = sorted[sync->observation_count / 2u];
    uint64_t delay = ((uint64_t)median * sync->sample_rate + 500u) / 1000u;
    if (delay > AUDIO_BT_DELAY_MAX_SAMPLES) delay = AUDIO_BT_DELAY_MAX_SAMPLES;
    sync->delay_samples = (uint32_t)delay;
    return sync->delay_samples;
}

size_t audio_bt_sync_process(audio_bt_sync_t *sync, const int16_t *input,
                             int16_t *output, size_t samples) {
    if (!sync || !input || !output || sync->sample_rate == 0u ||
        sync->delay_samples > AUDIO_BT_DELAY_MAX_SAMPLES) return 0;
    for (size_t i = 0; i < samples; i++) {
        uint32_t slot = (uint32_t)(sync->cursor % AUDIO_BT_DELAY_RING_CAP);
        int16_t current = input[i];
        sync->delay_ring[slot] = current;
        if (sync->delay_samples == 0u) output[i] = current;
        else if (sync->cursor >= sync->delay_samples) {
            uint32_t read = (uint32_t)((sync->cursor - sync->delay_samples) % AUDIO_BT_DELAY_RING_CAP);
            output[i] = sync->delay_ring[read];
        } else output[i] = 0;
        sync->cursor++;
    }
    return samples;
}

void audio_spatializer_init(audio_spatializer_t *spatializer, uint32_t sample_rate) {
    if (!spatializer) return;
    memset(spatializer, 0, sizeof(*spatializer));
    spatializer->sample_rate = (sample_rate >= 8000u && sample_rate <= 48000u) ? sample_rate : 16000u;
}

size_t audio_spatialize_binaural(audio_spatializer_t *spatializer,
                                 const int16_t *mono, size_t frames,
                                 float screen_x, float depth,
                                 int16_t *stereo_out, size_t stereo_capacity) {
    if (!spatializer || !mono || !stereo_out || spatializer->sample_rate == 0u ||
        frames > SIZE_MAX / 2u || stereo_capacity < frames * 2u ||
        !isfinite(screen_x) || !isfinite(depth)) return 0;
    if (screen_x < -1.0f) screen_x = -1.0f;
    if (screen_x > 1.0f) screen_x = 1.0f;
    if (depth < 0.0f) depth = 0.0f;
    if (depth > 200.0f) depth = 200.0f;
    float pan = fabsf(screen_x);
    uint32_t delay = (uint32_t)lrintf(pan * 0.00065f * (float)spatializer->sample_rate);
    if (delay >= AUDIO_SPATIAL_DELAY_CAP) delay = AUDIO_SPATIAL_DELAY_CAP - 1u;
    float far_gain = 1.0f - 0.35f * pan;
    float distance_gain = 1.0f / (1.0f + 0.035f * depth);
    uint64_t cursor = spatializer->cursor;
    for (size_t i = 0; i < frames; i++) {
        uint32_t slot = (uint32_t)(cursor % AUDIO_SPATIAL_DELAY_CAP);
        spatializer->ear_history[0][slot] = mono[i];
        spatializer->ear_history[1][slot] = mono[i];
        int16_t delayed = 0;
        if (cursor >= delay) {
            uint32_t read = (uint32_t)((cursor - delay) % AUDIO_SPATIAL_DELAY_CAP);
            delayed = spatializer->ear_history[0][read];
        }
        float left, right;
        if (screen_x > 0.0f) {
            left = (float)delayed * far_gain;
            right = (float)mono[i];
        } else if (screen_x < 0.0f) {
            left = (float)mono[i];
            right = (float)delayed * far_gain;
        } else {
            left = right = (float)mono[i];
        }
        stereo_out[i * 2u] = clamp16((int32_t)lrintf(left * distance_gain));
        stereo_out[i * 2u + 1u] = clamp16((int32_t)lrintf(right * distance_gain));
        cursor++;
    }
    spatializer->cursor = cursor;
    return frames * 2u;
}

static void resolve_url_portable(const char *base, const char *ref, char *out, size_t cap) {
#ifndef ESP_PLATFORM
    if (base && base[0] && net_resolve_relative_url(base, ref, out, cap) == NET_OK) return;
#endif
    (void)base;
    size_t n = strlen(ref);
    if (n >= cap) n = cap - 1;
    memcpy(out, ref, n); out[n] = '\0';
}

int audio_extract_m3u8(const char *text, const char *base_url,
                       audio_stream_entry_t *entries, int max_entries) {
    if (!text || !entries || max_entries <= 0) return 0;
    int cnt = 0;
    uint32_t pending_bw = 0;
    float pending_dur = 0.0f;
    int pending_var = 0;
    const char *p = text;
    while (*p && cnt < max_entries) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
        if (len > 0) {
            if (p[0] == '#') {
                if (len > 18 && strncmp(p, "#EXT-X-STREAM-INF:", 18) == 0) {
                    const char *bw = strstr(p, "BANDWIDTH=");
                    pending_bw = bw ? (uint32_t)strtoul(bw + 10, NULL, 10) : 0;
                    pending_var = 1;
                } else if (len > 8 && strncmp(p, "#EXTINF:", 8) == 0) {
                    pending_dur = strtof(p + 8, NULL);
                    pending_var = 0;
                }
            } else {
                char ref[512];
                size_t rl = len < sizeof(ref) - 1 ? len : sizeof(ref) - 1;
                memcpy(ref, p, rl); ref[rl] = '\0';
                memset(&entries[cnt], 0, sizeof(entries[cnt]));
                resolve_url_portable(base_url, ref, entries[cnt].url, sizeof(entries[cnt].url));
                entries[cnt].bandwidth = pending_bw;
                entries[cnt].duration = pending_dur;
                entries[cnt].is_variant = pending_var;
                cnt++;
                pending_bw = 0; pending_dur = 0.0f; pending_var = 0;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return cnt;
}

int audio_extract_pls(const char *text, audio_stream_entry_t *entries, int max_entries) {
    if (!text || !entries || max_entries <= 0) return 0;
    int cnt = 0;
    const char *p = text;
    while (*p && cnt < max_entries) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ')) len--;
        if (len > 6 && (p[0] == 'F' || p[0] == 'f') && strncmp(p + 1, "ile", 3) == 0) {
            const char *eq = memchr(p, '=', len);
            if (eq) {
                const char *v = eq + 1;
                size_t vl = len - (size_t)(v - p);
                if (vl >= sizeof(entries[cnt].url)) vl = sizeof(entries[cnt].url) - 1;
                memset(&entries[cnt], 0, sizeof(entries[cnt]));
                memcpy(entries[cnt].url, v, vl);
                entries[cnt].url[vl] = '\0';
                cnt++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return cnt;
}

void icy_demux_init(icy_demux_t *d, int metaint, icy_audio_cb on_audio, icy_meta_cb on_meta, void *ctx) {
    memset(d, 0, sizeof(*d));
    d->metaint = metaint; d->until_meta = metaint;
    d->on_audio = on_audio; d->on_meta = on_meta; d->ctx = ctx;
}

static void emit_icy_meta(icy_demux_t *d) {
    d->meta_buf[d->meta_len] = '\0';
    if (!d->on_meta) return;
    const char *st = strstr(d->meta_buf, "StreamTitle='");
    if (!st) return;
    st += 13;
    const char *end = strstr(st, "';");
    if (!end) end = strchr(st, '\'');
    if (!end) return;
    char title[256];
    size_t tl = (size_t)(end - st);
    if (tl >= sizeof(title)) tl = sizeof(title) - 1;
    memcpy(title, st, tl); title[tl] = '\0';
    d->on_meta(title, d->ctx);
}

int icy_demux_feed(icy_demux_t *d, const uint8_t *data, size_t len) {
    if (d->metaint <= 0) return d->on_audio ? d->on_audio(data, len, d->ctx) : 0;
    size_t i = 0;
    while (i < len) {
        if (d->until_meta > 0) {
            size_t take = len - i;
            if ((int)take > d->until_meta) take = (size_t)d->until_meta;
            if (d->on_audio && d->on_audio(data + i, take, d->ctx) != 0) return -1;
            i += take; d->until_meta -= (int)take;
        } else if (d->meta_rem == 0) {
            int mlen = (int)data[i++] * 16;
            if (mlen == 0) { d->until_meta = d->metaint; }
            else { d->meta_rem = mlen; d->meta_len = 0; }
        } else {
            size_t take = len - i;
            if ((int)take > d->meta_rem) take = (size_t)d->meta_rem;
            size_t room = sizeof(d->meta_buf) - 1 - (size_t)d->meta_len;
            size_t cp = take < room ? take : room;
            if (cp > 0) { memcpy(d->meta_buf + d->meta_len, data + i, cp); d->meta_len += (int)cp; }
            i += take; d->meta_rem -= (int)take;
            if (d->meta_rem == 0) { emit_icy_meta(d); d->until_meta = d->metaint; }
        }
    }
    return 0;
}

#if !defined(ESP_PLATFORM) && !defined(_WIN32)
int audio_decode_with_ffmpeg(const char *input_path_or_url, uint32_t target_sr,
                             int16_t **pcm_out, size_t *samples_out, size_t max_samples) {
    if (!input_path_or_url || !pcm_out || !samples_out) return -1;
    *pcm_out = NULL; *samples_out = 0;
    int pfd[2];
    if (pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return -1; }
    if (pid == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[0]); close(pfd[1]);
        char srbuf[16]; snprintf(srbuf, sizeof(srbuf), "%u", (unsigned)target_sr);
        char *argv[] = {
            "ffmpeg", "-v", "error", "-nostdin", "-i", (char *)input_path_or_url,
            "-f", "s16le", "-acodec", "pcm_s16le", "-ac", "1", "-ar", srbuf, "pipe:1", NULL
        };
        execvp("ffmpeg", argv);
        _exit(127);
    }
    close(pfd[1]);
    size_t cap = 65536, len = 0;
    if (max_samples == 0) max_samples = 16000u * 600u;
    int16_t *buf = (int16_t *)malloc(cap * sizeof(int16_t));
    if (!buf) { close(pfd[0]); waitpid(pid, NULL, 0); return -1; }
    uint8_t tmp[4096];
    for (;;) {
        ssize_t r = read(pfd[0], tmp, sizeof(tmp));
        if (r <= 0) break;
        size_t ns = (size_t)r / 2;
        if (len + ns > max_samples) ns = max_samples - len;
        if (len + ns > cap) {
            while (cap < len + ns) cap *= 2;
            int16_t *nb = (int16_t *)realloc(buf, cap * sizeof(int16_t));
            if (!nb) { free(buf); close(pfd[0]); waitpid(pid, NULL, 0); return -1; }
            buf = nb;
        }
        memcpy(buf + len, tmp, ns * 2);
        len += ns;
        if (len >= max_samples) break;
    }
    close(pfd[0]);
    int st = 0; waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0 || len == 0) { free(buf); return -1; }
    *pcm_out = buf; *samples_out = len;
    return 0;
}
#else /* _WIN32 / ESP: no fork()+execvp ffmpeg decode (fail-closed) */
int audio_decode_with_ffmpeg(const char *input_path_or_url, uint32_t target_sr,
                             int16_t **pcm_out, size_t *samples_out, size_t max_samples) {
    (void)input_path_or_url; (void)target_sr; (void)max_samples;
    if (pcm_out) *pcm_out = NULL;
    if (samples_out) *samples_out = 0;
    return -1;
}
#endif
