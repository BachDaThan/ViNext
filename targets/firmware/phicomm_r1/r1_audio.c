/*
 * Phicomm R1 Audio Sink — Real ALSA PCM via dlopen("libasound.so.2")
 * plus optional WAV dump mode for headless devices and automated CI tests.
 */
#define _POSIX_C_SOURCE 200809L
#include "r1_audio.h"
#include "../../audio_codec.h"
#include "../../net_tls.h"
#include "../../tts_formant.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int tried, loaded;
    int (*pcm_open)(void **, const char *, int, int);
    int (*pcm_set_params)(void *, int, int, unsigned int, unsigned int, int, unsigned int);
    long (*pcm_writei)(void *, const void *, unsigned long);
    int (*pcm_prepare)(void *);
    int (*pcm_drain)(void *);
    int (*pcm_close)(void *);
} alsa_api_t;

static alsa_api_t g_alsa;

static int load_alsa(void) {
    if (g_alsa.tried) return g_alsa.loaded;
    g_alsa.tried = 1;
    void *h = dlopen("libasound.so.2", RTLD_LAZY | RTLD_LOCAL);
    if (!h) return 0;
    void *p; int ok = 1;
    ok &= (p = dlsym(h, "snd_pcm_open")) != NULL; memcpy(&g_alsa.pcm_open, &p, sizeof(p));
    ok &= (p = dlsym(h, "snd_pcm_set_params")) != NULL; memcpy(&g_alsa.pcm_set_params, &p, sizeof(p));
    ok &= (p = dlsym(h, "snd_pcm_writei")) != NULL; memcpy(&g_alsa.pcm_writei, &p, sizeof(p));
    ok &= (p = dlsym(h, "snd_pcm_prepare")) != NULL; memcpy(&g_alsa.pcm_prepare, &p, sizeof(p));
    ok &= (p = dlsym(h, "snd_pcm_drain")) != NULL; memcpy(&g_alsa.pcm_drain, &p, sizeof(p));
    ok &= (p = dlsym(h, "snd_pcm_close")) != NULL; memcpy(&g_alsa.pcm_close, &p, sizeof(p));
    if (!ok) { dlclose(h); return 0; }
    g_alsa.loaded = 1;
    return 1;
}

void r1_audio_init(r1_audio_t *a, const char *alsa_dev, const char *dump_wav) {
    memset(a, 0, sizeof(*a));
    snprintf(a->device, sizeof(a->device), "%s", (alsa_dev && alsa_dev[0]) ? alsa_dev : "default");
    if (dump_wav && dump_wav[0]) snprintf(a->dump_wav, sizeof(a->dump_wav), "%s", dump_wav);
    a->alsa_ready = load_alsa();
    audio_rt_pipeline_init(&a->realtime_pipeline);
}

int r1_audio_play_pcm16(r1_audio_t *a, const int16_t *pcm, size_t samples, uint32_t sr) {
    if (!a || !pcm || samples == 0) return -1;
    if (a->dump_wav[0]) {
        return audio_write_wav(a->dump_wav, pcm, samples, sr, 1);
    }
    if (sr == 16000u) return r1_audio_play_pcm16_realtime(a, pcm, samples, sr);
    if (!a->alsa_ready) return 0; /* no audio hardware present */
    void *handle = NULL;
    /* SND_PCM_STREAM_PLAYBACK=0, SND_PCM_FORMAT_S16_LE=2, SND_PCM_ACCESS_RW_INTERLEAVED=3 */
    if (g_alsa.pcm_open(&handle, a->device, 0, 0) < 0) return -1;
    if (g_alsa.pcm_set_params(handle, 2, 3, 1, sr, 1, 100000) < 0) {
        g_alsa.pcm_close(handle); return -1;
    }
    size_t off = 0;
    while (off < samples) {
        long w = g_alsa.pcm_writei(handle, pcm + off, (unsigned long)(samples - off));
        if (w == -32) { g_alsa.pcm_prepare(handle); continue; } /* EPIPE underrun */
        if (w < 0) break;
        off += (size_t)w;
    }
    g_alsa.pcm_drain(handle);
    g_alsa.pcm_close(handle);
    return 0;
}

int r1_audio_play_pcm16_realtime(r1_audio_t *a, const int16_t *pcm, size_t samples, uint32_t sr) {
    if (!a || !pcm || samples == 0u || sr != 16000u || a->dump_wav[0]) return -1;
    if (!a->alsa_ready) return 0;
    void *handle = NULL;
    if (g_alsa.pcm_open(&handle, a->device, 0, 0) < 0) return -1;
    if (g_alsa.pcm_set_params(handle, 2, 3, 1, sr, 1, 100000) < 0) {
        g_alsa.pcm_close(handle);
        return -1;
    }
    int16_t limited[AUDIO_RT_BLOCK_CAP];
    size_t offset = 0u;
    int rc = 0;
    while (offset < samples) {
        size_t count = samples - offset;
        if (count > AUDIO_RT_BLOCK_CAP) count = AUDIO_RT_BLOCK_CAP;
        if (audio_rt_process_block(&a->realtime_pipeline, pcm + offset, limited, count) != count) {
            rc = -1;
            break;
        }
        size_t written = 0u;
        while (written < count) {
            long n = g_alsa.pcm_writei(handle, limited + written, (unsigned long)(count - written));
            if (n == -32) { (void)g_alsa.pcm_prepare(handle); continue; }
            if (n <= 0) { rc = -1; break; }
            written += (size_t)n;
        }
        if (rc != 0) break;
        offset += count;
    }
    (void)g_alsa.pcm_drain(handle);
    g_alsa.pcm_close(handle);
    return rc;
}

int r1_audio_speak(r1_audio_t *a, const char *utf8_text, float f0, float speed, size_t *samples_out) {
    tts_cfg_t cfg; tts_default_cfg(&cfg);
    cfg.base_f0_hz = f0; cfg.speed = speed;
    int16_t *pcm = NULL; size_t n = 0;
    if (tts_synthesize_buf(utf8_text, &cfg, &pcm, &n) != 0) return -1;
    if (samples_out) *samples_out = n;
    int rc = r1_audio_play_pcm16(a, pcm, n, cfg.sample_rate);
    free(pcm);
    return rc;
}

int r1_audio_play_url(r1_audio_t *a, const char *url, const char *ca_file, int insecure) {
    if (!a || !url || !url[0]) return -1;
    net_http_req_t req; memset(&req, 0, sizeof(req));
    req.method = "GET"; req.url = url; req.ca_file = ca_file;
    req.insecure_skip_verify = insecure; req.timeout_ms = 15000;
    size_t cap = 4 * 1024 * 1024, got = 0;
    uint8_t *buf = (uint8_t *)malloc(cap);
    if (!buf) return -1;
    net_http_resp_t resp;
    int rc = net_http_fetch(&req, &resp, buf, cap, &got);
    if (rc != NET_OK || resp.status_code != 200 || got == 0) { free(buf); return -1; }
    audio_info_t info; int16_t *pcm = NULL; size_t frames = 0;
    if (audio_decode_buffer(buf, got, &info, &pcm, &frames) != 0) {
        free(buf);
        if (audio_decode_with_ffmpeg(url, 16000, &pcm, &frames, 16000 * 120) != 0) return -1;
        rc = r1_audio_play_pcm16(a, pcm, frames, 16000);
        free(pcm);
        return rc;
    }
    free(buf);
    size_t rcap = (size_t)(((uint64_t)frames * 16000 + info.sample_rate) / info.sample_rate) + 16;
    int16_t *mono = (int16_t *)malloc(rcap * sizeof(int16_t));
    size_t mn = mono ? audio_resample_mono(pcm, frames, info.channels, info.sample_rate, mono, rcap, 16000) : 0;
    free(pcm);
    rc = mn ? r1_audio_play_pcm16(a, mono, mn, 16000) : -1;
    free(mono);
    return rc;
}
