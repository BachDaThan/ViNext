#include "evla_snapshot.h"
#include "../ai_train/hdc_memory.h"
#include <float.h>
#include <string.h>

_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128,
               "catom checkpoints require IEEE binary32");
enum { EVLA_RECORD = 60, EVLA_META = 4 };
_Static_assert(EVLA_MAX_CATOMS * EVLA_RECORD + EVLA_META + HDC_SNAPSHOT_OVERHEAD <= HDC_SNAPSHOT_LIMIT,
               "catom checkpoint fits FlashDB budget");
static uint32_t bits(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int finite_bits(uint32_t v) { return (v & UINT32_C(0x7f800000)) != UINT32_C(0x7f800000); }
static int emit(uint8_t **p, vec3_t v) {
    const float components[3] = { v.x, v.y, v.z };
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t raw;
        memcpy(&raw, &components[i], sizeof raw);
        if (!finite_bits(raw)) return 0;
        for (unsigned j = 0; j < 4; ++j) *(*p)++ = (uint8_t)(raw >> (8 * j));
    }
    return 1;
}
static vec3_t take(const uint8_t **p) {
    float v[3];
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t raw = bits(*p);
        *p += 4;
        memcpy(&v[i], &raw, sizeof raw);
    }
    return (vec3_t){v[0], v[1], v[2]};
}
size_t evla_dehydrate(const evla_catom_t *cats, unsigned count, evla_shape_t shape,
                      uint32_t step, uint8_t *packet, size_t capacity) {
    if (!cats || !packet || count < 4 || count > EVLA_MAX_CATOMS || (unsigned)shape > EVLA_SHAPE_SCENE ||
        capacity < HDC_SNAPSHOT_OVERHEAD + EVLA_META + EVLA_RECORD * count) return 0;
    uint8_t *p = packet + HDC_SNAPSHOT_HEADER;
    *p++ = (uint8_t)count; *p++ = (uint8_t)shape; *p++ = 0; *p++ = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!emit(&p, cats[i].pos) || !emit(&p, cats[i].vel) || !emit(&p, cats[i].target) ||
            !emit(&p, cats[i].err_int) || !emit(&p, cats[i].err_prev)) return 0;
    }
    return hdcmem_snapshot_seal(packet, capacity, HDC_SNAPSHOT_CATOMS, step,
                               (uint16_t)(EVLA_META + EVLA_RECORD * count));
}
int evla_rehydrate(evla_catom_t *cats, unsigned capacity, unsigned *count, evla_shape_t *shape,
                   uint32_t *step, const uint8_t *packet, size_t size) {
    hdcmem_snapshot_t view;
    if (!cats || !count || !shape || !step || hdcmem_snapshot_open(packet, size, &view) ||
        view.kind != HDC_SNAPSHOT_CATOMS || view.size < EVLA_META) return -1;
    const uint8_t *p = view.payload;
    unsigned n = p[0], kind = p[1];
    if (n < 4 || n > capacity || n > EVLA_MAX_CATOMS || kind > EVLA_SHAPE_SCENE || p[2] || p[3] ||
        view.size != EVLA_META + EVLA_RECORD * n) return -1;
    p += EVLA_META;
    for (unsigned i = 0; i < EVLA_RECORD * n; i += 4) if (!finite_bits(bits(p + i))) return -1;
    for (unsigned i = 0; i < n; ++i) {
        cats[i].pos = take(&p); cats[i].vel = take(&p); cats[i].target = take(&p);
        cats[i].err_int = take(&p); cats[i].err_prev = take(&p);
    }
    *count = n; *shape = (evla_shape_t)kind; *step = view.generation;
    return 0;
}
