/*
 * ViNext v2.0 — Power-Fail-Safe Semantic HDC FlashDB v2
 * Encodes UTF-8 text (Vietnamese/English/etc.) via word + character trigram
 * 2048-bit hypervectors and stores records append-only with CRC32-IEEE.
 * Portable pure C11 — runs on Linux, Phicomm R1, and ESP32 SPIFFS/LittleFS.
 */
#include "hdc_memory.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
        size_t got = fread(buf, 1, 276, f);
        if (got == 0) break;
        if (got < 276 || rd32(buf) != HDCMEM_MAGIC) { db->corrupt_tail_skipped++; break; }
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
    fflush(f);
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
    snprintf(tmp, sizeof(tmp), "%s.tmp", db->path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    size_t w = 0;
    for (size_t i = 0; i < db->count; i++) {
        if (db->entries[i].deleted) continue;
        if (write_record(f, &db->entries[i]) != 0) { fclose(f); remove(tmp); return -1; }
        db->entries[w++] = db->entries[i];
    }
    fflush(f);
    fclose(f);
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
            pos += (size_t)snprintf(out + pos, cap - pos, "Relevant remembered context:\n");
            started = 1;
        }
        const char *txt = db->entries[hits[i].index].text;
        int w = snprintf(out + pos, cap - pos, "- %s\n", txt);
        if (w <= 0 || pos + (size_t)w >= cap) break;
        pos += (size_t)w;
    }
    return pos;
}
