#include "genspan.h"

#include <string.h>

int vn_genspan_check(vn_genspan_t span, uint8_t current_gen, uint32_t index) {
    if (vn_genspan_gen(span) != current_gen) return -1; /* stale / UAF */
    if (index >= vn_genspan_len(span)) return -2;       /* out of bounds */
    return 0;
}

int vn_genspan_load_u8(const uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                       uint32_t index, uint8_t *out) {
    int rc = vn_genspan_check(span, current_gen, index);
    if (rc != 0) return rc;
    if (!out) return -3;
    *out = arena[vn_genspan_base(span) + index];
    return 0;
}

int vn_genspan_store_u8(uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                        uint32_t index, uint8_t value) {
    int rc = vn_genspan_check(span, current_gen, index);
    if (rc != 0) return rc;
    if (!arena) return -3;
    arena[vn_genspan_base(span) + index] = value;
    return 0;
}

int vn_genspan_load_u16(const uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                        uint32_t index, uint16_t *out) {
    if (vn_genspan_gen(span) != current_gen) return -1;
    if (index >= vn_genspan_len(span) || index + 1u >= vn_genspan_len(span)) return -2;
    if (!out) return -3;
    const uint8_t *p = arena + vn_genspan_base(span) + index;
    *out = (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
    return 0;
}

int vn_genspan_store_u16(uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                         uint32_t index, uint16_t value) {
    if (vn_genspan_gen(span) != current_gen) return -1;
    if (index >= vn_genspan_len(span) || index + 1u >= vn_genspan_len(span)) return -2;
    if (!arena) return -3;
    uint8_t *p = arena + vn_genspan_base(span) + index;
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    return 0;
}

int vn_genspan_load_u32(const uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                        uint32_t index, uint32_t *out) {
    if (vn_genspan_gen(span) != current_gen) return -1;
    if (index >= vn_genspan_len(span) || index + 3u >= vn_genspan_len(span)) return -2;
    if (!out) return -3;
    const uint8_t *p = arena + vn_genspan_base(span) + index;
    *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return 0;
}

int vn_genspan_store_u32(uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                         uint32_t index, uint32_t value) {
    if (vn_genspan_gen(span) != current_gen) return -1;
    if (index >= vn_genspan_len(span) || index + 3u >= vn_genspan_len(span)) return -2;
    if (!arena) return -3;
    uint8_t *p = arena + vn_genspan_base(span) + index;
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
    return 0;
}

int vn_genspan_load_u64(const uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                        uint32_t index, uint64_t *out) {
    if (vn_genspan_gen(span) != current_gen) return -1;
    if (index >= vn_genspan_len(span) || index + 7u >= vn_genspan_len(span)) return -2;
    if (!out) return -3;
    const uint8_t *p = arena + vn_genspan_base(span) + index;
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    *out = v;
    return 0;
}

int vn_genspan_store_u64(uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                         uint32_t index, uint64_t value) {
    if (vn_genspan_gen(span) != current_gen) return -1;
    if (index >= vn_genspan_len(span) || index + 7u >= vn_genspan_len(span)) return -2;
    if (!arena) return -3;
    uint8_t *p = arena + vn_genspan_base(span) + index;
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)value;
        value >>= 8;
    }
    return 0;
}

vn_genspan_t vn_genspan_slice(vn_genspan_t span, uint8_t current_gen,
                              uint32_t start, uint32_t len) {
    if (vn_genspan_gen(span) != current_gen) return VN_GENSPAN_NULL;
    if (len == 0u) return VN_GENSPAN_NULL;
    if (start >= vn_genspan_len(span)) return VN_GENSPAN_NULL;
    if (len > vn_genspan_len(span) - start) return VN_GENSPAN_NULL;
    return vn_genspan_pack(vn_genspan_base(span) + start, len, current_gen);
}

int vn_genspan_fill_u8(uint8_t *arena, vn_genspan_t span, uint8_t current_gen,
                       uint8_t value) {
    if (vn_genspan_gen(span) != current_gen) return -1;
    if (!vn_genspan_valid(span)) return -2;
    if (!arena) return -3;
    memset(arena + vn_genspan_base(span), value, vn_genspan_len(span));
    return 0;
}
