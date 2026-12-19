#include <assert.h>
#include <stdio.h>
#include "../targets/hil_hal.h"

int main(void) {
    uint8_t bytes[2 * (HIL_OVERHEAD + HIL_MAX_PAYLOAD)] = {0};
    assert(hil_crc32((const uint8_t *)"123456789", 9) == UINT32_C(0xcbf43926));
    for (uint8_t k = HIL_ISING; k <= HIL_MATTER; ++k) {
        bytes[HIL_HEADER] = k;
        size_t n = hil_seal(bytes, sizeof bytes, k, HIL_REQUEST, UINT32_C(0x89abcdef), HIL_MAX_PAYLOAD);
        assert(n == HIL_OVERHEAD + HIL_MAX_PAYLOAD);
        assert(bytes[8] == 0xef && bytes[11] == 0x89);
        size_t m = hil_seal(bytes + n, sizeof bytes - n, k, HIL_RESPONSE, UINT32_C(0x89abcdef), 0);
        hil_frame_t frame = {0};
        size_t consumed = 0;
        for (size_t i = 0; i < n; ++i) assert(hil_open(bytes, i, &frame, &consumed) == 0);
        assert(consumed == 0 && frame.payload == NULL);
        assert(hil_open(bytes, n + m, &frame, &consumed) == 1 && consumed == n);
        assert(frame.kernel == k && frame.direction == HIL_REQUEST && frame.sequence == UINT32_C(0x89abcdef));
        assert(frame.payload == bytes + HIL_HEADER && frame.payload[0] == k);
        assert(hil_open(bytes + n, m, &frame, &consumed) == 1 && consumed == m && frame.direction == HIL_RESPONSE);
        bytes[HIL_HEADER] ^= 1;
        assert(hil_open(bytes, n, &frame, &consumed) == -1);
        bytes[7] = 0xff;
        assert(hil_open(bytes, HIL_HEADER, &frame, &consumed) == -1);
    }
    assert(!hil_seal(bytes, sizeof bytes, 0, HIL_REQUEST, 0, 0));
    assert(!hil_seal(bytes, HIL_OVERHEAD - 1, HIL_ISING, HIL_REQUEST, 0, 0));
    puts("[hil] routing, framing, partial reads, concatenation and corruption PASS");
}
