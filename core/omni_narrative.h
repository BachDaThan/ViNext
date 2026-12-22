#ifndef VINEXT_OMNI_NARRATIVE_H
#define VINEXT_OMNI_NARRATIVE_H

#include "../ai_train/ai_train.h"
#include "../security/security.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.0 — Pillar 5 (Miền 10): OMNI-NARRATIVE
 *
 * Large-cast (>1,000 chapter) story engine over three cooperating structures:
 *
 *  1. Bi-temporal Knowledge Graph — every triple carries
 *     [chapter_start, chapter_end) (bitemporal validity window). Closed
 *     windows are immutable without an explicit resurrection event.
 *
 *  2. Foreshadowing Ledger — planted clues with a payoff chapter; the
 *     audit reports overdue unresolved clues when the story walks past
 *     the promised payoff (fail-closed for the "AI forgot the plant").
 *
 *  3. Anti-Resurrection Gate (MFOTL + SMT) — a DEAD/EXILED character
 *     cannot appear after its chapter_end unless an approved
 *     `resurrect` event exists. The refusal is PROVEN, not heuristic:
 *     the gate encodes the lifecycle as difference-logic constraints
 *     (appear <= death ∧ death < appear) and calls dl_check_sat —
 *     UNSAT means the scene is logically inconsistent -> BLOCK.
 *
 *  4. Voice DNA — per-character HDC 2048-bit fingerprint bundled from
 *     sha3-seeded utterance vectors; hamming match identifies who is
 *     speaking (and rejects impostors).
 *
 *  5. Anti-AI-Slop filter — bilingual phrase blacklist + structural
 *     heuristics (exclamation density, repeated openings) with a hard
 *     score threshold.
 *
 * Persistence: `nrt_save/nrt_load` write the portable ledger image
 * (default name `story_state.hfdb` in docs) — one record per line with
 * an 8-hex SHA3-256 tag, fail-closed on any corrupt/truncated line.
 *
 * DGM >=3 approaches for the anti-resurrection gate:
 *   1. timestamp compare (death_ch < appear_ch) — fast, but it is an
 *      assertion, not a proof, and cannot compose with other lifecycle
 *      constraints: rejected as the sole mechanism,
 *   2. pure MFOTL window (approved(resurrect) freshness) — windows are
 *      time-relative, story time is chapter-relative: rejected alone,
 *   3. MFOTL event ledger + DL refutation over chapter variables
 *      (CHOSEN): the monitor stores durable story events, the DL solver
 *      PROVES the inconsistency of "dead but present", and the two are
 *      cross-checked (belt and suspenders).
 */

#define NRT_CAST_MAX        96u
#define NRT_TRIPLE_MAX      384u
#define NRT_LEDGER_MAX      64u
#define NRT_NAME_MAX        23u   /* fits mfotl arg[24] — no truncation */
#define NRT_PRED_MAX        32u
#define NRT_CLUE_MAX        64u
#define NRT_UTTERANCES_MAX  24u
#define NRT_SLOP_THRESHOLD  50      /* score >= threshold => reject */
#define NRT_OPEN_END        0xFFFFFFFFu

typedef struct {
    char     subj[NRT_NAME_MAX];
    char     pred[NRT_PRED_MAX];
    char     obj[NRT_NAME_MAX];
    uint32_t chapter_start;
    uint32_t chapter_end;           /* NRT_OPEN_END = still valid */
} nrt_triple_t;

typedef struct {
    char     clue[NRT_CLUE_MAX];
    uint32_t planted_ch;
    uint32_t payoff_ch;
    uint8_t  resolved;
} nrt_clue_t;

typedef struct {
    char     name[NRT_NAME_MAX];
    hdc_vec_t voice;                /* bundled utterance fingerprint */
    uint8_t  voice_enrolled;
    uint16_t voice_utterances;
    uint32_t death_ch;              /* 0 = alive; >0 = died at chapter   */
    uint8_t  exiled;
    uint8_t  resurrected;           /* approved comeback already used    */
} nrt_char_t;

typedef struct {
    nrt_triple_t triples[NRT_TRIPLE_MAX];
    size_t       n_triples;
    nrt_clue_t   ledger[NRT_LEDGER_MAX];
    size_t       n_ledger;
    nrt_char_t   cast[NRT_CAST_MAX];
    size_t       n_cast;
    mfotl_mon_t  mon;               /* durable story-event monitor       */
    uint32_t     chapter;
    uint64_t     gate_blocked;      /* refused illegal appearances       */
    uint64_t     gate_allowed;
} omni_narrative_t;

void nrt_init(omni_narrative_t *n);

/* ---- chapter clock ---- */
void nrt_set_chapter(omni_narrative_t *n, uint32_t ch);

/* ---- bi-temporal KG ---- */
int nrt_assert(omni_narrative_t *n, const char *subj, const char *pred,
               const char *obj);            /* window = [cur, OPEN) */
int nrt_close_triple(omni_narrative_t *n, const char *subj,
                     const char *pred, const char *obj);  /* end = cur */
/* Lookup: 1 = found with window covering ch (validity), 0 = not valid. */
int nrt_query(const omni_narrative_t *n, const char *subj,
              const char *pred, const char *obj, uint32_t ch);

/* ---- lifecycle + anti-resurrection gate ---- */
int  nrt_kill(omni_narrative_t *n, const char *name, uint32_t chapter);
int  nrt_exile(omni_narrative_t *n, const char *name, uint32_t chapter);
/* Approved comeback (records resurrect event; one-shot per character). */
int  nrt_resurrect(omni_narrative_t *n, const char *name, uint32_t chapter);
/* 1 = appearance allowed, 0 = BLOCKED (illegal resurrection / exile
 * break). Increments gate counters. Proves inconsistency via DL when a
 * death window exists (see header comment). */
int  nrt_gate_appear(omni_narrative_t *n, const char *name, uint32_t ch);

/* ---- bi-temporal audit (v10.5 HLM-DAG) ---- */
/* Count subject+predicate pairs whose validity windows OVERLAP while
 * asserting DIFFERENT objects — a bi-temporal contradiction (the same
 * fact believed true at the same event-time from two ingest lines).
 * Returns the conflict count; *pairs_out (optional) totals the pairs
 * examined. O(n^2), n <= NRT_TRIPLE_MAX. */
size_t nrt_bitemporal_audit(const omni_narrative_t *n,
                            size_t *pairs_out);

/* ---- foreshadowing ledger ---- */
int      nrt_plant(omni_narrative_t *n, const char *clue, uint32_t payoff_ch);
int      nrt_resolve(omni_narrative_t *n, const char *clue);
/* Overdue = planted && !resolved && payoff_ch < current chapter. */
size_t   nrt_ledger_audit(const omni_narrative_t *n, size_t *resolved_out);

/* ---- Voice DNA ---- */
int  nrt_voice_enroll(omni_narrative_t *n, const char *name,
                      const char *const *utts, size_t n_utts);
/* Hamming distance to the enrolled fingerprint; -1 = not enrolled.
 * Same-utterance set => small distance; different set => ~1024. */
int  nrt_voice_match(const omni_narrative_t *n, const char *name,
                     const char *const *utts, size_t n_utts);
/* Identify the best-matching character (>= min_similarity = 1024 - 400).
 * Returns cast index or -1. */
int  nrt_voice_identify(const omni_narrative_t *n,
                        const char *const *utts, size_t n_utts,
                        int *dist_out);

/* ---- anti-AI-slop ---- */
/* 0..100 score; >= NRT_SLOP_THRESHOLD is slop. */
int  nrt_slop_score(const char *text);
static inline int nrt_slop_filter(const char *text) {
    return nrt_slop_score(text) < NRT_SLOP_THRESHOLD;
}

/* ---- persistence (story_state.hfdb) ---- */
int nrt_save(const omni_narrative_t *n, const char *path);
int nrt_load(omni_narrative_t *n, const char *path);   /* fail-closed */

#endif /* VINEXT_OMNI_NARRATIVE_H */
