#include <assert.h>
#include <stdio.h>
#include "../core/soph_active.h"
int main(void) {
    soph_active_t state, split;
    soph_action_t first, steady, constrained;
    const int16_t sensors[8] = {1024, -1024, 2048, -2048, 4096, -4096, 0, 2048};
    soph_active_init(&state);
    soph_active_init(&split);
    assert(!soph_active_step(&state, sensors, SOPH_Q, SOPH_Q, 1, &first));
    assert(!soph_active_step(&state, sensors, SOPH_Q, SOPH_Q, 255, &steady));
    assert(!soph_active_step(&split, sensors, SOPH_Q, SOPH_Q, 256, &constrained));
    assert(steady.free_energy == constrained.free_energy);
    assert(steady.free_energy < first.free_energy / 4);
    for (unsigned i = 0; i < SOPH_NEURONS; ++i) assert(state.z[i] == split.z[i]);
    assert(state.z[28] > 0 && state.z[29] < 0);
    assert(soph_active_step(&state, sensors, SOPH_Q, SOPH_Q, 257, &constrained) == -1);
    assert(state.ticks == 256);
    assert(!soph_active_step(&state, sensors, 0, SOPH_Q, 1, &constrained));
    assert(!constrained.compute && !constrained.explore && !constrained.adapt);
    assert(!soph_active_step(&state, sensors, SOPH_Q, 0, 1, &constrained));
    assert(!constrained.compute && !constrained.explore);
    puts("[soph] bounded integration, hierarchy, deterministic partitioning and homeostasis PASS");
}
