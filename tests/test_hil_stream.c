#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../targets/hil_stream.h"

static void peer(int fd, uint32_t sequence) {
    uint8_t packet[64];
    hil_frame_t view;
    size_t used;
    for (size_t i = 0; i < HIL_OVERHEAD; ++i) assert(read(fd, packet + i, 1) == 1);
    assert(hil_open(packet, HIL_OVERHEAD, &view, &used) == 1 && view.direction == HIL_REQUEST);
    packet[HIL_HEADER] = 42;
    size_t n = hil_seal(packet, sizeof packet, view.kernel, HIL_RESPONSE, sequence, 1);
    for (size_t i = 0; i < n; ++i) assert(write(fd, packet + i, 1) == 1);
    close(fd);
    _exit(0);
}
static void connected_tcp(int sockets[2]) {
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    assert(listener >= 0);
    struct sockaddr_in address = { .sin_family = AF_INET, .sin_addr = { htonl(INADDR_LOOPBACK) } };
    assert(!bind(listener, (struct sockaddr *)&address, sizeof address));
    assert(!listen(listener, 1));
    socklen_t size = sizeof address;
    assert(!getsockname(listener, (struct sockaddr *)&address, &size));
    sockets[0] = socket(AF_INET, SOCK_STREAM, 0);
    assert(sockets[0] >= 0 && !connect(sockets[0], (struct sockaddr *)&address, size));
    sockets[1] = accept(listener, NULL, NULL);
    assert(sockets[1] >= 0);
    close(listener);
}
int main(void) {
    for (unsigned mode = 0; mode < 3; ++mode) {
        int sockets[2];
        if (!mode) connected_tcp(sockets);
        else assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, sockets));
        assert(!fcntl(sockets[0], F_SETFL, O_NONBLOCK));
        pid_t child = mode == 2 ? 0 : fork();
        assert(child >= 0);
        if (mode != 2 && !child) {
            close(sockets[0]);
            peer(sockets[1], mode == 1 ? 8u : 7u);
        }
        if (mode != 2) close(sockets[1]);
        uint8_t request[64], response[64];
        size_t len = hil_seal(request, sizeof request, HIL_QEC, HIL_REQUEST, 7, 0);
        hil_frame_t view = {0};
        int rc = hil_exchange(sockets[0], request, len, response, sizeof response, &view, mode == 2 ? 20 : 5000);
        if (!mode) assert(!rc && view.payload[0] == 42 && view.size == 1);
        else assert(rc == -1 && view.payload == NULL);
        close(sockets[0]);
        if (mode == 2) close(sockets[1]);
        else {
            int status;
            assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        }
    }
    puts("[hil stream] real stream framing, sequence mismatch rejection, deadline PASS");
}
