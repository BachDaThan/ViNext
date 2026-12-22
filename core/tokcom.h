#ifndef VINEXT_TOKCOM_H
#define VINEXT_TOKCOM_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.1 — Session-Adaptive TokCom + C-GRiD counterexample notices
 *
 * TokCom: a PER-SESSION temporary vocabulary that maps high-frequency
 * topic phrases to short NUM-3-style codes (e.g. "the quarterly revenue"
 * -> "T07"). The table is learned from the session corpus itself (count +
 * phrase-length ranking), rebuilt on session change, and never leaves the
 * process — real BPE savings are measured on the encoded session stream.
 *
 * C-GRiD: SMT counterexamples translated into MINIMAL notices (~10 BPE
 * tokens): `CGR|<var>|<bad>|<expect>` — one line, no solver jargon.
 *
 * DGM >=3 approaches compared:
 *   1. greedy phrase ranking: count x avg_word_len, longest-first greed
 *      (CHOSEN): O(n log n) once, deterministic, no dictionary training,
 *   2. minimal-token dictionary (bipartite matching): rejected — optimal
 *      compression but O(n^3) on the hot path with negligible extra gain
 *      over greedy on natural topic text,
 *   3. suffix-array repeating-substring mining: rejected — great edge
 *      coverage but 2-4x memory (breaks the 64 KB scratch discipline)
 *      and needs 4-byte offsets per phrase.
 *
 * 0 malloc: table is static (caller-provided), sessions reset in place.
 */

#define TC_SESSION_MAX    4u
#define TC_ENTRY_MAX      24u
#define TC_PHRASE_MAX     48u
#define TC_CODE_MAX       8u
#define TC_OUT_MAX        2048u

typedef struct {
    char     phrase[TC_PHRASE_MAX];
    char     code[TC_CODE_MAX];      /* "T07" style               */
    uint32_t hits;                   /* occurrences in session    */
    uint16_t score;                  /* ranking score             */
} tc_entry_t;

typedef struct {
    uint32_t session_id;
    tc_entry_t entries[TC_ENTRY_MAX];
    uint16_t   n_entries;
    uint32_t   encoded_bytes;        /* bytes produced this session */
    uint32_t   source_bytes;         /* bytes consumed             */
} tc_session_t;

void tc_session_init(tc_session_t *s, uint32_t id);

/* Learn the session dictionary from a corpus (phrases >= 2 words that
 * appear >= tc_min_hits times). Returns entries kept. */
int  tc_learn(tc_session_t *s, const char *corpus, uint32_t min_hits);

/* Encode: replace learned phrases with their codes, verbatim otherwise.
 * Returns 0 and writes `out` (NUL-terminated), or -1 on overflow. */
int  tc_encode(const tc_session_t *s, const char *text, char *out,
               size_t cap);

/* Round-trip helper for tests: expand codes back to phrases. */
int  tc_decode(const tc_session_t *s, const char *text, char *out,
               size_t cap);

/* ---- C-GRiD: counterexample -> minimal notice ------------------------ */
/* Renders `CGR|<var>|<bad_value>|<expected>` (<= ~10 BPE tokens).
 * var/bad/expect are pre-validated short tokens (alnum + '.' + '-').
 * Returns length or -1. */
int  cgrid_notice(const char *var, const char *bad_value,
                  const char *expect, char *out, size_t cap);

#endif /* VINEXT_TOKCOM_H */
