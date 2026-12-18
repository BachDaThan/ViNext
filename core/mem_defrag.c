#include "mem_defrag.h"
#include <stdio.h>
#include <string.h>

static uint32_t align_up(uint32_t n) {
    if (n == 0) n = VN_ARENA_ALIGN;
    return (n + (VN_ARENA_ALIGN - 1u)) & ~(VN_ARENA_ALIGN - 1u);
}

static vn_handle_t make_handle(int idx, uint16_t gen) {
    return (vn_handle_t)(((uint32_t)(gen & 0x7fffu) << 16) | (uint32_t)(idx + 1));
}

static int decode_handle(const vn_compact_arena_t *a, vn_handle_t h) {
    if (!a || h <= 0) return -1;
    uint32_t u = (uint32_t)h;
    int idx = (int)(u & 0xffffu) - 1;
    uint16_t gen = (uint16_t)((u >> 16) & 0x7fffu);
    if (idx < 0 || idx >= VN_ARENA_MAX_HANDLES) return -1;
    if (!a->slots[idx].alive || a->slots[idx].gen != gen) return -1;
    return idx;
}

int vn_arena_init(vn_compact_arena_t *a, uint8_t *backing_buf, uint32_t cap) {
    if (!a || !backing_buf || cap < VN_ARENA_ALIGN) return -1;
    memset(a, 0, sizeof(*a));
    a->pool = backing_buf;
    a->cap = cap & ~(VN_ARENA_ALIGN - 1u);
    a->auto_compact_pct = 30u;
    for (int i = 0; i < VN_ARENA_MAX_HANDLES; i++) a->slots[i].gen = 1u;
    return 0;
}

uint32_t vn_arena_frag_pct(const vn_compact_arena_t *a) {
    if (!a || a->bump == 0) return 0u;
    if (a->live_bytes >= a->bump) return 0u;
    uint32_t hole = a->bump - a->live_bytes;
    return (uint32_t)(((uint64_t)hole * 100u) / (uint64_t)a->bump);
}

uint32_t vn_arena_compact(vn_compact_arena_t *a) {
    if (!a || !a->pool) return 0u;
    /* Collect live slot indices sorted by ascending pool offset (insertion sort, 0 heap) */
    int order[VN_ARENA_MAX_HANDLES];
    int n = 0;
    for (int i = 0; i < VN_ARENA_MAX_HANDLES; i++) {
        if (!a->slots[i].alive) continue;
        int j = n++;
        uint32_t off = a->slots[i].offset;
        while (j > 0 && a->slots[order[j - 1]].offset > off) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = i;
    }
    uint32_t cursor = 0;
    uint32_t moved = 0;
    for (int k = 0; k < n; k++) {
        vn_arena_slot_t *s = &a->slots[order[k]];
        if (s->offset != cursor) {
            memmove(a->pool + cursor, a->pool + s->offset, s->size);
            moved += s->size;
            s->offset = cursor;
        }
        cursor += s->aligned;
    }
    a->bump = cursor;
    a->live_bytes = cursor;
    a->compactions++;
    a->bytes_moved += moved;
    return moved;
}

vn_handle_t vn_arena_alloc(vn_compact_arena_t *a, uint32_t size, uint8_t tier) {
    if (!a || !a->pool) return VN_HANDLE_INVALID;
    uint32_t al = align_up(size);
    if (al > a->cap) return VN_HANDLE_INVALID;
    int free_idx = -1;
    for (int i = 0; i < VN_ARENA_MAX_HANDLES; i++) {
        if (!a->slots[i].alive) { free_idx = i; break; }
    }
    if (free_idx < 0) return VN_HANDLE_INVALID;

    if (a->bump > a->cap - al) {
        if (a->live_bytes <= a->cap - al) {
            (void)vn_arena_compact(a);
        }
        if (a->bump > a->cap - al) return VN_HANDLE_INVALID;
    }
    vn_arena_slot_t *s = &a->slots[free_idx];
    s->offset = a->bump;
    s->size = size;
    s->aligned = al;
    s->alive = 1u;
    s->tier = tier;
    a->bump += al;
    a->live_bytes += al;
    a->live_count++;
    return make_handle(free_idx, s->gen);
}

int vn_arena_free(vn_compact_arena_t *a, vn_handle_t h) {
    int idx = decode_handle(a, h);
    if (idx < 0) return -1;
    vn_arena_slot_t *s = &a->slots[idx];
    s->alive = 0u;
    s->gen = (uint16_t)(((s->gen + 1u) & 0x7fffu) | 1u);
    if (a->live_bytes >= s->aligned) a->live_bytes -= s->aligned;
    else a->live_bytes = 0u;
    if (a->live_count > 0) a->live_count--;
    if (a->live_count == 0) a->bump = 0u;
    return 0;
}

void *vn_arena_deref(vn_compact_arena_t *a, vn_handle_t h, uint32_t *size_out) {
    int idx = decode_handle(a, h);
    if (idx < 0) return NULL;
    if (size_out) *size_out = a->slots[idx].size;
    return a->pool + a->slots[idx].offset;
}

void vn_health_init(vn_hw_health_t *h, uint64_t flash_tbw_bytes) {
    if (!h) return;
    memset(h, 0, sizeof(*h));
    h->flash_tbw_bytes = flash_tbw_bytes ? flash_tbw_bytes : (32ULL * 1000ULL * 1000ULL * 1000ULL * 1000ULL);
    h->temp_c = 30.0f;
    h->peak_temp_c = 30.0f;
    h->ambient_c = 25.0f;
    h->battery_pct = 100.0f;
}

void vn_health_record_flash(vn_hw_health_t *h, uint64_t bytes_written, uint64_t bytes_read,
                            uint32_t write_ops, uint32_t coalesced_ops) {
    if (!h) return;
    h->flash_bytes_written += bytes_written;
    h->flash_bytes_read += bytes_read;
    h->flash_write_ops += write_ops;
    h->flash_coalesced_ops += coalesced_ops;
}

void vn_health_record_thermal(vn_hw_health_t *h, float temp_c, float ambient_c,
                              float battery_pct, int throttled) {
    if (!h) return;
    h->temp_c = temp_c;
    h->ambient_c = ambient_c;
    h->battery_pct = battery_pct;
    if (temp_c > h->peak_temp_c) h->peak_temp_c = temp_c;
    if (throttled) h->throttle_events++;
}

int vn_health_tick(vn_hw_health_t *h, vn_compact_arena_t *arena, uint64_t dt_sec) {
    if (!h) return 0;
    h->uptime_sec += dt_sec;
    int compacted = 0;
    if (arena) {
        uint32_t fp = vn_arena_frag_pct(arena);
        if (fp >= arena->auto_compact_pct && arena->auto_compact_pct > 0) {
            (void)vn_arena_compact(arena);
            compacted = 1;
            fp = vn_arena_frag_pct(arena);
        }
        h->frag_pct = fp;
        h->compactions = arena->compactions;
    }
    return compacted;
}

double vn_health_flash_wear_pct(const vn_hw_health_t *h) {
    if (!h || h->flash_tbw_bytes == 0) return 0.0;
    return ((double)h->flash_bytes_written * 100.0) / (double)h->flash_tbw_bytes;
}

size_t vn_health_to_json(const vn_hw_health_t *h, char *out, size_t cap) {
    if (!h || !out || cap == 0) return 0;
    int n = snprintf(out, cap,
                     "{\"uptime_sec\":%llu,\"flash_bytes_written\":%llu,\"flash_bytes_read\":%llu,"
                     "\"flash_wear_pct\":%.8f,\"flash_write_ops\":%u,\"flash_coalesced_ops\":%u,"
                     "\"temp_c\":%.2f,\"peak_temp_c\":%.2f,\"ambient_c\":%.2f,\"battery_pct\":%.1f,"
                     "\"throttle_events\":%u,\"frag_pct\":%u,\"compactions\":%u}",
                     (unsigned long long)h->uptime_sec,
                     (unsigned long long)h->flash_bytes_written,
                     (unsigned long long)h->flash_bytes_read,
                     vn_health_flash_wear_pct(h),
                     h->flash_write_ops, h->flash_coalesced_ops,
                     h->temp_c, h->peak_temp_c, h->ambient_c, h->battery_pct,
                     h->throttle_events, h->frag_pct, h->compactions);
    if (n < 0) return 0;
    return (size_t)n >= cap ? cap - 1 : (size_t)n;
}
