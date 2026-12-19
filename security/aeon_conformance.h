#ifndef VN_AEON_CONFORMANCE_H
#define VN_AEON_CONFORMANCE_H
#include "../core/world_sim.h"

/* Independent bit-vector interpreter for the closed bytecode grammar.
 * This is an exhaustive functional audit, not cryptographic certification. */
static inline unsigned aeon_audit_byte(unsigned x, unsigned key, unsigned op) {
    switch (op) {
    case 0: return (x | key) & ~(x & key);
    case 1: return (x + key) % 256u;
    case 2: return (x + 1u) % 256u;
    default: return (2u * x) % 256u + x / 128u;
    }
}

static inline unsigned aeon_audit_eval(unsigned family, const uint8_t *ops, unsigned len,
                                       unsigned x, unsigned y) {
    unsigned low = x % 16u, high = x / 16u;
    unsigned state = family == WS_DYN_HASH ? low + high : x;
    for (unsigned i = 0; i < len; ++i) {
        unsigned key = family == WS_DYN_HASH && i % 2u ? low ^ high ^ y : y;
        state = aeon_audit_byte(state, key, ops[i]);
    }
    return family == WS_DYN_STREAM ? ((x + state) / 2u) * 256u + state : state;
}

static inline int aeon_audit(unsigned family, uint64_t id, const uint8_t *ops, unsigned len) {
    if (family >= WS_DYN_FAMILIES || !ops || !len || len > WS_CODEC_MAX) return 0;
    for (unsigned i = 0; i < len; ++i) if (ops[i] >= WS_CODEC_OPS) return 0;
    uint8_t expected[WS_CODEC_MAX];
    unsigned n = ws_codec_generate(id, expected);
    unsigned keys = family == WS_DYN_HASH ? 16u : 256u;
    for (unsigned key = 0; key < keys; ++key) {
        uint32_t seen[8] = {0};
        for (unsigned x = 0; x < 256; ++x) {
            unsigned candidate = aeon_audit_eval(family, ops, len, x, key);
            if (candidate != aeon_audit_eval(family, expected, n, x, key) ||
                candidate != ws_dynamic_eval(family, ops, len, (uint8_t)x, (uint8_t)key)) return 0;
            if (family == WS_DYN_CODEC) {
                uint32_t mask = UINT32_C(1) << (candidate % 32u);
                if (seen[candidate / 32u] & mask) return 0;
                seen[candidate / 32u] |= mask;
            } else if (family == WS_DYN_HASH && candidate !=
                       aeon_audit_eval(family, ops, len, (x % 16u) * 16u + x / 16u, key)) return 0;
        }
    }
    return 1;
}
#endif
