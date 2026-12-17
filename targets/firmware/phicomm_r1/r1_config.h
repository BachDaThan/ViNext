#ifndef VINEXT_R1_CONFIG_H
#define VINEXT_R1_CONFIG_H

#include <stddef.h>

typedef struct {
    char  ssid[65];
    char  wifi_pass[129];
    char  api_key[256];
    char  model[64];
    char  base_url[256];
    char  ca_file[256];
    int   insecure_tls;
    float tts_f0;
    float tts_speed;
} r1_cfg_t;

void r1_cfg_defaults(r1_cfg_t *c);
int  r1_cfg_load(r1_cfg_t *c, const char *path);
int  r1_cfg_save(const r1_cfg_t *c, const char *path);
int  r1_cfg_write_wpa(const r1_cfg_t *c, const char *wpa_path);

#endif
