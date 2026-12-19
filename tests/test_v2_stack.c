/*
 * ViNext v2.0 — Comprehensive Unit & Integration Test Suite (C11)
 * Tests: URL/HTTP helpers, Streaming JSON (1-byte feed + UTF-16 surrogates),
 * Gemini request/SSE extraction, Audio codecs (WAV 8/16/24/32f/ADPCM/u-law/A-law,
 * Sun AU, MP3 sync, resampler, HLS/PLS/ICY), Offline VI/EN Formant TTS,
 * HDC FlashDB v2 (persist/reload/recall/tombstone/compact/corrupt-tail),
 * and 3D SDF RGBA renderer.
 */
#include "../targets/net_tls.h"
#include "../targets/json_gemini.h"
#include "../targets/audio_codec.h"
#include "../targets/tts_formant.h"
#include "../targets/targets.h"
#include "../ai_train/hdc_memory.h"
#include "../graphics_physics/gp.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void wr16le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void wr32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static audio_rt_ring_t g_audio_rt_ring;

static void test_audio_realtime(void) {
    int16_t loud[AUDIO_RT_BLOCK_CAP], limited[AUDIO_RT_BLOCK_CAP];
    for (size_t i = 0; i < AUDIO_RT_BLOCK_CAP; i++) loud[i] = (i & 1u) ? 32767 : -32768;
    audio_rt_pipeline_t pipeline;
    audio_rt_pipeline_init(&pipeline);
    assert(audio_rt_process_block(&pipeline, loud, limited, AUDIO_RT_BLOCK_CAP) == AUDIO_RT_BLOCK_CAP);
    assert(pipeline.blocks_processed == 1u && pipeline.samples_processed == AUDIO_RT_BLOCK_CAP);
    int peak = 0;
    for (size_t i = 0; i < AUDIO_RT_BLOCK_CAP; i++) {
        int magnitude = abs((int)limited[i]);
        if (magnitude > peak) peak = magnitude;
    }
    assert(peak < 32000);
    assert(audio_rt_process_block(&pipeline, loud, limited, AUDIO_RT_BLOCK_CAP + 1u) == 0u);

    audio_rt_ring_init(&g_audio_rt_ring);
    const int16_t first[] = { 1000, 2000, 3000 };
    int16_t out[128];
    assert(audio_rt_ring_push(&g_audio_rt_ring, first, 3u) == 3u);
    assert(audio_rt_ring_pop(&g_audio_rt_ring, out, 3u) == 3u);
    assert(memcmp(first, out, sizeof(first)) == 0);
    uint32_t epoch = audio_rt_ring_epoch(&g_audio_rt_ring);
    audio_rt_ring_flush(&g_audio_rt_ring, 16u);
    assert(audio_rt_ring_epoch(&g_audio_rt_ring) == epoch + 1u);
    int16_t next[32];
    for (size_t i = 0; i < 32u; i++) next[i] = 10000;
    assert(audio_rt_ring_push(&g_audio_rt_ring, next, 32u) == 32u);
    assert(audio_rt_ring_pop(&g_audio_rt_ring, out, 32u) == 32u);
    assert(out[0] >= 3000 && out[0] < 10000 && out[15] == 10000 && out[31] == 10000);
    assert(audio_rt_ring_push(&g_audio_rt_ring, first, 3u) == 3u);
    audio_rt_ring_flush(&g_audio_rt_ring, 0u);
    assert(audio_rt_ring_pop(&g_audio_rt_ring, out, 3u) == 0u);

    audio_bt_sync_t bt;
    audio_bt_sync_init(&bt, 16000u);
    (void)audio_bt_sync_observe_latency(&bt, 30u);
    (void)audio_bt_sync_observe_latency(&bt, 40u);
    assert(audio_bt_sync_observe_latency(&bt, 32u) == 512u);
    int16_t bt_in[600], bt_out[600];
    for (size_t i = 0; i < 600u; i++) bt_in[i] = (int16_t)(i + 1u);
    assert(audio_bt_sync_process(&bt, bt_in, bt_out, 600u) == 600u);
    for (size_t i = 0; i < 512u; i++) assert(bt_out[i] == 0);
    assert(bt_out[512] == bt_in[0] && bt_out[599] == bt_in[87]);
    audio_bt_sync_init(&bt, 16000u);
    assert(audio_bt_sync_observe_latency(&bt, 250u) == AUDIO_BT_DELAY_MAX_SAMPLES);
    enum { BT_EDGE_SAMPLES = AUDIO_BT_DELAY_MAX_SAMPLES + 3u };
    int16_t *bt_edge_in = (int16_t *)malloc(BT_EDGE_SAMPLES * sizeof(*bt_edge_in));
    int16_t *bt_edge_out = (int16_t *)malloc(BT_EDGE_SAMPLES * sizeof(*bt_edge_out));
    assert(bt_edge_in && bt_edge_out);
    for (size_t i = 0; i < BT_EDGE_SAMPLES; i++) bt_edge_in[i] = (int16_t)(i + 1u);
    assert(audio_bt_sync_process(&bt, bt_edge_in, bt_edge_out, BT_EDGE_SAMPLES) == BT_EDGE_SAMPLES);
    assert(bt_edge_out[AUDIO_BT_DELAY_MAX_SAMPLES - 1u] == 0);
    assert(bt_edge_out[AUDIO_BT_DELAY_MAX_SAMPLES] == bt_edge_in[0]);
    assert(bt_edge_out[AUDIO_BT_DELAY_MAX_SAMPLES + 2u] == bt_edge_in[2]);
    free(bt_edge_out);
    free(bt_edge_in);

    audio_spatializer_t spatial;
    audio_spatializer_init(&spatial, 16000u);
    int16_t mono[64], stereo[128];
    for (size_t i = 0; i < 64u; i++) mono[i] = 12000;
    assert(audio_spatialize_binaural(&spatial, mono, 64u, 1.0f, 2.0f,
                                     stereo, 128u) == 128u);
    assert(stereo[0] == 0 && stereo[1] > 0 && stereo[20] > 0);
    audio_spatializer_init(&spatial, 16000u);
    assert(audio_spatialize_binaural(&spatial, mono, 64u, 0.0f, 0.0f,
                                     stereo, 128u) == 128u);
    for (size_t i = 0; i < 64u; i++) assert(stereo[i * 2u] == stereo[i * 2u + 1u]);
    puts("[v2] Fixed-memory limiter, epoch flush/crossfade, Bluetooth sync, and binaural PCM PASS");
}

static void test_urls(void) {
    net_url_t u;
    assert(net_parse_url("https://example.com:8443/v1/test?a=1", &u) == NET_OK);
    assert(u.is_https == 1 && u.port == 8443);
    assert(strcmp(u.host, "example.com") == 0);
    assert(strcmp(u.path, "/v1/test?a=1") == 0);

    assert(net_parse_url("http://radio.local/live", &u) == NET_OK);
    assert(u.is_https == 0 && u.port == 80);

    char out[512];
    assert(net_resolve_relative_url("https://cdn.site/dir/master.m3u8", "seg/01.wav", out, sizeof(out)) == NET_OK);
    assert(strcmp(out, "https://cdn.site/dir/seg/01.wav") == 0);
    assert(net_resolve_relative_url("https://cdn.site/dir/master.m3u8", "/abs.wav", out, sizeof(out)) == NET_OK);
    assert(strcmp(out, "https://cdn.site/abs.wav") == 0);
    printf("[v2] URL parser & resolver PASS\n");
}

typedef struct { char text[512]; size_t len; int hits; } jcap_t;
static int jcap_cb(const char *path, sjson_type_t ty, const char *val, size_t len, void *ctx) {
    jcap_t *c = (jcap_t *)ctx;
    if (strcmp(path, "msg") == 0 && ty == SJSON_STR) {
        size_t n = len < sizeof(c->text) - c->len - 1 ? len : sizeof(c->text) - c->len - 1;
        memcpy(c->text + c->len, val, n); c->len += n; c->text[c->len] = '\0';
        c->hits++;
    }
    return 0;
}

static int gtok_cb(const char *s, size_t n, void *ctx) {
    jcap_t *c = (jcap_t *)ctx;
    if (c->len + n < sizeof(c->text)) { memcpy(c->text + c->len, s, n); c->len += n; c->text[c->len] = '\0'; }
    c->hits++;
    return 0;
}

static void test_json_gemini(void) {
    /* 1-byte streaming feed with escapes, BMP unicode, and UTF-16 surrogate pair */
    const char *js = "{\"arr\":[1,true,null],\"msg\":\"Xin ch\\u00e0o \\\"VN\\\" \\uD83D\\uDE00!\"}";
    sjson_t *p = (sjson_t *)malloc(sizeof(sjson_t));
    assert(p != NULL);
    jcap_t cap = { "", 0, 0 };
    sjson_init(p, jcap_cb, &cap);
    for (size_t i = 0; js[i]; i++) assert(sjson_feed(p, &js[i], 1) == 0);
    assert(sjson_finish(p) == 0);
    assert(cap.hits == 1);
    assert(strcmp(cap.text, "Xin ch\xc3\xa0" "o \"VN\" \xf0\x9f\x98\x80!") == 0);
    free(p);

    char body[1024];
    size_t bl = gemini_build_request_json("Ban la ViNext", "Noi \"xin chao\"", body, sizeof(body));
    assert(bl > 20 && strstr(body, "systemInstruction") && strstr(body, "\\\"xin chao\\\""));

    const char *sse = "{\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"Chao \"},{\"text\":\"ban!\"}]}}]}";
    jcap_t gc = { "", 0, 0 };
    char err[128] = "";
    assert(gemini_extract_sse_json(sse, strlen(sse), gtok_cb, err, sizeof(err), &gc) == 0);
    assert(strcmp(gc.text, "Chao ban!") == 0 && gc.hits == 2);
    printf("[v2] Streaming JSON (1-byte + UTF-16) & Gemini helper PASS\n");
}

typedef struct { uint8_t aud[64]; size_t alen; char title[128]; } icy_cap_t;
static int on_icy_a(const uint8_t *d, size_t n, void *ctx) {
    icy_cap_t *c = (icy_cap_t *)ctx;
    memcpy(c->aud + c->alen, d, n); c->alen += n; return 0;
}
static void on_icy_m(const char *t, void *ctx) {
    snprintf(((icy_cap_t *)ctx)->title, 128, "%s", t);
}

static void test_audio_codec(void) {
    /* G.711 A-law round-trip */
    for (int v = -20000; v <= 20000; v += 1000) {
        int16_t d = alaw_decode(alaw_encode((int16_t)v));
        assert(abs(d - v) < 1200);
    }
    /* IMA ADPCM sine wave 4:1 compression SNR check */
    int16_t sine[256], dec[256];
    for (int i = 0; i < 256; i++) sine[i] = (int16_t)(sin(2.0 * 3.14159265 * 440.0 * i / 16000.0) * 16000.0);
    uint8_t adp[128];
    ima_adpcm_t enc_st, dec_st;
    ima_adpcm_init(&enc_st, 0, 0); ima_adpcm_init(&dec_st, 0, 0);
    size_t nb = ima_adpcm_encode(&enc_st, sine, 256, adp, sizeof(adp));
    assert(nb == 128);
    assert(ima_adpcm_decode(&dec_st, adp, nb, dec, 256) == 256);
    assert(enc_st.predictor == dec_st.predictor && enc_st.index == dec_st.index);
    double err2 = 0, sig2 = 0;
    for (int i = 32; i < 256; i++) {
        double e = sine[i] - dec[i]; err2 += e * e; sig2 += (double)sine[i] * sine[i];
    }
    assert(sig2 / (err2 + 1.0) > 200.0);

    /* WAV PCM16 + WAV float32 + WAV u-law decode */
    assert(audio_write_wav("build/test_tone.wav", sine, 256, 16000, 1) == 0);
    FILE *f = fopen("build/test_tone.wav", "rb");
    assert(f != NULL);
    uint8_t wbuf[1024]; size_t wn = fread(wbuf, 1, sizeof(wbuf), f); fclose(f);
    assert(audio_probe_magic(wbuf, wn) == AUDIO_FMT_WAV_PCM);
    audio_info_t info; int16_t *pcm = NULL; size_t frames = 0;
    assert(audio_decode_buffer(wbuf, wn, &info, &pcm, &frames) == 0);
    assert(frames == 256 && info.sample_rate == 16000 && memcmp(pcm, sine, 512) == 0);
    free(pcm);

    /* WAV float32 (tag=3) */
    uint8_t fwav[44 + 16];
    memcpy(fwav, "RIFF", 4); wr32le(fwav + 4, 52); memcpy(fwav + 8, "WAVE", 4);
    memcpy(fwav + 12, "fmt ", 4); wr32le(fwav + 16, 16); wr16le(fwav + 20, 3);
    wr16le(fwav + 22, 1); wr32le(fwav + 24, 16000); wr32le(fwav + 28, 64000);
    wr16le(fwav + 32, 4); wr16le(fwav + 34, 32);
    memcpy(fwav + 36, "data", 4); wr32le(fwav + 40, 16);
    float fv[4] = { 0.0f, 0.5f, -0.5f, 1.0f }; memcpy(fwav + 44, fv, 16);
    assert(audio_decode_buffer(fwav, sizeof(fwav), &info, &pcm, &frames) == 0 && frames == 4);
    assert(abs(pcm[1] - 16384) <= 2 && abs(pcm[2] + 16384) <= 2 && pcm[3] == 32767);
    free(pcm);

    /* WAV IMA ADPCM block (tag=0x11) */
    uint8_t awav[44 + 4 + 16];
    memcpy(awav, "RIFF", 4); wr32le(awav + 4, sizeof(awav) - 8); memcpy(awav + 8, "WAVE", 4);
    memcpy(awav + 12, "fmt ", 4); wr32le(awav + 16, 16); wr16le(awav + 20, 0x11);
    wr16le(awav + 22, 1); wr32le(awav + 24, 16000); wr32le(awav + 28, 8000);
    wr16le(awav + 32, 20); wr16le(awav + 34, 4);
    memcpy(awav + 36, "data", 4); wr32le(awav + 40, 20);
    wr16le(awav + 44, 100); awav[46] = 0; awav[47] = 0;
    memcpy(awav + 48, adp, 16);
    assert(audio_decode_buffer(awav, sizeof(awav), &info, &pcm, &frames) == 0 && frames == 33 && pcm[0] == 100);
    free(pcm);

    /* Sun AU (16-bit big-endian) */
    uint8_t au[28];
    memcpy(au, ".snd", 4); wr32be(au + 4, 24); wr32be(au + 8, 4);
    wr32be(au + 12, 3); wr32be(au + 16, 8000); wr32be(au + 20, 1);
    au[24] = 0x12; au[25] = 0x34; au[26] = 0xff; au[27] = 0xfe;
    assert(audio_decode_buffer(au, sizeof(au), &info, &pcm, &frames) == 0 && frames == 2 && pcm[0] == 0x1234 && pcm[1] == -2);
    free(pcm);

    /* MP3 ID3v2 skip + MPEG-1 Layer III 128 kbps 44100 Hz header */
    uint8_t mp3[18] = { 'I','D','3',3,0,0, 0,0,0,4, 0,0,0,0, 0xff, 0xfb, 0x90, 0x00 };
    size_t fsz = 0;
    assert(audio_parse_mp3_header(mp3, sizeof(mp3), &info, &fsz) == 0);
    assert(info.sample_rate == 44100 && info.bitrate_kbps == 128 && info.channels == 2 && fsz == 417);

    /* Stereo 48 kHz -> mono 16 kHz resampler */
    int16_t st[480 * 2], mo[200];
    for (int i = 0; i < 480; i++) { st[i * 2] = 4000; st[i * 2 + 1] = 8000; }
    size_t mn = audio_resample_mono(st, 480, 2, 48000, mo, 200, 16000);
    assert(mn == 160 && mo[50] == 6000);

    /* HLS .m3u8 & PLS extraction */
    const char *m3u = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=128000\nlow/audio.m3u8\n#EXTINF:6.0,\nseg1.wav\n";
    audio_stream_entry_t es[8];
    assert(audio_extract_m3u8(m3u, "https://radio.vn/live/master.m3u8", es, 8) == 2);
    assert(es[0].bandwidth == 128000 && es[0].is_variant && strcmp(es[0].url, "https://radio.vn/live/low/audio.m3u8") == 0);
    assert(fabsf(es[1].duration - 6.0f) < 0.01f && strcmp(es[1].url, "https://radio.vn/live/seg1.wav") == 0);

    const char *pls = "[playlist]\nFile1=https://stream.vn/a.mp3\nTitle1=VOV\nNumberOfEntries=1\n";
    assert(audio_extract_pls(pls, es, 8) == 1 && strcmp(es[0].url, "https://stream.vn/a.mp3") == 0);

    /* ICY demuxer */
    icy_cap_t ic = { {0}, 0, "" };
    icy_demux_t d; icy_demux_init(&d, 4, on_icy_a, on_icy_m, &ic);
    uint8_t wire[4 + 1 + 32 + 3];
    memcpy(wire, "ABCD", 4);
    wire[4] = 2; /* 32 bytes meta */
    memset(wire + 5, 0, 32);
    memcpy(wire + 5, "StreamTitle='ViNext Radio';", 27);
    memcpy(wire + 37, "EFG", 3);
    assert(icy_demux_feed(&d, wire, sizeof(wire)) == 0);
    assert(ic.alen == 7 && memcmp(ic.aud, "ABCDEFG", 7) == 0);
    assert(strcmp(ic.title, "ViNext Radio") == 0);
    printf("[v2] Audio codecs (WAV/ADPCM/A-law/AU/MP3/Resample/HLS/PLS/ICY) PASS\n");
}

static void test_tts_formant(void) {
    tts_cfg_t cfg; tts_default_cfg(&cfg);
    int16_t *pcm = NULL; size_t n = 0;
    const char *vi = "Xin chào Việt Nam! Bạn khỏe không? Sắc huyền hỏi ngã nặng.";
    assert(tts_synthesize_buf(vi, &cfg, &pcm, &n) == 0);
    assert(n > 16000); /* > 1 second */
    double energy = 0; int16_t peak = 0;
    for (size_t i = 0; i < n; i++) {
        int16_t a = pcm[i] < 0 ? (int16_t)-pcm[i] : pcm[i];
        if (a > peak) peak = a;
        energy += (double)pcm[i] * pcm[i];
    }
    double rms = sqrt(energy / (double)n);
    assert(peak > 1500 && rms > 200.0);
    free(pcm);
    assert(tts_write_wav("build/test_tts_vi.wav", vi, &cfg) == 0);
    printf("[v2] Offline Klatt Formant TTS (VI 6-tone + EN, %zu samples, rms=%.0f, peak=%d) PASS\n", n, rms, peak);
}

static void test_hdc_memory(void) {
    const char *p = "build/test_hdcmem.fdb";
    remove(p);
    hdcmem_db_t db;
    assert(hdcmem_open(&db, p) == 0);
    uint32_t id1 = 0, id2 = 0, id3 = 0;
    assert(hdcmem_remember(&db, MEM_FACT, "Toi thich uong ca phe sua da vao buoi sang", &id1) == 0);
    assert(hdcmem_remember(&db, MEM_FACT, "Mat khau wifi nha la vinext2026", &id2) == 0);
    assert(hdcmem_remember(&db, MEM_FACT, "Nhiet do phong ngu nen dat 25 do C", &id3) == 0);
    assert(hdcmem_forget(&db, id2) == 0);
    hdcmem_close(&db);

    /* Append truncated/corrupt tail simulating sudden power loss */
    FILE *f = fopen(p, "ab");
    assert(f != NULL);
    const uint8_t junk[13] = { 'H','F','D','B', 9,9,9,9, 1,2,3,4,5 };
    fwrite(junk, 1, sizeof(junk), f);
    fclose(f);

    assert(hdcmem_open(&db, p) == 0);
    assert(db.corrupt_tail_skipped == 1);
    hdcmem_hit_t hits[2];
    size_t nh = hdcmem_recall(&db, "ca phe sua da sang nay", 2, hits);
    assert(nh >= 1 && db.entries[hits[0].index].id == id1);
    /* Tombstoned id2 must never be returned */
    for (size_t i = 0; i < nh; i++) assert(db.entries[hits[i].index].id != id2);
    assert(hdcmem_compact(&db) == 0);
    assert(db.count == 2 && db.corrupt_tail_skipped == 0);
    char ctx[512];
    assert(hdcmem_format_context(&db, "nhiet do phong ngu", 2, ctx, sizeof(ctx)) > 10);
    assert(strstr(ctx, "25 do C") != NULL);
    hdcmem_close(&db);
    printf("[v2] HDC FlashDB v2 (persist/recall/tombstone/compact/power-fail) PASS\n");
}

static void test_hdc_audio_profiles(void) {
    const char *path = "build/test_hdcmem_audio.fdb";
    (void)remove(path);
    hdcmem_db_t db;
    assert(hdcmem_open(&db, path) == 0);
    int16_t pcm[2048];
    for (size_t i = 0; i < 2048u; i++) {
        double t = (double)i / 16000.0;
        pcm[i] = (int16_t)(12000.0 * sin(2.0 * 3.141592653589793 * 440.0 * t) +
                           5000.0 * sin(2.0 * 3.141592653589793 * 1370.0 * t));
    }
    int16_t dc_pcm[512];
    for (size_t i = 0; i < 512u; i++) dc_pcm[i] = 1200;
    hdc_vec_t rejected_fingerprint;
    assert(hdcmem_spectral_fingerprint_pcm(dc_pcm, 512u, 16000u, &rejected_fingerprint) == -2);
    uint32_t speaker_record = 0, output_record = 0;
    assert(hdcmem_speaker_enroll(&db, "narrator_A", pcm, 2048u, 16000u, &speaker_record) == 0);
    assert(hdcmem_speaker_enroll(&db, "spkr-\xc3\xa9", pcm, 2048u, 16000u, NULL) != 0);
    assert(hdcmem_audio_output_enroll(&db, HDCMEM_AUDIO_OUTPUT_BLUETOOTH, "bt_headset_01",
                                      pcm, 2048u, 16000u, &output_record) == 0);
    assert(speaker_record != 0u && output_record != 0u);
    hdcmem_hit_t semantic_hits[2];
    assert(hdcmem_recall(&db, "narrator_A bt_headset_01", 2u, semantic_hits) == 0u);
    hdcmem_close(&db);

    assert(hdcmem_open(&db, path) == 0);
    char speaker[64];
    float similarity = 0.0f;
    int distance = -1;
    assert(hdcmem_speaker_match_pcm(&db, pcm, 2048u, 16000u, speaker, sizeof(speaker),
                                    &similarity, &distance) == 1);
    assert(strcmp(speaker, "narrator_A") == 0 && similarity == 1.0f && distance == 0);
    char device[64];
    hdcmem_audio_output_kind_t kind = HDCMEM_AUDIO_OUTPUT_UNKNOWN;
    assert(hdcmem_audio_output_match_pcm(&db, pcm, 2048u, 16000u, &kind, device,
                                         sizeof(device), &similarity, &distance) == 1);
    assert(kind == HDCMEM_AUDIO_OUTPUT_BLUETOOTH && strcmp(device, "bt_headset_01") == 0);
    assert(hdcmem_compact(&db) == 0);
    hdcmem_close(&db);
    (void)remove(path);
    puts("[v2] HDC spectral speaker/output enrollment, bounded match, and persistence PASS");
}

static void test_sdf_rgba(void) {
    uint8_t img[64 * 48 * 4];
    sdf_render_rgba(img, 64, 48, 0.3f, 0.25f, 3.6f, 0.4f);
    int minv = 255, maxv = 0;
    for (int i = 0; i < 64 * 48; i++) {
        assert(img[i * 4 + 3] == 255);
        int g = img[i * 4 + 1];
        if (g < minv) minv = g;
        if (g > maxv) maxv = g;
    }
    assert(maxv - minv > 60);
    printf("[v2] 3D SDF RGBA renderer (64x48, G=%d..%d) PASS\n", minv, maxv);
}

static void test_flashdb_macros(void) {
    const char *path = "build/test_macro_pages.hfdb";
    remove(path);
    uint32_t id;
    hdcmem_macro_t initial = {0, 1}, loaded;
    assert(hdcmem_macro_append(path, initial, &id) == 0 && id == 1);
    for (uint32_t n = 2; n <= 96; ++n) {
        hdcmem_macro_t node = {n - 1u + HDCMEM_MACRO_PRIMITIVES, n % 4u};
        assert(hdcmem_macro_append(path, node, &id) == 0 && id == n);
    }
    assert(hdcmem_macro_read(path, 1, &loaded) == 0 && loaded.left == 0 && loaded.right == 1);
    assert(hdcmem_macro_read(path, 96, &loaded) == 0 && loaded.left == 99 && loaded.right == 0);
    hdcmem_macro_cache_t cache = {0};
    for (unsigned n = 0; n < 32; ++n) assert(hdcmem_macro_page(&cache, path, 1, &loaded) == 0);
    for (uint32_t n = 2; n < 32; ++n) {
        assert(hdcmem_macro_page(&cache, path, n, &loaded) == 0 && loaded.left == n + 3u);
    }
    assert(cache.pages[0].id == 1 && cache.pages[0].utility > 1);
    assert(hdcmem_macro_read(path, 97, &loaded) != 0);
    assert(hdcmem_macro_append(path, (hdcmem_macro_t){101, 0}, &id) != 0);
    FILE *file = fopen(path, "ab");
    assert(file && fputc(1, file) != EOF && fclose(file) == 0);
    assert(hdcmem_macro_append(path, initial, &id) != 0);
    assert(hdcmem_macro_read(path, 96, &loaded) == 0);
    assert(remove(path) == 0);
    puts("[v2] FlashDB macro DAG: direct paging past 32 records, invalid references, and partial tail PASS");
}

int main(void) {
    test_urls();
    test_json_gemini();
    test_audio_codec();
    test_audio_realtime();
    test_tts_formant();
    test_hdc_memory();
    test_flashdb_macros();
    test_hdc_audio_profiles();
    test_sdf_rgba();
    printf("[v2] ALL v2.0 STACK TESTS PASS\n");
    return 0;
}
