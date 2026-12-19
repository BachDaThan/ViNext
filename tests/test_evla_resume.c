#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../targets/evla_snapshot.h"
#include "../ai_train/hdc_memory.h"

struct supply { uint32_t drop_at; unsigned battery; };
static int power_available(void *opaque, uint32_t step) {
    struct supply *s = opaque;
    return step < s->drop_at || s->battery > 10;
}

int main(void) {
    uint8_t packet[HDC_SNAPSHOT_LIMIT];
    size_t size = 0;
    struct supply battery = {19, 5};
    evla_matter_report_t continuous, suspended, resumed;
    pg_shard_t a, b;
    assert(!evla_matter_assemble(EVLA_SHAPE_TORUS, 32, 64, 42, &a, &continuous));
    assert(evla_matter_assemble_gated(EVLA_SHAPE_TORUS, 32, 64, 42, NULL, &suspended,
        power_available, &battery, NULL, 0, packet, sizeof packet, &size) == 1);
    hdcmem_snapshot_t info;
    assert(!hdcmem_snapshot_open(packet, size, &info));
    assert(info.generation == 19 && !suspended.shard_verified);
    assert(evla_matter_assemble_gated(EVLA_SHAPE_TORUS, 31, 64, 42, NULL, &resumed,
        NULL, NULL, packet, size, NULL, 0, NULL) == -1);
    battery.battery = 90;
    assert(!evla_matter_assemble_gated(EVLA_SHAPE_TORUS, 32, 64, 42, &b, &resumed,
        NULL, NULL, packet, size, NULL, 0, NULL));
    assert(continuous.shard_verified && resumed.shard_verified);
    assert(continuous.final_mean_err_m == resumed.final_mean_err_m);
    assert(continuous.final_max_sdf_m == resumed.final_max_sdf_m);
    assert(continuous.min_pair_dist_m == resumed.min_pair_dist_m);
    assert(!memcmp(&a, &b, sizeof a));
    puts("[evla] checkpoint at step 19, exact resumed trajectory and signed plan PASS");
}
