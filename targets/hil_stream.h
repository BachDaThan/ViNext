#ifndef VINEXT_HIL_STREAM_H
#define VINEXT_HIL_STREAM_H
#include "hil_hal.h"

/* POSIX serial or connected TCP descriptor. Caller sets the serial link
 * to raw mode and owns the descriptor. Use a nonblocking descriptor and
 * prevent SIGPIPE (e.g. ignore it in the owning process) before writes.
 * On any error after sending starts, close/reset the link: the peer may
 * have received the request even if no response arrived. Never auto-retry. */
int hil_exchange(int fd, const uint8_t *request, size_t request_size,
                 uint8_t *response, size_t response_capacity, hil_frame_t *view,
                 unsigned timeout_ms);
#endif
