#ifndef VINEXT_EVOPATH_H
#define VINEXT_EVOPATH_H

#include "egraph.h"
#include "smt.h"
#include "../security/security.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.1 — EvoPathBench: step-by-step inference-chain audit
 *
 * Anti-score-gaming: a solution is only credited when EVERY intermediate
 * step re-verifies under the original oracles:
 *   - EG   steps: rebuild both sides in an E-Graph, saturate, query
 *                 eg_equiv — a doctored rewrite cannot survive,
 *   - SMT  steps: re-assert the Difference-Logic claim and require
 *                 dl_prove_diff to succeed from scratch,
 *   - MFOTL steps: replay the recorded events through a fresh monitor
 *                 and require the policy verdict to match the claim.
 * A chain with any unverifiable, missing or mismatched step FAILS even
 * when the final answer is right (the whole point: no credit for a
 * lucky终点 with forged hops).
 *
 * DGM >=3 approaches compared:
 *   1. per-step independent re-verification (CHOSEN): O(steps) with
 *      fresh solver state each step — one poisoned step cannot leak into
 *      the next verdict,
 *   2. single global solver for the whole chain: rejected — a contradiction
 *      in step k poisons every later query (false rejects, not fail-safe),
 *   3. hash-chained step receipts only (no re-solve): rejected — detects
 *      tampering after the fact but never checks mathematical truth.
 *
 * 0 malloc: chain lives in a caller-provided static struct.
 */

#define EV_PATH_MAX     16u
#define EV_EXPR_MAX     64u
#define EV_NAME_MAX     24u

typedef enum { EV_STEP_EG = 0, EV_STEP_SMT = 1, EV_STEP_MFOTL = 2 } ev_kind_t;

typedef struct {
    ev_kind_t kind;
    char      label[EV_NAME_MAX];
    /* EG: RPN before/after; SMT: u,v,c claim (x_u - x_v <= c); MFOTL: */
    char      lhs[EV_EXPR_MAX];      /* EG before / MFOTL event pred    */
    char      rhs[EV_EXPR_MAX];      /* EG after  / MFOTL event arg     */
    int64_t   u, v, c;               /* SMT claim                        */
    int32_t   ts;                    /* MFOTL event timestamp            */
    uint8_t   claimed;               /* step claims to hold (1)          */
    uint8_t   verified;              /* filled by ev_verify              */
    uint8_t   verdict;               /* re-solved truth (1 = holds)      */
} ev_step_t;

typedef struct {
    ev_step_t steps[EV_PATH_MAX];
    uint8_t   n_steps;
    uint8_t   all_verified;          /* ev_verify result for the chain   */
    char      chain_sha8[9];         /* digest of verified verdicts      */
    mfotl_mon_t mfotl;               /* fresh monitor used for MFOTL replay */
} ev_chain_t;

void ev_chain_init(ev_chain_t *c);
/* Append a step (copies fields). Returns index or -1. */
int  ev_chain_add(ev_chain_t *c, ev_kind_t kind, const char *label);

/* Re-verify EVERY step with fresh solver state; sets verified/verdict,
 * chain digest and all_verified. Returns 1 iff every claimed step
 * re-verifies AND every verdict matches its claim. */
int  ev_verify(ev_chain_t *c);

#endif /* VINEXT_EVOPATH_H */
