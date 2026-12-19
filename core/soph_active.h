#ifndef VN_SOPH_ACTIVE_H
#define VN_SOPH_ACTIVE_H

#include <stdint.h>

enum { SOPH_CHANNELS = 8, SOPH_NEURONS = 32, SOPH_Q = 4096 };
enum soph_drive { SOPH_ENERGY, SOPH_INTEGRITY, SOPH_SURPRISE, SOPH_CURIOSITY, SOPH_DRIVES };

typedef struct {
    int32_t z[SOPH_NEURONS];
    int32_t precision[SOPH_CHANNELS];
    int32_t drives[SOPH_DRIVES];
    uint32_t ticks;
} soph_active_t;

typedef struct {
    uint32_t free_energy;
    uint16_t compute, adapt, explore;
} soph_action_t;

void soph_active_init(soph_active_t *state);
/* Q12 sensors [-1,1], reliability inputs [0,1], elapsed in 1/256 s ticks.
 * Advances at most 256 ticks per call; returns -1 without mutation otherwise. */
int soph_active_step(soph_active_t *state, const int16_t sensors[SOPH_CHANNELS],
                     uint16_t energy, uint16_t integrity, unsigned elapsed, soph_action_t *out);
#endif
