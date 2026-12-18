#ifndef VINEXT_KOLMOGOROV_PAGER_H
#define VINEXT_KOLMOGOROV_PAGER_H

#include "ai_train.h"
#include "hdc_memory.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — Infinite Kolmogorov-HDC Paging (Skill Seed Virtual Memory)
 *
 * Partitions knowledge/weight payloads into Skill Seeds compressed losslessly with
 * adaptive LZ77+rANS (respecting Shannon entropy — picks smallest of RAW, LZ77,
 * rANS, or LZ77+rANS), verified by IEEE CRC32, and indexed by both exact key hash
 * and 2048-bit HDC hypervector inside an append-only `.kpgr` store on disk.
 *
 * At runtime, `kpgr_fetch()` decompresses only the requested Skill Seed on demand
 * into a strictly caller-supplied static RAM pool (LRU eviction, zero malloc in
 * steady-state page hits, strict `ram_used <= ram_cap`). Dirty seeds updated via
 * `kpgr_put()` are appended/re-compressed on flush so a tight static RAM budget
 * (e.g., 16 MB on an edge device, or 8 KB in unit tests) can serve much larger
 * logical knowledge stores with minimal Flash wear.
 */

#define KPGR_MAGIC        0x5247504bu /* "KPGR" */
#define KPGR_MAX_INDEX    512
#define KPGR_MAX_SLOTS    32
#define KPGR_MAX_KEY      64
#define KPGR_MAX_SEED_SZ  4096        /* max uncompressed bytes per single Skill Seed */

typedef struct {
    char      key[KPGR_MAX_KEY];
    uint64_t  file_offset;
    uint32_t  comp_len;
    uint32_t  raw_len;
    uint32_t  crc32;
    uint8_t   codec_mode; /* 0=raw, 1=lz77, 2=rans, 3=lz77+rans */
    uint8_t   alive;
    hdc_vec_t vec;
} kpgr_idx_entry_t;

typedef struct {
    int32_t  idx;         /* index into index[], or -1 if free */
    uint32_t raw_len;
    uint32_t slot_cap;
    uint64_t last_use;
    uint8_t *data;        /* pointer inside caller's static RAM pool */
} kpgr_slot_t;

typedef struct {
    char             path[512];
    kpgr_idx_entry_t index[KPGR_MAX_INDEX];
    uint32_t         count;
    uint64_t         file_end;
    /* Strictly bounded caller-supplied static RAM page cache */
    uint8_t         *ram_pool;
    uint32_t         ram_cap;
    uint32_t         slot_size;
    uint32_t         num_slots;
    uint32_t         ram_used;
    kpgr_slot_t      slots[KPGR_MAX_SLOTS];
    uint64_t         clock;
    uint64_t         session_hash; /* current video/app cache epoch; 0 = unscoped */
    /* Telemetry (wear & compression stats) */
    uint64_t         hits;
    uint64_t         misses;
    uint64_t         evictions;
    uint64_t         total_raw_bytes;
    uint64_t         total_comp_bytes;
    uint64_t         flash_bytes_read;
    uint64_t         flash_bytes_written;
    uint32_t         flash_write_ops;
} kpgr_t;

int  kpgr_open(kpgr_t *p, const char *store_path,
               uint8_t *static_ram_pool, uint32_t ram_cap, uint32_t slot_size);
void kpgr_close(kpgr_t *p);

/* Compress & persist a Skill Seed (also updates/inserts into HDC index) */
int  kpgr_put(kpgr_t *p, const char *key, const char *hdc_desc,
              const uint8_t *raw, uint32_t raw_len, uint8_t *mode_out, uint32_t *comp_out);

/* Fetch seed by exact key into static RAM cache (LRU eviction on miss). Zero-alloc on hit. */
const uint8_t *kpgr_fetch(kpgr_t *p, const char *key, uint32_t *len_out);

/* Semantic HDC query returning top-k Skill Seed keys (does NOT load payloads until fetched) */
typedef struct {
    int32_t index;
    int     hamming;
    float   similarity;
} kpgr_hit_t;

size_t kpgr_search_hdc(const kpgr_t *p, const char *query, size_t top_k, kpgr_hit_t *hits);

/* Evict all cached slots (simulates ultra-low-RAM standby). A session switch
 * invalidates resident pages so no prior app/video context leaks across epochs. */
void   kpgr_evict_all(kpgr_t *p);
void   kpgr_set_session(kpgr_t *p, uint64_t session_hash);

size_t kpgr_stats_json(const kpgr_t *p, char *out, size_t cap);

#endif
