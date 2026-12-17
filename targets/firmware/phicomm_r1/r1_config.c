#define _POSIX_C_SOURCE 200809L
#include "r1_config.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void r1_cfg_defaults(r1_cfg_t *c) {
    memset(c, 0, sizeof(*c));
    snprintf(c->model, sizeof(c->model), "gemini-2.5-flash");
    c->tts_f0 = 138.0f;
    c->tts_speed = 1.0f;
}

static void trim_crlf(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n')) s[--n] = '\0';
}

static void sanitize_line(const char *in, char *out, size_t cap) {
    size_t w = 0;
    for (const char *p = in ? in : ""; *p && w + 1 < cap; p++) {
        if (*p == '\r' || *p == '\n') continue;
        out[w++] = *p;
    }
    out[w] = '\0';
}

int r1_cfg_load(r1_cfg_t *c, const char *path) {
    r1_cfg_defaults(c);
    if (!path || !path[0]) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        trim_crlf(line);
        if (!line[0] || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *k = line, *v = eq + 1;
        if (strcmp(k, "WIFI_SSID") == 0) sanitize_line(v, c->ssid, sizeof(c->ssid));
        else if (strcmp(k, "WIFI_PASS") == 0) sanitize_line(v, c->wifi_pass, sizeof(c->wifi_pass));
        else if (strcmp(k, "GEMINI_API_KEY") == 0) sanitize_line(v, c->api_key, sizeof(c->api_key));
        else if (strcmp(k, "GEMINI_MODEL") == 0 && v[0]) sanitize_line(v, c->model, sizeof(c->model));
        else if (strcmp(k, "GEMINI_BASE_URL") == 0) sanitize_line(v, c->base_url, sizeof(c->base_url));
        else if (strcmp(k, "TLS_CA_FILE") == 0) sanitize_line(v, c->ca_file, sizeof(c->ca_file));
        else if (strcmp(k, "TLS_INSECURE") == 0) c->insecure_tls = atoi(v) != 0;
        else if (strcmp(k, "TTS_F0") == 0) { float f0 = strtof(v, NULL); if (f0 >= 60 && f0 <= 400) c->tts_f0 = f0; }
        else if (strcmp(k, "TTS_SPEED") == 0) { float sp = strtof(v, NULL); if (sp >= 0.4f && sp <= 2.5f) c->tts_speed = sp; }
    }
    fclose(f);
    return 0;
}

int r1_cfg_save(const r1_cfg_t *c, const char *path) {
    if (!c || !path || !path[0]) return -1;
    char tmp[540];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return -1;
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); return -1; }
    char s1[65], s2[129], s3[256], s4[64], s5[256], s6[256];
    sanitize_line(c->ssid, s1, sizeof(s1));
    sanitize_line(c->wifi_pass, s2, sizeof(s2));
    sanitize_line(c->api_key, s3, sizeof(s3));
    sanitize_line(c->model, s4, sizeof(s4));
    sanitize_line(c->base_url, s5, sizeof(s5));
    sanitize_line(c->ca_file, s6, sizeof(s6));
    fprintf(f,
        "WIFI_SSID=%s\nWIFI_PASS=%s\nGEMINI_API_KEY=%s\n"
        "GEMINI_MODEL=%s\nGEMINI_BASE_URL=%s\nTLS_CA_FILE=%s\n"
        "TLS_INSECURE=%d\nTTS_F0=%.1f\nTTS_SPEED=%.2f\n",
        s1, s2, s3, s4, s5, s6, c->insecure_tls, c->tts_f0, c->tts_speed);
    fflush(f);
    fsync(fileno(f));
    fclose(f);
    chmod(tmp, 0600);
    if (rename(tmp, path) != 0) { unlink(tmp); return -1; }
    return 0;
}

static void write_wpa_escaped(FILE *f, const char *s) {
    fputc('"', f);
    for (const char *p = s; *p; p++) {
        if (*p == '"' || *p == '\\') fputc('\\', f);
        if ((unsigned char)*p >= 0x20) fputc(*p, f);
    }
    fputc('"', f);
}

int r1_cfg_write_wpa(const r1_cfg_t *c, const char *wpa_path) {
    if (!c || !c->ssid[0] || !wpa_path) return -1;
    int fd = open(wpa_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return -1;
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); return -1; }
    fputs("ctrl_interface=DIR=/var/run/wpa_supplicant GROUP=netdev\nupdate_config=1\nnetwork={\n    ssid=", f);
    write_wpa_escaped(f, c->ssid);
    fputc('\n', f);
    if (c->wifi_pass[0]) {
        fputs("    psk=", f);
        write_wpa_escaped(f, c->wifi_pass);
        fputc('\n', f);
    } else {
        fputs("    key_mgmt=NONE\n", f);
    }
    fputs("}\n", f);
    fclose(f);
    return 0;
}
