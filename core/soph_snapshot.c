#include "soph_snapshot.h"
#include "../ai_train/hdc_memory.h"

enum { SOPH_PAYLOAD = 2 * (SOPH_NEURONS + SOPH_CHANNELS + SOPH_DRIVES) };
static int limits(const soph_active_t *s) {
    for (unsigned i = 0; i < SOPH_NEURONS; ++i) if (s->z[i] < -SOPH_Q || s->z[i] > SOPH_Q) return 0;
    for (unsigned i = 0; i < SOPH_CHANNELS; ++i) if (s->precision[i] < SOPH_Q / 4 || s->precision[i] > SOPH_Q) return 0;
    for (unsigned i = 0; i < SOPH_DRIVES; ++i) if (s->drives[i] < 0 || s->drives[i] > SOPH_Q) return 0;
    return 1;
}
static void emit(uint8_t **p, const int32_t *v, unsigned n) {
    while (n--) {
        uint32_t x = (uint32_t)(*v++ + SOPH_Q);
        *(*p)++ = (uint8_t)x;
        *(*p)++ = (uint8_t)(x >> 8);
    }
}
static void take(const uint8_t **p, int32_t *v, unsigned n) {
    while (n--) {
        *v++ = (int32_t)((unsigned)(*p)[0] | ((unsigned)(*p)[1] << 8)) - SOPH_Q;
        *p += 2;
    }
}
size_t soph_dehydrate(const soph_active_t *s, uint8_t *packet, size_t capacity) {
    if (!s || !packet || capacity < SOPH_PAYLOAD + HDC_SNAPSHOT_OVERHEAD || !limits(s)) return 0;
    uint8_t *p = packet + HDC_SNAPSHOT_HEADER;
    emit(&p, s->z, SOPH_NEURONS);
    emit(&p, s->precision, SOPH_CHANNELS);
    emit(&p, s->drives, SOPH_DRIVES);
    return hdcmem_snapshot_seal(packet, capacity, HDC_SNAPSHOT_SOPH, s->ticks, SOPH_PAYLOAD);
}
int soph_rehydrate(soph_active_t *s, const uint8_t *packet, size_t size) {
    hdcmem_snapshot_t snapshot;
    if (!s || hdcmem_snapshot_open(packet, size, &snapshot) || snapshot.kind != HDC_SNAPSHOT_SOPH ||
        snapshot.size != SOPH_PAYLOAD) return -1;
    soph_active_t next;
    const uint8_t *p = snapshot.payload;
    take(&p, next.z, SOPH_NEURONS);
    take(&p, next.precision, SOPH_CHANNELS);
    take(&p, next.drives, SOPH_DRIVES);
    next.ticks = snapshot.generation;
    if (!limits(&next)) return -1;
    *s = next;
    return 0;
}
