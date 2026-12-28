/*
 * ViNext v12.0 — causal_weaver: bi-temporal causality engine and
 * counterfactual ("tua ngược" / what-if) re-evaluation.
 *
 * Every event carries TWO timestamps:
 *   valid_time       when the fact is true in the world,
 *   transaction_time when the engine learned it (physical ns from
 *                    security/q_entropy.c by default; strictly monotone
 *                    enforced, with a logical fallback counter when the
 *                    physical clock stalls - counted in `phys_fallbacks`).
 * Events are append-only, so transaction order = vector order, which is
 * what makes the bi-temporal replay well defined:
 *   cw_state_at(valid_q, tx_q) replays, in tx order, the events with
 *   tx <= tx_q and valid <= valid_q over <= 16 int64 variables.
 *   SET var = value | ADD var += value | COMPUTE var = op(var_a, var_b)
 *   with op in {ADD,SUB,MUL,MAX,MIN} reading the replay state.
 *
 * Counterfactuals: cw_whatif(engine, idx, new_value) forces a past SET
 * event to a hypothetical value and recomputes ONLY the causal cone:
 * the affected-variable closure of "COMPUTE reads an affected var".
 * The replay starts from the pre-target snapshot, applies SET/ADD
 * unconditionally, re-executes affected COMPUTEs (counted in
 * *recomputed), and for unaffected COMPUTEs takes the variable's
 * base-world value at that exact point (a lookup replay). By induction
 * on tx order this equals full brute-force replay of the modified
 * history - the test-suite asserts this on generated scenarios.
 * cw_do(engine, var, value) is the observational counterpart: force a
 * variable in the final state and propagate through affected computes
 * in tx order (single-pass structural semantics, documented).
 *
 * Causality is enforced at insertion (`causes` must reference earlier
 * events) and re-auditable via cw_check_causality.
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Full replay per what-if: REJECTED as the mechanism - O(n) causal
 *      work per query even when one variable changed; kept only as the
 *      test oracle.
 *   2. Static dependency graph with eager materialisation after every
 *      edit: REJECTED - pays the cone cost on writes, and bi-temporal
 *      (valid vs transaction) queries need the replay view anyway.
 *   3. Affected-cone incremental replay from the pre-target snapshot:
 *      CHOSEN - recomputes exactly the causal descendants of the change,
 *      provably equal to full replay under the stated semantics.
 *
 * Honest scope: 256 events / 16 variables fixed pools, 0 malloc; the
 * per-skip base-world lookup is O(n) so a what-if costs
 * O(affected + skipped) simple steps - far under 1 ms at these sizes,
 * which the tests also measure.
 */
#ifndef VINEXT_CAUSAL_WEAVER_H
#define VINEXT_CAUSAL_WEAVER_H

#include <stddef.h>
#include <stdint.h>

#define CW_MAX_EVENTS 256u
#define CW_MAX_VARS   16u
#define CW_MAX_CAUSES 4u

enum {
    CW_OK      =  0,
    CW_E_ARG   = -1,
    CW_E_FULL  = -2,
    CW_E_KIND  = -3,
    CW_E_VAR   = -4,
    CW_E_CAUSE = -5
};

enum { CW_EV_SET = 0, CW_EV_ADD = 1, CW_EV_COMPUTE = 2 };
enum { CW_OP_ADD = 0, CW_OP_SUB = 1, CW_OP_MUL = 2, CW_OP_MAX = 3, CW_OP_MIN = 4 };

typedef struct {
    uint64_t tx_time;
    uint64_t valid_time;
    int64_t  value;                        /* SET/ADD payload              */
    uint32_t causes[CW_MAX_CAUSES];        /* earlier event indices        */
    uint8_t  kind, var, op;
    int8_t   arg_a, arg_b;                 /* COMPUTE operand vars, else -1 */
    uint8_t  n_causes;
} cw_event_t;

/* Physical clock provider: returns nanoseconds (0 = unavailable). */
typedef uint64_t (*cw_clock_fn)(void *ctx);

typedef struct {
    cw_event_t   events[CW_MAX_EVENTS];
    uint32_t     n_events;
    uint8_t      n_vars;
    uint64_t     last_tx;
    uint64_t     phys_fallbacks;           /* monotone-logical fallbacks   */
    cw_clock_fn  clock_fn;                 /* NULL = q_entropy default     */
    void        *clock_ctx;
    uint32_t     n_whatif, n_do;
    uint64_t     total_recomputed;
    /* Audit ring: last 16 (seq, kind, aux) intervention records. */
    uint8_t      audit_kind[16];
    uint32_t     audit_aux[16];
    uint32_t     audit_seq;
} cw_engine_t;

void cw_init(cw_engine_t *e, uint32_t n_vars);
void cw_set_clock(cw_engine_t *e, cw_clock_fn fn, void *ctx);
/* Strictly monotone transaction stamp (physical when possible). */
uint64_t cw_now_tx(cw_engine_t *e);
/* Physical valid-time stamp for "now" facts (no monotonicity enforced). */
uint64_t cw_now_valid(cw_engine_t *e);

/* Append an event; tx is stamped internally. causes (n_causes <= 4) must
 * all be < the new index. Returns event index or <0. */
int cw_add(cw_engine_t *e, uint64_t valid_time, uint8_t kind, uint8_t var,
           int64_t value, uint8_t op, int8_t a, int8_t b,
           const uint32_t *causes, uint32_t n_causes);

/* Bi-temporal replay. out_state[v] for v in [0,n_vars). */
int cw_state_at(const cw_engine_t *e, uint64_t valid_q, uint64_t tx_q,
                int64_t out_state[CW_MAX_VARS]);
int cw_state_now(const cw_engine_t *e, int64_t out_state[CW_MAX_VARS]);

/* Affected-variable closure mask for a hypothetical change of event idx
 * (or, when idx == CW_DO_ALL, of an intervention on `var`). */
uint32_t cw_affected_mask(const cw_engine_t *e, uint32_t event_idx);

/* Counterfactual: force SET event `event_idx` to new_value, recompute
 * only its causal cone. *recomputed = affected COMPUTEs executed. */
int cw_whatif(cw_engine_t *e, uint32_t event_idx, int64_t new_value,
              int64_t out_state[CW_MAX_VARS], uint32_t *recomputed);
/* do(var = value) on the final state (structural single-pass). */
int cw_do(cw_engine_t *e, uint8_t var, int64_t value,
          int64_t out_state[CW_MAX_VARS], uint32_t *recomputed);

/* Re-audit causality over the stored history; returns violation count. */
uint32_t cw_check_causality(const cw_engine_t *e);

#endif /* VINEXT_CAUSAL_WEAVER_H */
