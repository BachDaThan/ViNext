/*
 * ViNext v2.0 — ESP32 Embedded Wi-Fi & Gemini Configuration Portal (esp_http_server)
 * Serves shared portal_html.h; credentials are persisted in NVS and never echoed back.
 */
#include "config_nvs.h"
#include "portal_html.h"
#include "json_gemini.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "vn_portal";
static vn_esp_cfg_t *g_cfg = NULL;

typedef struct { const char *key; char *out; size_t cap; int found; } jget_t;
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

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    size_t n = src ? strlen(src) : 0;
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int jget(const char *json, size_t len, const char *key, char *out, size_t cap) {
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

static int read_body(httpd_req_t *req, char *buf, size_t cap) {
    int total = req->content_len;
    if (total <= 0 || (size_t)total >= cap) return -1;
    int got = 0;
    while (got < total) {
        int r = httpd_req_recv(req, buf + got, (size_t)(total - got));
        if (r <= 0) return -1;
        got += r;
    }
    buf[got] = '\0';
    return got;
}

static esp_err_t h_index(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, VINEXT_PORTAL_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_status(httpd_req_t *req) {
    char es[256], em[256], eb[512], out[1536];
    sjson_escape(g_cfg->ssid, es, sizeof(es));
    sjson_escape(g_cfg->model, em, sizeof(em));
    sjson_escape(g_cfg->base_url, eb, sizeof(eb));
    snprintf(out, sizeof(out),
        "{\"device\":\"ESP32\",\"version\":\"2.0\",\"ssid\":\"%s\","
        "\"wifi_connected\":%s,\"has_wifi_pass\":%s,\"has_api_key\":%s,"
        "\"model\":\"%s\",\"base_url\":\"%s\",\"tts_f0\":%.1f,\"tts_speed\":%.2f,\"memories\":%u}",
        es, vn_wifi_is_sta_connected() ? "true" : "false",
        g_cfg->wifi_pass[0] ? "true" : "false", g_cfg->api_key[0] ? "true" : "false",
        em, eb, (double)g_cfg->tts_f0, (double)g_cfg->tts_speed, (unsigned)vn_memory_count());
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, out, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_config(httpd_req_t *req) {
    char body[2048];
    int blen = read_body(req, body, sizeof(body));
    if (blen < 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad body"); return ESP_FAIL; }
    char v[512];
    int wifi_changed = 0;
    if (jget(body, (size_t)blen, "ssid", v, sizeof(v))) {
        if (strcmp(v, g_cfg->ssid) != 0) wifi_changed = 1;
        copy_str(g_cfg->ssid, sizeof(g_cfg->ssid), v);
    }
    if (jget(body, (size_t)blen, "wifi_pass", v, sizeof(v)) && v[0]) {
        copy_str(g_cfg->wifi_pass, sizeof(g_cfg->wifi_pass), v);
        wifi_changed = 1;
    }
    if (jget(body, (size_t)blen, "api_key", v, sizeof(v)) && v[0])
        copy_str(g_cfg->api_key, sizeof(g_cfg->api_key), v);
    if (jget(body, (size_t)blen, "model", v, sizeof(v)) && v[0])
        copy_str(g_cfg->model, sizeof(g_cfg->model), v);
    if (jget(body, (size_t)blen, "base_url", v, sizeof(v)) && v[0])
        copy_str(g_cfg->base_url, sizeof(g_cfg->base_url), v);
    if (jget(body, (size_t)blen, "tts_f0", v, sizeof(v))) {
        float f0 = strtof(v, NULL); if (f0 >= 60.0f && f0 <= 400.0f) g_cfg->tts_f0 = f0;
    }
    if (jget(body, (size_t)blen, "tts_speed", v, sizeof(v))) {
        float sp = strtof(v, NULL); if (sp >= 0.4f && sp <= 2.5f) g_cfg->tts_speed = sp;
    }
    esp_err_t err = vn_cfg_save(g_cfg);
    httpd_resp_set_type(req, "application/json");
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "nvs save failed");
        return err;
    }
    httpd_resp_send(req, wifi_changed ? "{\"ok\":true,\"rebooting\":true}" : "{\"ok\":true}", HTTPD_RESP_USE_STRLEN);
    if (wifi_changed) esp_restart();
    return ESP_OK;
}

static esp_err_t h_tts(httpd_req_t *req) {
    char body[1024], txt[512];
    int blen = read_body(req, body, sizeof(body));
    if (blen < 0 || !jget(body, (size_t)blen, "text", txt, sizeof(txt))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing text"); return ESP_FAIL;
    }
    size_t ns = 0;
    vn_audio_speak_text(txt, &ns);
    char out[96];
    snprintf(out, sizeof(out), "{\"ok\":true,\"samples\":%u}", (unsigned)ns);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, out, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_ask(httpd_req_t *req) {
    char body[1536], prompt[1024];
    int blen = read_body(req, body, sizeof(body));
    if (blen < 0 || !jget(body, (size_t)blen, "prompt", prompt, sizeof(prompt))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing prompt"); return ESP_FAIL;
    }
    char *reply = (char *)malloc(2048);
    char *esc = (char *)malloc(4096);
    char *out = (char *)malloc(4352);
    if (!reply || !esc || !out) {
        free(reply); free(esc); free(out);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom"); return ESP_ERR_NO_MEM;
    }
    size_t ns = 0;
    int rc = vn_gemini_ask(prompt, reply, 2048, &ns);
    sjson_escape(reply, esc, 4096);
    snprintf(out, 4352, "{\"ok\":%s,\"reply\":\"%s\",\"tts_samples\":%u}",
             rc == 0 ? "true" : "false", esc, (unsigned)ns);
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, out, HTTPD_RESP_USE_STRLEN);
    free(reply); free(esc); free(out);
    return err;
}

esp_err_t vn_portal_start(vn_esp_cfg_t *cfg) {
    g_cfg = cfg;
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 8192;
    hc.max_uri_handlers = 8;
    httpd_handle_t srv = NULL;
    esp_err_t err = httpd_start(&srv, &hc);
    if (err != ESP_OK) return err;
    static const httpd_uri_t uris[] = {
        { "/",           HTTP_GET,  h_index,  NULL },
        { "/api/status", HTTP_GET,  h_status, NULL },
        { "/api/config", HTTP_POST, h_config, NULL },
        { "/api/tts",    HTTP_POST, h_tts,    NULL },
        { "/api/ask",    HTTP_POST, h_ask,    NULL }
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(srv, &uris[i]);
    }
    ESP_LOGI(TAG, "Portal HTTP started on port %d", hc.server_port);
    return ESP_OK;
}
