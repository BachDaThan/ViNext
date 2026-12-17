#ifndef VINEXT_ESP32_CONFIG_NVS_H
#define VINEXT_ESP32_CONFIG_NVS_H

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char  ssid[65];
    char  wifi_pass[129];
    char  api_key[256];
    char  model[64];
    char  base_url[256];
    float tts_f0;
    float tts_speed;
} vn_esp_cfg_t;

void      vn_cfg_defaults(vn_esp_cfg_t *c);
esp_err_t vn_cfg_load(vn_esp_cfg_t *c);
esp_err_t vn_cfg_save(const vn_esp_cfg_t *c);

/* Implemented in app_main.c and called by wifi_portal.c */
esp_err_t vn_audio_speak_text(const char *utf8, size_t *samples_out);
int       vn_gemini_ask(const char *prompt, char *reply_buf, size_t reply_cap, size_t *tts_samples);
size_t    vn_memory_count(void);
int       vn_memory_add(const char *text, uint32_t *id_out);
int       vn_wifi_is_sta_connected(void);

/* Implemented in wifi_portal.c */
esp_err_t vn_portal_start(vn_esp_cfg_t *cfg);

#endif
