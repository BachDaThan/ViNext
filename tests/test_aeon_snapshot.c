#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "../core/soph_snapshot.h"
#include "../targets/evla_snapshot.h"
#include "../ai_train/hdc_memory.h"

int main(void) {
    uint8_t bytes[HDC_SNAPSHOT_LIMIT], copy[HDC_SNAPSHOT_LIMIT];
    soph_active_t original, restored;
    soph_action_t a, b;
    const int16_t sensor[8] = {4096, -1024, 4, 5, 6, 7, 8, 9};
    soph_active_init(&original);
    assert(!soph_active_step(&original, sensor, 80, 4096, 256, &a));
    size_t n = soph_dehydrate(&original, bytes, sizeof bytes);
    assert(n == 140);
    assert(!soph_rehydrate(&restored, bytes, n));
    assert(!soph_active_step(&original, sensor, 4096, 4096, 12, &a));
    assert(!soph_active_step(&restored, sensor, 4096, 4096, 12, &b));
    assert(a.free_energy == b.free_energy && a.compute == b.compute && a.adapt == b.adapt && a.explore == b.explore);
    for (size_t i = 0; i < n; ++i) {
        bytes[i] ^= 1;
        assert(soph_rehydrate(&restored, bytes, n) == -1 && restored.ticks == original.ticks);
        bytes[i] ^= 1;
        assert(soph_rehydrate(&restored, bytes, i) == -1);
    }
    evla_catom_t cats[EVLA_MAX_CATOMS] = {0}, resumed[EVLA_MAX_CATOMS];
    for (unsigned i = 0; i < EVLA_MAX_CATOMS; ++i) {
        cats[i].pos.x = (float)i / 16;
        cats[i].vel.y = -(float)i;
        cats[i].target.z = 1.25f;
        cats[i].err_int.x = -0.0625f;
        cats[i].err_prev.y = 0.125f;
    }
    n = evla_dehydrate(cats, EVLA_MAX_CATOMS, EVLA_SHAPE_TORUS, 123, bytes, sizeof bytes);
    assert(n == 7736);
    char dir[] = "/tmp/vinext-aeon-XXXXXX", path[128];
    assert(mkdtemp(dir));
    assert(snprintf(path, sizeof path, "%s/catoms.hfdb", dir) > 0);
    assert(!hdcmem_snapshot_save(path, bytes, n));
    assert(hdcmem_snapshot_save(path, bytes, n - 1) == -1);
    FILE *f = fopen(path, "rb");
    assert(f && fread(copy, 1, sizeof copy, f) == n && fclose(f) == 0);
    assert(!memcmp(copy, bytes, n));
    assert(unlink(path) == 0 && rmdir(dir) == 0);
    unsigned count = 0;
    uint32_t step = 0;
    evla_shape_t shape = EVLA_SHAPE_SPHERE;
    assert(evla_rehydrate(resumed, EVLA_MAX_CATOMS - 1, &count, &shape, &step, copy, n) == -1 && count == 0);
    assert(!evla_rehydrate(resumed, EVLA_MAX_CATOMS, &count, &shape, &step, copy, n));
    assert(count == EVLA_MAX_CATOMS && shape == EVLA_SHAPE_TORUS && step == 123);
    assert(evla_dehydrate(resumed, count, shape, step, copy, sizeof copy) == n && !memcmp(copy, bytes, n));
    /* A valid checksum is not a substitute for validating decoded state. */
    copy[HDC_SNAPSHOT_HEADER + 4 + 2] = 0x80;
    copy[HDC_SNAPSHOT_HEADER + 4 + 3] = 0x7f;
    assert(hdcmem_snapshot_seal(copy, sizeof copy, HDC_SNAPSHOT_CATOMS, 124, n - HDC_SNAPSHOT_OVERHEAD) == n);
    assert(evla_rehydrate(resumed, EVLA_MAX_CATOMS, &count, &shape, &step, copy, n) == -1 && step == 123);
    puts("[aeon] SOPH continuation, 128-catom checkpoint, tamper rejection, atomic file PASS");
}
