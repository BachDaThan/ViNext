/* ViNext v10.1 — Shared Static Scratch Arena implementation. */
#include "scratch_arena.h"

#include <stdio.h>
#include <string.h>

static scratch_arena_t g_sa;   /* the one shared instance: static RAM */

scratch_arena_t *sa_shared(void) { return &g_sa; }

void sa_init(scratch_arena_t *a) {
    if (!a) return;
    memset(a, 0, sizeof(*a));
    a->canary = SA_CANARY;
}

static void *sa_alloc_raw(scratch_arena_t *a, size_t n) {
    if (!a) return NULL;
    size_t aligned = (n + 7u) & ~(size_t)7u;          /* 8-byte align */
    if (aligned > SA_POOL_BYTES || a->used + aligned > SA_POOL_BYTES) {
        a->oom++;
        return NULL;                                   /* fail-closed */
    }
    void *p = a->pool + a->used;
    a->used += (uint32_t)aligned;
    if (a->used > a->peak) a->peak = a->used;
    return p;
}

void *sa_alloc(scratch_arena_t *a, size_t n) {
    void *p = sa_alloc_raw(a, n);
    if (p) memset(p, 0, n);                            /* zeroed */
    return p;
}

char *sa_strdup(scratch_arena_t *a, const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *p = (char *)sa_alloc_raw(a, n);
    if (p) memcpy(p, s, n);
    return p;
}

int sa_scope_push(scratch_arena_t *a) {
    if (!a || a->scope_depth >= 16u) return -1;
    a->scope_stack[a->scope_depth++] = a->used;
    return 0;
}

int sa_scope_pop(scratch_arena_t *a) {
    if (!a || a->scope_depth == 0) return -1;
    a->used = a->scope_stack[--a->scope_depth];
    return 0;
}

void sa_reset(scratch_arena_t *a) {
    if (!a) return;
    a->used = 0;
    a->scope_depth = 0;
    /* peak + oom intentionally preserved: diagnostics survive resets */
}

uint32_t sa_used(const scratch_arena_t *a) { return a ? a->used : 0; }
uint32_t sa_peak(const scratch_arena_t *a) { return a ? a->peak : 0; }

int sa_canary_ok(const scratch_arena_t *a) {
    return a && a->canary == SA_CANARY;
}
