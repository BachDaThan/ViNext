/*
 * ViNext v2.0 — Phicomm R1 (Rockchip RK3229 / Linux ARM & x86-64) Smart Speaker Daemon
 * Complete standalone daemon: embedded HTTP/1.1 Wi-Fi & Gemini API portal,
 * HDC FlashDB v2 memory, Gemini SSE streaming over TLS 1.2/1.3, offline
 * Vietnamese/English Formant TTS, ALSA/WAV playback, and optional LED/GPIO hooks.
 */
#define _POSIX_C_SOURCE 200809L
#include "../portal_html.h"
#include "r1_config.h"
#include "r1_audio.h"
#include "../../json_gemini.h"
#include "../../net_tls.h"
#include "../../../ai_train/hdc_memory.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop = 0;
static void on_sig(int s) { (void)s; g_stop = 1; }

typedef struct {
    r1_cfg_t    cfg;
    char        cfg_path[512];
    char        wpa_path[512];
    hdcmem_db_t db;
    r1_audio_t  audio;
    char        led_path[256];
} app_t;

static void set_led(const app_t *app, int on) {
    if (!app->led_path[0]) return;
    FILE *f = fopen(app->led_path, "wb");
    if (f) { fprintf(f, "%d\n", on ? 255 : 0); fclose(f); }
}

static size_t active_memories(const hdcmem_db_t *db) {
    size_t c = 0;
    for (size_t i = 0; i < db->count; i++) if (!db->entries[i].deleted) c++;
    return c;
}

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    size_t n = src ? strlen(src) : 0;
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void send_http(int fd, int code, const char *status, const char *ctype, const char *body, size_t blen) {
    char hdr[512];
    int n = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
        code, status, ctype, blen);
    if (n > 0) (void)send(fd, hdr, (size_t)n, MSG_NOSIGNAL);
    size_t sent = 0;
    while (sent < blen) {
        ssize_t r = send(fd, body + sent, blen - sent, MSG_NOSIGNAL);
        if (r <= 0) break;
        sent += (size_t)r;
    }
}

typedef struct {
    const char *key;
    char       *out;
    size_t      cap;
    int         found;
} jget_t;

static int jget_cb(const char *path, sjson_type_t ty, const char *val, size_t len, void *ctx) {
    (void)ty;
    jget_t *j = (jget_t *)ctx;
    if (strcmp(path, j->key) == 0 && !j->found) {
        size_t n = len < j->cap - 1 ? len : j->cap - 1;
        memcpy(j->out, val, n); j->out[n] = '\0';
        j->found = 1;
    }
    return 0;
}

static int json_get_field(const char *json, size_t len, const char *key, char *out, size_t cap) {
    sjson_t *p = (sjson_t *)malloc(sizeof(sjson_t));
    if (!p) return 0;
    out[0] = '\0';
    jget_t j = { key, out, cap, 0 };
    sjson_init(p, jget_cb, &j);
    sjson_feed(p, json, len);
    sjson_finish(p);
    free(p);
    return j.found;
}

typedef struct { char *buf; size_t len, cap; } strb_t;
static int collect_tok(const char *s, size_t n, void *ctx) {
    strb_t *b = (strb_t *)ctx;
    if (b->len + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 2048;
        while (nc < b->len + n + 1) nc *= 2;
        char *nb = (char *)realloc(b->buf, nc);
        if (!nb) return -1;
        b->buf = nb; b->cap = nc;
    }
    memcpy(b->buf + b->len, s, n);
    b->len += n; b->buf[b->len] = '\0';
    return 0;
}

static void handle_client(app_t *app, int fd) {
    struct timeval tv = { 10, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    char *req = (char *)malloc(32768);
    if (!req) return;
    size_t rlen = 0, hdr_end = 0;
    long clen = 0;
    while (rlen < 32767) {
        ssize_t r = recv(fd, req + rlen, 32767 - rlen, 0);
        if (r <= 0) break;
        rlen += (size_t)r;
        req[rlen] = '\0';
        if (!hdr_end) {
            char *sep = strstr(req, "\r\n\r\n");
            if (sep) {
                hdr_end = (size_t)(sep - req) + 4;
                const char *cl = strstr(req, "Content-Length:");
                if (!cl) cl = strstr(req, "content-length:");
                if (cl && cl < sep) clen = strtol(cl + 15, NULL, 10);
                if (clen < 0) clen = 0;
            }
        }
        if (hdr_end && (long)(rlen - hdr_end) >= clen) break;
    }
    if (!hdr_end) { free(req); return; }
    char method[16] = "", path[256] = "";
    if (sscanf(req, "%15s %255s", method, path) != 2) { free(req); return; }
    const char *body = req + hdr_end;
    size_t blen = (rlen >= hdr_end) ? rlen - hdr_end : 0;

    if (strcmp(method, "GET") == 0 && strcmp(path, "/") == 0) {
        send_http(fd, 200, "OK", "text/html; charset=utf-8", VINEXT_PORTAL_HTML, strlen(VINEXT_PORTAL_HTML));
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/status") == 0) {
        char es[256], em[256], eb[512], resp[2048];
        sjson_escape(app->cfg.ssid, es, sizeof(es));
        sjson_escape(app->cfg.model, em, sizeof(em));
        sjson_escape(app->cfg.base_url, eb, sizeof(eb));
        int n = snprintf(resp, sizeof(resp),
            "{\"device\":\"Phicomm-R1\",\"version\":\"2.0\",\"ssid\":\"%s\","
            "\"has_wifi_pass\":%s,\"has_api_key\":%s,\"model\":\"%s\","
            "\"base_url\":\"%s\",\"tls_available\":%s,\"alsa_ready\":%s,"
            "\"tts_f0\":%.1f,\"tts_speed\":%.2f,\"memories\":%zu}",
            es, app->cfg.wifi_pass[0] ? "true" : "false",
            app->cfg.api_key[0] ? "true" : "false", em, eb,
            net_tls_available() ? "true" : "false",
            app->audio.alsa_ready ? "true" : "false",
            app->cfg.tts_f0, app->cfg.tts_speed, active_memories(&app->db));
        send_http(fd, 200, "OK", "application/json", resp, (size_t)n);
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/config") == 0) {
        char v[512];
        if (json_get_field(body, blen, "ssid", v, sizeof(v))) copy_str(app->cfg.ssid, sizeof(app->cfg.ssid), v);
        if (json_get_field(body, blen, "wifi_pass", v, sizeof(v)) && v[0]) copy_str(app->cfg.wifi_pass, sizeof(app->cfg.wifi_pass), v);
        if (json_get_field(body, blen, "api_key", v, sizeof(v)) && v[0]) copy_str(app->cfg.api_key, sizeof(app->cfg.api_key), v);
        if (json_get_field(body, blen, "model", v, sizeof(v)) && v[0]) copy_str(app->cfg.model, sizeof(app->cfg.model), v);
        if (json_get_field(body, blen, "base_url", v, sizeof(v))) copy_str(app->cfg.base_url, sizeof(app->cfg.base_url), v);
        if (json_get_field(body, blen, "tts_f0", v, sizeof(v))) { float f0 = strtof(v, NULL); if (f0 >= 60 && f0 <= 400) app->cfg.tts_f0 = f0; }
        if (json_get_field(body, blen, "tts_speed", v, sizeof(v))) { float sp = strtof(v, NULL); if (sp >= 0.4f && sp <= 2.5f) app->cfg.tts_speed = sp; }
        int ok = r1_cfg_save(&app->cfg, app->cfg_path) == 0;
        if (ok && app->wpa_path[0] && app->cfg.ssid[0]) r1_cfg_write_wpa(&app->cfg, app->wpa_path);
        const char *msg = ok ? "{\"ok\":true,\"saved\":true}" : "{\"ok\":false,\"error\":\"save_failed\"}";
        send_http(fd, ok ? 200 : 500, ok ? "OK" : "Error", "application/json", msg, strlen(msg));
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/tts") == 0) {
        char txt[1024];
        if (!json_get_field(body, blen, "text", txt, sizeof(txt)) || !txt[0]) {
            const char *e = "{\"ok\":false,\"error\":\"missing_text\"}";
            send_http(fd, 400, "Bad Request", "application/json", e, strlen(e));
        } else {
            size_t ns = 0;
            set_led(app, 1);
            int rc = r1_audio_speak(&app->audio, txt, app->cfg.tts_f0, app->cfg.tts_speed, &ns);
            set_led(app, 0);
            char resp[128];
            int n = snprintf(resp, sizeof(resp), "{\"ok\":%s,\"samples\":%zu}", rc == 0 ? "true" : "false", ns);
            send_http(fd, rc == 0 ? 200 : 500, rc == 0 ? "OK" : "Error", "application/json", resp, (size_t)n);
        }
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/memory") == 0) {
        char txt[512];
        if (!json_get_field(body, blen, "text", txt, sizeof(txt)) || !txt[0]) {
            const char *e = "{\"ok\":false,\"error\":\"missing_text\"}";
            send_http(fd, 400, "Bad Request", "application/json", e, strlen(e));
        } else {
            uint32_t id = 0;
            int rc = hdcmem_remember(&app->db, MEM_FACT, txt, &id);
            char resp[128];
            int n = snprintf(resp, sizeof(resp), "{\"ok\":%s,\"id\":%u,\"memories\":%zu}",
                             rc == 0 ? "true" : "false", id, active_memories(&app->db));
            send_http(fd, rc == 0 ? 200 : 500, rc == 0 ? "OK" : "Error", "application/json", resp, (size_t)n);
        }
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/play") == 0) {
        char url[1024];
        if (!json_get_field(body, blen, "url", url, sizeof(url)) || !url[0]) {
            const char *e = "{\"ok\":false,\"error\":\"missing_url\"}";
            send_http(fd, 400, "Bad Request", "application/json", e, strlen(e));
        } else {
            int rc = r1_audio_play_url(&app->audio, url, app->cfg.ca_file[0] ? app->cfg.ca_file : NULL, app->cfg.insecure_tls);
            const char *msg = rc == 0 ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"play_failed\"}";
            send_http(fd, rc == 0 ? 200 : 502, rc == 0 ? "OK" : "Bad Gateway", "application/json", msg, strlen(msg));
        }
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/ask") == 0) {
        char prompt[2048];
        if (!json_get_field(body, blen, "prompt", prompt, sizeof(prompt)) || !prompt[0]) {
            const char *e = "{\"ok\":false,\"error\":\"missing_prompt\"}";
            send_http(fd, 400, "Bad Request", "application/json", e, strlen(e));
        } else {
            char ctx_buf[2048] = "";
            hdcmem_format_context(&app->db, prompt, 3, ctx_buf, sizeof(ctx_buf));
            gemini_req_t greq; memset(&greq, 0, sizeof(greq));
            greq.api_key = app->cfg.api_key;
            greq.model = app->cfg.model;
            greq.base_url = app->cfg.base_url;
            greq.system_instruction = ctx_buf[0] ? ctx_buf : NULL;
            greq.prompt = prompt;
            greq.ca_file = app->cfg.ca_file[0] ? app->cfg.ca_file : NULL;
            greq.insecure_skip_verify = app->cfg.insecure_tls;

            strb_t rb = { NULL, 0, 0 };
            gemini_resp_t gresp;
            set_led(app, 1);
            int rc = gemini_stream_chat(&greq, &gresp, collect_tok, &rb);
            if (rc == NET_OK && rb.buf && rb.len > 0) {
                size_t ns = 0;
                r1_audio_speak(&app->audio, rb.buf, app->cfg.tts_f0, app->cfg.tts_speed, &ns);
                char note[HDCMEM_MAX_TEXT];
                snprintf(note, sizeof(note), "User: %.200s | AI: %.240s", prompt, rb.buf);
                hdcmem_remember(&app->db, MEM_USER, note, NULL);
                char *esc = (char *)malloc(rb.len * 2 + 64);
                char *resp = (char *)malloc(rb.len * 2 + 512);
                if (esc && resp) {
                    sjson_escape(rb.buf, esc, rb.len * 2 + 64);
                    int n = snprintf(resp, rb.len * 2 + 512,
                        "{\"ok\":true,\"reply\":\"%s\",\"tls\":\"%s\",\"chunks\":%d,\"tts_samples\":%zu}",
                        esc, gresp.tls_version, gresp.chunks_seen, ns);
                    send_http(fd, 200, "OK", "application/json", resp, (size_t)n);
                }
                free(esc); free(resp);
            } else {
                char ee[512], resp[1024];
                sjson_escape(gresp.error_msg[0] ? gresp.error_msg : "upstream_failed", ee, sizeof(ee));
                int n = snprintf(resp, sizeof(resp), "{\"ok\":false,\"rc\":%d,\"http\":%d,\"error\":\"%s\"}",
                                 rc, gresp.http_status, ee);
                send_http(fd, 502, "Bad Gateway", "application/json", resp, (size_t)n);
            }
            set_led(app, 0);
            free(rb.buf);
        }
    } else {
        const char *nf = "{\"error\":\"not_found\"}";
        send_http(fd, 404, "Not Found", "application/json", nf, strlen(nf));
    }
    free(req);
}

int main(int argc, char **argv) {
    app_t app;
    memset(&app, 0, sizeof(app));
    const char *bind_ip = "0.0.0.0";
    int port = 8080;
    const char *alsa_dev = "default";
    const char *audio_out = NULL;
    const char *db_path = "/var/lib/vinext/memory.fdb";
    snprintf(app.cfg_path, sizeof(app.cfg_path), "/etc/vinext/config.env");

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--bind") == 0 && i + 1 < argc) bind_ip = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = atoi(argv[++i]);
        else if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) snprintf(app.cfg_path, sizeof(app.cfg_path), "%s", argv[++i]);
        else if (strcmp(argv[i], "--wpa") == 0 && i + 1 < argc) snprintf(app.wpa_path, sizeof(app.wpa_path), "%s", argv[++i]);
        else if (strcmp(argv[i], "--db") == 0 && i + 1 < argc) db_path = argv[++i];
        else if (strcmp(argv[i], "--alsa") == 0 && i + 1 < argc) alsa_dev = argv[++i];
        else if (strcmp(argv[i], "--audio-out") == 0 && i + 1 < argc) audio_out = argv[++i];
        else if (strcmp(argv[i], "--ca") == 0 && i + 1 < argc) snprintf(app.cfg.ca_file, sizeof(app.cfg.ca_file), "%s", argv[++i]);
        else if (strcmp(argv[i], "--led") == 0 && i + 1 < argc) snprintf(app.led_path, sizeof(app.led_path), "%s", argv[++i]);
        else if (strcmp(argv[i], "--version") == 0) { puts("vinext-r1 2.0.0"); return 0; }
    }
    char cli_ca[256]; snprintf(cli_ca, sizeof(cli_ca), "%s", app.cfg.ca_file);
    r1_cfg_load(&app.cfg, app.cfg_path);
    if (cli_ca[0]) snprintf(app.cfg.ca_file, sizeof(app.cfg.ca_file), "%s", cli_ca);
    if (hdcmem_open(&app.db, db_path) != 0) { fprintf(stderr, "vinext-r1: failed to open %s\n", db_path); return 1; }
    r1_audio_init(&app.audio, alsa_dev, audio_out);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); hdcmem_close(&app.db); return 1; }
    int one = 1; setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, bind_ip, &a.sin_addr) != 1 ||
        bind(srv, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(srv, 16) != 0) {
        perror("bind/listen"); close(srv); hdcmem_close(&app.db); return 1;
    }

    struct sigaction sa; memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sig;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    printf("vinext-r1 v2.0 listening on http://%s:%d (tls=%d alsa=%d memories=%zu)\n",
           bind_ip, port, net_tls_available(), app.audio.alsa_ready, active_memories(&app.db));
    fflush(stdout);

    while (!g_stop) {
        struct timeval tv = { 1, 0 };
        setsockopt(srv, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        int cli = accept(srv, NULL, NULL);
        if (cli < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            break;
        }
        handle_client(&app, cli);
        close(cli);
    }
    close(srv);
    hdcmem_close(&app.db);
    return 0;
}
