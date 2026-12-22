#ifndef VINEXT_SCRATCH_ARENA_H
#define VINEXT_SCRATCH_ARENA_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.1 — Shared Static Scratch Arena (<= 64 KB, 0 malloc)
 *
 * ONE common scratch pool for E-Graph, Bi-Temporal KG, Category Functor,
 * GWP-1.0 and GENESIS-COSMOS. Bump allocation with scoped reset — no
 * fragmentation metadata, no free lists, no heap.
 *
 * DGM >=3 approaches compared:
 *   1. bump arena + scoped reset (CHOSEN): O(1) alloc, zero metadata,
 *      deterministic peak measurement, works under ASan,
 *   2. segregated free-lists: rejected — per-block headers eat the 64 KB
 *      budget and free/coalescing is an adversarial fragmentation surface,
 *   3. power-of-two size classes with buddy merge: rejected — merge logic
 *      is O(log n) with mutation races across scopes, overkill for a
 *      single-threaded fail-closed hot path.
 *
 * Fail-closed: exhaustion returns NULL (caller must degrade), the pool is
 * guarded by a trailing canary that tests assert intact.
 */

#define SA_POOL_BYTES      (64u * 1024u)
#define SA_CANARY          0xA5u

typedef struct {
    uint32_t used;            /* bytes handed out since last reset       */
    uint32_t peak;            /* high-water mark across all scopes       */
    uint32_t scope_stack[16]; /* saved watermarks for nested scopes      */
    uint8_t  scope_depth;
    uint32_t oom;             /* failed allocations (must stay 0 in tests)*/
    uint8_t  pool[SA_POOL_BYTES];   /* payload — metadata BEFORE pool so */
    uint8_t  canary;               /* overflow lands on the canary       */
} scratch_arena_t;

/* The single shared instance (static RAM, 0 malloc, 0 TLS). */
scratch_arena_t *sa_shared(void);

void  sa_init(scratch_arena_t *a);
void *sa_alloc(scratch_arena_t *a, size_t n);        /*8-byte aligned   */
char *sa_strdup(scratch_arena_t *a, const char *s);
/* Nested scope: everything allocated inside is released on sa_scope_pop. */
int   sa_scope_push(scratch_arena_t *a);
int   sa_scope_pop(scratch_arena_t *a);
void  sa_reset(scratch_arena_t *a);                  /* full reset      */
/* Diagnostics: bytes used, peak, canary intact (1) / smashed (0). */
uint32_t sa_used(const scratch_arena_t *a);
uint32_t sa_peak(const scratch_arena_t *a);
int      sa_canary_ok(const scratch_arena_t *a);

#endif /* VINEXT_SCRATCH_ARENA_H */
