/*
 * ViNext v2.0 — Power-Fail-Safe Semantic HDC FlashDB v2
 * Encodes UTF-8 text (Vietnamese/English/etc.) via word + character trigram
 * 2048-bit hypervectors and stores records append-only with CRC32-IEEE.
 * Portable pure C11 — runs on Linux, Phicomm R1, and ESP32 SPIFFS/LittleFS.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "hdc_memory.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <unistd.h>
#endif

static void sync_file(FILE *f) {
    if (!f) return;
    fflush(f);
#ifndef _WIN32
    int fd = fileno(f);
    if (fd >= 0) (void)fsync(fd);
#endif
}

static uint64_t fnv1a_u64(const uint8_t *p, size_t n, uint64_t seed) {
    uint64_t h = 14695981039346656037ULL ^ seed;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

static void accum_vec(int32_t acc[2048], const hdc_vec_t *v, int32_t weight) {
    for (int w = 0; w < HDC_WORDS; w++) {
        uint64_t bits = v->w[w];
        for (int b = 0; b < 64; b++) {
            acc[w * 64 + b] += ((bits >> b) & 1ULL) ? weight : -weight;
        }
    }
}

void hdc_encode_text_utf8(const char *utf8, hdc_vec_t *out) {
    int32_t acc[2048];
    memset(acc, 0, sizeof(acc));
    memset(out, 0, sizeof(*out));
    if (!utf8 || !utf8[0]) return;

    /* Lowercase ASCII copy (preserve UTF-8 multibyte letters verbatim) */
    uint8_t norm[HDCMEM_MAX_TEXT];
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)utf8; *p && n + 1 < sizeof(norm); p++) {
        norm[n++] = (*p < 0x80) ? (uint8_t)tolower(*p) : *p;
    }
    norm[n] = 0;

    /* 1. Word-level random indexing (weight 3) */
    size_t i = 0;
    while (i < n) {
        while (i < n && norm[i] < 0x80 && (isspace(norm[i]) || ispunct(norm[i]))) i++;
        size_t st = i;
        while (i < n && (norm[i] >= 0x80 || (!isspace(norm[i]) && !ispunct(norm[i])))) i++;
        if (i > st) {
            hdc_vec_t wv;
            hdc_random(&wv, fnv1a_u64(norm + st, i - st, 0x574f5244ULL));
            accum_vec(acc, &wv, 3);
        }
    }
    /* 2. Overlapping byte/UTF-8 3-grams (weight 1, catches morphology & accents) */
    if (n >= 3) {
        for (size_t k = 0; k + 3 <= n; k++) {
            hdc_vec_t gv;
            hdc_random(&gv, fnv1a_u64(norm + k, 3, 0x4752414dULL));
            accum_vec(acc, &gv, 1);
        }
    }
    for (int bit = 0; bit < 2048; bit++) {
        if (acc[bit] >= 0) out->w[bit / 64] |= (1ULL << (bit % 64));
    }
}

/* On-disk packed header (20 bytes) + hdc_vec_t (256 bytes) + text[text_len] + crc32 (4 bytes) */
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void wr64(uint8_t *p, uint64_t v) { wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32)); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }

static int write_record(FILE *f, const hdcmem_entry_t *e) {
    uint8_t buf[20 + 256 + HDCMEM_MAX_TEXT + 4];
    uint16_t tl = e->text_len < HDCMEM_MAX_TEXT ? e->text_len : (uint16_t)(HDCMEM_MAX_TEXT - 1);
    wr32(buf + 0, HDCMEM_MAGIC);
    wr32(buf + 4, e->id);
    wr64(buf + 8, e->timestamp);
    buf[16] = e->kind;
    buf[17] = 0;
    wr16(buf + 18, tl);
    for (int w = 0; w < HDC_WORDS; w++) wr64(buf + 20 + w * 8, e->vec.w[w]);
    if (tl > 0) memcpy(buf + 276, e->text, tl);
    uint32_t crc = crc32_ieee(buf, 276 + tl);
    wr32(buf + 276 + tl, crc);
    size_t total = 280 + tl;
    return fwrite(buf, 1, total, f) == total ? 0 : -1;
}

static int push_entry(hdcmem_db_t *db, const hdcmem_entry_t *e) {
    if (e->kind == MEM_TOMBSTONE) {
        for (size_t i = 0; i < db->count; i++) {
            if (db->entries[i].id == e->id) db->entries[i].deleted = 1;
        }
        return 0;
    }
    if (db->count >= db->cap) {
        size_t nc = db->cap ? db->cap * 2 : 32;
        hdcmem_entry_t *ne = (hdcmem_entry_t *)realloc(db->entries, nc * sizeof(hdcmem_entry_t));
        if (!ne) return -1;
        db->entries = ne; db->cap = nc;
    }
    db->entries[db->count++] = *e;
    if (e->id >= db->next_id) db->next_id = e->id + 1;
    return 0;
}

int hdcmem_open(hdcmem_db_t *db, const char *path) {
    memset(db, 0, sizeof(*db));
    db->next_id = 1;
    if (!path || !path[0]) return -1;
    snprintf(db->path, sizeof(db->path), "%s", path);
    FILE *f = fopen(path, "rb");
    if (!f) return 0; /* new DB */

    uint8_t buf[20 + 256 + HDCMEM_MAX_TEXT + 4];
    for (;;) {
        uint8_t m4[4];
        size_t mg = fread(m4, 1, 4, f);
        if (mg == 0) break;
        if (mg < 4) { db->corrupt_tail_skipped++; break; }
        uint32_t magic = rd32(m4);
        if (magic == HDCMEM_CAUSAL_MAGIC) {
            /* Skip valid HFCL record when mixed in same FlashDB v2 file */
            uint8_t chdr[116];
            if (fread(chdr, 1, 116, f) != 116) { db->corrupt_tail_skipped++; break; }
            uint16_t pl = rd16(chdr + 114);
            if (pl > HDCMEM_MAX_PAYLOAD || fseek(f, (long)(pl + 4u), SEEK_CUR) != 0) {
                db->corrupt_tail_skipped++; break;
            }
            continue;
        }
        if (magic != HDCMEM_MAGIC) { db->corrupt_tail_skipped++; break; }
        memcpy(buf, m4, 4);
        size_t got = fread(buf + 4, 1, 272, f);
        if (got < 272) { db->corrupt_tail_skipped++; break; }
        uint16_t tl = rd16(buf + 18);
        if (tl >= HDCMEM_MAX_TEXT) { db->corrupt_tail_skipped++; break; }
        if (fread(buf + 276, 1, tl + 4u, f) != tl + 4u) { db->corrupt_tail_skipped++; break; }
        uint32_t want = rd32(buf + 276 + tl);
        if (crc32_ieee(buf, 276 + tl) != want) { db->corrupt_tail_skipped++; break; }
        hdcmem_entry_t e;
        memset(&e, 0, sizeof(e));
        e.id = rd32(buf + 4);
        e.timestamp = rd64(buf + 8);
        e.kind = buf[16];
        e.text_len = tl;
        for (int w = 0; w < HDC_WORDS; w++) e.vec.w[w] = rd64(buf + 20 + w * 8);
        if (tl > 0) memcpy(e.text, buf + 276, tl);
        e.text[tl] = '\0';
        if (push_entry(db, &e) != 0) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}

void hdcmem_close(hdcmem_db_t *db) {
    if (!db) return;
    free(db->entries);
    memset(db, 0, sizeof(*db));
}

int hdcmem_remember(hdcmem_db_t *db, uint8_t kind, const char *utf8_text, uint32_t *id_out) {
    if (!db || !utf8_text) return -1;
    hdcmem_entry_t e;
    memset(&e, 0, sizeof(e));
    e.id = db->next_id;
    e.timestamp = (uint64_t)time(NULL);
    e.kind = kind;
    size_t tl = strlen(utf8_text);
    if (tl >= HDCMEM_MAX_TEXT) tl = HDCMEM_MAX_TEXT - 1;
    memcpy(e.text, utf8_text, tl);
    e.text[tl] = '\0';
    e.text_len = (uint16_t)tl;
    hdc_encode_text_utf8(e.text, &e.vec);

    FILE *f = fopen(db->path, "ab");
    if (!f) return -1;
    int rc = write_record(f, &e);
    sync_file(f);
    fclose(f);
    if (rc != 0) return -1;
    if (push_entry(db, &e) != 0) return -1;
    if (id_out) *id_out = e.id;
    return 0;
}

int hdcmem_forget(hdcmem_db_t *db, uint32_t id) {
    if (!db) return -1;
    int found = 0;
    for (size_t i = 0; i < db->count; i++) {
        if (db->entries[i].id == id && !db->entries[i].deleted) { found = 1; break; }
    }
    if (!found) return -1;
    hdcmem_entry_t t;
    memset(&t, 0, sizeof(t));
    t.id = id; t.kind = MEM_TOMBSTONE; t.timestamp = (uint64_t)time(NULL);
    FILE *f = fopen(db->path, "ab");
    if (!f) return -1;
    int rc = write_record(f, &t);
    sync_file(f);
    fclose(f);
    if (rc != 0) return -1;
    return push_entry(db, &t);
}

size_t hdcmem_recall(const hdcmem_db_t *db, const char *query, size_t top_k, hdcmem_hit_t *hits) {
    if (!db || !query || top_k == 0 || !hits) return 0;
    hdc_vec_t qv;
    hdc_encode_text_utf8(query, &qv);
    size_t found = 0;
    for (size_t i = 0; i < db->count; i++) {
        if (db->entries[i].deleted) continue;
        int d = hdc_hamming(&qv, &db->entries[i].vec);
        hdcmem_hit_t h = { i, d, 1.0f - ((float)d / 2048.0f) };
        size_t pos = found;
        while (pos > 0 && hits[pos - 1].hamming_dist > d) {
            if (pos < top_k) hits[pos] = hits[pos - 1];
            pos--;
        }
        if (pos < top_k) {
            hits[pos] = h;
            if (found < top_k) found++;
        }
    }
    return found;
}

int hdcmem_compact(hdcmem_db_t *db) {
    if (!db || !db->path[0]) return -1;
    char tmp[540];
    int tn = snprintf(tmp, sizeof(tmp), "%s.tmp", db->path);
    if (tn < 0 || (size_t)tn >= sizeof(tmp)) return -1;
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    size_t w = 0;
    for (size_t i = 0; i < db->count; i++) {
        if (db->entries[i].deleted) continue;
        if (write_record(f, &db->entries[i]) != 0) { fclose(f); remove(tmp); return -1; }
        db->entries[w++] = db->entries[i];
    }
    sync_file(f);
    if (fclose(f) != 0) { remove(tmp); return -1; }
    if (rename(tmp, db->path) != 0) { remove(tmp); return -1; }
    db->count = w;
    db->corrupt_tail_skipped = 0;
    return 0;
}

size_t hdcmem_format_context(const hdcmem_db_t *db, const char *query, size_t top_k, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    hdcmem_hit_t hits[8];
    if (top_k > 8) top_k = 8;
    size_t n = hdcmem_recall(db, query, top_k, hits);
    size_t pos = 0;
    int started = 0;
    for (size_t i = 0; i < n; i++) {
        if (hits[i].hamming_dist > 995) continue; /* only inject genuinely relevant memories */
        if (!started) {
            int hw = snprintf(out + pos, cap - pos, "Relevant remembered context:\n");
            if (hw <= 0 || pos + (size_t)hw >= cap) return pos;
            pos += (size_t)hw;
            started = 1;
        }
        const char *txt = db->entries[hits[i].index].text;
        int w = snprintf(out + pos, cap - pos, "- %s\n", txt);
        if (w <= 0 || pos + (size_t)w >= cap) break;
        pos += (size_t)w;
    }
    return pos;
}

/* ---- Immortal Causal Actors (HFCL records) ---- */
static uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }

/* Compact portable 256-bit ARX sponge hash (zero external deps, ESP32-safe) */
static void causal_hash256(const uint8_t *data, size_t len, uint8_t out[32]) {
    uint64_t s[4] = {
        0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL,
        0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL
    };
    for (size_t i = 0; i < len; i += 8) {
        uint64_t lane = 0;
        for (size_t b = 0; b < 8 && i + b < len; b++) lane |= (uint64_t)data[i + b] << (b * 8);
        s[0] ^= lane;
        for (int r = 0; r < 6; r++) {
            s[0] += s[1]; s[1] = rotl64(s[1], 13) ^ s[0];
            s[2] += s[3]; s[3] = rotl64(s[3], 16) ^ s[2];
            s[0] += s[3]; s[3] = rotl64(s[3], 21) ^ s[0];
            s[2] += s[1]; s[1] = rotl64(s[1], 17) ^ s[2];
        }
    }
    s[3] ^= (uint64_t)len;
    for (int r = 0; r < 12; r++) {
        s[0] += s[1]; s[1] = rotl64(s[1], 13) ^ s[0];
        s[2] += s[3]; s[3] = rotl64(s[3], 16) ^ s[2];
        s[0] += s[3]; s[3] = rotl64(s[3], 21) ^ s[0];
        s[2] += s[1]; s[1] = rotl64(s[1], 17) ^ s[2];
    }
    for (int i = 0; i < 4; i++) wr64(out + i * 8, s[i]);
}

void hdcmem_derive_id16(const char *seed, uint8_t out_id[16]) {
    uint8_t h[32];
    const char *s = seed ? seed : "vinext-default";
    causal_hash256((const uint8_t *)s, strlen(s), h);
    memcpy(out_id, h, 16);
}

/*
 * HFCL on-disk layout (120-byte header + payload[pl] + crc32):
 *  [0..3]   magic "HFCL"
 *  [4..19]  actor_id[16]
 *  [20..35] device_id[16]
 *  [36..43] seq (u64)
 *  [44..51] lamport (u64)
 *  [52..83] parent_hash[32]
 *  [84..115] event_hash[32]
 *  [116]    kind
 *  [117]    reserved (0)
 *  [118..119] payload_len (u16)
 *  [120..120+pl-1] payload
 *  [120+pl..123+pl] crc32
 */
static void compute_event_hash(const vn_causal_event_t *ev, uint8_t out[32]) {
    uint8_t tmp[84 + 4 + HDCMEM_MAX_PAYLOAD];
    memcpy(tmp + 0, ev->actor_id, 16);
    memcpy(tmp + 16, ev->device_id, 16);
    wr64(tmp + 32, ev->seq);
    wr64(tmp + 40, ev->lamport);
    memcpy(tmp + 48, ev->parent_hash, 32);
    tmp[80] = ev->kind;
    tmp[81] = 0;
    wr16(tmp + 82, ev->payload_len);
    if (ev->payload_len > 0) memcpy(tmp + 84, ev->payload, ev->payload_len);
    causal_hash256(tmp, 84u + ev->payload_len, out);
}

static int write_causal_record(FILE *f, const vn_causal_event_t *ev) {
    uint8_t buf[120 + HDCMEM_MAX_PAYLOAD + 4];
    uint16_t pl = ev->payload_len <= HDCMEM_MAX_PAYLOAD ? ev->payload_len : HDCMEM_MAX_PAYLOAD;
    wr32(buf + 0, HDCMEM_CAUSAL_MAGIC);
    memcpy(buf + 4, ev->actor_id, 16);
    memcpy(buf + 20, ev->device_id, 16);
    wr64(buf + 36, ev->seq);
    wr64(buf + 44, ev->lamport);
    memcpy(buf + 52, ev->parent_hash, 32);
    memcpy(buf + 84, ev->event_hash, 32);
    buf[116] = ev->kind;
    buf[117] = 0;
    wr16(buf + 118, pl);
    if (pl > 0) memcpy(buf + 120, ev->payload, pl);
    uint32_t crc = crc32_ieee(buf, 120u + pl);
    wr32(buf + 120u + pl, crc);
    size_t total = 124u + pl;
    return fwrite(buf, 1, total, f) == total ? 0 : -1;
}

static int push_causal(vn_causal_log_t *log, const vn_causal_event_t *ev) {
    if (log->count >= log->cap) {
        size_t nc = log->cap ? log->cap * 2 : 32;
        vn_causal_event_t *ne = (vn_causal_event_t *)realloc(log->events, nc * sizeof(vn_causal_event_t));
        if (!ne) return -1;
        log->events = ne; log->cap = nc;
    }
    log->events[log->count++] = *ev;
    if (ev->lamport > log->max_lamport) log->max_lamport = ev->lamport;
    return 0;
}

int hdcmem_causal_open(vn_causal_log_t *log, const char *path) {
    memset(log, 0, sizeof(*log));
    if (!path || !path[0]) return -1;
    snprintf(log->path, sizeof(log->path), "%s", path);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    uint8_t buf[120 + HDCMEM_MAX_PAYLOAD + 4];
    for (;;) {
        uint8_t m4[4];
        size_t mg = fread(m4, 1, 4, f);
        if (mg == 0) break;
        if (mg < 4) { log->corrupt_tail_skipped++; break; }
        uint32_t magic = rd32(m4);
        if (magic == HDCMEM_MAGIC) {
            uint8_t hhdr[272];
            if (fread(hhdr, 1, 272, f) != 272) { log->corrupt_tail_skipped++; break; }
            uint16_t tl = rd16(hhdr + 14);
            if (tl >= HDCMEM_MAX_TEXT || fseek(f, (long)(tl + 4u), SEEK_CUR) != 0) {
                log->corrupt_tail_skipped++; break;
            }
            continue;
        }
        if (magic != HDCMEM_CAUSAL_MAGIC) { log->corrupt_tail_skipped++; break; }
        memcpy(buf, m4, 4);
        if (fread(buf + 4, 1, 116, f) != 116) { log->corrupt_tail_skipped++; break; }
        uint16_t pl = rd16(buf + 118);
        if (pl > HDCMEM_MAX_PAYLOAD) { log->corrupt_tail_skipped++; break; }
        if (fread(buf + 120, 1, pl + 4u, f) != pl + 4u) { log->corrupt_tail_skipped++; break; }
        uint32_t want = rd32(buf + 120u + pl);
        if (crc32_ieee(buf, 120u + pl) != want) { log->corrupt_tail_skipped++; break; }
        vn_causal_event_t ev;
        memset(&ev, 0, sizeof(ev));
        memcpy(ev.actor_id, buf + 4, 16);
        memcpy(ev.device_id, buf + 20, 16);
        ev.seq = rd64(buf + 36);
        ev.lamport = rd64(buf + 44);
        memcpy(ev.parent_hash, buf + 52, 32);
        memcpy(ev.event_hash, buf + 84, 32);
        ev.kind = buf[116];
        ev.payload_len = pl;
        if (pl > 0) memcpy(ev.payload, buf + 120, pl);
        if (push_causal(log, &ev) != 0) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}

void hdcmem_causal_close(vn_causal_log_t *log) {
    if (!log) return;
    free(log->events);
    memset(log, 0, sizeof(*log));
}

int hdcmem_causal_append(vn_causal_log_t *log, const uint8_t actor_id[16],
                         const uint8_t device_id[16], uint8_t kind,
                         const void *payload, uint16_t payload_len,
                         vn_causal_event_t *ev_out) {
    if (!log || !actor_id || !device_id || payload_len > HDCMEM_MAX_PAYLOAD) return -1;
    vn_causal_event_t ev;
    memset(&ev, 0, sizeof(ev));
    memcpy(ev.actor_id, actor_id, 16);
    memcpy(ev.device_id, device_id, 16);
    ev.seq = 1;
    /* Link to latest event of same actor on this device */
    for (size_t i = log->count; i > 0; i--) {
        const vn_causal_event_t *prev = &log->events[i - 1];
        if (memcmp(prev->actor_id, actor_id, 16) == 0 &&
            memcmp(prev->device_id, device_id, 16) == 0) {
            ev.seq = prev->seq + 1;
            memcpy(ev.parent_hash, prev->event_hash, 32);
            break;
        }
    }
    ev.lamport = log->max_lamport + 1;
    ev.kind = kind;
    ev.payload_len = payload_len;
    if (payload && payload_len > 0) memcpy(ev.payload, payload, payload_len);
    compute_event_hash(&ev, ev.event_hash);

    FILE *f = fopen(log->path, "ab");
    if (!f) return -1;
    int rc = write_causal_record(f, &ev);
    sync_file(f);
    if (fclose(f) != 0) rc = -1;
    if (rc != 0) return -1;
    if (push_causal(log, &ev) != 0) return -1;
    if (ev_out) *ev_out = ev;
    return 0;
}

int hdcmem_causal_verify_chain(const vn_causal_log_t *log, size_t *bad_idx_out) {
    if (!log) return -1;
    uint8_t zero[32]; memset(zero, 0, sizeof(zero));
    for (size_t i = 0; i < log->count; i++) {
        const vn_causal_event_t *ev = &log->events[i];
        uint8_t h[32];
        compute_event_hash(ev, h);
        if (memcmp(h, ev->event_hash, 32) != 0) {
            if (bad_idx_out) *bad_idx_out = i;
            return -1;
        }
        if (ev->seq > 1) {
            int found = 0;
            for (size_t j = 0; j < log->count; j++) {
                if (j == i) continue;
                const vn_causal_event_t *p = &log->events[j];
                if (memcmp(p->actor_id, ev->actor_id, 16) == 0 &&
                    memcmp(p->device_id, ev->device_id, 16) == 0 &&
                    p->seq == ev->seq - 1 &&
                    memcmp(p->event_hash, ev->parent_hash, 32) == 0) {
                    found = 1; break;
                }
            }
            if (!found) {
                if (bad_idx_out) *bad_idx_out = i;
                return -2;
            }
        } else if (memcmp(ev->parent_hash, zero, 32) != 0) {
            if (bad_idx_out) *bad_idx_out = i;
            return -3;
        }
    }
    return 0;
}

static int cmp_causal(const void *a, const void *b) {
    const vn_causal_event_t *x = (const vn_causal_event_t *)a;
    const vn_causal_event_t *y = (const vn_causal_event_t *)b;
    if (x->lamport != y->lamport) return x->lamport < y->lamport ? -1 : 1;
    int c = memcmp(x->actor_id, y->actor_id, 16);
    if (c != 0) return c;
    c = memcmp(x->device_id, y->device_id, 16);
    if (c != 0) return c;
    if (x->seq != y->seq) return x->seq < y->seq ? -1 : 1;
    return 0;
}

int hdcmem_causal_replay(const vn_causal_log_t *log, const uint8_t actor_id[16],
                         int from_checkpoint, uint8_t *out_payload, uint16_t cap,
                         uint16_t *len_out, uint64_t *lamport_out) {
    if (!log || !actor_id) return -1;
    const vn_causal_event_t *best = NULL;
    for (size_t i = 0; i < log->count; i++) {
        const vn_causal_event_t *ev = &log->events[i];
        if (memcmp(ev->actor_id, actor_id, 16) != 0) continue;
        if (from_checkpoint && ev->kind != ACT_CHECKPOINT) continue;
        if (!from_checkpoint && ev->kind != ACT_STATE && ev->kind != ACT_CHECKPOINT &&
            ev->kind != ACT_HEAL && ev->kind != ACT_SKILL &&
            ev->kind != ACT_DGM && ev->kind != ACT_OTA && ev->kind != ACT_PARTITION)
            continue;
        if (!best || cmp_causal(ev, best) > 0) best = ev;
    }
    if (!best) return -1;
    uint16_t n = best->payload_len < cap ? best->payload_len : cap;
    if (out_payload && n > 0) memcpy(out_payload, best->payload, n);
    if (len_out) *len_out = best->payload_len;
    if (lamport_out) *lamport_out = best->lamport;
    return 0;
}

int hdcmem_causal_merge_sync(vn_causal_log_t *dst, const vn_causal_log_t *remote,
                             size_t *added_out) {
    if (!dst || !remote) return -1;
    size_t added = 0;
    FILE *f = fopen(dst->path, "ab");
    if (!f) return -1;
    for (size_t i = 0; i < remote->count; i++) {
        const vn_causal_event_t *re = &remote->events[i];
        int dup = 0;
        for (size_t j = 0; j < dst->count; j++) {
            if (memcmp(dst->events[j].event_hash, re->event_hash, 32) == 0) { dup = 1; break; }
        }
        if (dup) continue;
        /* Validate integrity before accepting remote event */
        uint8_t h[32];
        compute_event_hash(re, h);
        if (memcmp(h, re->event_hash, 32) != 0) { fclose(f); return -2; }
        if (write_causal_record(f, re) != 0 || push_causal(dst, re) != 0) { fclose(f); return -1; }
        added++;
    }
    sync_file(f);
    if (fclose(f) != 0) return -1;
    if (added > 0) qsort(dst->events, dst->count, sizeof(vn_causal_event_t), cmp_causal);
    if (added_out) *added_out = added;
    return 0;
}

/* ---- ViNext v5.0: Knowledge Graph on HDC FlashDB v2 ---- */
static void kg_clean_field(const char *in, char *out, size_t cap) {
    size_t o = 0;
    if (!in) in = "";
    for (; *in && o + 1 < cap; in++) {
        char c = *in;
        if (c == '|' || c == '\n' || c == '\r' || c == '\t') c = ' ';
        out[o++] = c;
    }
    out[o] = '\0';
}

static int kg_parse_triple(const char *text, char s[96], char p[64], char o[96], char m[192]) {
    if (!text) return 0;
    const char *p1 = strchr(text, '|'); if (!p1) return 0;
    const char *p2 = strchr(p1 + 1, '|'); if (!p2) return 0;
    const char *p3 = strchr(p2 + 1, '|');
    size_t ls = (size_t)(p1 - text); if (ls > 95) ls = 95;
    size_t lp = (size_t)(p2 - (p1 + 1)); if (lp > 63) lp = 63;
    size_t lo = p3 ? (size_t)(p3 - (p2 + 1)) : strlen(p2 + 1); if (lo > 95) lo = 95;
    memcpy(s, text, ls); s[ls] = '\0';
    memcpy(p, p1 + 1, lp); p[lp] = '\0';
    memcpy(o, p2 + 1, lo); o[lo] = '\0';
    if (p3) snprintf(m, 192, "%.191s", p3 + 1); else m[0] = '\0';
    return ls > 0 && lp > 0 && lo > 0;
}

static int kg_ci_contains(const char *hay, const char *ndl) {
    if (!ndl || !ndl[0]) return 0;
    size_t nl = strlen(ndl);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nl && p[i]) {
            char a = p[i], b = ndl[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) break;
            i++;
        }
        if (i == nl) return 1;
    }
    return 0;
}

int hdcmem_kg_add(hdcmem_db_t *db, const char *subj, const char *pred,
                  const char *obj, const char *meta, uint32_t *id_out) {
    if (!db || !subj || !pred || !obj || !subj[0] || !pred[0] || !obj[0]) return -1;
    char cs[96], cp[64], co[96], cm[192], line[HDCMEM_MAX_TEXT];
    kg_clean_field(subj, cs, sizeof(cs));
    kg_clean_field(pred, cp, sizeof(cp));
    kg_clean_field(obj, co, sizeof(co));
    kg_clean_field(meta ? meta : "", cm, sizeof(cm));
    int n = snprintf(line, sizeof(line), "%.95s|%.63s|%.95s|%.191s", cs, cp, co, cm);
    if (n <= 0) return -1;
    /* Idempotent: avoid exact duplicate triples */
    for (size_t i = 0; i < db->count; i++) {
        if (!db->entries[i].deleted && db->entries[i].kind == MEM_KG_TRIPLE &&
            strcmp(db->entries[i].text, line) == 0) {
            if (id_out) *id_out = db->entries[i].id;
            return 0;
        }
    }
    /* Encode role-bound HDC triple: bundle(S, bind(S, perm(P,1)), bind(P, perm(O,2)), O) */
    hdc_vec_t vs, vp, vo, pp, po, b1, b2, parts[4];
    hdc_encode_text_utf8(cs, &vs);
    hdc_encode_text_utf8(cp, &vp);
    hdc_encode_text_utf8(co, &vo);
    hdc_permute(&vp, 1, &pp);
    hdc_permute(&vo, 2, &po);
    hdc_bind(&vs, &pp, &b1);
    hdc_bind(&vp, &po, &b2);
    parts[0] = vs; parts[1] = b1; parts[2] = b2; parts[3] = vo;

    hdcmem_entry_t e;
    memset(&e, 0, sizeof(e));
    e.id = db->next_id;
    e.timestamp = (uint64_t)time(NULL);
    e.kind = MEM_KG_TRIPLE;
    size_t tl = strlen(line);
    if (tl >= HDCMEM_MAX_TEXT) tl = HDCMEM_MAX_TEXT - 1;
    memcpy(e.text, line, tl); e.text[tl] = '\0'; e.text_len = (uint16_t)tl;
    hdc_bundle(parts, 4, &e.vec);

    FILE *f = fopen(db->path, "ab");
    if (!f) return -1;
    int rc = write_record(f, &e);
    sync_file(f);
    fclose(f);
    if (rc != 0) return -1;
    if (push_entry(db, &e) != 0) return -1;
    if (id_out) *id_out = e.id;
    return 0;
}

size_t hdcmem_kg_query(const hdcmem_db_t *db, const char *query, int max_hops,
                       size_t top_k, hdcmem_kg_hit_t *hits) {
    if (!db || !query || !query[0] || !hits || top_k == 0) return 0;
    if (max_hops < 1) max_hops = 1;
    if (max_hops > 3) max_hops = 3;
    hdc_vec_t qv;
    hdc_encode_text_utf8(query, &qv);

    /* Collect hop-1 direct/semantic matches and frontier entities */
    char frontier[64][96];
    int nf = 0;
    snprintf(frontier[nf++], 96, "%.95s", query);

    hdcmem_kg_hit_t cand[256];
    size_t nc = 0;
    for (int hop = 1; hop <= max_hops; hop++) {
        int prev_nf = nf;
        for (size_t i = 0; i < db->count; i++) {
            const hdcmem_entry_t *e = &db->entries[i];
            if (e->deleted || e->kind != MEM_KG_TRIPLE) continue;
            char s[96], p[64], o[96], m[192];
            if (!kg_parse_triple(e->text, s, p, o, m)) continue;
            float sc = 0.0f;
            int matched = 0;
            for (int f = 0; f < prev_nf; f++) {
                if (kg_ci_contains(s, frontier[f]) || kg_ci_contains(o, frontier[f]) ||
                    (hop == 1 && (kg_ci_contains(p, frontier[f]) || kg_ci_contains(m, frontier[f])))) {
                    matched = 1;
                    sc = (hop == 1) ? 0.95f : (hop == 2 ? 0.72f : 0.55f);
                    break;
                }
            }
            if (!matched && hop == 1) {
                int dist = hdc_hamming(&qv, &e->vec);
                float sim = 1.0f - (float)dist / 2048.0f;
                if (sim >= 0.54f) { matched = 1; sc = sim * 0.85f; }
            }
            if (!matched) continue;
            /* Deduplicate by (s,p,o) */
            int dup = 0;
            for (size_t c = 0; c < nc; c++) {
                if (!strcmp(cand[c].subj, s) && !strcmp(cand[c].pred, p) && !strcmp(cand[c].obj, o)) {
                    if (sc > cand[c].score) { cand[c].score = sc; cand[c].hop = hop; }
                    dup = 1; break;
                }
            }
            if (!dup && nc < 256) {
                snprintf(cand[nc].subj, sizeof(cand[nc].subj), "%.95s", s);
                snprintf(cand[nc].pred, sizeof(cand[nc].pred), "%.63s", p);
                snprintf(cand[nc].obj, sizeof(cand[nc].obj), "%.95s", o);
                snprintf(cand[nc].meta, sizeof(cand[nc].meta), "%.191s", m);
                cand[nc].hop = hop; cand[nc].score = sc; nc++;
            }
            if (hop < max_hops) {
                const char *nbrs[2] = { s, o };
                for (int k = 0; k < 2 && nf < 64; k++) {
                    int seen = 0;
                    for (int f = 0; f < nf; f++) if (!strcmp(frontier[f], nbrs[k])) { seen = 1; break; }
                    if (!seen) snprintf(frontier[nf++], 96, "%.95s", nbrs[k]);
                }
            }
        }
    }
    /* Sort candidates descending by score */
    for (size_t i = 0; i < nc; i++) {
        for (size_t j = i + 1; j < nc; j++) {
            if (cand[j].score > cand[i].score) { hdcmem_kg_hit_t t = cand[i]; cand[i] = cand[j]; cand[j] = t; }
        }
    }
    size_t take = nc < top_k ? nc : top_k;
    for (size_t i = 0; i < take; i++) hits[i] = cand[i];
    return take;
}
