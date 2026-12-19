#ifndef VINEXT_EVOLVE_ENGINE_H
#define VINEXT_EVOLVE_ENGINE_H

#include <stdint.h>

#define EV_OMNI_GRAPH_VERSION 1u
#define EV_OMNI_GRAPH_VERTICES 4u

#define EV_DYNAMIC_VERSION 2u
#define EV_DYNAMIC_TRIALS 5u
#define EV_DYNAMIC_BUDGET 256u

static inline int ev_dynamic_zpd(unsigned solved) {
    return solved >= 1 && solved <= 4;
}

#endif
