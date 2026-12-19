#ifndef VN_EVLA_SNAPSHOT_H
#define VN_EVLA_SNAPSHOT_H
#include "embodied_vla.h"

/* PID state, including integral and previous error, at a completed step. */
size_t evla_dehydrate(const evla_catom_t *cats, unsigned count, evla_shape_t shape,
                      uint32_t step, uint8_t *packet, size_t capacity);
int evla_rehydrate(evla_catom_t *cats, unsigned capacity, unsigned *count, evla_shape_t *shape,
                   uint32_t *step, const uint8_t *packet, size_t size);
#endif
