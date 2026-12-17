#ifndef VINEXT_JSON_GEMINI_H
#define VINEXT_JSON_GEMINI_H

#include <stddef.h>
#include <stdint.h>

/* ---- Zero-malloc incremental Streaming JSON Push Parser ---- */
#define SJSON_MAX_DEPTH 32
#define SJSON_MAX_KEY   64
#define SJSON_MAX_VAL   16384

typedef enum {
    SJSON_STR = 1,
    SJSON_NUM = 2,
    SJSON_BOOL = 3,
    SJSON_NULL = 4
} sjson_type_t;

/* path uses dot-notation with [] for arrays, e.g. "candidates[].content.parts[].text" */
typedef int (*sjson_val_cb)(const char *path, sjson_type_t type, const char *val, size_t len, void *ctx);

typedef struct {
    uint8_t      is_arr;
    uint8_t      expect_key;
    uint8_t      expect_colon;
    char         key[SJSON_MAX_KEY];
} sjson_frame_t;

typedef struct {
    sjson_frame_t stack[SJSON_MAX_DEPTH];
    int           depth;
    int           state;      /* 0=ws/val, 1=str, 2=esc, 3=uhex, 4=prim */
    int           in_key;
    uint32_t      u_acc;
    int           u_cnt;
    uint32_t      hi_surr;
    char          buf[SJSON_MAX_VAL];
    size_t        blen;
    sjson_val_cb  cb;
    void         *ctx;
    int           error;
} sjson_t;

void   sjson_init(sjson_t *p, sjson_val_cb cb, void *ctx);
int    sjson_feed(sjson_t *p, const char *data, size_t len);
int    sjson_finish(sjson_t *p);
size_t sjson_escape(const char *src, char *dst, size_t cap);

/* ---- Gemini streamGenerateContent?alt=sse Client ---- */
typedef int (*gemini_token_cb)(const char *utf8_chunk, size_t len, void *ctx);

typedef struct {
    const char *api_key;
    const char *model;                /* e.g. "gemini-2.5-flash" */
    const char *base_url;             /* NULL -> "https://generativelanguage.googleapis.com" */
    const char *system_instruction;   /* optional, e.g. recalled HDC FlashDB context */
    const char *prompt;
    const char *ca_file;              /* optional custom CA for TLS */
    int         insecure_skip_verify; /* 0 = verify peer cert (default) */
    int         timeout_ms;
} gemini_req_t;

typedef struct {
    int    http_status;
    size_t total_chars;
    int    chunks_seen;
    char   tls_version[32];
    char   error_msg[256];
} gemini_resp_t;

/* Pure JSON payload parser helper (reusable on ESP32 esp_http_client too!) */
int gemini_extract_sse_json(const char *json, size_t len, gemini_token_cb on_tok,
                            char *err_buf, size_t err_cap, void *ctx);

/* Builds properly escaped Gemini generateContent JSON request body */
size_t gemini_build_request_json(const char *system_inst, const char *prompt, char *out, size_t cap);

#ifndef ESP_PLATFORM
int gemini_stream_chat(const gemini_req_t *req, gemini_resp_t *resp, gemini_token_cb on_tok, void *ctx);
#endif

#endif
