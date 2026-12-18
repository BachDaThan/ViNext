#include "kolmogorov_pager.h"
#include "../compression/compression.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t  magic;
    uint32_t  comp_len;
    uint32_t  raw_len;
    uint32_t  crc32;
    uint8_t   codec_mode;
    uint8_t   reserved[3];
    char      key[KPGR_MAX_KEY];
    hdc_vec_t vec;
} kpgr_rec_hdr_t;

static int kpgr_find_key(const kpgr_t *p, const char *key) {
    for (uint32_t i = 0; i < p->count; i++) {
        if (p->index[i].alive && strcmp(p->index[i].key, key) == 0) return (int)i;
    }
    return -1;
}

static void kpgr_recompute_ram_used(kpgr_t *p) {
    uint32_t used = 0;
    for (uint32_t s = 0; s < p->num_slots; s++) {
        if (p->slots[s].idx >= 0) used += p->slots[s].raw_len;
    }
    p->ram_used = used;
}

int kpgr_open(kpgr_t *p, const char *store_path,
              uint8_t *static_ram_pool, uint32_t ram_cap, uint32_t slot_size) {
    if (!p || !store_path || !static_ram_pool || ram_cap == 0) return -1;
    if (slot_size == 0 || slot_size > KPGR_MAX_SEED_SZ) return -1;
    memset(p, 0, sizeof(*p));
    snprintf(p->path, sizeof(p->path), "%.511s", store_path);
    p->ram_pool = static_ram_pool;
    p->ram_cap = ram_cap;
    p->slot_size = slot_size;
    uint32_t ns = ram_cap / slot_size;
    if (ns == 0) return -1;
    if (ns > KPGR_MAX_SLOTS) ns = KPGR_MAX_SLOTS;
    p->num_slots = ns;
    for (uint32_t s = 0; s < ns; s++) {
        p->slots[s].idx = -1;
        p->slots[s].slot_cap = slot_size;
        p->slots[s].data = static_ram_pool + (size_t)s * (size_t)slot_size;
    }

    FILE *f = fopen(store_path, "rb");
    if (!f) return 0; /* new store created lazily on first put */
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long fsz = ftell(f);
    if (fsz < 0) { fclose(f); return -1; }
    rewind(f);

    uint64_t off = 0;
    while (off + sizeof(kpgr_rec_hdr_t) <= (uint64_t)fsz) {
        kpgr_rec_hdr_t hdr;
        if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr)) break;
        if (hdr.magic != KPGR_MAGIC || hdr.raw_len > KPGR_MAX_SEED_SZ ||
            hdr.comp_len > KPGR_MAX_SEED_SZ + 2048u) break;
        if (off + sizeof(hdr) + hdr.comp_len > (uint64_t)fsz) break;
        hdr.key[KPGR_MAX_KEY - 1] = '\0';
        uint64_t body_off = off + sizeof(hdr);
        int existing = kpgr_find_key(p, hdr.key);
        int slot_i = existing;
        if (slot_i < 0) {
            if (p->count >= KPGR_MAX_INDEX) break;
            slot_i = (int)(p->count++);
        } else {
            p->total_raw_bytes -= p->index[slot_i].raw_len;
            p->total_comp_bytes -= p->index[slot_i].comp_len;
        }
        kpgr_idx_entry_t *e = &p->index[slot_i];
        memcpy(e->key, hdr.key, KPGR_MAX_KEY);
        e->file_offset = body_off;
        e->comp_len = hdr.comp_len;
        e->raw_len = hdr.raw_len;
        e->crc32 = hdr.crc32;
        e->codec_mode = hdr.codec_mode;
        e->alive = 1u;
        e->vec = hdr.vec;
        p->total_raw_bytes += hdr.raw_len;
        p->total_comp_bytes += hdr.comp_len;

        off = body_off + hdr.comp_len;
        if (fseek(f, (long)off, SEEK_SET) != 0) break;
    }
    p->file_end = off;
    fclose(f);
    return 0;
}

void kpgr_close(kpgr_t *p) {
    if (!p) return;
    kpgr_evict_all(p);
}

void kpgr_evict_all(kpgr_t *p) {
    if (!p) return;
    for (uint32_t s = 0; s < p->num_slots; s++) {
        if (p->slots[s].idx >= 0) {
            p->slots[s].idx = -1;
            p->slots[s].raw_len = 0;
            p->evictions++;
        }
    }
    p->ram_used = 0;
}

void kpgr_set_session(kpgr_t *p, uint64_t session_hash) {
    if (!p || p->session_hash == session_hash) return;
    kpgr_evict_all(p);
    p->session_hash = session_hash;
}

int kpgr_put(kpgr_t *p, const char *key, const char *hdc_desc,
             const uint8_t *raw, uint32_t raw_len, uint8_t *mode_out, uint32_t *comp_out) {
    if (!p || !key || !key[0] || (!raw && raw_len > 0)) return -1;
    if (raw_len > p->slot_size || raw_len > KPGR_MAX_SEED_SZ) return -2;
    int existing = kpgr_find_key(p, key);
    if (existing < 0 && p->count >= KPGR_MAX_INDEX) return -3;

    uint8_t comp[KPGR_MAX_SEED_SZ + 1536];
    uint8_t mode = 0;
    size_t clen = lz77_rans_compress(raw, raw_len, comp, sizeof(comp), &mode);
    if (clen == 0) return -4;

    kpgr_rec_hdr_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = KPGR_MAGIC;
    hdr.comp_len = (uint32_t)clen;
    hdr.raw_len = raw_len;
    hdr.crc32 = crc32_ieee(raw, raw_len);
    hdr.codec_mode = mode;
    snprintf(hdr.key, sizeof(hdr.key), "%.63s", key);
    char desc[256];
    snprintf(desc, sizeof(desc), "%.63s %.180s", key, hdc_desc ? hdc_desc : "");
    hdc_encode_text_utf8(desc, &hdr.vec);

    FILE *f = fopen(p->path, "ab");
    if (!f) return -5;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -5; }
    long pos = ftell(f);
    if (pos < 0) { fclose(f); return -5; }
    uint64_t body_off = (uint64_t)pos + sizeof(hdr);
    int we = (fwrite(&hdr, 1, sizeof(hdr), f) != sizeof(hdr)) ||
             (fwrite(comp, 1, clen, f) != clen);
    if (fclose(f) != 0 || we) return -5;

    p->file_end = body_off + clen;
    p->flash_bytes_written += sizeof(hdr) + clen;
    p->flash_write_ops++;

    int idx = existing >= 0 ? existing : (int)(p->count++);
    if (existing >= 0) {
        p->total_raw_bytes -= p->index[idx].raw_len;
        p->total_comp_bytes -= p->index[idx].comp_len;
        /* Invalidate stale cache slot if present */
        for (uint32_t s = 0; s < p->num_slots; s++) {
            if (p->slots[s].idx == idx) { p->slots[s].idx = -1; p->slots[s].raw_len = 0; }
        }
        kpgr_recompute_ram_used(p);
    }
    kpgr_idx_entry_t *e = &p->index[idx];
    memcpy(e->key, hdr.key, KPGR_MAX_KEY);
    e->file_offset = body_off;
    e->comp_len = (uint32_t)clen;
    e->raw_len = raw_len;
    e->crc32 = hdr.crc32;
    e->codec_mode = mode;
    e->alive = 1u;
    e->vec = hdr.vec;
    p->total_raw_bytes += raw_len;
    p->total_comp_bytes += clen;

    if (mode_out) *mode_out = mode;
    if (comp_out) *comp_out = (uint32_t)clen;
    return 0;
}

const uint8_t *kpgr_fetch(kpgr_t *p, const char *key, uint32_t *len_out) {
    if (!p || !key) return NULL;
    int idx = kpgr_find_key(p, key);
    if (idx < 0) return NULL;

    /* 1. Fast zero-allocation cache hit */
    for (uint32_t s = 0; s < p->num_slots; s++) {
        if (p->slots[s].idx == idx) {
            p->slots[s].last_use = ++p->clock;
            p->hits++;
            if (len_out) *len_out = p->slots[s].raw_len;
            return p->slots[s].data;
        }
    }

    /* 2. Cache miss: pick free or LRU slot inside static RAM pool */
    p->misses++;
    uint32_t victim = 0;
    uint64_t best_ts = UINT64_MAX;
    for (uint32_t s = 0; s < p->num_slots; s++) {
        if (p->slots[s].idx < 0) { victim = s; break; }
        if (p->slots[s].last_use < best_ts) { best_ts = p->slots[s].last_use; victim = s; }
    }
    if (p->slots[victim].idx >= 0) {
        p->evictions++;
        p->slots[victim].idx = -1;
        p->slots[victim].raw_len = 0;
    }

    const kpgr_idx_entry_t *e = &p->index[idx];
    if (e->raw_len > p->slots[victim].slot_cap || e->comp_len > KPGR_MAX_SEED_SZ + 2048u) {
        kpgr_recompute_ram_used(p);
        return NULL;
    }
    uint8_t comp[KPGR_MAX_SEED_SZ + 2048];
    FILE *f = fopen(p->path, "rb");
    if (!f) return NULL;
    int ok = (fseek(f, (long)e->file_offset, SEEK_SET) == 0) &&
             (fread(comp, 1, e->comp_len, f) == e->comp_len);
    fclose(f);
    if (!ok) return NULL;
    p->flash_bytes_read += e->comp_len;

    size_t dlen = lz77_rans_decompress(comp, e->comp_len, p->slots[victim].data, p->slots[victim].slot_cap);
    if (dlen != e->raw_len) return NULL;
    if (crc32_ieee(p->slots[victim].data, e->raw_len) != e->crc32) return NULL; /* corruption guard */

    p->slots[victim].idx = idx;
    p->slots[victim].raw_len = e->raw_len;
    p->slots[victim].last_use = ++p->clock;
    kpgr_recompute_ram_used(p);
    if (len_out) *len_out = e->raw_len;
    return p->slots[victim].data;
}

size_t kpgr_search_hdc(const kpgr_t *p, const char *query, size_t top_k, kpgr_hit_t *hits) {
    if (!p || !query || !hits || top_k == 0) return 0;
    hdc_vec_t qv;
    hdc_encode_text_utf8(query, &qv);
    size_t got = 0;
    for (uint32_t i = 0; i < p->count; i++) {
        if (!p->index[i].alive) continue;
        int d = hdc_hamming(&qv, &p->index[i].vec);
        /* Insertion sort into top_k ascending by Hamming distance */
        if (got < top_k || d < hits[got - 1].hamming) {
            size_t pos = (got < top_k) ? got++ : top_k - 1;
            while (pos > 0 && d < hits[pos - 1].hamming) {
                hits[pos] = hits[pos - 1];
                pos--;
            }
            hits[pos].index = (int32_t)i;
            hits[pos].hamming = d;
            hits[pos].similarity = 1.0f - (float)d / (float)(HDC_WORDS * 64);
        }
    }
    return got;
}

size_t kpgr_stats_json(const kpgr_t *p, char *out, size_t cap) {
    if (!p || !out || cap == 0) return 0;
    double ratio = p->total_comp_bytes > 0 ? (double)p->total_raw_bytes / (double)p->total_comp_bytes : 1.0;
    int n = snprintf(out, cap,
                     "{\"seeds\":%u,\"ram_cap\":%u,\"ram_used\":%u,\"slots\":%u,"
                     "\"total_raw_bytes\":%llu,\"total_comp_bytes\":%llu,\"compression_ratio\":%.3f,"
                     "\"hits\":%llu,\"misses\":%llu,\"evictions\":%llu,"
                     "\"flash_bytes_read\":%llu,\"flash_bytes_written\":%llu,\"flash_write_ops\":%u}",
                     p->count, p->ram_cap, p->ram_used, p->num_slots,
                     (unsigned long long)p->total_raw_bytes, (unsigned long long)p->total_comp_bytes, ratio,
                     (unsigned long long)p->hits, (unsigned long long)p->misses, (unsigned long long)p->evictions,
                     (unsigned long long)p->flash_bytes_read, (unsigned long long)p->flash_bytes_written,
                     p->flash_write_ops);
    if (n < 0) return 0;
    return (size_t)n >= cap ? cap - 1 : (size_t)n;
}
