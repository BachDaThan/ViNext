/*
 * ViNext v12.0 — world_tree implementation. See world_tree.h.
 * Append-only pool, ascending sweeps only, 0 malloc.
 */
#include "world_tree.h"
#include "../security/security.h"

#include <string.h>

static void wt_digest_node(const uint8_t payload_digest[32],
                           const uint8_t *da, const uint8_t *db,
                           uint8_t out[32]) {
    static const uint8_t zero32[32] = {0};
    uint8_t buf[3 + 32 + 32 + 32];
    memcpy(buf, "WT1", 3);
    memcpy(buf + 3, payload_digest, 32);
    memcpy(buf + 35, da ? da : zero32, 32);
    memcpy(buf + 67, db ? db : zero32, 32);
    sha3_256(buf, sizeof(buf), out);
}

static void wt_fingerprint(const uint8_t payload_digest[32], uint8_t fp[16]) {
    for (int i = 0; i < 16; i++) fp[i] = (uint8_t)(payload_digest[i] ^ payload_digest[i + 16]);
}

static int wt_valid_node(const wt_tree_t *t, uint32_t id) {
    return t && id < t->n_nodes;
}

void wt_init(wt_tree_t *t) {
    if (!t) return;
    memset(t, 0, sizeof(*t));
}

int wt_insert(wt_tree_t *t, const uint8_t *payload, size_t len,
              uint32_t parent_a, uint32_t parent_b) {
    if (!t || !payload) return WT_E_ARG;
    if (t->n_nodes >= WT_MAX_NODES) return WT_E_FULL;
    if (parent_a != WT_NONE && parent_a >= t->n_nodes) return WT_E_NODE;
    if (parent_b != WT_NONE && parent_b >= t->n_nodes) return WT_E_NODE;
    uint32_t id = t->n_nodes;
    wt_node_t *nd = &t->nodes[id];
    memset(nd, 0, sizeof(*nd));
    sha3_256(payload, len, nd->payload_digest);
    wt_fingerprint(nd->payload_digest, nd->fp);
    nd->parent_a = parent_a;
    nd->parent_b = parent_b;
    uint16_t depth = 0;
    if (parent_a != WT_NONE) {
        const uint8_t *da = t->nodes[parent_a].digest;
        if (t->nodes[parent_a].depth + 1u > depth)
            depth = (uint16_t)(t->nodes[parent_a].depth + 1u);
        (void)da;
    }
    if (parent_b != WT_NONE && t->nodes[parent_b].depth + 1u > depth)
        depth = (uint16_t)(t->nodes[parent_b].depth + 1u);
    nd->depth = depth;
    nd->flags = 1u;
    wt_digest_node(nd->payload_digest,
                   parent_a != WT_NONE ? t->nodes[parent_a].digest : NULL,
                   parent_b != WT_NONE ? t->nodes[parent_b].digest : NULL,
                   nd->digest);
    t->n_nodes++;
    t->seq++;
    return (int)id;
}

static void wt_copy_name(char dst[WT_NAME_LEN], const char *src) {
    size_t i = 0;
    if (src) {
        while (src[i] && i < WT_NAME_LEN - 1u) { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

int wt_world_create(wt_tree_t *t, const char *name, const uint8_t *payload,
                    size_t len, uint32_t *world_id) {
    if (!t || !payload || !world_id) return WT_E_ARG;
    if (t->n_worlds >= WT_MAX_WORLDS) return WT_E_WORLD;
    int root = wt_insert(t, payload, len, WT_NONE, WT_NONE);
    if (root < 0) return root;
    uint32_t wid = t->n_worlds++;
    memset(&t->worlds[wid], 0, sizeof(t->worlds[wid]));
    wt_copy_name(t->worlds[wid].name, name);
    t->worlds[wid].head = (uint32_t)root;
    t->worlds[wid].ops = 1;
    t->worlds[wid].created_seq = t->seq;
    *world_id = wid;
    return WT_OK;
}

int wt_world_advance(wt_tree_t *t, uint32_t world_id, const uint8_t *payload,
                     size_t len, uint32_t merge_with, uint32_t *out_node) {
    if (!t || !payload || world_id >= t->n_worlds) return WT_E_WORLD;
    uint32_t head = t->worlds[world_id].head;
    int id = wt_insert(t, payload, len, head, merge_with);
    if (id < 0) return id;
    t->worlds[world_id].head = (uint32_t)id;
    t->worlds[world_id].ops++;
    if (out_node) *out_node = (uint32_t)id;
    return WT_OK;
}

int wt_fork(wt_tree_t *t, uint32_t src_world, const char *name,
            uint32_t *dst_world) {
    if (!t || !dst_world || src_world >= t->n_worlds) return WT_E_WORLD;
    if (t->n_worlds >= WT_MAX_WORLDS) return WT_E_WORLD;
    uint32_t wid = t->n_worlds++;
    memset(&t->worlds[wid], 0, sizeof(t->worlds[wid]));
    wt_copy_name(t->worlds[wid].name, name);
    t->worlds[wid].head = t->worlds[src_world].head;
    t->worlds[wid].ops = t->worlds[src_world].ops;
    t->worlds[wid].created_seq = t->seq;
    *dst_world = wid;
    return WT_OK;
}

int wt_cow_update(wt_tree_t *t, uint32_t node_id, const uint8_t *payload,
                  size_t len, uint32_t *out_node) {
    if (!t || !payload || !wt_valid_node(t, node_id)) return WT_E_NODE;
    uint32_t pa = t->nodes[node_id].parent_a;
    uint32_t pb = t->nodes[node_id].parent_b;
    int id = wt_insert(t, payload, len, pa, pb);
    if (id < 0) return id;
    if (out_node) *out_node = (uint32_t)id;
    return WT_OK;
}

int wt_propagate(wt_tree_t *t, uint32_t world_id, uint32_t node_id,
                 const uint8_t *payload, size_t len, uint32_t *out_updated) {
    if (!t || !payload || world_id >= t->n_worlds ||
        !wt_valid_node(t, node_id)) return WT_E_ARG;
    uint32_t new_root = 0;
    int rc = wt_cow_update(t, node_id, payload, len, &new_root);
    if (rc != WT_OK) return rc;
    /* map[] lives on the stack: 1024 * 4 B, well inside one frame. */
    int32_t map_tab[WT_MAX_NODES];
    for (uint32_t i = 0; i < WT_MAX_NODES; i++) map_tab[i] = -1;
    map_tab[node_id] = (int32_t)new_root;
    uint32_t limit = t->n_nodes;   /* snapshot: only pre-existing nodes   */
    uint32_t updated = 1;
    for (uint32_t i = 0; i < limit; i++) {
        const wt_node_t *nd = &t->nodes[i];
        int hit_a = nd->parent_a != WT_NONE && map_tab[nd->parent_a] >= 0;
        int hit_b = nd->parent_b != WT_NONE && map_tab[nd->parent_b] >= 0;
        if (!hit_a && !hit_b) continue;
        uint32_t na = nd->parent_a;
        uint32_t nb = nd->parent_b;
        if (hit_a) na = (uint32_t)map_tab[nd->parent_a];
        if (hit_b) nb = (uint32_t)map_tab[nd->parent_b];
        /* Rebuild via payload_digest directly (payload bytes not stored). */
        uint32_t nid = t->n_nodes;
        if (nid >= WT_MAX_NODES) return WT_E_FULL;
        wt_node_t *nn = &t->nodes[nid];
        memcpy(nn->payload_digest, nd->payload_digest, 32);
        memcpy(nn->fp, nd->fp, 16);
        nn->parent_a = na;
        nn->parent_b = nb;
        uint16_t depth = 0;
        if (na != WT_NONE && t->nodes[na].depth + 1u > depth)
            depth = (uint16_t)(t->nodes[na].depth + 1u);
        if (nb != WT_NONE && t->nodes[nb].depth + 1u > depth)
            depth = (uint16_t)(t->nodes[nb].depth + 1u);
        nn->depth = depth;
        nn->flags = nd->flags;
        wt_digest_node(nn->payload_digest,
                       na != WT_NONE ? t->nodes[na].digest : NULL,
                       nb != WT_NONE ? t->nodes[nb].digest : NULL,
                       nn->digest);
        t->n_nodes++;
        t->seq++;
        map_tab[i] = (int32_t)nid;
        updated++;
    }
    uint32_t head = t->worlds[world_id].head;
    if (head < WT_MAX_NODES && map_tab[head] >= 0)
        t->worlds[world_id].head = (uint32_t)map_tab[head];
    t->worlds[world_id].ops += updated;
    if (out_updated) *out_updated = updated;
    (void)limit;
    return WT_OK;
}

uint32_t wt_verify_all(const wt_tree_t *t) {
    if (!t) return 1;
    uint32_t bad = 0;
    for (uint32_t i = 0; i < t->n_nodes; i++) {
        const wt_node_t *nd = &t->nodes[i];
        uint8_t expect[32];
        const uint8_t *da = NULL, *db = NULL;
        if (nd->parent_a != WT_NONE) {
            if (nd->parent_a >= t->n_nodes) { bad++; continue; }
            da = t->nodes[nd->parent_a].digest;
        }
        if (nd->parent_b != WT_NONE) {
            if (nd->parent_b >= t->n_nodes) { bad++; continue; }
            db = t->nodes[nd->parent_b].digest;
        }
        wt_digest_node(nd->payload_digest, da, db, expect);
        if (memcmp(expect, nd->digest, 32) != 0) bad++;
    }
    return bad;
}

/* Iterative DFS over parent edges using an explicit stack. */
static uint32_t wt_walk(const wt_tree_t *t, uint32_t head, uint32_t target,
                        int want_target) {
    if (!t || !wt_valid_node(t, head)) return want_target ? 0u : 0u;
    uint8_t seen[WT_MAX_NODES];
    uint32_t stack[WT_MAX_NODES];
    memset(seen, 0, sizeof(seen));
    uint32_t sp = 0, found = 0;
    stack[sp++] = head;
    seen[head] = 1;
    while (sp > 0) {
        uint32_t cur = stack[--sp];
        if (want_target && cur == target) { found = 1; break; }
        if (!want_target) found++;
        uint32_t pa = t->nodes[cur].parent_a;
        uint32_t pb = t->nodes[cur].parent_b;
        if (pa != WT_NONE && pa < t->n_nodes && !seen[pa]) {
            seen[pa] = 1; stack[sp++] = pa;
        }
        if (pb != WT_NONE && pb < t->n_nodes && !seen[pb]) {
            seen[pb] = 1; stack[sp++] = pb;
        }
    }
    return found;
}

int wt_contains(const wt_tree_t *t, uint32_t head, uint32_t node_id) {
    if (!wt_valid_node(t, node_id)) return 0;
    return (int)wt_walk(t, head, node_id, 1);
}

uint32_t wt_reachable_count(const wt_tree_t *t, uint32_t head) {
    return wt_walk(t, head, 0, 0);
}

static uint32_t wt_pop128(const uint8_t a[16], const uint8_t b[16]) {
    uint32_t n = 0;
    for (int i = 0; i < 16; i++) {
        uint8_t x = (uint8_t)(a[i] ^ b[i]);
        while (x) { x &= (uint8_t)(x - 1); n++; }
    }
    return n;
}

int wt_nearest(const wt_tree_t *t, const uint8_t *payload, size_t len,
               uint32_t *out_node, uint32_t *out_hamming) {
    if (!t || !payload || t->n_nodes == 0) return WT_E_ARG;
    uint8_t pd[32], fp[16];
    sha3_256(payload, len, pd);
    wt_fingerprint(pd, fp);
    uint32_t best = UINT32_MAX, best_id = 0;
    for (uint32_t i = 0; i < t->n_nodes; i++) {
        uint32_t d = wt_pop128(fp, t->nodes[i].fp);
        if (d < best) { best = d; best_id = i; }
    }
    if (out_node) *out_node = best_id;
    if (out_hamming) *out_hamming = best;
    return WT_OK;
}

/* ------------------------------------------------------------- lenses --- */

void wt_lens_get(const wt_lens_t *lens, const wt_record_t *rec,
                 wt_record_t *view) {
    if (!lens || !rec || !view) return;
    for (int i = 0; i < 4; i++)
        view->f[i] = (lens->field_mask & (1u << i)) ? rec->f[i] : 0;
}

void wt_lens_put(const wt_lens_t *lens, const wt_record_t *view,
                 const wt_record_t *base, wt_record_t *out) {
    if (!lens || !view || !base || !out) return;
    for (int i = 0; i < 4; i++)
        out->f[i] = (lens->field_mask & (1u << i)) ? view->f[i] : base->f[i];
}

int wt_record_eq(const wt_record_t *a, const wt_record_t *b) {
    if (!a || !b) return 0;
    return a->f[0] == b->f[0] && a->f[1] == b->f[1] &&
           a->f[2] == b->f[2] && a->f[3] == b->f[3];
}

uint32_t wt_lens_check_laws(const wt_lens_t *lens, const wt_record_t *a,
                            const wt_record_t *b) {
    if (!lens || !a || !b) return 0;
    uint32_t bits = 0;
    wt_record_t got, back, back2, put1, put2;
    /* GetPut: put(get(a), a) == a */
    wt_lens_get(lens, a, &got);
    wt_lens_put(lens, &got, a, &back);
    if (wt_record_eq(&back, a)) bits |= 1u;
    /* PutGet: get(put(b, a)) == get(b) i.e. masked fields of put come from b */
    wt_lens_put(lens, b, a, &put1);
    wt_record_t got_put, got_b;
    wt_lens_get(lens, &put1, &got_put);
    wt_lens_get(lens, b, &got_b);
    if (wt_record_eq(&got_put, &got_b)) bits |= 2u;
    /* PutPut: put(b2, put(b1, a)) == put(b2, a) with b2 = b, b1 = get-ish a */
    wt_record_t b1;
    wt_lens_get(lens, a, &b1);
    wt_lens_put(lens, &b1, a, &put1);
    wt_lens_put(lens, b, &put1, &put2);
    wt_lens_put(lens, b, a, &back2);
    if (wt_record_eq(&put2, &back2)) bits |= 4u;
    return bits;
}
