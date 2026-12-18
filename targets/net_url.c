/* Portable URL parsing and relative-reference resolution shared by host, mobile, and embedded builds. */
#include "net_tls.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int ascii_incmp_url(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int ca = tolower((unsigned char)a[i]);
        int cb = tolower((unsigned char)b[i]);
        if (ca != cb) return ca - cb;
        if (ca == 0) return 0;
    }
    return 0;
}

static void copy_str_url(char *dst, size_t cap, const char *src, size_t len) {
    if (cap == 0u) return;
    if (len >= cap) len = cap - 1u;
    if (len > 0u) memcpy(dst, src, len);
    dst[len] = '\0';
}

int net_parse_url(const char *url, net_url_t *out) {
    if (!url || !out) return NET_ERR_PARAM;
    memset(out, 0, sizeof(*out));
    const char *p = url;
    if (ascii_incmp_url(p, "https://", 8) == 0) {
        out->is_https = 1; out->port = 443; p += 8;
    } else if (ascii_incmp_url(p, "http://", 7) == 0) {
        out->is_https = 0; out->port = 80; p += 7;
    } else {
        return NET_ERR_PARAM;
    }
    if (*p == '[') {
        p++;
        const char *rb = strchr(p, ']');
        if (!rb) return NET_ERR_PARAM;
        copy_str_url(out->host, sizeof(out->host), p, (size_t)(rb - p));
        p = rb + 1;
    } else {
        const char *hstart = p;
        while (*p && *p != ':' && *p != '/' && *p != '?' && *p != '#') p++;
        if (p == hstart) return NET_ERR_PARAM;
        copy_str_url(out->host, sizeof(out->host), hstart, (size_t)(p - hstart));
    }
    if (*p == ':') {
        p++;
        long v = 0;
        if (!isdigit((unsigned char)*p)) return NET_ERR_PARAM;
        while (isdigit((unsigned char)*p)) { v = v * 10 + (*p++ - '0'); if (v > 65535) return NET_ERR_PARAM; }
        if (v <= 0) return NET_ERR_PARAM;
        out->port = (uint16_t)v;
    }
    if (*p == '/' || *p == '?') {
        const char *hash = strchr(p, '#');
        size_t plen = hash ? (size_t)(hash - p) : strlen(p);
        if (*p == '?') {
            out->path[0] = '/';
            copy_str_url(out->path + 1, sizeof(out->path) - 1, p, plen);
        } else {
            copy_str_url(out->path, sizeof(out->path), p, plen);
        }
    } else {
        strcpy(out->path, "/");
    }
    return NET_OK;
}

int net_resolve_relative_url(const char *base_url, const char *ref, char *out, size_t cap) {
    if (!ref || !out || cap == 0) return NET_ERR_PARAM;
    if (ascii_incmp_url(ref, "http://", 7) == 0 || ascii_incmp_url(ref, "https://", 8) == 0) {
        copy_str_url(out, cap, ref, strlen(ref));
        return NET_OK;
    }
    net_url_t bu;
    if (net_parse_url(base_url, &bu) != NET_OK) return NET_ERR_PARAM;
    const char *scheme = bu.is_https ? "https" : "http";
    char port_s[16] = "";
    if ((bu.is_https && bu.port != 443) || (!bu.is_https && bu.port != 80)) {
        snprintf(port_s, sizeof(port_s), ":%u", (unsigned)bu.port);
    }
    int is_v6 = strchr(bu.host, ':') != NULL;
    if (ref[0] == '/' && ref[1] == '/') {
        snprintf(out, cap, "%s:%s", scheme, ref);
        return NET_OK;
    }
    if (ref[0] == '/') {
        snprintf(out, cap, is_v6 ? "%s://[%s]%s%s" : "%s://%s%s%s", scheme, bu.host, port_s, ref);
        return NET_OK;
    }
    char dir[1024];
    const char *q = strchr(bu.path, '?');
    size_t blen = q ? (size_t)(q - bu.path) : strlen(bu.path);
    copy_str_url(dir, sizeof(dir), bu.path, blen);
    char *sl = strrchr(dir, '/');
    if (sl) sl[1] = '\0'; else strcpy(dir, "/");
    snprintf(out, cap, is_v6 ? "%s://[%s]%s%s%s" : "%s://%s%s%s%s", scheme, bu.host, port_s, dir, ref);
    return NET_OK;
}
