#define _POSIX_C_SOURCE 200809L
#include "hil_stream.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>

static int64_t clock_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return -1;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int transfer(int fd, const uint8_t *tx, uint8_t *rx, size_t len, int64_t deadline) {
    size_t done = 0;
    while (done < len) {
        int64_t now = clock_ms();
        if (now < 0 || now >= deadline) return -1;
        struct pollfd f = { fd, tx ? POLLOUT : POLLIN, 0 };
        int ready = poll(&f, 1, (int)(deadline - now));
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0 || !(f.revents & f.events)) return -1;
        ssize_t n = tx ? write(fd, tx + done, len - done) : read(fd, rx + done, len - done);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) continue;
        if (n <= 0) return -1;
        done += (size_t)n;
    }
    return 0;
}

int hil_exchange(int fd, const uint8_t *request, size_t request_size,
                 uint8_t *response, size_t response_capacity, hil_frame_t *view,
                 unsigned timeout_ms) {
    hil_frame_t req, got;
    size_t consumed;
    if (!response || !view || response_capacity < HIL_OVERHEAD || !timeout_ms || timeout_ms > 60000 ||
        hil_open(request, request_size, &req, &consumed) != 1 || consumed != request_size || req.direction != HIL_REQUEST)
        return -1;
    int flags = fcntl(fd, F_GETFL);
    int64_t now = clock_ms();
    if (flags < 0 || !(flags & O_NONBLOCK) || now < 0) return -1;
    int64_t deadline = now + timeout_ms;
    if (transfer(fd, request, NULL, request_size, deadline) ||
        transfer(fd, NULL, response, HIL_HEADER, deadline) ||
        hil_open(response, HIL_HEADER, &got, &consumed) < 0) return -1;
    size_t size = (size_t)response[6] + ((size_t)response[7] << 8);
    if (HIL_OVERHEAD + size > response_capacity ||
        transfer(fd, NULL, response + HIL_HEADER, size + 4, deadline) ||
        hil_open(response, HIL_OVERHEAD + size, &got, &consumed) != 1 ||
        got.kernel != req.kernel || got.sequence != req.sequence || got.direction == HIL_REQUEST) return -1;
    *view = got;
    return 0;
}
