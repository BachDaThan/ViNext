#ifndef VINEXT_EPOCH_ARENA_H
#define VINEXT_EPOCH_ARENA_H

/*
 * ViNext v11.0 — Epoch-Typed Zero-Lock Arenas
 *
 * A bump arena whose handles are vn_genspan_t values stamped with the arena
 * epoch.  Reset is O(1): the epoch counter advances and the bump pointer goes
 * back to zero; no block is walked and no memory is cleared.  Every span
 * issued before the reset therefore carries a stale generation and is rejected
 * by vn_epoch_arena_live() / vn_genspan_check(), which is what makes
 * use-after-free impossible without a lock.
 *
 * Zero-lock contract: an arena has exactly one writer at a time.  Parallel
 * threads that must not touch each other's memory use per-thread arenas; the
 * epoch stamp then also proves that two threads never address the same span.
 * No mutex, no atomic, no malloc.
 *
 * DGM >=3 approaches compared:
 *   1. epoch bump + generation-stamped spans (CHOSEN): O(1) reset, O(1) UAF
 *      detection, one register per handle,
 *   2. free-list with per-block generation headers: O(1) alloc but reset is
 *      O(blocks) and headers consume the budget,
 *   3. lock-free stack of blocks: needs atomics and ABA protection, rejected
 *      for a fail-closed single-writer compile-time hot path.
 */

#include "genspan.h"

#include <stddef.h>
#include <stdint.h>

#define VN_EPOCH_ARENA_MAX_BYTES (64u * 1024u)

typedef struct {
    uint8_t  *storage;
    uint32_t  capacity;
    uint32_t  offset;    /* bump pointer, bytes handed out */
    uint32_t  watermark; /* high-water mark across resets */
    uint16_t  epoch;     /* monotonically increasing; low 8 bits go to spans */
    uint32_t  allocs;
    uint32_t  resets;
    uint32_t  oom;       /* failed allocations (must stay 0 in tests) */
} vn_epoch_arena_t;

void vn_epoch_arena_init(vn_epoch_arena_t *a, uint8_t *storage, uint32_t capacity);

/* Allocate `bytes` (aligned up to `align`, a power of two) and return a span
 * stamped with the current epoch.  Returns VN_GENSPAN_NULL on exhaustion or
 * invalid arguments. */
vn_genspan_t vn_epoch_arena_alloc(vn_epoch_arena_t *a, uint32_t bytes, uint32_t align);
vn_genspan_t vn_epoch_arena_alloc_zeroed(vn_epoch_arena_t *a, uint32_t bytes, uint32_t align);

/* O(1) full reset: epoch++ and offset = 0.  Spans from earlier epochs become
 * stale immediately.  Watermark/allocs/resets/oom are diagnostics and
 * intentionally survive the reset. */
void vn_epoch_arena_reset(vn_epoch_arena_t *a);

/* O(1) scoped reset: everything allocated after the mark is released. */
uint32_t vn_epoch_arena_mark(const vn_epoch_arena_t *a);
void     vn_epoch_arena_restore(vn_epoch_arena_t *a, uint32_t mark);

/* 1 when the span is live in the CURRENT epoch and fully inside the arena. */
int      vn_epoch_arena_live(const vn_epoch_arena_t *a, vn_genspan_t span);
/* Raw pointer for a live span, NULL otherwise (never a dangling pointer). */
void    *vn_epoch_arena_ptr(const vn_epoch_arena_t *a, vn_genspan_t span);

uint8_t  vn_epoch_arena_gen(const vn_epoch_arena_t *a);
uint16_t vn_epoch_arena_epoch(const vn_epoch_arena_t *a);
uint32_t vn_epoch_arena_used(const vn_epoch_arena_t *a);
uint32_t vn_epoch_arena_available(const vn_epoch_arena_t *a);
uint32_t vn_epoch_arena_watermark(const vn_epoch_arena_t *a);
uint32_t vn_epoch_arena_allocs(const vn_epoch_arena_t *a);
uint32_t vn_epoch_arena_resets(const vn_epoch_arena_t *a);
uint32_t vn_epoch_arena_oom(const vn_epoch_arena_t *a);

#endif /* VINEXT_EPOCH_ARENA_H */
