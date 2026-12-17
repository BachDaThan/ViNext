#include "cache_blake3.h"
#include <string.h>

#define CHUNK_START 1u
#define CHUNK_END   2u
#define PARENT      4u
#define ROOT        8u
#define KEYED_HASH  16u

static const uint32_t B3_IV[8] = {
    0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
    0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u
};

static const uint8_t MSG_PERM[16] = {
    2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8
};

static uint32_t rotr32(uint32_t x, uint32_t n) { return (x >> n) | (x << (32u - n)); }

static uint32_t load_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void store_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void g_fn(uint32_t s[16], int a, int b, int c, int d, uint32_t mx, uint32_t my) {
    s[a] = s[a] + s[b] + mx; s[d] = rotr32(s[d] ^ s[a], 16);
    s[c] = s[c] + s[d];      s[b] = rotr32(s[b] ^ s[c], 12);
    s[a] = s[a] + s[b] + my; s[d] = rotr32(s[d] ^ s[a], 8);
    s[c] = s[c] + s[d];      s[b] = rotr32(s[b] ^ s[c], 7);
}

static void compress(const uint32_t cv[8], const uint8_t block[64], uint8_t block_len,
                     uint64_t counter, uint8_t flags, uint32_t out[16]) {
    uint32_t m[16], pm[16];
    for (int i = 0; i < 16; i++) m[i] = load_le32(block + i * 4);
    for (int i = 0; i < 8; i++) out[i] = cv[i];
    out[8]  = B3_IV[0]; out[9]  = B3_IV[1]; out[10] = B3_IV[2]; out[11] = B3_IV[3];
    out[12] = (uint32_t)(counter & 0xffffffffULL);
    out[13] = (uint32_t)(counter >> 32);
    out[14] = (uint32_t)block_len;
    out[15] = (uint32_t)flags;
    for (int r = 0; r < 7; r++) {
        g_fn(out, 0, 4,  8, 12, m[0],  m[1]);
        g_fn(out, 1, 5,  9, 13, m[2],  m[3]);
        g_fn(out, 2, 6, 10, 14, m[4],  m[5]);
        g_fn(out, 3, 7, 11, 15, m[6],  m[7]);
        g_fn(out, 0, 5, 10, 15, m[8],  m[9]);
        g_fn(out, 1, 6, 11, 12, m[10], m[11]);
        g_fn(out, 2, 7,  8, 13, m[12], m[13]);
        g_fn(out, 3, 4,  9, 14, m[14], m[15]);
        if (r < 6) {
            for (int i = 0; i < 16; i++) pm[i] = m[MSG_PERM[i]];
            memcpy(m, pm, sizeof(m));
        }
    }
    for (int i = 0; i < 8; i++) {
        out[i] ^= out[i + 8];
        out[i + 8] ^= cv[i];
    }
}

typedef struct {
    uint32_t cv[8];
    uint8_t  block[64];
    uint8_t  block_len;
    uint64_t counter;
    uint8_t  flags;
} b3_output;

static void output_cv(const b3_output *o, uint32_t cv_out[8]) {
    uint32_t words[16];
    compress(o->cv, o->block, o->block_len, o->counter, o->flags, words);
    memcpy(cv_out, words, 32);
}

static b3_output parent_output(const uint32_t left[8], const uint32_t right[8],
                               const uint32_t key[8], uint8_t flags) {
    b3_output o;
    memcpy(o.cv, key, 32);
    for (int i = 0; i < 8; i++) {
        store_le32(o.block + i * 4, left[i]);
        store_le32(o.block + 32 + i * 4, right[i]);
    }
    o.block_len = 64;
    o.counter = 0;
    o.flags = (uint8_t)(flags | PARENT);
    return o;
}

static b3_output chunk_output(const b3_hasher *h) {
    b3_output o;
    memcpy(o.cv, h->cv, 32);
    memset(o.block, 0, 64);
    memcpy(o.block, h->buf, h->buf_len);
    o.block_len = h->buf_len;
    o.counter = h->chunk_counter;
    uint8_t f = h->flags | CHUNK_END;
    if (h->blocks_compressed == 0) f |= CHUNK_START;
    o.flags = f;
    return o;
}

static void add_chunk_cv(b3_hasher *h, uint32_t new_cv[8], uint64_t total_chunks) {
    while ((total_chunks & 1ULL) == 0 && h->cv_stack_len > 0) {
        h->cv_stack_len--;
        b3_output po = parent_output(h->cv_stack[h->cv_stack_len], new_cv, h->key, h->flags);
        output_cv(&po, new_cv);
        total_chunks >>= 1;
    }
    memcpy(h->cv_stack[h->cv_stack_len++], new_cv, 32);
}

static void init_internal(b3_hasher *h, const uint32_t key[8], uint8_t flags) {
    memset(h, 0, sizeof(*h));
    memcpy(h->cv, key, 32);
    memcpy(h->key, key, 32);
    h->flags = flags;
}

void b3_init(b3_hasher *h) { init_internal(h, B3_IV, 0); }

void b3_init_keyed(b3_hasher *h, const uint8_t key[32]) {
    uint32_t kw[8];
    for (int i = 0; i < 8; i++) kw[i] = load_le32(key + i * 4);
    init_internal(h, kw, KEYED_HASH);
}

void b3_update(b3_hasher *h, const void *input, size_t len) {
    const uint8_t *p = (const uint8_t *)input;
    while (len > 0) {
        size_t chunk_len = (size_t)h->blocks_compressed * 64 + h->buf_len;
        if (chunk_len == 1024) {
            b3_output co = chunk_output(h);
            uint32_t cv[8];
            output_cv(&co, cv);
            uint64_t total = h->chunk_counter + 1;
            add_chunk_cv(h, cv, total);
            memcpy(h->cv, h->key, 32);
            h->chunk_counter = total;
            h->buf_len = 0;
            h->blocks_compressed = 0;
        }
        size_t want_chunk = 1024 - ((size_t)h->blocks_compressed * 64 + h->buf_len);
        size_t take_chunk = len < want_chunk ? len : want_chunk;
        size_t rem = take_chunk;
        while (rem > 0) {
            if (h->buf_len == 64) {
                uint32_t words[16];
                uint8_t f = h->flags | (h->blocks_compressed == 0 ? CHUNK_START : 0);
                compress(h->cv, h->buf, 64, h->chunk_counter, f, words);
                memcpy(h->cv, words, 32);
                h->blocks_compressed++;
                h->buf_len = 0;
            }
            size_t want = 64 - h->buf_len;
            size_t take = rem < want ? rem : want;
            memcpy(h->buf + h->buf_len, p, take);
            h->buf_len = (uint8_t)(h->buf_len + take);
            p += take;
            rem -= take;
        }
        len -= take_chunk;
    }
}

void b3_finalize(const b3_hasher *h, uint8_t out[BLAKE3_OUT_LEN]) {
    b3_output o = chunk_output(h);
    uint8_t n = h->cv_stack_len;
    while (n > 0) {
        n--;
        uint32_t right[8];
        output_cv(&o, right);
        o = parent_output(h->cv_stack[n], right, h->key, h->flags);
    }
    uint32_t words[16];
    compress(o.cv, o.block, o.block_len, 0, (uint8_t)(o.flags | ROOT), words);
    for (int i = 0; i < 8; i++) store_le32(out + i * 4, words[i]);
}

void b3_hash(const void *input, size_t len, uint8_t out[BLAKE3_OUT_LEN]) {
    b3_hasher h;
    b3_init(&h);
    b3_update(&h, input, len);
    b3_finalize(&h, out);
}

void b3_to_hex(const uint8_t hash[BLAKE3_OUT_LEN], char hex_out[65]) {
    static const char *hex = "0123456789abcdef";
    for (int i = 0; i < BLAKE3_OUT_LEN; i++) {
        hex_out[i * 2] = hex[hash[i] >> 4];
        hex_out[i * 2 + 1] = hex[hash[i] & 0x0f];
    }
    hex_out[64] = '\0';
}

/* Zero-allocation open-addressed cache */
void zcache_init(zcache *c) { memset(c, 0, sizeof(*c)); }

int zcache_put(zcache *c, const void *key_data, size_t key_len, const void *val, uint32_t val_len) {
    if (val_len > ZCACHE_MAX_VAL) return -1;
    uint8_t k[BLAKE3_OUT_LEN];
    b3_hash(key_data, key_len, k);
    uint32_t idx = load_le32(k) & (ZCACHE_SLOTS - 1);
    for (uint32_t i = 0; i < ZCACHE_SLOTS; i++) {
        uint32_t s = (idx + i) & (ZCACHE_SLOTS - 1);
        if (!c->slots[s].used || memcmp(c->slots[s].key, k, BLAKE3_OUT_LEN) == 0) {
            if (!c->slots[s].used) c->count++;
            c->slots[s].used = 1;
            memcpy(c->slots[s].key, k, BLAKE3_OUT_LEN);
            c->slots[s].val_len = val_len;
            if (val_len > 0) memcpy(c->slots[s].val, val, val_len);
            return 0;
        }
    }
    return -1;
}

int zcache_get(zcache *c, const void *key_data, size_t key_len, void *out_val, uint32_t *out_len) {
    uint8_t k[BLAKE3_OUT_LEN];
    b3_hash(key_data, key_len, k);
    uint32_t idx = load_le32(k) & (ZCACHE_SLOTS - 1);
    for (uint32_t i = 0; i < ZCACHE_SLOTS; i++) {
        uint32_t s = (idx + i) & (ZCACHE_SLOTS - 1);
        if (!c->slots[s].used) break;
        if (memcmp(c->slots[s].key, k, BLAKE3_OUT_LEN) == 0) {
            c->hits++;
            if (out_val && c->slots[s].val_len > 0) memcpy(out_val, c->slots[s].val, c->slots[s].val_len);
            if (out_len) *out_len = c->slots[s].val_len;
            return 1;
        }
    }
    c->misses++;
    return 0;
}
