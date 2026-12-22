/*
 * build/vinext_assistant — Unified Voice, Memory, Gemini & Telemetry CLI (v3.1)
 * Connects: net_tls (TCP/TLS 1.2-1.3/HTTPS), json_gemini (SSE streaming),
 * audio_codec (WAV/ADPCM/u-law/A-law/AU/HLS/ICY), tts_formant (offline VI/EN),
 * hdc_memory (2048-bit semantic FlashDB v2), and crash_telemetry (opt-in only).
 */
#include "net_tls.h"
#include "json_gemini.h"
#include "audio_codec.h"
#include "tts_formant.h"
#include "../ai_train/hdc_memory.h"
#include "../security/crash_telemetry.h"
#include <signal.h>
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
        "  telemetry-report --opt-in [--in-snap <file>] [--component <c>] [--detail <m>]\n"
        "         [--out <issue.json>] [--send --repo <owner/repo>] [--api-base <url>]\n"
        "         [--token <gh_token>] [--ca <pem>] [--insecure]\n"
        "  telemetry-demo-crash --opt-in --snap <file>  (test async-signal-safe dump)\n"
        "  status\n");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    const char *cmd = argv[1];

    if (strcmp(cmd, "status") == 0) {
        printf("{\"version\":\"9.0.0\",\"tls_available\":%s,\"telemetry_default\":\"off\",\"native_codecs\":[\"wav\",\"adpcm\",\"ulaw\",\"alaw\",\"au\"],\"tts\":\"klatt-formant-vi-en\"}\n",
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

    if (strcmp(cmd, "telemetry-demo-crash") == 0) {
        int opt_in = 0;
        const char *snap_path = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--opt-in") == 0) opt_in = 1;
            else if (strcmp(argv[i], "--snap") == 0 && i + 1 < argc) snap_path = argv[++i];
        }
        if (!opt_in) { fprintf(stderr, "[telemetry] refused: --opt-in is required\n"); return 2; }
        if (!snap_path) { usage(); return 2; }
        static tt_dbg_t dbg;
        tt_init(&dbg);
        tt_exec_set(&dbg, 0, 1024, "ring_cap");
        tt_exec_set(&dbg, 1, 0, "state_init");
        tt_exec_set(&dbg, 2, 42, "load /home/alice/secret.txt");
        tt_exec_set(&dbg, 1, -1, "err token=ghp_SecretToken999");
        if (ct_install_handlers(opt_in, snap_path, "vinext_assistant", &dbg) != CT_OK) return 1;
        raise(SIGABRT);
        return 1;
    }

    if (strcmp(cmd, "telemetry-report") == 0) {
        int opt_in = 0, do_send = 0, insecure = 0;
        const char *in_snap = NULL, *comp = "vinext_assistant", *detail = "manual report";
        const char *out_json = NULL, *repo = NULL, *api_base = "https://api.github.com";
        const char *token = NULL, *ca_file = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--opt-in") == 0) opt_in = 1;
            else if (strcmp(argv[i], "--send") == 0) do_send = 1;
            else if (strcmp(argv[i], "--insecure") == 0) insecure = 1;
            else if (strcmp(argv[i], "--in-snap") == 0 && i + 1 < argc) in_snap = argv[++i];
            else if (strcmp(argv[i], "--component") == 0 && i + 1 < argc) comp = argv[++i];
            else if (strcmp(argv[i], "--detail") == 0 && i + 1 < argc) detail = argv[++i];
            else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_json = argv[++i];
            else if (strcmp(argv[i], "--repo") == 0 && i + 1 < argc) repo = argv[++i];
            else if (strcmp(argv[i], "--api-base") == 0 && i + 1 < argc) api_base = argv[++i];
            else if (strcmp(argv[i], "--token") == 0 && i + 1 < argc) token = argv[++i];
            else if (strcmp(argv[i], "--ca") == 0 && i + 1 < argc) ca_file = argv[++i];
        }
        if (!opt_in) {
            fprintf(stderr, "[telemetry] disabled: pass --opt-in to package or send crash telemetry\n");
            return 2;
        }
        ct_snapshot_t snap;
        memset(&snap, 0, sizeof(snap));
        if (in_snap) {
            if (ct_load_snapshot(in_snap, &snap) != CT_OK) {
                fprintf(stderr, "[telemetry] failed to load snapshot: %s\n", in_snap);
                return 1;
            }
        } else {
            snap.magic = CT_SNAP_MAGIC; snap.version = CT_SNAP_VERSION;
            snap.signum = 0; snap.exit_code = 1; snap.fault_var = 0;
            snprintf(snap.component, sizeof(snap.component), "%s", comp);
            snprintf(snap.detail, sizeof(snap.detail), "%s", detail);
            tt_init(&snap.trace);
            tt_exec_set(&snap.trace, 0, 1, "report_event");
        }
        char payload[16384];
        size_t plen = 0;
        if (ct_format_issue_json(opt_in, &snap, payload, sizeof(payload), &plen) != CT_OK) {
            fprintf(stderr, "[telemetry] format failed\n");
            return 1;
        }
        if (out_json) {
            FILE *f = fopen(out_json, "wb");
            if (!f || fwrite(payload, 1, plen, f) != plen) {
                if (f) fclose(f);
                fprintf(stderr, "[telemetry] failed writing %s\n", out_json);
                return 1;
            }
            fclose(f);
            fprintf(stderr, "[telemetry] wrote anonymized issue payload (%zu B) -> %s\n", plen, out_json);
        } else {
            fwrite(payload, 1, plen, stdout);
            fputc('\n', stdout);
        }
        if (do_send) {
            if (!token) token = getenv("GH_TOKEN");
            if (!token) token = getenv("GITHUB_TOKEN");
            if (!repo) repo = getenv("VINEXT_CRASH_REPO");
            if (!repo || !repo[0]) repo = "BachDaThan/ViNext";
            if (!token || !token[0]) {
                fprintf(stderr, "[telemetry] --send skipped gracefully: GH_TOKEN / GITHUB_TOKEN not set\n");
                return 0;
            }
            char url[512], auth[320];
            snprintf(url, sizeof(url), "%s/repos/%s/issues", api_base, repo);
            snprintf(auth, sizeof(auth), "Bearer %.280s", token);
            net_header_t hdrs[3] = {
                { "Authorization", auth },
                { "Accept", "application/vnd.github+json" },
                { "User-Agent", "ViNext-Telemetry-3.1" }
            };
            net_http_req_t req;
            memset(&req, 0, sizeof(req));
            req.method = "POST"; req.url = url;
            req.headers = hdrs; req.header_count = 3;
            req.body = (const uint8_t *)payload; req.body_len = plen;
            req.content_type = "application/json";
            req.ca_file = ca_file; req.insecure_skip_verify = insecure;
            req.timeout_ms = 10000;
            net_http_resp_t resp;
            uint8_t rbuf[4096]; size_t rlen = 0;
            int rc = net_http_fetch(&req, &resp, rbuf, sizeof(rbuf) - 1, &rlen);
            if (rc != NET_OK || resp.status_code < 200 || resp.status_code >= 300) {
                fprintf(stderr, "[telemetry] upload failed rc=%d http=%d\n", rc, resp.status_code);
                return 1;
            }
            fprintf(stderr, "[telemetry] uploaded ok http=%d repo=%s\n", resp.status_code, repo);
        }
        return 0;
    }

    usage();
    return 2;
}
