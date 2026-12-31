/*
 * ViNext v14.0 — Secret Shield & PII Guard (Live Secret Redaction).
 *
 * One-pass, 0-malloc, 0-float C11 state-machine scanner that rewrites
 * secrets and PII in-flight into `[REDACTED:<TYPE>]` markers:
 *
 *   OPENAI        sk-<token>            (word-boundary prefix + run)
 *   GITHUB        ghp_<token>
 *   GITHUB_PAT    github_pat_<token>
 *   HF            hf_<token>
 *   GOOGLE        AIza<token>
 *   BEARER        Bearer <token>        (case-insensitive scheme)
 *   KEYVAL        high-entropy run adjacent (<=16 chars) to a key-ish
 *                 keyword (key/apikey/api_key/secret/token/pass/
 *                 password/passwd/auth)
 *   IPV4_INTERNAL 10. / 127. / 192.168. / 172.16-31. / 169.254.
 *                 (strict 4-octet parse; public addresses kept)
 *   UNIX_PATH     /home/<user>/...
 *   WIN_PATH      C:\Users\<user>\...
 *
 * Wire-integrity contract (v14.0 pillar 1): NUM-3 (`D.CCC.SSS.PPP.KK`),
 * SOMA-PULSE (`S.TTT.EEE.HHH.PPP.FFF.BBB.D`) and `GWP1|...` frames are
 * copied through byte-identical — the shield MUST NOT corrupt the
 * signed/checked wire formats. GWP1 frames are additionally scanned
 * report-only: a secret smuggled inside a frame bumps
 * `frame_secret_hits` in the report (detection without modification).
 *
 * Choke points (the reason this module exists):
 *   C1: `core/hlm_dag.c` `hlm_ingest()` — every byte that reaches the
 *       Warm/Cold tier (and the hot ring / verbose stream) is scanned
 *       first; over-cap output after redaction is fail-closed REJECTED
 *       (the cold store promises byte-identical restores, so it never
 *       stores half-redacted text).
 *   C2: `mcp/server.mjs` — every tool result is scanned before it
 *       becomes `structuredContent` (JS mirror `security/secret_shield.mjs`,
 *       cross-checked byte-for-byte against this C core in
 *       `tests/test_v14_suite.mjs`).
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Regex engine over a heap buffer (PCRE/re2 style): REJECTED —
 *      malloc in the hot path, backtracking is an adversarial DoS
 *      surface (catastrophic backtracking), not embeddable in the
 *      fixed-state core budget.
 *   2. Two-pass full-copy + post-scan masking: REJECTED — touches every
 *      byte twice (2x CPU on the memory-tier path), needs a full-size
 *      second buffer, and a secret can land across the pass boundary.
 *   3. Single-pass streaming state machine with bounded lookahead
 *      (CHOSEN): 1 CPU pass, O(1) fixed state (keyword window + token
 *      classifier), every byte emitted exactly once, fail-closed on
 *      output over-cap (no silent truncation of redacted text).
 *
 * Factions: Ascetics (fixed state, no heap, no deps beyond sha3),
 * Expansionists (10 secret/PII classes + wire passthrough), Wardens
 * (fail-closed over-cap rejection, report-only frame counter, word
 * boundaries to avoid false redactions), Synthesists (plugs into the
 * existing hlm_dag tier writer and the MCP server without changing
 * their formats).
 */
#ifndef VINEXT_SECRET_SHIELD_H
#define VINEXT_SECRET_SHIELD_H

#include <stddef.h>
#include <stdint.h>

#define SS_T_COUNT        10u   /* secret/PII classes                  */
#define SS_KW_WINDOW      16u   /* keyword->value distance (chars)     */
#define SS_MIN_ENTROPY_RUN 16u  /* min run for KEYVAL redaction        */
#define SS_MIN_TOKEN_RUN   8u   /* min run after a scheme prefix       */

enum {
    SS_OK       =  0,
    SS_E_ARG    = -1,
    SS_E_TRUNC  = -2    /* redacted output exceeded cap: fail-closed,
                             caller must reject (never store half-redact) */
};

enum { SS_FALSE = 0, SS_TRUE = 1 };

typedef struct {
    uint32_t redactions;          /* total spans rewritten              */
    uint32_t by_type[SS_T_COUNT]; /* per-class counters                 */
    uint32_t frame_secret_hits;   /* secrets seen inside GWP1 frames
                                     (report-only, wire kept intact)    */
    uint32_t wires_passed;        /* NUM-3 / SOMA / GWP1 passthroughs   */
    uint32_t truncated;           /* fail-closed: output cap exceeded   */
    uint64_t in_bytes;
    uint64_t out_bytes;
    uint8_t  in_digest[32];       /* SHA3-256 of the raw input          */
    uint8_t  out_digest[32];      /* SHA3-256 of the redacted output    */
} ss_report_t;

/* Scan `in[0..n)` and write the redacted copy into `out` (capacity
 * `cap`, NUL-terminated). One pass, fixed state, no allocation.
 * Count-only mode: `out == NULL && cap == 0` measures the redacted
 * size (rep->out_bytes) and bumps all counters without writing.
 * Returns SS_OK, SS_E_ARG (null args / bad cap pairing) or SS_E_TRUNC
 * (the redacted output does not fit: `out` holds the safe prefix and
 * rep->truncated=1; callers MUST treat the whole record as rejected —
 * a half-redacted secret is still a leaked secret). */
int ss_scan(const char *in, size_t n, char *out, size_t cap,
            ss_report_t *rep);

/* Span classifier used by tests and the JS mirror: returns the SS_T_*
 * class of the token starting at in[i] (SS_T_COUNT = none) WITHOUT
 * writing anything. Exposed so both implementations share one
 * decision table. */
int ss_probe(const char *in, size_t n, size_t i);

/* Total scan size bound: inputs above this are rejected up-front
 * (fail-closed) instead of silently scanning a prefix. */
#define SS_MAX_INPUT (1u << 20)

#endif /* VINEXT_SECRET_SHIELD_H */
