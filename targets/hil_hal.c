#include "hil_hal.h"

uint32_t hil_crc32(const uint8_t *bytes, size_t size) {
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= *bytes++;
        for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static uint32_t get32(const uint8_t *p) {
    uint32_t v = 0;
    for (unsigned i = 0; i < 4; ++i) v |= (uint32_t)p[i] << (i * 8);
    return v;
}
static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (i * 8));
}
static int valid(uint8_t kernel, uint8_t direction, uint16_t size) {
    return kernel >= HIL_ISING && kernel <= HIL_MATTER &&
           direction >= HIL_REQUEST && direction <= HIL_FAULT && size <= HIL_MAX_PAYLOAD;
}
size_t hil_seal(uint8_t *p, size_t capacity, uint8_t kernel, uint8_t direction,
                uint32_t sequence, uint16_t size) {
    if (!p || !valid(kernel, direction, size) || capacity < HIL_OVERHEAD + (size_t)size) return 0;
    p[0] = 'V'; p[1] = 'H'; p[2] = 'L'; p[3] = 1;
    p[4] = kernel; p[5] = direction; p[6] = (uint8_t)size; p[7] = (uint8_t)(size >> 8);
    put32(p + 8, sequence);
    put32(p + HIL_HEADER + size, hil_crc32(p, HIL_HEADER + size));
    return HIL_OVERHEAD + (size_t)size;
}
int hil_open(const uint8_t *p, size_t available, hil_frame_t *view, size_t *consumed) {
    if (!p || !view || !consumed) return -1;
    if (available < HIL_HEADER) return 0;
    uint16_t size = (uint16_t)((unsigned)p[6] | ((unsigned)p[7] << 8));
    if (p[0] != 'V' || p[1] != 'H' || p[2] != 'L' || p[3] != 1 || !valid(p[4], p[5], size)) return -1;
    size_t total = HIL_OVERHEAD + (size_t)size;
    if (available < total) return 0;
    if (hil_crc32(p, total - 4) != get32(p + total - 4)) return -1;
    *view = (hil_frame_t){p + HIL_HEADER, get32(p + 8), size, p[4], p[5]};
    *consumed = total;
    return 1;
}
