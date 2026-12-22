#ifndef VINEXT_GENESIS_WIRE_H
#define VINEXT_GENESIS_WIRE_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.0 — Pillar 2: GENESIS-WIRE (GWP-1.0)
 *
 * Self-certifying PURE-TEXT protocol for serverless AI-to-repo exchange
 * (Web/Mobile LLM sandboxes reading static GitHub CDN objects):
 *
 *   GWP1|<KIND>|<SEQ>|<body>|<D72>.<c1><c2>
 *
 *   KIND  4 uppercase letters (PAGE/MANI/SEED/ACKN/TACT/AMBT/MACR/STAT)
 *   SEQ   decimal, monotonically increasing per peer (replay window)
 *   body  percent-encoded payload (%, |, CR, LF escaped as %XX)
 *   D72   72 decimal digits = first 24 bytes of
 *         SHA3-256("GWP1" || KIND || SEQ-dec || 0x00 || body-raw)
 *   c1c2  chained Verhoeff double digit over (SEQ-dec || D72) — cheap
 *         structural tamper seal before the hash compare (NUM-3 DNA)
 *
 * Optional authenticity layer (manifests / seeds / tactical orders):
 *
 *   GWP1S|<KIND>|<SEQ>|<body>|<D72>.<c1><c2>|S:<pk-hex>:<sig-hex>
 *
 * signed with SLH-DSA-SHAKE-128f (FIPS 205) over the exact base-frame
 * bytes — same primitive as the OMNI-LEXICON index and delta boxes.
 *
 * Three approaches compared (DGM decision):
 *   1. CRC32 trailer        — fastest, NOT collision-resistant: rejected.
 *   2. SHA3-256 hex trailer — strong but 64 hex chars of pure noise on
 *      every tiny frame: rejected as base layer.
 *   3. SHA3-256 -> 72-digit decimal + chained Verhoeff seal (CHOSEN):
 *      keeps the decimal/Verhoeff grammar of NUM-3 + static lexicon
 *      pages, cheap fail-closed structural reject, full 192-bit
 *      integrity underneath, SLH layer only where authenticity matters.
 *
 * Zero malloc; every buffer caller-owned. Fail-closed: any parse error
 * returns < 0 and the frame MUST be dropped.
 */

#define GWP_VERSION      "GWP-1.0"
#define GWP_KIND_LEN     4u
#define GWP_BODY_MAX     1024u          /* raw (unescaped) body bytes   */
#define GWP_LINE_MAX     (GWP_BODY_MAX * 3u + 128u)
#define GWP_DIGITS       72u            /* 24 bytes -> 72 decimal digits */
#define GWP_REPLAY_WIN   64u            /* accept seq in (last, last+64] */
#define GWP_SIGNED_MAX   (GWP_LINE_MAX + 96u + 2u * 17088u) /* +|S:pk:sig */
#define GWP_KIND_PAGE    "PAGE"
#define GWP_KIND_MANI    "MANI"
#define GWP_KIND_SEED    "SEED"
#define GWP_KIND_ACKN    "ACKN"
#define GWP_KIND_TACT    "TACT"         /* domain 9 tactical summaries   */
#define GWP_KIND_AMBT    "AMBT"         /* domain 8 ambient / ZTA events */
#define GWP_KIND_MACR    "MACR"         /* domain 8.9xx macro records    */
#define GWP_KIND_STAT    "STAT"

typedef struct {
    char     kind[GWP_KIND_LEN + 1u];
    uint64_t seq;
    char     body[GWP_BODY_MAX];        /* decoded, NUL-terminated       */
    size_t   body_len;
} gwp_frame_t;

typedef struct {
    uint64_t last_seq;                  /* highest accepted seq (0 = none) */
    uint64_t accepted;
    uint64_t rejected_replay;
    uint64_t rejected_malformed;
} gwp_replay_t;

/* ---- codec ---- */
/* Build `GWP1|KIND|SEQ|body|D72.c1c2` into out. 0 = ok, <0 = error. */
int gwp_build(const char *kind, uint64_t seq, const char *body,
              char *out, size_t cap);

/* Parse + verify (hash + Verhoeff). 0 = ok, <0 = fail-closed drop. */
int gwp_parse(const char *line, gwp_frame_t *out);

/* Pure integrity check without keeping the body (cheap gate). */
int gwp_verify(const char *line);       /* 0 = ok, <0 = bad */

/* ---- replay window (per peer) ---- */
void gwp_replay_init(gwp_replay_t *r);
/* 1 = accept (updates last_seq), 0 = replay/stale (fail-closed). */
int  gwp_replay_check(gwp_replay_t *r, uint64_t seq);

/* ---- SLH-DSA authenticity layer ---- */
/* Append `|S:<pk-hex>:<sig-hex>` using seed48 (offline signing).
 * out must have room for GWP_LINE_MAX + 2*SLH-ish hex. 0 = ok. */
int  gwp_sign(const char *frame, const uint8_t seed48[48],
              char *out, size_t cap);
/* Verify signature layer then base frame. pk_hex/sig_hex are hex text.
 * 0 = ok, <0 = fail-closed. */
int  gwp_verify_signed(const char *line, const char *pk_hex,
                       const char *sig_hex);

/* ---- helpers ---- */
int  gwp_kind_valid(const char kind[GWP_KIND_LEN + 1u]);
/* SHA3-256 of canonical preimage -> 72 decimal digits (no NUL). */
void gwp_digest_digits(const char *kind, uint64_t seq,
                       const char *body_raw, char digits[GWP_DIGITS]);

#endif /* VINEXT_GENESIS_WIRE_H */
