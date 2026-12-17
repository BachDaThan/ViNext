/*
 * ViNext v2.0 — Lightweight POSIX TCP + TLS 1.2/1.3 + HTTP/1.1 + SSE Client
 * Uses OpenSSL directly when compiled with -DHAVE_OPENSSL, or dynamically loads
 * libssl.so.3 / libssl.so.1.1 via dlopen() (zero third-party compile headers).
 * Refuses plaintext downgrade when https:// is requested without TLS support.
 */
#define _POSIX_C_SOURCE 200809L
#include "net_tls.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#ifdef HAVE_OPENSSL
#include <openssl/ssl.h>
#include <openssl/err.h>
#else
#include <dlfcn.h>
#endif

static int ascii_icmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a++);
        int cb = tolower((unsigned char)*b++);
        if (ca != cb) return ca - cb;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int ascii_incmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int ca = tolower((unsigned char)a[i]);
        int cb = tolower((unsigned char)b[i]);
        if (ca != cb) return ca - cb;
        if (ca == 0) return 0;
    }
    return 0;
}

static void copy_str(char *dst, size_t cap, const char *src, size_t len) {
    if (cap == 0) return;
    if (len >= cap) len = cap - 1;
    if (len > 0) memcpy(dst, src, len);
    dst[len] = '\0';
}

int net_parse_url(const char *url, net_url_t *out) {
    if (!url || !out) return NET_ERR_PARAM;
    memset(out, 0, sizeof(*out));
    const char *p = url;
    if (ascii_incmp(p, "https://", 8) == 0) {
        out->is_https = 1; out->port = 443; p += 8;
    } else if (ascii_incmp(p, "http://", 7) == 0) {
        out->is_https = 0; out->port = 80; p += 7;
    } else {
        return NET_ERR_PARAM;
    }
    if (*p == '[') {
        p++;
        const char *rb = strchr(p, ']');
        if (!rb) return NET_ERR_PARAM;
        copy_str(out->host, sizeof(out->host), p, (size_t)(rb - p));
        p = rb + 1;
    } else {
        const char *hstart = p;
        while (*p && *p != ':' && *p != '/' && *p != '?' && *p != '#') p++;
        if (p == hstart) return NET_ERR_PARAM;
        copy_str(out->host, sizeof(out->host), hstart, (size_t)(p - hstart));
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
            copy_str(out->path + 1, sizeof(out->path) - 1, p, plen);
        } else {
            copy_str(out->path, sizeof(out->path), p, plen);
        }
    } else {
        strcpy(out->path, "/");
    }
    return NET_OK;
}

int net_resolve_relative_url(const char *base_url, const char *ref, char *out, size_t cap) {
    if (!ref || !out || cap == 0) return NET_ERR_PARAM;
    if (ascii_incmp(ref, "http://", 7) == 0 || ascii_incmp(ref, "https://", 8) == 0) {
        copy_str(out, cap, ref, strlen(ref));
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
    copy_str(dir, sizeof(dir), bu.path, blen);
    char *sl = strrchr(dir, '/');
    if (sl) sl[1] = '\0'; else strcpy(dir, "/");
    snprintf(out, cap, is_v6 ? "%s://[%s]%s%s%s" : "%s://%s%s%s%s", scheme, bu.host, port_s, dir, ref);
    return NET_OK;
}

/* ---- Dynamic OpenSSL loader (ABI-stable TLS 1.2/1.3 subset) ---- */
#ifndef HAVE_OPENSSL
typedef struct {
    int loaded;
    int tried;
    const void *(*TLS_client_method)(void);
    void *(*SSL_CTX_new)(const void *);
    void (*SSL_CTX_free)(void *);
    int (*SSL_CTX_set_default_verify_paths)(void *);
    int (*SSL_CTX_load_verify_locations)(void *, const char *, const char *);
    void (*SSL_CTX_set_verify)(void *, int, void *);
    long (*SSL_CTX_ctrl)(void *, int, long, void *);
    void *(*SSL_new)(void *);
    void (*SSL_free)(void *);
    int (*SSL_set_fd)(void *, int);
    long (*SSL_ctrl)(void *, int, long, void *);
    int (*SSL_connect)(void *);
    int (*SSL_read)(void *, void *, int);
    int (*SSL_write)(void *, const void *, int);
    int (*SSL_shutdown)(void *);
    const char *(*SSL_get_version)(const void *);
} ssl_api_t;

static ssl_api_t g_ssl;

static int load_sym(void *h, const char *name, void **dst) {
    *dst = dlsym(h, name);
    return *dst != NULL;
}

static int ensure_ssl(void) {
    if (g_ssl.tried) return g_ssl.loaded;
    g_ssl.tried = 1;
    static const char *names[] = { "libssl.so.3", "libssl.so.1.1", "libssl.so", NULL };
    void *h = NULL;
    for (int i = 0; names[i] && !h; i++) h = dlopen(names[i], RTLD_LAZY | RTLD_LOCAL);
    if (!h) return 0;
    int ok = 1;
    void *p = NULL;
    ok &= load_sym(h, "TLS_client_method", &p); memcpy(&g_ssl.TLS_client_method, &p, sizeof(p));
    ok &= load_sym(h, "SSL_CTX_new", &p); memcpy(&g_ssl.SSL_CTX_new, &p, sizeof(p));
    ok &= load_sym(h, "SSL_CTX_free", &p); memcpy(&g_ssl.SSL_CTX_free, &p, sizeof(p));
    ok &= load_sym(h, "SSL_CTX_set_default_verify_paths", &p); memcpy(&g_ssl.SSL_CTX_set_default_verify_paths, &p, sizeof(p));
    ok &= load_sym(h, "SSL_CTX_load_verify_locations", &p); memcpy(&g_ssl.SSL_CTX_load_verify_locations, &p, sizeof(p));
    ok &= load_sym(h, "SSL_CTX_set_verify", &p); memcpy(&g_ssl.SSL_CTX_set_verify, &p, sizeof(p));
    ok &= load_sym(h, "SSL_CTX_ctrl", &p); memcpy(&g_ssl.SSL_CTX_ctrl, &p, sizeof(p));
    ok &= load_sym(h, "SSL_new", &p); memcpy(&g_ssl.SSL_new, &p, sizeof(p));
    ok &= load_sym(h, "SSL_free", &p); memcpy(&g_ssl.SSL_free, &p, sizeof(p));
    ok &= load_sym(h, "SSL_set_fd", &p); memcpy(&g_ssl.SSL_set_fd, &p, sizeof(p));
    ok &= load_sym(h, "SSL_ctrl", &p); memcpy(&g_ssl.SSL_ctrl, &p, sizeof(p));
    ok &= load_sym(h, "SSL_connect", &p); memcpy(&g_ssl.SSL_connect, &p, sizeof(p));
    ok &= load_sym(h, "SSL_read", &p); memcpy(&g_ssl.SSL_read, &p, sizeof(p));
    ok &= load_sym(h, "SSL_write", &p); memcpy(&g_ssl.SSL_write, &p, sizeof(p));
    ok &= load_sym(h, "SSL_shutdown", &p); memcpy(&g_ssl.SSL_shutdown, &p, sizeof(p));
    ok &= load_sym(h, "SSL_get_version", &p); memcpy(&g_ssl.SSL_get_version, &p, sizeof(p));
    if (!ok) { dlclose(h); return 0; }
    g_ssl.loaded = 1;
    return 1;
}
#endif

int net_tls_available(void) {
#ifdef HAVE_OPENSSL
    return 1;
#else
    return ensure_ssl();
#endif
}

static int tcp_connect_timeout(const char *host, uint16_t port, int timeout_ms) {
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, pstr, &hints, &res) != 0) return NET_ERR_DNS;

    int fd = -1, last_err = NET_ERR_CONNECT;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s < 0) continue;
        int flags = fcntl(s, F_GETFL, 0);
        if (flags >= 0) fcntl(s, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(s, ai->ai_addr, ai->ai_addrlen);
        if (rc == 0) {
            fd = s;
        } else if (errno == EINPROGRESS) {
            struct pollfd pfd; pfd.fd = s; pfd.events = POLLOUT; pfd.revents = 0;
            int pr = poll(&pfd, 1, timeout_ms);
            if (pr > 0) {
                int soerr = 0; socklen_t sl = sizeof(soerr);
                if (getsockopt(s, SOL_SOCKET, SO_ERROR, &soerr, &sl) == 0 && soerr == 0) fd = s;
                else last_err = NET_ERR_CONNECT;
            } else if (pr == 0) {
                last_err = NET_ERR_TIMEOUT;
            }
        }
        if (fd >= 0) {
            if (flags >= 0) fcntl(s, F_SETFL, flags);
            struct timeval tv;
            tv.tv_sec = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            break;
        }
        close(s);
    }
    freeaddrinfo(res);
    return fd >= 0 ? fd : last_err;
}

int net_connect(net_conn_t *c, const char *host, uint16_t port, int use_tls,
                const char *ca_file, int insecure_skip_verify, int timeout_ms) {
    if (!c || !host || port == 0) return NET_ERR_PARAM;
    memset(c, 0, sizeof(*c));
    c->fd = -1;
    if (timeout_ms <= 0) timeout_ms = 15000;
    if (use_tls && !net_tls_available()) return NET_ERR_NO_TLS;

    int fd = tcp_connect_timeout(host, port, timeout_ms);
    if (fd < 0) return fd;
    c->fd = fd;
    if (!use_tls) return NET_OK;

    c->is_tls = 1;
#ifdef HAVE_OPENSSL
    SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) { net_close(c); return NET_ERR_TLS_HANDSHAKE; }
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
    if (!insecure_skip_verify) {
        if (ca_file) SSL_CTX_load_verify_locations(ctx, ca_file, NULL);
        else SSL_CTX_set_default_verify_paths(ctx);
        SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
    } else {
        SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, NULL);
    }
    SSL *ssl = SSL_new(ctx);
    if (!ssl) { SSL_CTX_free(ctx); net_close(c); return NET_ERR_TLS_HANDSHAKE; }
    SSL_set_fd(ssl, fd);
    SSL_set_tlsext_host_name(ssl, host);
    c->ssl_ctx = ctx; c->ssl = ssl;
    if (SSL_connect(ssl) != 1) { net_close(c); return NET_ERR_TLS_HANDSHAKE; }
    const char *ver = SSL_get_version(ssl);
    if (ver) copy_str(c->tls_version, sizeof(c->tls_version), ver, strlen(ver));
#else
    enum {
        OSSL_VERIFY_NONE = 0,
        OSSL_VERIFY_PEER = 1,
        OSSL_CTRL_SET_TLSEXT_HOSTNAME = 55,
        OSSL_CTRL_SET_MIN_PROTO_VERSION = 123,
        OSSL_TLS1_2_VERSION = 0x0303
    };
    void *ctx = g_ssl.SSL_CTX_new(g_ssl.TLS_client_method());
    if (!ctx) { net_close(c); return NET_ERR_TLS_HANDSHAKE; }
    g_ssl.SSL_CTX_ctrl(ctx, OSSL_CTRL_SET_MIN_PROTO_VERSION, OSSL_TLS1_2_VERSION, NULL);
    if (!insecure_skip_verify) {
        if (ca_file) g_ssl.SSL_CTX_load_verify_locations(ctx, ca_file, NULL);
        else g_ssl.SSL_CTX_set_default_verify_paths(ctx);
        g_ssl.SSL_CTX_set_verify(ctx, OSSL_VERIFY_PEER, NULL);
    } else {
        g_ssl.SSL_CTX_set_verify(ctx, OSSL_VERIFY_NONE, NULL);
    }
    void *ssl = g_ssl.SSL_new(ctx);
    if (!ssl) { g_ssl.SSL_CTX_free(ctx); net_close(c); return NET_ERR_TLS_HANDSHAKE; }
    g_ssl.SSL_set_fd(ssl, fd);
    g_ssl.SSL_ctrl(ssl, OSSL_CTRL_SET_TLSEXT_HOSTNAME, 0, (void *)host);
    c->ssl_ctx = ctx; c->ssl = ssl;
    if (g_ssl.SSL_connect(ssl) != 1) { net_close(c); return NET_ERR_TLS_HANDSHAKE; }
    const char *ver = g_ssl.SSL_get_version(ssl);
    if (ver) copy_str(c->tls_version, sizeof(c->tls_version), ver, strlen(ver));
#endif
    return NET_OK;
}

int net_write_all(net_conn_t *c, const uint8_t *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int chunk = (len - sent > 16384) ? 16384 : (int)(len - sent);
        int r;
        if (c->is_tls) {
#ifdef HAVE_OPENSSL
            r = SSL_write((SSL *)c->ssl, buf + sent, chunk);
#else
            r = g_ssl.SSL_write(c->ssl, buf + sent, chunk);
#endif
        } else {
            ssize_t sr = send(c->fd, buf + sent, (size_t)chunk, MSG_NOSIGNAL);
            if (sr < 0 && errno == EINTR) continue;
            r = (int)sr;
        }
        if (r <= 0) return NET_ERR_IO;
        sent += (size_t)r;
    }
    return NET_OK;
}

int net_read(net_conn_t *c, uint8_t *buf, size_t cap) {
    if (cap == 0) return 0;
    int want = cap > 16384 ? 16384 : (int)cap;
    if (c->is_tls) {
#ifdef HAVE_OPENSSL
        return SSL_read((SSL *)c->ssl, buf, want);
#else
        return g_ssl.SSL_read(c->ssl, buf, want);
#endif
    }
    for (;;) {
        ssize_t r = recv(c->fd, buf, (size_t)want, 0);
        if (r < 0 && errno == EINTR) continue;
        return (int)r;
    }
}

void net_close(net_conn_t *c) {
    if (!c) return;
    if (c->ssl) {
#ifdef HAVE_OPENSSL
        SSL_shutdown((SSL *)c->ssl);
        SSL_free((SSL *)c->ssl);
#else
        g_ssl.SSL_shutdown(c->ssl);
        g_ssl.SSL_free(c->ssl);
#endif
        c->ssl = NULL;
    }
    if (c->ssl_ctx) {
#ifdef HAVE_OPENSSL
        SSL_CTX_free((SSL_CTX *)c->ssl_ctx);
#else
        g_ssl.SSL_CTX_free(c->ssl_ctx);
#endif
        c->ssl_ctx = NULL;
    }
    if (c->fd >= 0) { close(c->fd); c->fd = -1; }
    c->is_tls = 0;
}

typedef struct {
    int    state; /* 0=size, 1=data, 2=cr, 3=lf, 4=done */
    size_t rem;
    int    got_hex;
    int    in_ext;
} chunk_dec_t;

static int hex_v(uint8_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static int feed_chunked(chunk_dec_t *d, const uint8_t *buf, size_t len, net_chunk_cb cb, void *ctx) {
    size_t i = 0;
    while (i < len && d->state != 4) {
        if (d->state == 0) {
            uint8_t c = buf[i++];
            if (c == '\n') {
                if (!d->got_hex) return NET_ERR_HTTP;
                d->state = (d->rem == 0) ? 4 : 1;
                d->in_ext = 0;
            } else if (c == '\r') {
                continue;
            } else if (c == ';') {
                d->in_ext = 1;
            } else if (!d->in_ext) {
                int hv = hex_v(c);
                if (hv >= 0) { d->rem = (d->rem << 4) | (size_t)hv; d->got_hex = 1; }
            }
        } else if (d->state == 1) {
            size_t take = len - i;
            if (take > d->rem) take = d->rem;
            if (cb && take > 0 && cb(buf + i, take, ctx) != 0) return NET_ERR_ABORTED;
            i += take; d->rem -= take;
            if (d->rem == 0) d->state = 2;
        } else if (d->state == 2) {
            uint8_t c = buf[i++];
            if (c == '\n') { d->state = 0; d->rem = 0; d->got_hex = 0; }
            else if (c == '\r') d->state = 3;
        } else if (d->state == 3) {
            uint8_t c = buf[i++];
            if (c == '\n') { d->state = 0; d->rem = 0; d->got_hex = 0; }
        }
    }
    return NET_OK;
}

static int http_once(const net_http_req_t *req, const char *url, net_http_resp_t *resp,
                     net_hdr_cb on_hdr, net_chunk_cb on_data, void *ctx) {
    net_url_t u;
    int rc = net_parse_url(url, &u);
    if (rc != NET_OK) return rc;
    memset(resp, 0, sizeof(*resp));
    resp->content_length = -1;

    net_conn_t c;
    rc = net_connect(&c, u.host, u.port, u.is_https, req->ca_file, req->insecure_skip_verify, req->timeout_ms);
    if (rc != NET_OK) return rc;
    copy_str(resp->tls_version, sizeof(resp->tls_version), c.tls_version, strlen(c.tls_version));

    char hbuf[8192];
    const char *method = req->method ? req->method : (req->body ? "POST" : "GET");
    int is_v6 = strchr(u.host, ':') != NULL;
    int n = 0;
    if ((u.is_https && u.port != 443) || (!u.is_https && u.port != 80)) {
        n = snprintf(hbuf, sizeof(hbuf),
            is_v6 ? "%s %s HTTP/1.1\r\nHost: [%s]:%u\r\nUser-Agent: ViNext/2.0\r\nConnection: close\r\n"
                  : "%s %s HTTP/1.1\r\nHost: %s:%u\r\nUser-Agent: ViNext/2.0\r\nConnection: close\r\n",
            method, u.path, u.host, (unsigned)u.port);
    } else {
        n = snprintf(hbuf, sizeof(hbuf),
            is_v6 ? "%s %s HTTP/1.1\r\nHost: [%s]\r\nUser-Agent: ViNext/2.0\r\nConnection: close\r\n"
                  : "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: ViNext/2.0\r\nConnection: close\r\n",
            method, u.path, u.host);
    }
    if (req->content_type && n > 0 && (size_t)n < sizeof(hbuf))
        n += snprintf(hbuf + n, sizeof(hbuf) - (size_t)n, "Content-Type: %s\r\n", req->content_type);
    if (req->body_len > 0 && n > 0 && (size_t)n < sizeof(hbuf))
        n += snprintf(hbuf + n, sizeof(hbuf) - (size_t)n, "Content-Length: %zu\r\n", req->body_len);
    for (size_t i = 0; i < req->header_count && n > 0 && (size_t)n < sizeof(hbuf); i++) {
        if (req->headers[i].name && req->headers[i].value)
            n += snprintf(hbuf + n, sizeof(hbuf) - (size_t)n, "%s: %s\r\n", req->headers[i].name, req->headers[i].value);
    }
    if (n <= 0 || (size_t)n + 3 >= sizeof(hbuf)) { net_close(&c); return NET_ERR_PARAM; }
    hbuf[n++] = '\r'; hbuf[n++] = '\n';

    rc = net_write_all(&c, (const uint8_t *)hbuf, (size_t)n);
    if (rc == NET_OK && req->body && req->body_len > 0) rc = net_write_all(&c, req->body, req->body_len);
    if (rc != NET_OK) { net_close(&c); return rc; }

    /* Read response headers */
    uint8_t rbuf[16384];
    size_t rlen = 0, hdr_end = 0;
    while (!hdr_end) {
        if (rlen >= sizeof(rbuf) - 1) { net_close(&c); return NET_ERR_HTTP; }
        int got = net_read(&c, rbuf + rlen, sizeof(rbuf) - 1 - rlen);
        if (got <= 0) { net_close(&c); return NET_ERR_IO; }
        rlen += (size_t)got;
        for (size_t i = 3; i < rlen; i++) {
            if (rbuf[i - 3] == '\r' && rbuf[i - 2] == '\n' && rbuf[i - 1] == '\r' && rbuf[i] == '\n') {
                hdr_end = i + 1; break;
            }
        }
    }
    /* Parse status line & headers */
    char *hp = (char *)rbuf;
    char *hend = (char *)(rbuf + hdr_end - 4);
    *hend = '\0';
    char *nl = strstr(hp, "\r\n");
    if (nl) *nl = '\0';
    char *sp = strchr(hp, ' ');
    if (!sp) { net_close(&c); return NET_ERR_HTTP; }
    resp->status_code = atoi(sp + 1);
    while (nl && nl + 2 <= hend) {
        char *line = nl + 2;
        nl = strstr(line, "\r\n");
        if (nl) *nl = '\0';
        char *col = strchr(line, ':');
        if (!col) continue;
        *col = '\0';
        char *val = col + 1;
        while (*val == ' ' || *val == '\t') val++;
        if (ascii_icmp(line, "Content-Type") == 0) copy_str(resp->content_type, sizeof(resp->content_type), val, strlen(val));
        else if (ascii_icmp(line, "Location") == 0) copy_str(resp->location, sizeof(resp->location), val, strlen(val));
        else if (ascii_icmp(line, "Content-Length") == 0) resp->content_length = strtoll(val, NULL, 10);
        else if (ascii_icmp(line, "Transfer-Encoding") == 0 && strstr(val, "chunked")) resp->is_chunked = 1;
        else if (ascii_icmp(line, "icy-metaint") == 0) resp->icy_metaint = atoi(val);
        if (on_hdr) on_hdr(line, val, ctx);
    }

    /* Skip body if redirect */
    if ((resp->status_code == 301 || resp->status_code == 302 || resp->status_code == 307 || resp->status_code == 308) && resp->location[0]) {
        net_close(&c);
        return NET_OK;
    }

    /* Stream body */
    chunk_dec_t cd; memset(&cd, 0, sizeof(cd));
    int64_t body_seen = 0;
    size_t init_len = rlen - hdr_end;
    const uint8_t *cur = rbuf + hdr_end;
    size_t clen = init_len;
    for (;;) {
        if (clen > 0) {
            if (resp->is_chunked) {
                rc = feed_chunked(&cd, cur, clen, on_data, ctx);
                if (rc != NET_OK) { net_close(&c); return rc; }
                if (cd.state == 4) break;
            } else {
                size_t take = clen;
                if (resp->content_length >= 0 && body_seen + (int64_t)take > resp->content_length)
                    take = (size_t)(resp->content_length - body_seen);
                if (on_data && take > 0 && on_data(cur, take, ctx) != 0) { net_close(&c); return NET_ERR_ABORTED; }
                body_seen += (int64_t)take;
                if (resp->content_length >= 0 && body_seen >= resp->content_length) break;
            }
        }
        int got = net_read(&c, rbuf, sizeof(rbuf));
        if (got <= 0) break;
        cur = rbuf; clen = (size_t)got;
    }
    net_close(&c);
    return NET_OK;
}

int net_http_stream(const net_http_req_t *req, net_http_resp_t *resp,
                    net_hdr_cb on_hdr, net_chunk_cb on_data, void *ctx) {
    if (!req || !req->url || !resp) return NET_ERR_PARAM;
    int max_r = req->max_redirects > 0 ? req->max_redirects : 5;
    char cur_url[1536];
    copy_str(cur_url, sizeof(cur_url), req->url, strlen(req->url));
    for (int hop = 0; hop <= max_r; hop++) {
        int rc = http_once(req, cur_url, resp, on_hdr, on_data, ctx);
        if (rc != NET_OK) return rc;
        if ((resp->status_code == 301 || resp->status_code == 302 ||
             resp->status_code == 307 || resp->status_code == 308) && resp->location[0]) {
            char next_url[1536];
            if (net_resolve_relative_url(cur_url, resp->location, next_url, sizeof(next_url)) != NET_OK)
                return NET_ERR_REDIRECT;
            copy_str(cur_url, sizeof(cur_url), next_url, strlen(next_url));
            continue;
        }
        return NET_OK;
    }
    return NET_ERR_REDIRECT;
}

typedef struct { uint8_t *buf; size_t cap, len; } fetch_ctx_t;
static int fetch_cb(const uint8_t *d, size_t n, void *ctx) {
    fetch_ctx_t *f = (fetch_ctx_t *)ctx;
    size_t room = f->cap > f->len ? f->cap - f->len : 0;
    size_t take = n < room ? n : room;
    if (take > 0) memcpy(f->buf + f->len, d, take);
    f->len += take;
    return 0;
}

int net_http_fetch(const net_http_req_t *req, net_http_resp_t *resp,
                   uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    fetch_ctx_t fc = { out_buf, out_cap, 0 };
    int rc = net_http_stream(req, resp, NULL, fetch_cb, &fc);
    if (out_len) *out_len = fc.len;
    return rc;
}

/* ---- SSE Framer ---- */
void net_sse_init(net_sse_t *s, net_sse_cb cb, void *ctx) {
    memset(s, 0, sizeof(*s));
    s->cb = cb; s->ctx = ctx;
}

static int sse_dispatch(net_sse_t *s) {
    int rc = 0;
    if (s->has_data && s->cb) {
        s->data[s->data_len] = '\0';
        rc = s->cb(s->event[0] ? s->event : "message", s->data, s->data_len, s->ctx);
    }
    s->event[0] = '\0';
    s->data_len = 0;
    s->has_data = 0;
    return rc;
}

static int sse_line(net_sse_t *s) {
    s->line[s->line_len] = '\0';
    if (s->line_len == 0) return sse_dispatch(s);
    if (s->line[0] == ':') return 0;
    if (strncmp(s->line, "data:", 5) == 0) {
        const char *v = s->line + 5;
        if (*v == ' ') v++;
        size_t vl = strlen(v);
        if (s->has_data && s->data_len + 1 < sizeof(s->data)) s->data[s->data_len++] = '\n';
        if (s->data_len + vl >= sizeof(s->data)) vl = sizeof(s->data) - 1 - s->data_len;
        memcpy(s->data + s->data_len, v, vl);
        s->data_len += vl;
        s->has_data = 1;
    } else if (strncmp(s->line, "event:", 6) == 0) {
        const char *v = s->line + 6;
        if (*v == ' ') v++;
        copy_str(s->event, sizeof(s->event), v, strlen(v));
    }
    return 0;
}

int net_sse_feed(net_sse_t *s, const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char c = (char)buf[i];
        if (c == '\r') continue;
        if (c == '\n') {
            int rc = sse_line(s);
            s->line_len = 0;
            if (rc != 0) return rc;
        } else if (s->line_len + 1 < sizeof(s->line)) {
            s->line[s->line_len++] = c;
        }
    }
    return 0;
}

int net_sse_flush(net_sse_t *s) {
    if (s->line_len > 0) {
        int rc = sse_line(s);
        s->line_len = 0;
        if (rc != 0) return rc;
    }
    return sse_dispatch(s);
}
