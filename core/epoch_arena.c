#include "epoch_arena.h"

#include <string.h>

void vn_epoch_arena_init(vn_epoch_arena_t *a, uint8_t *storage, uint32_t capacity) {
    if (!a) return;
    memset(a, 0, sizeof(*a));
    a->storage = storage;
    a->capacity = storage ? capacity : 0u;
}

static uint32_t align_up(uint32_t value, uint32_t align) {
    if (align == 0u) align = 1u;
    if (align & (align - 1u)) return 0xffffffffu; /* not a power of two */
    return (value + align - 1u) & ~(align - 1u);
}

vn_genspan_t vn_epoch_arena_alloc(vn_epoch_arena_t *a, uint32_t bytes, uint32_t align) {
    if (!a || !a->storage || bytes == 0u) return VN_GENSPAN_NULL;
    uint32_t base = align_up(a->offset, align);
    if (base == 0xffffffffu) return VN_GENSPAN_NULL;
    if (bytes > a->capacity || base > a->capacity - bytes) {
        a->oom++;
        return VN_GENSPAN_NULL; /* fail-closed */
    }
    a->offset = base + bytes;
    if (a->offset > a->watermark) a->watermark = a->offset;
    a->allocs++;
    return vn_genspan_pack(base, bytes, vn_epoch_arena_gen(a));
}

vn_genspan_t vn_epoch_arena_alloc_zeroed(vn_epoch_arena_t *a, uint32_t bytes, uint32_t align) {
    vn_genspan_t span = vn_epoch_arena_alloc(a, bytes, align);
    if (vn_genspan_valid(span)) {
        memset(a->storage + vn_genspan_base(span), 0, vn_genspan_len(span));
    }
    return span;
}

void vn_epoch_arena_reset(vn_epoch_arena_t *a) {
    if (!a) return;
    a->offset = 0u;
    a->epoch++;
    a->resets++;
}

uint32_t vn_epoch_arena_mark(const vn_epoch_arena_t *a) {
    return a ? a->offset : 0u;
}

void vn_epoch_arena_restore(vn_epoch_arena_t *a, uint32_t mark) {
    if (!a || mark > a->offset) return;
    a->offset = mark;
}

int vn_epoch_arena_live(const vn_epoch_arena_t *a, vn_genspan_t span) {
    if (!a || !vn_genspan_valid(span)) return 0;
    if (vn_genspan_gen(span) != vn_epoch_arena_gen(a)) return 0;
    uint64_t end = vn_genspan_base(span) + vn_genspan_len(span);
    return end <= (uint64_t)a->offset && end <= (uint64_t)a->capacity;
}

void *vn_epoch_arena_ptr(const vn_epoch_arena_t *a, vn_genspan_t span) {
    if (!vn_epoch_arena_live(a, span)) return NULL;
    return a->storage + vn_genspan_base(span);
}

uint8_t  vn_epoch_arena_gen(const vn_epoch_arena_t *a) {
    return a ? (uint8_t)(a->epoch & 0xffu) : 0u;
}

uint16_t vn_epoch_arena_epoch(const vn_epoch_arena_t *a) { return a ? a->epoch : 0u; }
uint32_t vn_epoch_arena_used(const vn_epoch_arena_t *a) { return a ? a->offset : 0u; }
uint32_t vn_epoch_arena_available(const vn_epoch_arena_t *a) {
    return a ? a->capacity - a->offset : 0u;
}
uint32_t vn_epoch_arena_watermark(const vn_epoch_arena_t *a) { return a ? a->watermark : 0u; }
uint32_t vn_epoch_arena_allocs(const vn_epoch_arena_t *a) { return a ? a->allocs : 0u; }
uint32_t vn_epoch_arena_resets(const vn_epoch_arena_t *a) { return a ? a->resets : 0u; }
uint32_t vn_epoch_arena_oom(const vn_epoch_arena_t *a) { return a ? a->oom : 0u; }
