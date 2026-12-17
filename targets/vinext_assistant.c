/*
 * build/vinext_assistant — Unified Voice, Memory & Gemini Streaming CLI (v2.0)
 * Connects: net_tls (TCP/TLS 1.2-1.3/HTTPS), json_gemini (SSE streaming),
 * audio_codec (WAV/ADPCM/u-law/A-law/AU/HLS/ICY), tts_formant (offline VI/EN),
 * and hdc_memory (2048-bit semantic FlashDB v2).
 */
#include "net_tls.h"
#include "json_gemini.h"
#include "audio_codec.h"
#include "tts_formant.h"
#include "../ai_train/hdc_memory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char  *buf;
    size_t len, cap;
    int    quiet;
} reply_buf_t;

static int on_token(const char *s, size_t n, void *ctx) {
    reply_buf_t *r = (reply_buf_t *)ctx;
    if (!r->quiet) { fwrite(s, 1, n, stdout); fflush(stdout); }
    if (r->len + n + 1 > r->cap) {
        size_t nc = r->cap ? r->cap * 2 : 4096;
        while (nc < r->len + n + 1) nc *= 2;
        char *nb = (char *)realloc(r->buf, nc);
        if (!nb) return -1;
        r->buf = nb; r->cap = nc;
    }
    memcpy(r->buf + r->len, s, n);
    r->len += n; r->buf[r->len] = '\0';
    return 0;
}

static void usage(void) {
    fprintf(stderr,
        "Usage: vinext_assistant <command> [options]\n"
        "  tts    --text <utf8> --out <file.wav> [--f0 138] [--speed 1.0]\n"
        "  decode --in <file> --out <out.wav> [--rate 16000]\n"
        "  memory --db <file.fdb> add <text> | search <query> | compact | list\n"
        "  chat   --prompt <utf8> [--api-key <k>] [--model gemini-2.5-flash]\n"
        "         [--base-url <url>] [--ca <pem>] [--db <file.fdb>] [--wav <out.wav>]\n"
        "         [--insecure]\n"
        "  status\n");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    const char *cmd = argv[1];

    if (strcmp(cmd, "status") == 0) {
        printf("{\"version\":\"2.0\",\"tls_available\":%s,\"native_codecs\":[\"wav\",\"adpcm\",\"ulaw\",\"alaw\",\"au\"],\"tts\":\"klatt-formant-vi-en\"}\n",
               net_tls_available() ? "true" : "false");
        return 0;
    }

    if (strcmp(cmd, "tts") == 0) {
        const char *text = NULL, *out = NULL;
        tts_cfg_t cfg; tts_default_cfg(&cfg);
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--text") == 0 && i + 1 < argc) text = argv[++i];
            else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out = argv[++i];
            else if (strcmp(argv[i], "--f0") == 0 && i + 1 < argc) cfg.base_f0_hz = strtof(argv[++i], NULL);
            else if (strcmp(argv[i], "--speed") == 0 && i + 1 < argc) cfg.speed = strtof(argv[++i], NULL);
        }
        if (!text || !out) { usage(); return 2; }
        if (tts_write_wav(out, text, &cfg) != 0) { fprintf(stderr, "tts failed\n"); return 1; }
        printf("[tts] wrote %s\n", out);
        return 0;
    }

    if (strcmp(cmd, "decode") == 0) {
        const char *in = NULL, *out = NULL;
        uint32_t rate = 16000;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--in") == 0 && i + 1 < argc) in = argv[++i];
            else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out = argv[++i];
            else if (strcmp(argv[i], "--rate") == 0 && i + 1 < argc) rate = (uint32_t)atoi(argv[++i]);
        }
        if (!in || !out) { usage(); return 2; }
        FILE *f = fopen(in, "rb");
        if (!f) { perror("open"); return 1; }
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > 64 * 1024 * 1024) { fclose(f); return 1; }
        uint8_t *raw = (uint8_t *)malloc((size_t)sz);
        if (!raw || fread(raw, 1, (size_t)sz, f) != (size_t)sz) { free(raw); fclose(f); return 1; }
        fclose(f);
        audio_info_t info; int16_t *pcm = NULL; size_t frames = 0;
        if (audio_decode_buffer(raw, (size_t)sz, &info, &pcm, &frames) != 0) {
            free(raw);
            if (audio_decode_with_ffmpeg(in, rate, &pcm, &frames, 0) != 0) {
                fprintf(stderr, "decode failed (unsupported format and ffmpeg unavailable)\n");
                return 1;
            }
            int rc = audio_write_wav(out, pcm, frames, rate, 1);
            free(pcm);
            return rc == 0 ? 0 : 1;
        }
        free(raw);
        if (info.sample_rate != rate || info.channels != 1) {
            size_t cap = (size_t)(((uint64_t)frames * rate + info.sample_rate) / info.sample_rate) + 16;
            int16_t *rs = (int16_t *)malloc(cap * sizeof(int16_t));
            size_t rn = rs ? audio_resample_mono(pcm, frames, info.channels, info.sample_rate, rs, cap, rate) : 0;
            free(pcm);
            int rc = rn ? audio_write_wav(out, rs, rn, rate, 1) : -1;
            free(rs);
            return rc == 0 ? 0 : 1;
        }
        int rc = audio_write_wav(out, pcm, frames, info.sample_rate, 1);
        free(pcm);
        return rc == 0 ? 0 : 1;
    }

    if (strcmp(cmd, "memory") == 0) {
        const char *db_path = "vinext_memory.fdb", *sub = NULL, *arg = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--db") == 0 && i + 1 < argc) db_path = argv[++i];
            else if (!sub) sub = argv[i];
            else if (!arg) arg = argv[i];
        }
        if (!sub) { usage(); return 2; }
        hdcmem_db_t db;
        if (hdcmem_open(&db, db_path) != 0) { fprintf(stderr, "cannot open db\n"); return 1; }
        if (strcmp(sub, "add") == 0 && arg) {
            uint32_t id = 0;
            hdcmem_remember(&db, MEM_FACT, arg, &id);
            printf("{\"ok\":true,\"id\":%u}\n", id);
        } else if (strcmp(sub, "search") == 0 && arg) {
            hdcmem_hit_t hits[5];
            size_t n = hdcmem_recall(&db, arg, 5, hits);
            for (size_t i = 0; i < n; i++) {
                printf("[%u] sim=%.3f dist=%d %s\n",
                       db.entries[hits[i].index].id, hits[i].similarity,
                       hits[i].hamming_dist, db.entries[hits[i].index].text);
            }
        } else if (strcmp(sub, "compact") == 0) {
            hdcmem_compact(&db);
            printf("{\"ok\":true,\"count\":%zu}\n", db.count);
        } else if (strcmp(sub, "list") == 0) {
            for (size_t i = 0; i < db.count; i++) {
                if (!db.entries[i].deleted) printf("[%u] %s\n", db.entries[i].id, db.entries[i].text);
            }
        }
        hdcmem_close(&db);
        return 0;
    }

    if (strcmp(cmd, "chat") == 0) {
        gemini_req_t greq; memset(&greq, 0, sizeof(greq));
        greq.api_key = getenv("GEMINI_API_KEY");
        greq.model = "gemini-2.5-flash";
        const char *db_path = NULL, *wav_out = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--prompt") == 0 && i + 1 < argc) greq.prompt = argv[++i];
            else if (strcmp(argv[i], "--api-key") == 0 && i + 1 < argc) greq.api_key = argv[++i];
            else if (strcmp(argv[i], "--model") == 0 && i + 1 < argc) greq.model = argv[++i];
            else if (strcmp(argv[i], "--base-url") == 0 && i + 1 < argc) greq.base_url = argv[++i];
            else if (strcmp(argv[i], "--ca") == 0 && i + 1 < argc) greq.ca_file = argv[++i];
            else if (strcmp(argv[i], "--db") == 0 && i + 1 < argc) db_path = argv[++i];
            else if (strcmp(argv[i], "--wav") == 0 && i + 1 < argc) wav_out = argv[++i];
            else if (strcmp(argv[i], "--insecure") == 0) greq.insecure_skip_verify = 1;
        }
        if (!greq.prompt) { usage(); return 2; }
        hdcmem_db_t db; int has_db = 0;
        char ctx_buf[2048] = "";
        if (db_path && hdcmem_open(&db, db_path) == 0) {
            has_db = 1;
            hdcmem_format_context(&db, greq.prompt, 3, ctx_buf, sizeof(ctx_buf));
            if (ctx_buf[0]) greq.system_instruction = ctx_buf;
        }
        reply_buf_t rb = { NULL, 0, 0, 0 };
        gemini_resp_t gresp;
        int rc = gemini_stream_chat(&greq, &gresp, on_token, &rb);
        if (rb.len > 0) { fputc('\n', stdout); fflush(stdout); }
        if (rc != NET_OK) {
            fprintf(stderr, "gemini error rc=%d http=%d msg=%s\n", rc, gresp.http_status, gresp.error_msg);
            free(rb.buf); if (has_db) hdcmem_close(&db);
            return 1;
        }
        if (wav_out && rb.buf && rb.len > 0) {
            tts_cfg_t tc; tts_default_cfg(&tc);
            tts_write_wav(wav_out, rb.buf, &tc);
        }
        if (has_db) {
            char note[HDCMEM_MAX_TEXT];
            snprintf(note, sizeof(note), "User: %.200s | AI: %.240s", greq.prompt, rb.buf ? rb.buf : "");
            hdcmem_remember(&db, MEM_USER, note, NULL);
            hdcmem_close(&db);
        }
        fprintf(stderr, "[gemini] ok http=%d tls=%s chunks=%d chars=%zu\n",
                gresp.http_status, gresp.tls_version[0] ? gresp.tls_version : "plain",
                gresp.chunks_seen, gresp.total_chars);
        free(rb.buf);
        return 0;
    }

    usage();
    return 2;
}
