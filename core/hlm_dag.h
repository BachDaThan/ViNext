#ifndef VINEXT_HLM_DAG_H
#define VINEXT_HLM_DAG_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../ai_train/ai_train.h"
#include "scratch_arena.h"

/*
 * ViNext v10.5 — Holographic Lossless Memory DAG (HLM-DAG)
 * & Infinite Context Engine.
 *
 * Three-tier memory for long sessions (5,000+ consecutive events),
 * working RAM <= 8,192 B on the hot path (ingest/expand/activate),
 * no malloc in our code, shared scratch_arena for one-shot staging.
 * Every original byte is restorable from the FlashDB v2 cold store
 * (LZ77 + rANS + CRC32 + SLH-DSA) in < 1 ms per expansion.
 *
 *   Hot  (RAM)  : last 5 turns verbatim + constitution (MFOTL law
 *                 text) at 100% fidelity — never lossy.
 *   Warm (idx)  : every 8 old turns collapse into one parent node
 *                 (hlm_node_t, ~13-15 wire tokens): NUM-3/RPN summary
 *                 + H-MEM hierarchical positional routing (splitmix of
 *                 the group path) + child page range + 32-bit
 *                 perceptual simhash (HDC-2048 folded).
 *   Cold (bin)  : every original byte in a fixed368 B slot, LZ77+rANS
 *                 compressed, CRC32 per record; store header signed
 *                 SLH-DSA-SHAKE-128f. No byte dropped —
 *                 hlm_expand(page_id) restores byte-identical and
 *                 fails closed on any CRC/signature mismatch.
 *
 * Spreading activation (excitation + lateral inhibition) runs over the
 * warm graph (temporal + domain adjacency + near-dup simhash edges —
 * the Omega Mind edge rule) and wakes exactly 2-3 leaves; bi-temporal
 * MFOTL semantics keep event-time and ingest-time ordered (watermark,
 * conflict ring, divergence check).
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Full-materialized DAG in RAM (all warm nodes + HDC vectors
 *      resident): REJECTED — 625 nodes x (256 B HDC + overhead) ~= 176 KB
 *      blows the8 KB budget and the64 KB shared scratch.
 *   2. Cold-resident warm tier + RAM group index (simhash+tag per group)
 *      + spreading activation over compact projections, HDC-2048
 *      recomputed on demand (holographic content-addressable) — CHOSEN:
 *      O(1) RAM per group, bounded transient (<1 KB), exact expansion.
 *   3. Pure LSH banding without activation dynamics: REJECTED — loses
 *      the excitation/inhibition behavior the directive requires and
 *      degrades adversarially (Wardens bit-flip probes) because band
 *      collisions are unranked.
 *
 * Compression sub-layer DGM >=3:
 *   1. compression/entropy.c adaptive lz77_rans: REJECTED for the hot
 *      path — it malloc()s three work buffers per call.
 *   2. raw + RLE: REJECTED — ratio too weak for the92% BPE gate.
 *   3. own greedy LZ77 (u16 hash table, window1536, token stream that
 *      decodes WITHOUT a table) + order-0 rANS with a fixed canonical
 *      model rebuilt deterministically — CHOSEN:0 malloc, decode needs
 *      no side table, model is part of the format.
 */

/* ------------------------------------------------------------ limits -- */
#define HLM_EVENT_MAX     320u   /* verbatim turn bound (hot pool unit)  */
#define HLM_HOT_TURNS       5u   /* hot tier depth (directive)           */
#define HLM_GROUP_SPAN      8u   /* warm collapse:8 turns ->1 parent     */
#define HLM_MAX_GROUPS    640u   /* >= ceil(5000/8)=625, headroom        */
#define HLM_MAX_EVENTS   5120u
#define HLM_STATE_BUDGET 8192u   /* working RAM ceiling (directive a)    */
#define HLM_BI_RING        24u   /* bi-temporal audit ring               */
#define HLM_ACT_TOP         3u   /* groups woken per query               */
#define HLM_LEAF_TOP        3u   /* leaves woken (directive:2-3)         */
#define HLM_EXPAND_BUDGET_NS 1000000u  /* <1 ms per expansion            */

#define HLM_HDR_BYTES     32u
#define HLM_SLOT_BYTES    368u          /* fixed cold-record slot */
#define HLM_GROUP_BYTES   44u    /* group-index record                  */

/* cold store paths (build/, never a committed artifact) */
#define HLM_STORE_PATH    "build/hlm_cold.bin"   /* default base + .bin  */

/* ------------------------------------------------------------ state ---- */
typedef struct {
    /* ---- hot tier: last5 turns verbatim + constitution verbatim ---- */
    uint8_t  hot_text[HLM_HOT_TURNS][HLM_EVENT_MAX];
    uint16_t hot_len[HLM_HOT_TURNS];
    uint64_t hot_tev[HLM_HOT_TURNS];
    uint32_t hot_count;
    uint8_t  const_text[320];
    uint16_t const_len;

    /* ---- warm tier RAM index: simhash + tag per parent node -------- */
    uint32_t sim[HLM_MAX_GROUPS];
    uint8_t  tags[HLM_MAX_GROUPS];
    uint32_t n_groups, n_events;
    uint16_t g_count;                    /* events in the open group    */
    uint8_t  g_tag;
    uint8_t  g_bitcnt[32];               /* majority vote for simhash   */
    uint32_t g_nums[4];                  /* NUM-3 summary literals      */
    uint8_t  g_nnums;

    /* ---- spreading activation (single buffer, in-place Gauss-Seidel) */
    uint8_t  act[HLM_MAX_GROUPS];
    uint32_t query_sim;
    uint32_t woken[HLM_ACT_TOP];
    uint32_t n_woken;

    /* ---- bi-temporal audit ring (MFOTL once-semantics, two axes) --- */
    struct {
        uint32_t key, chash;
        uint64_t tev, ting;
    } bi[HLM_BI_RING];
    uint32_t bi_pos, bi_conflicts, bi_drifts, bi_backfills;
    uint64_t ingest_watermark, ev_watermark;

    /* ---- cold store (FlashDB v2 layout, single writer) ------------- */
    FILE    *fp;
    uint32_t idx_roll;                   /* streaming CRC of index      */
    char     base[96];                   /* store path prefix           */

    /* ---- stats / gates --------------------------------------------- */
    uint32_t state_bytes;                /* sizeof resident state       */
    uint32_t peak_bytes;                 /* state + max transient       */
    uint32_t expands, expand_ns_max, expand_ns_total;
    uint32_t sha_tests, sha_matches;     /* byte-identical restores     */
    uint32_t tamper_rejected;            /* fail-closed CRC hits        */
    uint32_t leaves_woke, activates;
    uint32_t codec_in, codec_out;        /* cold-tier byte accounting   */
    uint32_t hot_fidelity;               /* hot turns kept verbatim     */

    /* ---- corpus writers (v10.5 long-session BPE pair) -------------- */
    uint32_t corpus_on;
    FILE    *fv;                         /* verbose JSONL stream        */
} hlm_state_t;

/* ------------------------------------------------------------- API ---- */
/* base_prefix: store paths become base+".bin"/".idx"/".slhsig" and the
 * verbose stream base+"_verbose.txt". corpus_on enables streaming. */
int  hlm_init(hlm_state_t *h, const char *base_prefix, uint32_t corpus_on);
/* Snapshot the MFOTL constitution text verbatim into the hot tier. */
int  hlm_set_constitution(hlm_state_t *h, const char *const *laws,
                          size_t n_laws);
/* Ingest one event: verbatim copy to hot ring, cold record to store,
 * warm accumulators, bi-temporal audit, verbose line when corpus_on.
 * v14.0: the event passes the Secret Shield first — secret/PII spans
 * are redacted in-flight (choke point C1), NUM-3 / SOMA-PULSE / GWP1
 * wires stay byte-identical; events whose REDACTED form does not fit
 * the shield staging budget are rejected with -2 (fail-closed: the
 * cold store never stores a half-redacted secret). */
int  hlm_ingest(hlm_state_t *h, const char *text, size_t len,
                uint64_t t_event, uint64_t t_ingest, uint8_t tag);
/* Close the trailing partial warm group. */
int  hlm_flush(hlm_state_t *h);
/* Finalize: rewrite signed header, SLH-DSA sign, close handles. */
int  hlm_close(hlm_state_t *h, uint8_t root_out[32]);
/* Reopen read-only: header CRC + index CRC + SLH-DSA verify
 * (fail-closed), rebuild the RAM warm index. path may be the ".bin". */
int  hlm_open(hlm_state_t *h, const char *path);
/* Restore event page_id byte-identical into out. CRC-checked; on any
 * mismatch returns0 (tamper_rejected++, no partial output). Latency
 * measured — expand_ns_max must stay <1 ms. */
int  hlm_expand(hlm_state_t *h, uint32_t page_id, char *out, size_t cap,
                size_t *len_out);
/* Spreading activation over the warm graph: wakes2-3 leaves. */
int  hlm_activate(hlm_state_t *h, const char *query,
                  uint32_t *leaves, uint32_t maxk, uint32_t *n_out);
/* Bi-temporal audit totals: conflicts (same key, overlapping event
 * windows, different content) + drifts (ingest-order violations) +
 * backfills (late event-time accepted). */
uint32_t hlm_bitemporal_audit(const hlm_state_t *h);
/* Dump the in-context wire representation: header + hot verbatim turns
 * + constitution + one line per warm parent + store pointer. This is
 * the `wire` side the BPE gate measures. */
int  hlm_dump_context(hlm_state_t *h, const char *wire_path);
/* Flush the verbose stream (lines already written during ingest). */
int  hlm_dump_verbose(hlm_state_t *h, const char *path);
/* End the current read/write session (close handles; no re-sign). The
 * store is single-writer: re-open after external edits to re-verify. */
int  hlm_detach(hlm_state_t *h);

uint32_t hlm_state_bytes(void);          /* sizeof resident state        */
uint32_t hlm_peak_bytes(const hlm_state_t *h);
uint32_t hlm_group_count(const hlm_state_t *h);
uint32_t hlm_event_count(const hlm_state_t *h);
/* H-MEM hierarchical positional route (deterministic, both sides). */
uint64_t hlm_hmem_route(uint32_t group_idx);
/* SHA-256 (FIPS180-4) — used for the store descriptor root and for the
 * gate-(c) byte-identity proofs (original vs expanded). */
void hlm_sha256(const uint8_t *data, size_t len, uint8_t out[32]);
/* Canonical store descriptor root: sha256 over the contract string
 * (both C and scripts/seed_atlas.mjs derive the identical root). */
void hlm_descriptor_root(uint32_t n_events, uint32_t n_groups,
                         uint32_t hot_turns, uint8_t out[32]);

#endif /* VINEXT_HLM_DAG_H */
