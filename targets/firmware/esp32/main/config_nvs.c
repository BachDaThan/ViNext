#include "config_nvs.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NVS_NS "vinext"

void vn_cfg_defaults(vn_esp_cfg_t *c) {
    memset(c, 0, sizeof(*c));
    snprintf(c->model, sizeof(c->model), "gemini-2.5-flash");
    snprintf(c->base_url, sizeof(c->base_url), "https://generativelanguage.googleapis.com");
    c->tts_f0 = 138.0f;
    c->tts_speed = 1.0f;
}

static void rd_str(nvs_handle_t h, const char *k, char *dst, size_t cap) {
    size_t len = cap;
    if (nvs_get_str(h, k, dst, &len) != ESP_OK) return;
    dst[cap - 1] = '\0';
}

esp_err_t vn_cfg_load(vn_esp_cfg_t *c) {
    vn_cfg_defaults(c);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    rd_str(h, "ssid", c->ssid, sizeof(c->ssid));
    rd_str(h, "wpass", c->wifi_pass, sizeof(c->wifi_pass));
    rd_str(h, "apikey", c->api_key, sizeof(c->api_key));
    char tmp[256] = "";
    rd_str(h, "model", tmp, sizeof(tmp));
    if (tmp[0]) { size_t n = strlen(tmp); if (n >= sizeof(c->model)) n = sizeof(c->model) - 1; memcpy(c->model, tmp, n); c->model[n] = '\0'; }
    tmp[0] = '\0';
    rd_str(h, "burl", tmp, sizeof(tmp));
    if (tmp[0]) { size_t n = strlen(tmp); if (n >= sizeof(c->base_url)) n = sizeof(c->base_url) - 1; memcpy(c->base_url, tmp, n); c->base_url[n] = '\0'; }
    uint32_t f0_x10 = 0, spd_x100 = 0;
    if (nvs_get_u32(h, "f0", &f0_x10) == ESP_OK && f0_x10 >= 600 && f0_x10 <= 4000) c->tts_f0 = (float)f0_x10 / 10.0f;
    if (nvs_get_u32(h, "spd", &spd_x100) == ESP_OK && spd_x100 >= 40 && spd_x100 <= 250) c->tts_speed = (float)spd_x100 / 100.0f;
    nvs_close(h);
    return ESP_OK;
}

esp_err_t vn_cfg_save(const vn_esp_cfg_t *c) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_set_str(h, "ssid", c->ssid);
    nvs_set_str(h, "wpass", c->wifi_pass);
    nvs_set_str(h, "apikey", c->api_key);
    nvs_set_str(h, "model", c->model[0] ? c->model : "gemini-2.5-flash");
    nvs_set_str(h, "burl", c->base_url[0] ? c->base_url : "https://generativelanguage.googleapis.com");
    nvs_set_u32(h, "f0", (uint32_t)(c->tts_f0 * 10.0f));
    nvs_set_u32(h, "spd", (uint32_t)(c->tts_speed * 100.0f));
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}
