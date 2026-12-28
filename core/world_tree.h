/*
 * ViNext v12.0 — world_tree: persistent copy-on-write Merkle-HDC DAG
 * ("Yggdrasil") grown from the hlm_dag lineage (bi-temporal audit,
 * simhash-indexed warm tier, content-addressed cold records).
 *
 * Model: an append-only pool of <= 1024 immutable nodes. A node stores
 * only digests: payload_digest = SHA3-256(payload), a 128-bit folded
 * HDC-style fingerprint, up to two parents, and its Merkle digest
 *   digest = SHA3-256("WT1" || payload_digest || digest(parent_a)
 *                     || digest(parent_b)).
 * Parents always have smaller indices than children (append-only), so
 * verification is a single ascending sweep and descendant rebuilds are
 * a single ascending pass - no recursion, no allocation.
 *
 * Persistence / branching: worlds are named heads into the shared pool.
 * Forking a world is O(1) (copy the head index); thousands of worlds
 * share all untouched nodes. Updates are copy-on-write: wt_cow_update
 * never mutates an existing node, it appends a replacement with the same
 * parents. wt_propagate then rebuilds exactly the descendant cone of a
 * node (new nodes appended, world head remapped) - untouched branches
 * keep their old digests bit-for-bit.
 *
 * Categorical lenses: a lens over a 4-field record is a field mask.
 * get projects masked fields, put merges a view back into a base.
 * wt_lens_check_laws evaluates the three lens laws (GetPut, PutGet,
 * PutPut) on concrete samples and returns which hold - computed, not
 * asserted.
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Mutable tree with in-place node edits: REJECTED - breaks every
 *      other world's history and destroys auditability (anti-teleport).
 *   2. Full copy of the DAG per world branch: REJECTED - O(n) memory per
 *      world, the opposite of the shared-pool design.
 *   3. Append-only persistent CoW DAG + named world heads + Merkle
 *      digests + folded-HDC fingerprints: CHOSEN - O(1) fork, O(1)
 *      untouched-branch cost, exact propagation cone, hash-verifiable.
 *
 * Honest scope: payloads are addressed by digest (bytes live with the
 * caller / cold store, exactly as hlm_dag separates hot index from cold
 * bytes); node pool is fixed at compile time, 0 malloc.
 */
#ifndef VINEXT_WORLD_TREE_H
#define VINEXT_WORLD_TREE_H

#include <stddef.h>
#include <stdint.h>

#define WT_MAX_NODES    1024u
#define WT_MAX_WORLDS   64u
#define WT_NAME_LEN     24u
#define WT_NONE         0xffffffffu

enum {
    WT_OK      =  0,
    WT_E_ARG   = -1,
    WT_E_FULL  = -2,
    WT_E_NODE  = -3,
    WT_E_WORLD = -4
};

typedef struct {
    uint8_t  digest[32];            /* Merkle digest of this node          */
    uint8_t  payload_digest[32];    /* SHA3-256 of the payload bytes       */
    uint8_t  fp[16];                /* 128-bit folded HDC fingerprint      */
    uint32_t parent_a;              /* WT_NONE when absent                 */
    uint32_t parent_b;              /* second parent (merge), WT_NONE opt. */
    uint16_t depth;
    uint16_t flags;                 /* bit0: has payload-anchored record   */
} wt_node_t;

typedef struct {
    char     name[WT_NAME_LEN];
    uint32_t head;                  /* node index of the world tip         */
    uint32_t ops;                   /* advances applied to this world      */
    uint64_t created_seq;
} wt_world_t;

typedef struct {
    wt_node_t  nodes[WT_MAX_NODES];
    wt_world_t worlds[WT_MAX_WORLDS];
    uint32_t   n_nodes;
    uint32_t   n_worlds;
    uint64_t   seq;
} wt_tree_t;

void wt_init(wt_tree_t *t);

/* Append a node. parent_b may be WT_NONE. Returns node id or <0. */
int wt_insert(wt_tree_t *t, const uint8_t *payload, size_t len,
              uint32_t parent_a, uint32_t parent_b);
/* Create a world rooted at a fresh payload node. */
int wt_world_create(wt_tree_t *t, const char *name, const uint8_t *payload,
                    size_t len, uint32_t *world_id);
/* Advance a world: new node on top of its head (optionally merging
 * `merge_with`, WT_NONE for a plain advance). */
int wt_world_advance(wt_tree_t *t, uint32_t world_id, const uint8_t *payload,
                     size_t len, uint32_t merge_with, uint32_t *out_node);
/* O(1) fork: a new world sharing the source world's head. */
int wt_fork(wt_tree_t *t, uint32_t src_world, const char *name,
            uint32_t *dst_world);
/* Copy-on-write replacement: same parents, new payload, old node intact. */
int wt_cow_update(wt_tree_t *t, uint32_t node_id, const uint8_t *payload,
                  size_t len, uint32_t *out_node);
/* Replace a node's payload and rebuild its full descendant cone inside
 * one world. *out_updated = number of nodes rebuilt (incl. the node). */
int wt_propagate(wt_tree_t *t, uint32_t world_id, uint32_t node_id,
                 const uint8_t *payload, size_t len, uint32_t *out_updated);
/* Recompute every digest ascending; returns count of mismatching nodes. */
uint32_t wt_verify_all(const wt_tree_t *t);
/* 1 when node_id is reachable from `head` by walking parents. */
int wt_contains(const wt_tree_t *t, uint32_t head, uint32_t node_id);
/* Reachable node count of a world head (including the head itself). */
uint32_t wt_reachable_count(const wt_tree_t *t, uint32_t head);
/* Nearest node by 128-bit fingerprint hamming distance to a payload. */
int wt_nearest(const wt_tree_t *t, const uint8_t *payload, size_t len,
               uint32_t *out_node, uint32_t *out_hamming);

/* ------------------------------------------------------------- lenses --- */
typedef struct {
    int32_t f[4];
} wt_record_t;

typedef struct {
    uint32_t field_mask;            /* bit i set = field i in the view     */
} wt_lens_t;

void wt_lens_get(const wt_lens_t *lens, const wt_record_t *rec,
                 wt_record_t *view);
void wt_lens_put(const wt_lens_t *lens, const wt_record_t *view,
                 const wt_record_t *base, wt_record_t *out);
int wt_record_eq(const wt_record_t *a, const wt_record_t *b);
/* Evaluate GetPut|PutGet<<1|PutPut<<2 on samples a (base) and b (view
 * source); returns the bitmask of laws that actually hold. */
uint32_t wt_lens_check_laws(const wt_lens_t *lens, const wt_record_t *a,
                            const wt_record_t *b);

#endif /* VINEXT_WORLD_TREE_H */
