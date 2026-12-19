#ifndef VN_SOPH_SNAPSHOT_H
#define VN_SOPH_SNAPSHOT_H
#include "soph_active.h"
#include <stddef.h>
size_t soph_dehydrate(const soph_active_t *state, uint8_t *packet, size_t capacity);
int soph_rehydrate(soph_active_t *state, const uint8_t *packet, size_t size);
#endif
