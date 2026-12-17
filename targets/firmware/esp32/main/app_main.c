/*
 * ViNext v2.0 — ESP32 (ESP-IDF v5.x) Complete Firmware Entry Point
 * Real subsystems:
 *   - NVS flash persistence (Wi-Fi SSID/password, Gemini API key, TTS settings)
 *   - SPIFFS mount + CRC32-protected HDC FlashDB v2 semantic memory
 *   - Wi-Fi STA auto-connect with automatic SoftAP ("ViNext-Setup", 192.168.4.1) fallback
 *   - Embedded HTTP configuration & voice portal (esp_http_server)
 *   - Gemini API SSE streaming over mbedTLS + esp_crt_bundle (zero-malloc sjson_t)
 *   - I2S DMA (MAX98357A / PCM5102A) playback of offline Klatt 3-formant TTS
 */
#include "config_nvs.h"
#include "json_gemini.h"
#include "tts_formant.h"
#include "hdc_memory.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_spiffs.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PIN_I2S_BCLK  GPIO_NUM_26
#define PIN_I2S_LRCK  GPIO_NUM_25
#define PIN_I2S_DOUT  GPIO_NUM_22
#define PIN_LED       GPIO_NUM_2
#define WIFI_OK_BIT   BIT0
#define WIFI_FAIL_BIT BIT1

static const char *TAG = "vinext_esp32";
static vn_esp_cfg_t g_cfg;
static hdcmem_db_t g_db;
static i2s_chan_handle_t g_i2s_tx = NULL;
static EventGroupHandle_t g_wifi_ev = NULL;
static int g_retry = 0;
static int g_sta_connected = 0;

int vn_wifi_is_sta_connected(void) { return g_sta_connected; }

size_t vn_memory_count(void) {
    size_t c = 0;
    for (size_t i = 0; i < g_db.count; i++) if (!g_db.entries[i].deleted) c++;
    return c;
}

int vn_memory_add(const char *text, uint32_t *id_out) {
    return hdcmem_remember(&g_db, MEM_FACT, text, id_out);
}

static void init_i2s(void) {
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    if (i2s_new_channel(&chan_cfg, &g_i2s_tx, NULL) != ESP_OK) return;
    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(16000),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_I2S_BCLK,
            .ws   = PIN_I2S_LRCK,
            .dout = PIN_I2S_DOUT,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = 0, .bclk_inv = 0, .ws_inv = 0 }
        }
    };
    if (i2s_channel_init_std_mode(g_i2s_tx, &std_cfg) == ESP_OK) {
        i2s_channel_enable(g_i2s_tx);
    }
}

typedef struct { size_t total; } i2s_ctx_t;
static int i2s_pcm_cb(const int16_t *pcm, size_t count, void *ctx) {
    i2s_ctx_t *ic = (i2s_ctx_t *)ctx;
    ic->total += count;
    if (g_i2s_tx) {
        size_t written = 0;
        i2s_channel_write(g_i2s_tx, pcm, count * sizeof(int16_t), &written, portMAX_DELAY);
    }
    return 0;
}

esp_err_t vn_audio_speak_text(const char *utf8, size_t *samples_out) {
    tts_cfg_t tc; tts_default_cfg(&tc);
    tc.sample_rate = 16000;
    tc.base_f0_hz = g_cfg.tts_f0;
    tc.speed = g_cfg.tts_speed;
    i2s_ctx_t ic = { 0 };
    gpio_set_level(PIN_LED, 1);
    tts_synthesize_stream(utf8, &tc, i2s_pcm_cb, &ic);
    gpio_set_level(PIN_LED, 0);
    if (samples_out) *samples_out = ic.total;
    return ESP_OK;
}

/* Streaming SSE line + JSON text extractor for esp_http_client */
typedef struct {
    char  *reply;
    size_t rlen, rcap;
    char   line[2048];
    size_t llen;
} sse_esp_t;

static int esp_tok_cb(const char *val, size_t len, void *ctx) {
    sse_esp_t *s = (sse_esp_t *)ctx;
    if (s->rlen + len + 1 < s->rcap) {
        memcpy(s->reply + s->rlen, val, len);
        s->rlen += len;
        s->reply[s->rlen] = '\0';
    }
    return 0;
}

static void sse_esp_line(sse_esp_t *s) {
    if (s->llen > 5 && strncmp(s->line, "data:", 5) == 0) {
        const char *p = s->line + 5;
        while (*p == ' ') p++;
        if (strcmp(p, "[DONE]") != 0) {
            char ebuf[128] = "";
            gemini_extract_sse_json(p, strlen(p), esp_tok_cb, ebuf, sizeof(ebuf), s);
            if (ebuf[0] && s->rlen == 0) snprintf(s->reply, s->rcap, "%s", ebuf);
        }
    }
    s->llen = 0;
}

int vn_gemini_ask(const char *prompt, char *reply_buf, size_t reply_cap, size_t *tts_samples) {
    reply_buf[0] = '\0';
    if (!g_cfg.api_key[0]) { snprintf(reply_buf, reply_cap, "missing_api_key"); return -1; }
    char url[512];
    snprintf(url, sizeof(url), "%s/v1beta/models/%s:streamGenerateContent?alt=sse",
             g_cfg.base_url[0] ? g_cfg.base_url : "https://generativelanguage.googleapis.com",
             g_cfg.model[0] ? g_cfg.model : "gemini-2.5-flash");

    char *ctx_buf = (char *)malloc(1024);
    char *body = (char *)malloc(4096);
    sse_esp_t *sse = (sse_esp_t *)calloc(1, sizeof(sse_esp_t));
    if (!ctx_buf || !body || !sse) { free(ctx_buf); free(body); free(sse); return -1; }
    hdcmem_format_context(&g_db, prompt, 2, ctx_buf, 1024);
    size_t blen = gemini_build_request_json(ctx_buf[0] ? ctx_buf : NULL, prompt, body, 4096);
    sse->reply = reply_buf; sse->rcap = reply_cap;

    esp_http_client_config_t hc = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000
    };
    esp_http_client_handle_t cli = esp_http_client_init(&hc);
    if (!cli) { free(ctx_buf); free(body); free(sse); return -1; }
    esp_http_client_set_header(cli, "Content-Type", "application/json");
    esp_http_client_set_header(cli, "Accept", "text/event-stream");
    esp_http_client_set_header(cli, "x-goog-api-key", g_cfg.api_key);

    int rc = -1;
    if (esp_http_client_open(cli, (int)blen) == ESP_OK &&
        esp_http_client_write(cli, body, (int)blen) == (int)blen) {
        esp_http_client_fetch_headers(cli);
        int status = esp_http_client_get_status_code(cli);
        char chunk[512];
        int r;
        while ((r = esp_http_client_read(cli, chunk, sizeof(chunk))) > 0) {
            for (int i = 0; i < r; i++) {
                if (chunk[i] == '\n') sse_esp_line(sse);
                else if (chunk[i] != '\r' && sse->llen + 1 < sizeof(sse->line))
                    sse->line[sse->llen++] = chunk[i], sse->line[sse->llen] = '\0';
            }
        }
        if (sse->llen > 0) sse_esp_line(sse);
        if (status == 200 && sse->rlen > 0) rc = 0;
        else if (!reply_buf[0]) snprintf(reply_buf, reply_cap, "http_%d", status);
    } else {
        snprintf(reply_buf, reply_cap, "connect_failed");
    }
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    free(ctx_buf); free(body); free(sse);

    if (rc == 0) {
        vn_audio_speak_text(reply_buf, tts_samples);
        char note[HDCMEM_MAX_TEXT];
        snprintf(note, sizeof(note), "User: %.200s | AI: %.240s", prompt, reply_buf);
        hdcmem_remember(&g_db, MEM_USER, note, NULL);
    }
    return rc;
}

static void wifi_ev_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        g_sta_connected = 0;
        if (g_retry++ < 8) esp_wifi_connect();
        else xEventGroupSetBits(g_wifi_ev, WIFI_FAIL_BIT);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        g_retry = 0; g_sta_connected = 1;
        xEventGroupSetBits(g_wifi_ev, WIFI_OK_BIT);
    }
}

static void start_softap(void) {
    wifi_config_t ap; memset(&ap, 0, sizeof(ap));
    snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "ViNext-Setup");
    ap.ap.ssid_len = (uint8_t)strlen("ViNext-Setup");
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    esp_wifi_start();
    ESP_LOGI(TAG, "SoftAP active: SSID=ViNext-Setup IP=192.168.4.1");
}

static void init_wifi(void) {
    g_wifi_ev = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t wic = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wic));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_ev_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_ev_handler, NULL));

    if (!g_cfg.ssid[0]) { start_softap(); return; }
    wifi_config_t sta; memset(&sta, 0, sizeof(sta));
    snprintf((char *)sta.sta.ssid, sizeof(sta.sta.ssid), "%s", g_cfg.ssid);
    snprintf((char *)sta.sta.password, sizeof(sta.sta.password), "%s", g_cfg.wifi_pass);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &sta);
    esp_wifi_start();
    EventBits_t bits = xEventGroupWaitBits(g_wifi_ev, WIFI_OK_BIT | WIFI_FAIL_BIT, pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
    if (!(bits & WIFI_OK_BIT)) {
        ESP_LOGW(TAG, "STA connect failed, starting SoftAP fallback");
        esp_wifi_stop();
        start_softap();
    }
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    gpio_reset_pin(PIN_LED);
    gpio_set_direction(PIN_LED, GPIO_MODE_OUTPUT);

    esp_vfs_spiffs_conf_t sc = {
        .base_path = "/spiffs", .partition_label = "storage",
        .max_files = 4, .format_if_mount_failed = true
    };
    esp_vfs_spiffs_register(&sc);
    hdcmem_open(&g_db, "/spiffs/memory.fdb");

    vn_cfg_load(&g_cfg);
    init_i2s();
    init_wifi();
    vn_portal_start(&g_cfg);
    vn_audio_speak_text("Xin chao", NULL);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
