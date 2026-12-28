/*
 * ViNext v12.0 — multiverse_law: per-world law compiler and exchange gate.
 *
 * A world law is text in a small .vn-flavoured DSL:
 *
 *   world Alpha {                                   // MFOTL-flavoured
 *     var energy : [0, 1000]                        // bounded integer var
 *     var temp   : [200, 400]
 *     @require energy <= 800                        // always (every tick)
 *     @require temp >= energy                       // var-var form
 *     @require_once pressure <= 900                 // once in the trace
 *     @ensure  temp <= energy + 50                  // must be ENTAILED
 *   }
 *
 * Operators: <=  <  ==  >=  >  (strict forms convert to <=/>= integer
 * neighbours).  RHS: integer literal, variable, or variable +/- literal.
 * Duplicate var names, unknown variables, malformed lines are hard
 * parse errors (offending byte offset returned) - no silent recovery.
 *
 * Checking is dual-theory, reusing core/smt.c:
 *   - @require sets plus var bounds go to the LIA difference solver
 *     (x_u - x_v <= c, Bellman-Ford). Consistency = SAT.
 *   - Every @ensure must be entailed: dl_dual_theory_check must return
 *     verdict 2 (LIA proves the constraint by refutation AND the BV
 *     equality subsystem over Z/2^64 is consistent). A proof resting on
 *     a modular contradiction is withheld, as in smt.h.
 *
 * Exchange barrier (Conformal Risk Control):
 *   ml_risk_score(world, proposal) = Q15 fraction of violated checks
 *   (bounds + @require + @ensure evaluated on the proposal values).
 *   ml_crc_calibrate(scores, n, alpha) returns the conformal quantile
 *   ceil((n+1)(1-alpha))-th smallest score (alpha = 0.01 default).
 *   ml_gate allows exchange only when the world is consistent AND the
 *   score is at or below the calibrated threshold.
 *
 * Wormhole packet GWP-1.0: "GWP1" || ver || law_digest[32] || seq_le64
 * || len_le32 || payload, signed with FIPS 205 SLH-DSA-SHAKE-128f
 * (security/pq_sig.c, deterministic). Verification binds the packet to
 * the exact law digest it was authorised under.
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Ad-hoc if-chains per world in application code: REJECTED -
 *      unverifiable, unportable between worlds, no proof objects.
 *   2. Full SMT-LIB/Z3 dependency: REJECTED - megabytes of solver,
 *      breaks the <=150 KB / 0-libc discipline, non-deterministic tails.
 *   3. Bounded DSL + in-tree dual-theory difference logic + conformal
 *      gate + signed GWP packet: CHOSEN - proofs are checkable in-tree,
 *      sizes are fixed (8 vars / 32 rules), and the risk barrier is a
 *      theorem-backed quantile, not a hand-tuned constant.
 *
 * Honest scope: linear difference constraints only (that is exactly the
 * fragment the dual-theory engine proves). 0 malloc.
 */
#ifndef VINEXT_MULTIVERSE_LAW_H
#define VINEXT_MULTIVERSE_LAW_H

#include <stddef.h>
#include <stdint.h>
#include "../security/security.h"   /* slh_* (FIPS 205) */

#define ML_MAX_VARS  8u
#define ML_MAX_RULES 32u
#define ML_NAME_LEN  24u

enum {
    ML_PARSE_OK     =  0,
    ML_PARSE_ARG    = -1,
    ML_PARSE_SYNTAX = -2,
    ML_PARSE_VAR    = -3,   /* unknown / duplicate variable              */
    ML_PARSE_FULL   = -4
};

enum {
    ML_OP_LE = 0, ML_OP_LT, ML_OP_EQ, ML_OP_GE, ML_OP_GT
};

enum {
    ML_GATE_ALLOW           = 0,
    ML_GATE_DENY_INCONSISTENT = 1,
    ML_GATE_DENY_RISK       = 2
};

typedef struct {
    uint8_t  is_ensure;   /* 0 = @require/_once, 1 = @ensure               */
    uint8_t  is_once;     /* @require_once temporal flavour                */
    uint8_t  op;          /* ML_OP_*                                         */
    int8_t   var_a;       /* LHS variable index                            */
    int8_t   var_b;       /* RHS variable index, -1 = constant form        */
    int64_t  c;           /* constant, or additive offset for var-var form */
} ml_rule_t;

typedef struct {
    char     name[ML_NAME_LEN];
    char     var_names[ML_MAX_VARS][ML_NAME_LEN];
    uint8_t  n_vars;
    int64_t  lo[ML_MAX_VARS];
    int64_t  hi[ML_MAX_VARS];
    ml_rule_t rules[ML_MAX_RULES];
    uint32_t n_rules;
    uint8_t  law_digest[32];      /* SHA3-256 of the canonical encoding    */
    uint64_t seq;                 /* world law revision counter            */
} ml_world_t;

typedef struct {
    int require_sat;              /* 1 = @require system is consistent     */
    int ensure_ok;                /* 1 = every @ensure entailed (verdict2) */
    int n_ensure_failed;
} ml_verdict_t;

/* Parse a world law. On error *err_off (when non-NULL) gets the byte
 * offset of the offending token. The world is zeroed on entry. */
int ml_parse_world(const char *text, ml_world_t *w, size_t *err_off);

/* Canonical digest recompute (also run by ml_parse_world). */
void ml_world_digest(const ml_world_t *w, uint8_t out[32]);

/* @require consistency (bounds + requires) via LIA difference logic. */
int ml_check_require(const ml_world_t *w);
/* Full verdict: require SAT + every @ensure dual-theory entailed. */
ml_verdict_t ml_verify_world(const ml_world_t *w);

/* Evaluate all bounds+rules on a proposal (values per var index).
 * Returns Q15 violated fraction in [0,32767]; *violated gets the count. */
int32_t ml_risk_score(const ml_world_t *w, const int64_t *proposal,
                      uint32_t *violated);
/* Conformal quantile threshold for level alpha_q15 (32767 = 1.0). */
int32_t ml_crc_calibrate(const int32_t *scores_q15, size_t n,
                         int32_t alpha_q15);
/* Exchange gate: allow iff world consistent and score <= threshold. */
int ml_gate(const ml_world_t *w, const int64_t *proposal,
            int32_t threshold_q15, int32_t *score_out);

/* Trace semantics: @require at every tick, @require_once at >= 1 tick.
 * ticks holds n_ticks * n_vars int64 values. Returns 1 pass / 0 fail. */
int ml_check_trace(const ml_world_t *w, const int64_t *ticks,
                   uint32_t n_ticks);

/* ------------------------------------------------------------ GWP-1.0 -- */
#define ML_GWP_HDR_BYTES 49u   /* magic4+ver1+digest32+seq8+len4 */
size_t ml_gwp_encode(const ml_world_t *w, const uint8_t *payload,
                     size_t len, uint64_t seq, uint8_t *out, size_t cap);
int ml_gwp_sign(const slh_sk_t *sk, const uint8_t *pkt, size_t len,
                slh_sig_t *sig);
int ml_gwp_verify(const slh_pk_t *pk, const uint8_t *pkt, size_t len,
                  const slh_sig_t *sig);
/* Structural check: magic, version and law-digest binding. */
int ml_gwp_check_header(const ml_world_t *w, const uint8_t *pkt, size_t len);

#endif /* VINEXT_MULTIVERSE_LAW_H */
