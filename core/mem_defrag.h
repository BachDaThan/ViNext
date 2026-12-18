#ifndef VINEXT_MEM_DEFRAG_H
#define VINEXT_MEM_DEFRAG_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — Handle-Based Zero-Fragmentation Compacting Arena
 * & Local Hardware Health Telemetry Monitor
 *
 * Callers hold opaque integer handles (1..MEM_DEFRAG_MAX_HANDLES) instead of raw
 * pointers. When fragmentation crosses `auto_compact_pct` (default 30%) during
 * multi-day uptime, `vn_arena_compact()` slides all live blocks tightly toward
 * offset 0 via memmove and updates the handle offset table atomically — reducing
 * external fragmentation to 0% while keeping every live payload byte-identical
 * and requiring zero dynamic heap allocation (`malloc` is never called).
 */

#define VN_ARENA_MAX_HANDLES 256
#define VN_ARENA_ALIGN       8u

typedef int32_t vn_handle_t;
#define VN_HANDLE_INVALID ((vn_handle_t)0)

typedef struct {
    uint32_t offset;
    uint32_t size;      /* requested logical size */
    uint32_t aligned;   /* rounded up to VN_ARENA_ALIGN */
    uint16_t gen;       /* ABA generation guard */
    uint8_t  alive;
    uint8_t  tier;      /* 0=critical, 1=active, 2=background */
} vn_arena_slot_t;

typedef struct {
    uint8_t         *pool;
    uint32_t         cap;
    uint32_t         bump;        /* high-water mark in pool */
    uint32_t         live_bytes;  /* sum of aligned sizes of live slots */
    uint32_t         live_count;
    uint32_t         compactions;
    uint64_t         bytes_moved;
    uint32_t         auto_compact_pct;
    vn_arena_slot_t  slots[VN_ARENA_MAX_HANDLES];
} vn_compact_arena_t;

typedef struct {
    uint64_t flash_bytes_written;
    uint64_t flash_bytes_read;
    uint64_t flash_tbw_bytes;     /* rated endurance (e.g. 32 TB = 32e12 B, or smaller for eMMC) */
    uint32_t flash_write_ops;
    uint32_t flash_coalesced_ops;
    float    temp_c;
    float    peak_temp_c;
    float    ambient_c;
    float    battery_pct;
    uint32_t throttle_events;
    uint32_t frag_pct;
    uint32_t compactions;
    uint64_t uptime_sec;
} vn_hw_health_t;

int         vn_arena_init(vn_compact_arena_t *a, uint8_t *backing_buf, uint32_t cap);
vn_handle_t vn_arena_alloc(vn_compact_arena_t *a, uint32_t size, uint8_t tier);
int         vn_arena_free(vn_compact_arena_t *a, vn_handle_t h);
void       *vn_arena_deref(vn_compact_arena_t *a, vn_handle_t h, uint32_t *size_out);
uint32_t    vn_arena_frag_pct(const vn_compact_arena_t *a);
uint32_t    vn_arena_compact(vn_compact_arena_t *a); /* returns bytes moved */

void        vn_health_init(vn_hw_health_t *h, uint64_t flash_tbw_bytes);
void        vn_health_record_flash(vn_hw_health_t *h, uint64_t bytes_written, uint64_t bytes_read,
                                   uint32_t write_ops, uint32_t coalesced_ops);
void        vn_health_record_thermal(vn_hw_health_t *h, float temp_c, float ambient_c,
                                     float battery_pct, int throttled);
int         vn_health_tick(vn_hw_health_t *h, vn_compact_arena_t *arena, uint64_t dt_sec);
double      vn_health_flash_wear_pct(const vn_hw_health_t *h);
size_t      vn_health_to_json(const vn_hw_health_t *h, char *out, size_t cap);

#endif
