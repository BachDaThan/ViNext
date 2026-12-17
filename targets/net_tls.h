#ifndef VINEXT_NET_TLS_H
#define VINEXT_NET_TLS_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    NET_OK = 0,
    NET_ERR_PARAM = -1,
    NET_ERR_DNS = -2,
    NET_ERR_CONNECT = -3,
    NET_ERR_TIMEOUT = -4,
    NET_ERR_NO_TLS = -5,
    NET_ERR_TLS_HANDSHAKE = -6,
    NET_ERR_IO = -7,
    NET_ERR_HTTP = -8,
    NET_ERR_REDIRECT = -9,
    NET_ERR_ABORTED = -10
} net_err_t;

typedef struct {
    int      is_https;
    char     host[256];
    uint16_t port;
    char     path[1024];
} net_url_t;

typedef struct {
    int   fd;
    void *ssl_ctx;
    void *ssl;
    int   is_tls;
    char  tls_version[32];
} net_conn_t;

typedef struct {
    const char *name;
    const char *value;
} net_header_t;

typedef struct {
    const char         *method;               /* "GET", "POST", ... */
    const char         *url;
    const net_header_t *headers;
    size_t              header_count;
    const uint8_t      *body;
    size_t              body_len;
    const char         *content_type;
    const char         *ca_file;              /* NULL -> system default CA bundle */
    int                 insecure_skip_verify; /* 0 = verify peer cert (default) */
    int                 timeout_ms;           /* 0 -> 15000 ms */
    int                 max_redirects;        /* default 5 */
} net_http_req_t;

typedef int (*net_chunk_cb)(const uint8_t *data, size_t len, void *ctx);
typedef int (*net_hdr_cb)(const char *name, const char *value, void *ctx);

typedef struct {
    int     status_code;
    char    content_type[128];
    char    location[1024];
    int64_t content_length; /* -1 if unknown / chunked */
    int     is_chunked;
    int     icy_metaint;
    char    tls_version[32];
} net_http_resp_t;

int  net_parse_url(const char *url, net_url_t *out);
int  net_resolve_relative_url(const char *base_url, const char *ref, char *out, size_t cap);
int  net_tls_available(void);

int  net_connect(net_conn_t *c, const char *host, uint16_t port, int use_tls,
                 const char *ca_file, int insecure_skip_verify, int timeout_ms);
int  net_write_all(net_conn_t *c, const uint8_t *buf, size_t len);
int  net_read(net_conn_t *c, uint8_t *buf, size_t cap);
void net_close(net_conn_t *c);

int  net_http_stream(const net_http_req_t *req, net_http_resp_t *resp,
                     net_hdr_cb on_hdr, net_chunk_cb on_data, void *ctx);
int  net_http_fetch(const net_http_req_t *req, net_http_resp_t *resp,
                    uint8_t *out_buf, size_t out_cap, size_t *out_len);

/* Incremental SSE ("data: ...") line framer */
typedef int (*net_sse_cb)(const char *event, const char *data, size_t data_len, void *ctx);

typedef struct {
    char       event[64];
    char       line[8192];
    size_t     line_len;
    char       data[32768];
    size_t     data_len;
    int        has_data;
    net_sse_cb cb;
    void      *ctx;
} net_sse_t;

void net_sse_init(net_sse_t *s, net_sse_cb cb, void *ctx);
int  net_sse_feed(net_sse_t *s, const uint8_t *buf, size_t len);
int  net_sse_flush(net_sse_t *s);

#endif
