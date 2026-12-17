#include "esp_err.h"
typedef void *httpd_handle_t;
typedef struct { size_t content_len; void *user_ctx; } httpd_req_t;
typedef esp_err_t (*httpd_handler_t)(httpd_req_t *r);
typedef enum { HTTP_GET = 1, HTTP_POST = 2 } httpd_method_t;
typedef struct { const char *uri; httpd_method_t method; httpd_handler_t handler; void *user_ctx; } httpd_uri_t;
typedef struct { int server_port; size_t stack_size; uint16_t max_uri_handlers; } httpd_config_t;
typedef enum { HTTPD_400_BAD_REQUEST = 400, HTTPD_500_INTERNAL_SERVER_ERROR = 500 } httpd_err_code_t;
#define HTTPD_DEFAULT_CONFIG() { 80, 4096, 8 }
#define HTTPD_RESP_USE_STRLEN (-1)
esp_err_t httpd_start(httpd_handle_t *h, const httpd_config_t *cfg);
esp_err_t httpd_register_uri_handler(httpd_handle_t h, const httpd_uri_t *u);
int httpd_req_recv(httpd_req_t *r, char *buf, size_t len);
esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *type);
esp_err_t httpd_resp_send(httpd_req_t *r, const char *buf, ptrdiff_t len);
esp_err_t httpd_resp_send_err(httpd_req_t *r, httpd_err_code_t code, const char *msg);
