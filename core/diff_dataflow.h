#ifndef GENESIS_DIFF_DATAFLOW_H
#define GENESIS_DIFF_DATAFLOW_H

#include <stdint.h>

/* Differential Dataflow: multiset (key, val, time, diff) + incremental reduction */
#define DD_MAX_KEYS   256
#define DD_MAX_DELTAS 1024

typedef struct {
    int32_t key;
    int64_t val;
    int32_t time;
    int32_t diff; /* +1 insert, -1 delete */
} dd_delta_t;

typedef struct {
    dd_delta_t items[DD_MAX_DELTAS];
    int        len;
} dd_batch_t;

typedef struct {
    int64_t  sums[DD_MAX_KEYS];
    int32_t  counts[DD_MAX_KEYS];
    uint64_t delta_ops;
    int64_t  min_filter; /* incremental filter predicate: val >= min_filter */
    uint64_t session_hash;
    uint64_t session_generation;
    uint8_t  session_active;
} dd_index_t;

void dd_batch_init(dd_batch_t *b);
int  dd_batch_push(dd_batch_t *b, int32_t key, int64_t val, int32_t time, int32_t diff);
void dd_consolidate(dd_batch_t *b);

void dd_index_init(dd_index_t *idx, int64_t min_filter);
void dd_index_reset_session(dd_index_t *idx, uint64_t session_hash);
void dd_apply_deltas(dd_index_t *idx, const dd_batch_t *b);
/* First session-scoped apply resets any unscoped contents; hash 0 is valid. */
void dd_apply_session_deltas(dd_index_t *idx, const dd_batch_t *b, uint64_t session_hash);

/* Algebraic Lenses for lossless schema migration (GetPut, PutGet, PutPut) */
typedef struct {
    int32_t id;
    int64_t score;
    int32_t version;
    int32_t flags;
} user_v2_t;

typedef struct {
    int32_t id;
    int64_t score;
} user_v1_t;

user_v1_t lens_v2_to_v1_get(user_v2_t s);
user_v2_t lens_v2_to_v1_put(user_v2_t s, user_v1_t v);
int64_t   lens_v1_score_get(user_v1_t v);
user_v1_t lens_v1_score_put(user_v1_t v, int64_t sc);
/* Composed lens: user_v2 -> score */
int64_t   lens_v2_score_get(user_v2_t s);
user_v2_t lens_v2_score_put(user_v2_t s, int64_t sc);

#endif
