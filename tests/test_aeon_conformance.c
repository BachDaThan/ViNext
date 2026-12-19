#include <assert.h>
#include <stdio.h>
#include "../security/aeon_conformance.h"

int main(void) {
    const uint64_t id = UINT64_C(0xaed32c10);
    uint8_t ops[WS_CODEC_MAX];
    unsigned n = ws_codec_generate(id, ops);
    for (unsigned family = 0; family < WS_DYN_FAMILIES; ++family) {
        assert(aeon_audit(family, id, ops, n));
        uint8_t last = ops[n - 1];
        ops[n - 1] = (uint8_t)((last + 1) % WS_CODEC_OPS);
        assert(!aeon_audit(family, id, ops, n));
        ops[n - 1] = 255;
        assert(!aeon_audit(family, id, ops, n));
        ops[n - 1] = last;
    }
    assert(!aeon_audit(WS_DYN_FAMILIES, id, ops, n));
    puts("[aeon audit] exhaustive interpreter agreement and invalid-program rejection PASS");
}
