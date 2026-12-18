#include "diff_dataflow.h"
#include <string.h>

void dd_batch_init(dd_batch_t *b) { b->len = 0; }

int dd_batch_push(dd_batch_t *b, int32_t key, int64_t val, int32_t time, int32_t diff) {
    if (b->len >= DD_MAX_DELTAS || diff == 0) return -1;
    b->items[b->len++] = (dd_delta_t){ key, val, time, diff };
    return 0;
}

void dd_consolidate(dd_batch_t *b) {
    int w = 0;
    for (int i = 0; i < b->len; i++) {
        dd_delta_t cur = b->items[i];
        int merged = 0;
        for (int j = 0; j < w; j++) {
            if (b->items[j].key == cur.key && b->items[j].val == cur.val && b->items[j].time == cur.time) {
                b->items[j].diff += cur.diff;
                merged = 1;
                break;
            }
        }
        if (!merged) b->items[w++] = cur;
    }
    int out = 0;
    for (int i = 0; i < w; i++) {
        if (b->items[i].diff != 0) b->items[out++] = b->items[i];
    }
    b->len = out;
}

void dd_index_init(dd_index_t *idx, int64_t min_filter) {
    memset(idx, 0, sizeof(*idx));
    idx->min_filter = min_filter;
}

void dd_index_reset_session(dd_index_t *idx, uint64_t session_hash) {
    if (!idx) return;
    int64_t min_filter = idx->min_filter;
    uint64_t generation = idx->session_generation + 1u;
    memset(idx->sums, 0, sizeof(idx->sums));
    memset(idx->counts, 0, sizeof(idx->counts));
    idx->delta_ops = 0;
    idx->min_filter = min_filter;
    idx->session_hash = session_hash;
    idx->session_generation = generation;
    idx->session_active = 1u;
}

void dd_apply_deltas(dd_index_t *idx, const dd_batch_t *b) {
    for (int i = 0; i < b->len; i++) {
        const dd_delta_t *d = &b->items[i];
        if (d->key < 0 || d->key >= DD_MAX_KEYS) continue;
        idx->delta_ops++;
        if (d->val < idx->min_filter) continue;
        idx->sums[d->key] += d->val * (int64_t)d->diff;
        idx->counts[d->key] += d->diff;
    }
}

void dd_apply_session_deltas(dd_index_t *idx, const dd_batch_t *b, uint64_t session_hash) {
    if (!idx || !b) return;
    if (!idx->session_active || idx->session_hash != session_hash)
        dd_index_reset_session(idx, session_hash);
    dd_apply_deltas(idx, b);
}

user_v1_t lens_v2_to_v1_get(user_v2_t s) { return (user_v1_t){ s.id, s.score }; }
user_v2_t lens_v2_to_v1_put(user_v2_t s, user_v1_t v) { s.id = v.id; s.score = v.score; return s; }
int64_t   lens_v1_score_get(user_v1_t v) { return v.score; }
user_v1_t lens_v1_score_put(user_v1_t v, int64_t sc) { v.score = sc; return v; }
int64_t   lens_v2_score_get(user_v2_t s) { return lens_v1_score_get(lens_v2_to_v1_get(s)); }
user_v2_t lens_v2_score_put(user_v2_t s, int64_t sc) {
    return lens_v2_to_v1_put(s, lens_v1_score_put(lens_v2_to_v1_get(s), sc));
}
