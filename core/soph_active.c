#include "soph_active.h"

_Static_assert(sizeof(soph_active_t) + 512 < 16384, "SOPH working set");

static int32_t clip(int32_t value, int32_t lo, int32_t hi) {
    return value < lo ? lo : value > hi ? hi : value;
}

static int32_t magnitude(int32_t value) { return value < 0 ? -value : value; }

void soph_active_init(soph_active_t *s) {
    for (unsigned i = 0; i < SOPH_NEURONS; ++i) s->z[i] = 0;
    for (unsigned i = 0; i < SOPH_CHANNELS; ++i) s->precision[i] = SOPH_Q;
    for (unsigned i = 0; i < SOPH_DRIVES; ++i) s->drives[i] = 0;
    s->drives[SOPH_ENERGY] = SOPH_Q;
    s->drives[SOPH_INTEGRITY] = SOPH_Q;
    s->ticks = 0;
}

int soph_active_step(soph_active_t *s, const int16_t sensors[SOPH_CHANNELS],
                     uint16_t energy, uint16_t integrity, unsigned elapsed, soph_action_t *out) {
    if (!s || !sensors || !out || !elapsed || elapsed > 256 || energy > SOPH_Q || integrity > SOPH_Q ||
        s->ticks > UINT32_MAX - elapsed) return -1;
    for (unsigned i = 0; i < SOPH_NEURONS; ++i)
        if (s->z[i] < -SOPH_Q || s->z[i] > SOPH_Q) return -1;
    for (unsigned i = 0; i < SOPH_DRIVES; ++i)
        if (s->drives[i] < 0 || s->drives[i] > SOPH_Q) return -1;
    for (unsigned i = 0; i < SOPH_CHANNELS; ++i)
        if (sensors[i] < -SOPH_Q || sensors[i] > SOPH_Q ||
            s->precision[i] < SOPH_Q / 4 || s->precision[i] > SOPH_Q) return -1;
    uint32_t free_energy = 0;
    for (unsigned t = 0; t < elapsed; ++t) {
        int32_t next[SOPH_NEURONS], surprise = 0;
        free_energy = 0;
        for (unsigned i = 0; i < SOPH_CHANNELS; ++i) {
            int32_t error = sensors[i] - s->z[i];
            int32_t weighted = error * s->precision[i] / SOPH_Q;
            free_energy += (uint32_t)(weighted * error / (2 * SOPH_Q));
            surprise += magnitude(error);
            for (unsigned layer = 0; layer < 4; ++layer) {
                unsigned j = layer * SOPH_CHANNELS + i;
                int32_t below = layer ? s->z[j - SOPH_CHANNELS] - s->z[j] : weighted;
                int32_t above = layer < 3 ? s->z[j + SOPH_CHANNELS] - s->z[j] : 0;
                /* State-dependent inverse time constant; synchronous Euler step. */
                int32_t gain = 16 + magnitude(s->z[layer * SOPH_CHANNELS + (i + 1) % SOPH_CHANNELS]) / 256;
                next[j] = clip(s->z[j] + (below + above) * gain / 256, -SOPH_Q, SOPH_Q);
            }
            int32_t target = clip(SOPH_Q - magnitude(error) / 2, SOPH_Q / 4, SOPH_Q);
            s->precision[i] += (target - s->precision[i]) / 32;
        }
        for (unsigned j = 0; j < SOPH_NEURONS; ++j) s->z[j] = next[j];
        surprise = clip(surprise / SOPH_CHANNELS, 0, SOPH_Q);
        const int32_t targets[SOPH_DRIVES] = { energy, integrity, surprise, SOPH_Q - surprise };
        for (unsigned j = 0; j < SOPH_DRIVES; ++j) s->drives[j] += (targets[j] - s->drives[j]) / 16;
    }
    s->ticks += elapsed;
    unsigned capacity = (unsigned)clip(s->drives[SOPH_ENERGY], 0, energy);
    unsigned trust = (unsigned)clip(s->drives[SOPH_INTEGRITY], 0, integrity);
    out->free_energy = free_energy;
    out->compute = (uint16_t)(capacity * trust / SOPH_Q);
    out->adapt = (uint16_t)(capacity * (unsigned)s->drives[SOPH_SURPRISE] / SOPH_Q);
    out->explore = (uint16_t)(out->compute * (unsigned)s->drives[SOPH_CURIOSITY] / SOPH_Q);
    return 0;
}
