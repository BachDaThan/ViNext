#include <assert.h>
#include <stdio.h>
#include "../core/aeon_mspd.h"

int main(void) {
    /* Both measured paths return x, but their intermediate paths differ. */
    const aeon_stage_t double_xor = {{0, 0}, 2}, increment_twice = {{2, 2}, 2};
    aeon_stage_t a[8], b[8];
    for (unsigned i = 0; i < 8; ++i) a[i] = b[i] = double_xor;
    const uint8_t identity[8] = {3,3,3,3,3,3,3,3};
    aeon_path_t x, y;
    aeon_path(WS_DYN_CODEC, double_xor.ops, 2, &x);
    aeon_path(WS_DYN_CODEC, identity, 8, &y);
    for (unsigned p = 0; p < AEON_PROBES; ++p) assert(x.point[2][p] == y.point[2][p]);
    assert(aeon_divergence(&x, &x) == 0 && aeon_divergence(&x, &y) > 0);
    assert(aeon_divergence(&x, &y) == aeon_divergence(&y, &x));
    hdc_vec_t hx, hy;
    aeon_descriptor(WS_DYN_CODEC, &x, &hx);
    aeon_descriptor(WS_DYN_CODEC, &y, &hy);
    assert(hdc_hamming(&hx, &hy) > 0);
    assert(aeon_grade(a, b, 8));
    b[6] = increment_twice;
    assert(!aeon_grade(a, b, 8));
    b[6] = double_xor;
    b[7].ops[1] = WS_CODEC_OPS;
    assert(!aeon_grade(a, b, 8) && !aeon_grade(a, a, AEON_MAX_STAGES + 1));
    puts("[mspd] distinguishes identical endpoints; depth-eight grade rejects late errors PASS");
}
