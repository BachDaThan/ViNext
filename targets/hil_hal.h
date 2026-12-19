#ifndef VINEXT_HIL_HAL_H
#define VINEXT_HIL_HAL_H
#include <stddef.h>
#include <stdint.h>

enum hil_kernel { HIL_ISING = 1, HIL_MZI, HIL_AER, HIL_VQE, HIL_QEC, HIL_MATTER };
enum hil_direction { HIL_REQUEST = 1, HIL_RESPONSE, HIL_FAULT };
enum { HIL_HEADER = 12, HIL_OVERHEAD = 16, HIL_MAX_PAYLOAD = 4096 };
typedef struct {
    const uint8_t *payload;
    uint32_t sequence;
    uint16_t size;
    uint8_t kernel, direction;
} hil_frame_t;

/* Serial/TCP use the same length-delimited, little-endian frame. Payload
 * belongs to the device schema; this layer never actuates hardware. */
uint32_t hil_crc32(const uint8_t *bytes, size_t size);
/* Payload is written directly at packet + HIL_HEADER before sealing. */
size_t hil_seal(uint8_t *packet, size_t capacity, uint8_t kernel, uint8_t direction,
                uint32_t sequence, uint16_t payload_size);
/* 1 = frame, 0 = incomplete, -1 = malformed (discard/reconnect transport).
 * On success view borrows packet and consumed excludes trailing frames. */
int hil_open(const uint8_t *packet, size_t available, hil_frame_t *view, size_t *consumed);
#endif
