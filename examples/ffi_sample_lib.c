/* Standalone PIC shared library (-nostdlib -shared -fPIC) for FFI self-host test */
#include <stdint.h>

static int64_t g_bias = 100;
static const int64_t *g_bias_ptr = &g_bias; /* exercises R_X86_64_RELATIVE */

int64_t vinext_add3(int64_t a, int64_t b, int64_t c) {
    return a + b + c;
}

int64_t vinext_biased_fma(int64_t a, int64_t b, int64_t c) {
    return a * b + c + *g_bias_ptr;
}

int64_t vinext_sum6(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f;
}
