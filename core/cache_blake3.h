#ifndef GENESIS_CACHE_BLAKE3_H
#define GENESIS_CACHE_BLAKE3_H

#include <stddef.h>
#include <stdint.h>

#define BLAKE3_OUT_LEN 32

typedef struct {
    uint32_t cv[8];
    uint64_t chunk_counter;
    uint8_t  buf[64];
    uint8_t  buf_len;
    uint8_t  blocks_compressed;
    uint32_t key[8];
    uint8_t  flags;
    uint32_t cv_stack[54][8];
    uint8_t  cv_stack_len;
} b3_hasher;

void b3_init(b3_hasher *h);
void b3_init_keyed(b3_hasher *h, const uint8_t key[32]);
void b3_update(b3_hasher *h, const void *input, size_t len);
void b3_finalize(const b3_hasher *h, uint8_t out[BLAKE3_OUT_LEN]);
void b3_hash(const void *input, size_t len, uint8_t out[BLAKE3_OUT_LEN]);
void b3_to_hex(const uint8_t hash[BLAKE3_OUT_LEN], char hex_out[65]);

/* Zero-allocation content-addressed cache backed by caller-owned static arena */
#define ZCACHE_SLOTS 256
#define ZCACHE_MAX_VAL 256

typedef struct {
    uint8_t  used;
    uint8_t  key[BLAKE3_OUT_LEN];
    uint32_t val_len;
    uint8_t  val[ZCACHE_MAX_VAL];
} zcache_slot;

typedef struct {
    zcache_slot slots[ZCACHE_SLOTS];
    uint64_t hits;
    uint64_t misses;
    uint32_t count;
} zcache;

void zcache_init(zcache *c);
int  zcache_put(zcache *c, const void *key_data, size_t key_len, const void *val, uint32_t val_len);
int  zcache_get(zcache *c, const void *key_data, size_t key_len, void *out_val, uint32_t *out_len);

#endif
