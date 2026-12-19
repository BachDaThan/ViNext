#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include <stdio.h>
#include <time.h>
#include "../ai_train/hdc_memory.h"
#include "../targets/evla_snapshot.h"

static uint64_t ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return 0;
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

int main(void) {
    static evla_catom_t cats[EVLA_MAX_CATOMS], live[EVLA_MAX_CATOMS];
    uint8_t packet[HDC_SNAPSHOT_LIMIT];
    uint64_t pack = 0, restore = 0;
    enum { N = 1000 };
    for (unsigned i = 0; i < EVLA_MAX_CATOMS; ++i) {
        cats[i].pos.x = (float)i;
        cats[i].target.y = (float)i / 3.0f;
    }
    for (uint32_t i = 0; i < N; ++i) {
        unsigned count;
        evla_shape_t shape;
        uint32_t step;
        uint64_t a = ns();
        size_t size = evla_dehydrate(cats, EVLA_MAX_CATOMS, EVLA_SHAPE_TORUS, i, packet, sizeof packet);
        uint64_t b = ns();
        if (!size || evla_rehydrate(live, EVLA_MAX_CATOMS, &count, &shape, &step, packet, size)) return 1;
        uint64_t c = ns();
        if (!a || a > b || b > c || count != EVLA_MAX_CATOMS || shape != EVLA_SHAPE_TORUS || step != i ||
            live[i % EVLA_MAX_CATOMS].pos.x != cats[i % EVLA_MAX_CATOMS].pos.x) return 1;
        pack += b - a;
        restore += c - b;
    }
    printf("[aeon benchmark] %u samples, 128 catoms, RAM only: seal mean=%" PRIu64
           " ns; verify+restore mean=%" PRIu64 " ns\n", N, pack / N, restore / N);
}
