/*
 * ViNext v2.0 — Streaming JSON Push Parser & Gemini API SSE Client
 * Portable pure C11 (zero malloc) — shared across Linux, Phicomm R1, and ESP32.
 */
#include "json_gemini.h"
#ifndef ESP_PLATFORM
#include "net_tls.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void buf_push(sjson_t *p, char c) {
    if (p->blen + 1 < sizeof(p->buf)) p->buf[p->blen++] = c;
}

static void buf_push_utf8(sjson_t *p, uint32_t cp) {
    if (cp < 0x80) {
        buf_push(p, (char)cp);
    } else if (cp < 0x800) {
        buf_push(p, (char)(0xc0 | (cp >> 6)));
        buf_push(p, (char)(0x80 | (cp & 0x3f)));
    } else if (cp < 0x10000) {
        buf_push(p, (char)(0xe0 | (cp >> 12)));
        buf_push(p, (char)(0x80 | ((cp >> 6) & 0x3f)));
        buf_push(p, (char)(0x80 | (cp & 0x3f)));
    } else if (cp <= 0x10ffff) {
        buf_push(p, (char)(0xf0 | (cp >> 18)));
        buf_push(p, (char)(0x80 | ((cp >> 12) & 0x3f)));
        buf_push(p, (char)(0x80 | ((cp >> 6) & 0x3f)));
        buf_push(p, (char)(0x80 | (cp & 0x3f)));
    }
}

static void build_path(const sjson_t *p, char *out, size_t cap) {
    size_t pos = 0;
    for (int i = 0; i < p->depth; i++) {
        if (p->stack[i].is_arr) {
            if (pos + 2 < cap) { out[pos++] = '['; out[pos++] = ']'; }
        } else if (p->stack[i].key[0]) {
            if (pos > 0 && pos + 1 < cap) out[pos++] = '.';
            size_t kl = strlen(p->stack[i].key);
            if (pos + kl >= cap) kl = cap - 1 - pos;
            memcpy(out + pos, p->stack[i].key, kl);
            pos += kl;
        }
    }
    out[pos] = '\0';
}

static int emit_val(sjson_t *p, sjson_type_t ty) {
    p->buf[p->blen] = '\0';
    if (!p->cb) return 0;
    char path[512];
    build_path(p, path, sizeof(path));
    return p->cb(path, ty, p->buf, p->blen, p->ctx);
}

static int finish_prim(sjson_t *p) {
    p->buf[p->blen] = '\0';
    sjson_type_t ty = SJSON_NUM;
    if (strcmp(p->buf, "true") == 0 || strcmp(p->buf, "false") == 0) ty = SJSON_BOOL;
    else if (strcmp(p->buf, "null") == 0) ty = SJSON_NULL;
    int rc = emit_val(p, ty);
    p->blen = 0; p->state = 0;
    return rc;
}

static int hex_n(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

void sjson_init(sjson_t *p, sjson_val_cb cb, void *ctx) {
    memset(p, 0, sizeof(*p));
    p->cb = cb; p->ctx = ctx;
}

int sjson_feed(sjson_t *p, const char *data, size_t len) {
    if (p->error) return p->error;
    for (size_t i = 0; i < len; i++) {
        char c = data[i];
        if (p->state == 1) { /* inside string */
            if (p->hi_surr && c != '\\') { buf_push_utf8(p, 0xfffd); p->hi_surr = 0; }
            if (c == '"') {
                p->buf[p->blen] = '\0';
                if (p->in_key && p->depth > 0) {
                    size_t kl = p->blen < SJSON_MAX_KEY - 1 ? p->blen : SJSON_MAX_KEY - 1;
                    memcpy(p->stack[p->depth - 1].key, p->buf, kl);
                    p->stack[p->depth - 1].key[kl] = '\0';
                    p->stack[p->depth - 1].expect_key = 0;
                    p->stack[p->depth - 1].expect_colon = 1;
                } else {
                    int rc = emit_val(p, SJSON_STR);
                    if (rc != 0) { p->error = rc; return rc; }
                }
                p->blen = 0; p->state = 0; p->in_key = 0;
            } else if (c == '\\') {
                p->state = 2;
            } else {
                buf_push(p, c);
            }
            continue;
        }
        if (p->state == 2) { /* escape */
            if (c == 'u') { p->state = 3; p->u_acc = 0; p->u_cnt = 0; continue; }
            if (p->hi_surr) { buf_push_utf8(p, 0xfffd); p->hi_surr = 0; }
            if (c == 'n') buf_push(p, '\n');
            else if (c == 't') buf_push(p, '\t');
            else if (c == 'r') buf_push(p, '\r');
            else if (c == 'b') buf_push(p, '\b');
            else if (c == 'f') buf_push(p, '\f');
            else if (c == '"' || c == '\\' || c == '/') buf_push(p, c);
            else buf_push(p, c);
            p->state = 1;
            continue;
        }
        if (p->state == 3) { /* \uXXXX */
            int h = hex_n(c);
            if (h < 0) { p->error = -1; return -1; }
            p->u_acc = (p->u_acc << 4) | (uint32_t)h;
            if (++p->u_cnt == 4) {
                uint32_t u = p->u_acc;
                if (u >= 0xd800 && u <= 0xdbff) {
                    if (p->hi_surr) buf_push_utf8(p, 0xfffd);
                    p->hi_surr = u;
                } else if (u >= 0xdc00 && u <= 0xdfff && p->hi_surr) {
                    uint32_t cp = 0x10000 + ((p->hi_surr - 0xd800) << 10) + (u - 0xdc00);
                    buf_push_utf8(p, cp);
                    p->hi_surr = 0;
                } else {
                    if (p->hi_surr) { buf_push_utf8(p, 0xfffd); p->hi_surr = 0; }
                    buf_push_utf8(p, u);
                }
                p->state = 1;
            }
            continue;
        }
        if (p->state == 4) { /* primitive */
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '}' || c == ']') {
                int rc = finish_prim(p);
                if (rc != 0) { p->error = rc; return rc; }
                /* fall through to handle delimiter */
            } else {
                buf_push(p, c);
                continue;
            }
        }
        /* state 0: structural */
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '{' || c == '[') {
            if (p->depth >= SJSON_MAX_DEPTH) { p->error = -2; return -2; }
            sjson_frame_t *f = &p->stack[p->depth++];
            memset(f, 0, sizeof(*f));
            f->is_arr = (c == '[');
            f->expect_key = (c == '{');
        } else if (c == '}' || c == ']') {
            if (p->depth <= 0) { p->error = -3; return -3; }
            p->depth--;
        } else if (c == ':') {
            if (p->depth > 0) p->stack[p->depth - 1].expect_colon = 0;
        } else if (c == ',') {
            if (p->depth > 0 && !p->stack[p->depth - 1].is_arr) {
                p->stack[p->depth - 1].expect_key = 1;
                p->stack[p->depth - 1].key[0] = '\0';
            }
        } else if (c == '"') {
            p->in_key = (p->depth > 0 && !p->stack[p->depth - 1].is_arr && p->stack[p->depth - 1].expect_key);
            p->blen = 0; p->hi_surr = 0; p->state = 1;
        } else {
            p->blen = 0; buf_push(p, c); p->state = 4;
        }
    }
    return 0;
}

int sjson_finish(sjson_t *p) {
    if (p->state == 4) return finish_prim(p);
    if (p->state != 0 || p->depth != 0) return -4;
    return p->error;
}

size_t sjson_escape(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return 0;
    size_t w = 0;
    for (const unsigned char *p = (const unsigned char *)(src ? src : ""); *p && w + 6 < cap; p++) {
        unsigned char c = *p;
        if (c == '"') { dst[w++] = '\\'; dst[w++] = '"'; }
        else if (c == '\\') { dst[w++] = '\\'; dst[w++] = '\\'; }
        else if (c == '\n') { dst[w++] = '\\'; dst[w++] = 'n'; }
        else if (c == '\r') { dst[w++] = '\\'; dst[w++] = 'r'; }
        else if (c == '\t') { dst[w++] = '\\'; dst[w++] = 't'; }
        else if (c < 0x20) { w += (size_t)snprintf(dst + w, cap - w, "\\u%04x", (unsigned)c); }
        else { dst[w++] = (char)c; }
    }
    dst[w] = '\0';
    return w;
}

size_t gemini_build_request_json(const char *system_inst, const char *prompt, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    size_t ecap = cap < 16384 ? cap : 16384;
    char *esc_sys = (char *)malloc(ecap);
    char *esc_prm = (char *)malloc(ecap);
    if (!esc_sys || !esc_prm) { free(esc_sys); free(esc_prm); out[0] = '\0'; return 0; }
    sjson_escape(prompt ? prompt : "", esc_prm, ecap);
    int n;
    if (system_inst && system_inst[0]) {
        sjson_escape(system_inst, esc_sys, ecap);
        n = snprintf(out, cap,
            "{\"systemInstruction\":{\"parts\":[{\"text\":\"%s\"}]},"
            "\"contents\":[{\"role\":\"user\",\"parts\":[{\"text\":\"%s\"}]}]}",
            esc_sys, esc_prm);
    } else {
        n = snprintf(out, cap,
            "{\"contents\":[{\"role\":\"user\",\"parts\":[{\"text\":\"%s\"}]}]}",
            esc_prm);
    }
    free(esc_sys);
    free(esc_prm);
    return (n > 0 && (size_t)n < cap) ? (size_t)n : 0;
}

typedef struct {
    gemini_token_cb on_tok;
    void           *ctx;
    char           *err_buf;
    size_t          err_cap;
    size_t         *total_chars;
    int            *chunks_seen;
} gem_parse_ctx_t;

static int gem_json_cb(const char *path, sjson_type_t ty, const char *val, size_t len, void *ctx) {
    gem_parse_ctx_t *g = (gem_parse_ctx_t *)ctx;
    if (ty == SJSON_STR && strcmp(path, "candidates[].content.parts[].text") == 0) {
        if (g->total_chars) *g->total_chars += len;
        if (g->chunks_seen) (*g->chunks_seen)++;
        if (g->on_tok) return g->on_tok(val, len, g->ctx);
    } else if (ty == SJSON_STR && strcmp(path, "error.message") == 0 && g->err_buf && g->err_cap > 0) {
        size_t cl = len < g->err_cap - 1 ? len : g->err_cap - 1;
        memcpy(g->err_buf, val, cl);
        g->err_buf[cl] = '\0';
    }
    return 0;
}

int gemini_extract_sse_json(const char *json, size_t len, gemini_token_cb on_tok,
                            char *err_buf, size_t err_cap, void *ctx) {
    if (len == 6 && memcmp(json, "[DONE]", 6) == 0) return 0;
    sjson_t p;
    gem_parse_ctx_t gc = { on_tok, ctx, err_buf, err_cap, NULL, NULL };
    sjson_init(&p, gem_json_cb, &gc);
    int rc = sjson_feed(&p, json, len);
    if (rc == 0) rc = sjson_finish(&p);
    return rc;
}

#ifndef ESP_PLATFORM
typedef struct {
    net_sse_t       sse;
    gemini_resp_t  *resp;
    gemini_token_cb on_tok;
    void           *ctx;
    char            raw_err[2048];
    size_t          raw_err_len;
    int             non_sse;
} gem_stream_t;

static int gem_sse_cb(const char *ev, const char *data, size_t len, void *ctx) {
    (void)ev;
    gem_stream_t *gs = (gem_stream_t *)ctx;
    if (len == 6 && memcmp(data, "[DONE]", 6) == 0) return 0;
    sjson_t p;
    gem_parse_ctx_t gc = { gs->on_tok, gs->ctx, gs->resp->error_msg, sizeof(gs->resp->error_msg),
                           &gs->resp->total_chars, &gs->resp->chunks_seen };
    sjson_init(&p, gem_json_cb, &gc);
    int rc = sjson_feed(&p, data, len);
    if (rc == 0) sjson_finish(&p);
    return rc;
}

static int gem_hdr_cb(const char *name, const char *val, void *ctx) {
    gem_stream_t *gs = (gem_stream_t *)ctx;
    if (strcmp(name, "Content-Type") == 0 || strcmp(name, "content-type") == 0) {
        if (strstr(val, "application/json") && !strstr(val, "event-stream")) gs->non_sse = 1;
    }
    return 0;
}

static int gem_chunk_cb(const uint8_t *d, size_t n, void *ctx) {
    gem_stream_t *gs = (gem_stream_t *)ctx;
    if (gs->non_sse) {
        size_t take = sizeof(gs->raw_err) - 1 - gs->raw_err_len;
        if (n < take) take = n;
        memcpy(gs->raw_err + gs->raw_err_len, d, take);
        gs->raw_err_len += take;
        return 0;
    }
    return net_sse_feed(&gs->sse, d, n);
}

int gemini_stream_chat(const gemini_req_t *req, gemini_resp_t *resp, gemini_token_cb on_tok, void *ctx) {
    if (!req || !resp || !req->prompt) return NET_ERR_PARAM;
    memset(resp, 0, sizeof(*resp));
    const char *base = (req->base_url && req->base_url[0]) ? req->base_url : "https://generativelanguage.googleapis.com";
    const char *model = (req->model && req->model[0]) ? req->model : "gemini-2.5-flash";
    char url[1024];
    snprintf(url, sizeof(url), "%s/v1beta/models/%s:streamGenerateContent?alt=sse", base, model);

    char *body = (char *)malloc(20480);
    gem_stream_t *gs = (gem_stream_t *)calloc(1, sizeof(gem_stream_t));
    if (!body || !gs) { free(body); free(gs); return NET_ERR_IO; }
    size_t blen = gemini_build_request_json(req->system_instruction, req->prompt, body, 20480);
    if (blen == 0) { free(body); free(gs); return NET_ERR_PARAM; }

    gs->resp = resp; gs->on_tok = on_tok; gs->ctx = ctx;
    net_sse_init(&gs->sse, gem_sse_cb, gs);

    net_header_t hdrs[2];
    size_t hc = 0;
    hdrs[hc].name = "Accept"; hdrs[hc].value = "text/event-stream"; hc++;
    if (req->api_key && req->api_key[0]) {
        hdrs[hc].name = "x-goog-api-key"; hdrs[hc].value = req->api_key; hc++;
    }

    net_http_req_t hreq;
    memset(&hreq, 0, sizeof(hreq));
    hreq.method = "POST";
    hreq.url = url;
    hreq.headers = hdrs;
    hreq.header_count = hc;
    hreq.body = (const uint8_t *)body;
    hreq.body_len = blen;
    hreq.content_type = "application/json";
    hreq.ca_file = req->ca_file;
    hreq.insecure_skip_verify = req->insecure_skip_verify;
    hreq.timeout_ms = req->timeout_ms > 0 ? req->timeout_ms : 30000;

    net_http_resp_t hresp;
    int rc = net_http_stream(&hreq, &hresp, gem_hdr_cb, gem_chunk_cb, gs);
    net_sse_flush(&gs->sse);
    resp->http_status = hresp.status_code;
    snprintf(resp->tls_version, sizeof(resp->tls_version), "%s", hresp.tls_version);

    if (gs->non_sse && gs->raw_err_len > 0) {
        sjson_t p;
        gem_parse_ctx_t gc = { on_tok, ctx, resp->error_msg, sizeof(resp->error_msg),
                               &resp->total_chars, &resp->chunks_seen };
        sjson_init(&p, gem_json_cb, &gc);
        sjson_feed(&p, gs->raw_err, gs->raw_err_len);
        sjson_finish(&p);
    }
    free(body); free(gs);
    if (rc != NET_OK) return rc;
    return (resp->http_status >= 200 && resp->http_status < 300) ? NET_OK : NET_ERR_HTTP;
}
#endif
