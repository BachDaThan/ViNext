/*
 * ViNext v12.0 — q_entropy: hardware entropy harvester, NIST SP 800-90B
 * online health tests and self-certifying dice ("qdice").
 *
 * Physical jitter sources (no OS RNG, no getrandom, works offline):
 *   S0  x86-64 RDTSC / AArch64 CNTVCT_EL0 cycle counter
 *   S1  CLOCK_MONOTONIC_RAW nanosecond clock (CLOCK_MONOTONIC fallback)
 *   S2  C11 timespec_get(TIME_UTC) wall clock (independent clock domain)
 *   S3  L1 cache-line contention jitter: timed strided reads over a static
 *       single-line probe array (no malloc anywhere in this module)
 *
 * Health gate (fail-closed, NIST SP 800-90B style):
 *   RCT  Repetition Count Test on the low-byte symbol stream, cutoff
 *        C = 1 + ceil(32/Hmin) with the conservative Hmin = 1 bit/symbol.
 *   APT  Adaptive Proportion Test, window W = 1024 symbols, reference =
 *        first symbol of the window, cutoff C = W*p + 14*sqrt(W*p*(1-p))
 *        with p = 2^-4 (Hmin = 4 bit/symbol claim for the byte stream).
 *   STUCK discrete 3rd-derivative test on the 64-bit samples:
 *        d3[i] = s[i] - 3 s[i-1] + 3 s[i-2] - s[i-3]; a run of >= 4 zero
 *        d3 values, or > 1/8 zero d3 overall, proves a frozen / linearly
 *        replayed clock (sandbox snapshot clone) -> QE_E_FROZEN.
 * On any health failure the caller gets an error and the output buffer is
 * zeroed: the module NEVER fabricates entropy.
 *
 * Conditioning: SHAKE-256 (FIPS 202, security/sha3.c) over the serialized
 * sample block.  Dice faces d2..d1000 via Lemire's fast unbiased method
 * (one 64x32 multiply, rejection only in the astronomically rare low tail).
 *
 * Anti-reroll chain: tip_{k+1} = SHA3-256(tip_k || seq_k || faces_k) with a
 * strictly monotone seq, so rolls cannot be silently re-done after the fact.
 * Receipts are serialized as VNM1 records and signed with the existing
 * FIPS 205 SLH-DSA-SHAKE-128f (security/pq_sig.c), constant-time, 0 div on
 * secret data.
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. OS getrandom()/arc4random only: REJECTED as sole source - opaque,
 *      cannot fail-closed on a frozen sandbox clock, often unavailable in
 *      bare-metal/freestanding contexts, and gives no auditable raw data.
 *   2. Single RDTSC stream + modulo reduction: REJECTED - modulo bias on
 *      d1000 and a single point of failure (VMs may virtualise TSC).
 *   3. Multi-source physical jitter + SP 800-90B health gate + SHAKE-256
 *      conditioning + Lemire unbiased mapping + hash chain + SLH-DSA
 *      receipt: CHOSEN - auditable, fail-closed on clone/freeze, unbiased.
 *
 * Zero-allocation: all state lives in caller-provided structs on stack or
 * static storage; hot working set <= 2 KiB sample block + 200 B sponge.
 */
#ifndef VINEXT_Q_ENTROPY_H
#define VINEXT_Q_ENTROPY_H

#include <stddef.h>
#include <stdint.h>
#include "../security/security.h"   /* sha3_256, shake256, slh_* (FIPS 202/205) */

#define QE_SRC_COUNT        4u
#define QE_SAMPLES_PER_SRC  64u
#define QE_DICE_MIN         2u
#define QE_DICE_MAX         1000u
#define QE_RCT_CUTOFF       33u     /* 1 + ceil(32/1)                         */
#define QE_APT_WINDOW       1024u
#define QE_APT_P_NUM        1u      /* p = 1/16                               */
#define QE_APT_P_DEN        16u
#define QE_STUCK_MAX_RUN    4u      /* >= 4 consecutive zero d3 -> frozen     */
#define QE_RECEIPT_BYTES    88u     /* serialized VNM1 record                 */
#define QE_RECEIPT_MAGIC    "VNM1"

enum {
    QE_OK            =  0,
    QE_E_ARG         = -1,
    QE_E_FROZEN      = -2,   /* health gate failed: refuse to emit entropy */
    QE_E_UNSUPPORTED = -3,   /* no usable physical source on this target   */
    QE_E_EXHAUSTED   = -4,   /* caller word stream ran out mid-roll        */
    QE_E_CHAIN       = -5    /* hash-chain verification mismatch           */
};

/* Health-failure bitmask bits. */
enum {
    QE_HF_RCT   = 1u << 0,
    QE_HF_APT   = 1u << 1,
    QE_HF_STUCK = 1u << 2
};

typedef struct {
    uint64_t s[QE_SRC_COUNT][QE_SAMPLES_PER_SRC]; /* [src][round] */
    uint32_t sources_ok;                          /* bitmask of live sources */
} qe_sample_block_t;

/* ------------------------------------------------------------ platform -- */
/* Fill `blk` with one round of physical reads per source. Returns QE_OK
 * when at least two independent sources produced values, QE_E_UNSUPPORTED
 * otherwise. Never blocks, never allocates. */
int qe_collect(qe_sample_block_t *blk);

/* Best-effort physical nanosecond timestamp (max of the live clocks).
 * Returns 0 only when no clock source exists. Used by causal_weaver. */
uint64_t qe_physical_ns(void);

/* ---------------------------------------------------------- health tests */
/* Repetition Count Test over the low-byte symbol stream (little-endian byte
 * order of each 64-bit sample). Returns 1 = pass, 0 = fail; *max_run (when
 * non-NULL) receives the longest run of identical symbols. */
int qe_health_rct(const uint64_t *samples, size_t n, uint32_t *max_run);

/* Adaptive Proportion Test over the same symbol stream. Returns
 * 1 = pass, 0 = fail. Trailing partial windows are ignored. */
int qe_health_apt(const uint64_t *samples, size_t n);

/* 3rd-derivative stuck test. Returns 1 = pass, 0 = frozen/linear replay. */
int qe_health_stuck(const uint64_t *samples, size_t n);

/* Run all three tests; returns failure bitmask (0 = healthy). */
uint32_t qe_health_all(const uint64_t *samples, size_t n);

/* ------------------------------------------------------- conditioning --- */
/* SHAKE-256 conditioning of a sample block into `out_len` bytes. */
void qe_distill(const qe_sample_block_t *blk, const uint8_t *personal,
                size_t personal_len, uint8_t *out, size_t out_len);

/* ------------------------------------------------------------ dice core - */
/* Lemire's fast unbiased mapping of one 32-bit word r into [0,bound) plus
 * the rejection predicate: returns 1 and writes *result when accepted,
 * 0 when the caller must draw the next word. bound must be in [1, 2^31]. */
int qe_lemire32_try(uint32_t r, uint32_t bound, uint32_t *result);

/* Roll `nout` faces in [1..sides] from a word stream (rejection-safe).
 * *consumed (when non-NULL) receives the number of words used. Returns
 * QE_OK, QE_E_ARG (bad sides) or QE_E_EXHAUSTED (stream ran dry; outputs
 * are zeroed). Pure function: fully deterministic for a given stream. */
int qe_roll_words(const uint32_t *words, size_t nwords, uint32_t sides,
                  uint32_t *out, size_t nout, size_t *consumed);

/* --------------------------------------------------- anti-reroll chain -- */
typedef struct {
    uint8_t  tip[32];   /* SHA3-256 chain tip                               */
    uint64_t seq;       /* monotone sequence counter (next append uses it)  */
} qe_chain_t;

void qe_chain_init(qe_chain_t *ch, const uint8_t seed32[32]);
/* Append one roll record: tip' = SHA3(tip || seq_le64 || payload), seq++. */
void qe_chain_append(qe_chain_t *ch, const uint8_t *payload, size_t len);
/* Current tip (copied out). */
void qe_chain_tip(const qe_chain_t *ch, uint8_t out_tip[32]);

/* ------------------------------------------------------------ receipts -- */
typedef struct {
    char     magic[4];          /* "VNM1"                                   */
    uint64_t seq;               /* chain sequence of this roll              */
    uint32_t sides;             /* die size d2..d1000                       */
    uint32_t result;            /* face value in [1..sides]                 */
    uint8_t  chain_tip[32];     /* chain tip AFTER this roll                */
    uint8_t  entropy_digest[32];/* SHA3-256 of the conditioned pool         */
} qe_receipt_t;

#define QE_RECEIPT_SER_BYTES 84u    /* magic4+seq8+sides4+result4+tip32+dig32 */
/* Serialize little-endian into buf (>= QE_RECEIPT_SER_BYTES). Returns bytes. */
size_t qe_receipt_serialize(const qe_receipt_t *r, uint8_t *buf, size_t cap);
int    qe_receipt_deserialize(const uint8_t *buf, size_t len, qe_receipt_t *r);

/* SLH-DSA-SHAKE-128f keygen from a 48-byte seed (see slh_keygen). */
void qe_receipt_keygen(const uint8_t seed48[48], slh_pk_t *pk, slh_sk_t *sk);
/* Sign (deterministic, opt_rand = NULL per FIPS 205) / verify a receipt. */
int  qe_receipt_sign(const slh_sk_t *sk, const qe_receipt_t *r, slh_sig_t *sig);
int  qe_receipt_verify(const slh_pk_t *pk, const qe_receipt_t *r,
                       const slh_sig_t *sig);

/* ------------------------------------------------------------- high level */
/* Collect physical jitter, run the health gate, condition with SHAKE-256
 * and roll `nout` faces of a d`sides`. FAIL-CLOSED: on QE_E_FROZEN the
 * output array is zeroed and no face is produced. `dig` (when non-NULL)
 * receives SHA3-256 of the conditioned pool for the receipt record. */
int qe_roll(uint32_t sides, uint32_t *out, size_t nout, uint8_t dig[32]);

/* Derive a 48-byte receipt signing seed from fresh physical entropy.
 * Returns QE_E_FROZEN when the health gate trips. The seed material is
 * zeroized after copying into the caller's buffer. */
int qe_seed48(uint8_t seed48[48], uint8_t dig[32]);

#endif /* VINEXT_Q_ENTROPY_H */
