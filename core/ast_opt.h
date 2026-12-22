#ifndef GENESIS_AST_OPT_H
#define GENESIS_AST_OPT_H

#include <stddef.h>
#include <stdint.h>

/* ViNext v10.3 — OMEGA AST/DSL peephole optimizer.
 *
 * Directive (item 5b): >=8 NEW AST/DSL optimizations with REAL token savings,
 * every rewrite proven semantics-preserving before it may fire.
 *
 * Input language: postfix (RPN) expressions over int64 arithmetic — the same
 * dialect the judge contracts and the wire codec speak:
 *   terms   : integer literals and variable names (a, b, c, ...)
 *   ops     : + - * /
 *
 * Verification (two independent methods, BOTH required per application):
 *   1) numerical equivalence — the candidate rewrite is evaluated on a fixed
 *      64-point sample set (edge values 0, 1, -1, INT64 boundaries, randoms)
 *      and must produce bit-identical results to the original on every point
 *      where the original is defined (no new division by zero is introduced);
 *   2) egraph equivalence — both trees are inserted into the versioned
 *      e-graph (core/egraph.h), saturated, and `eg_equiv` must confirm the
 *      roots are in the same class; if the e-graph cannot prove it (its rule
 *      set is incomplete) the rewrite is REJECTED — numerical agreement
 *      alone is not enough to ship a rule.
 * A rule that fails either check never fires (returns 0) — no exceptions.
 *
 * DGM >=3 approaches compared for the rewrite engine:
 *   1. postfix window peephole + dual proof (CHOSEN): O(n) scans, every
 *      candidate proven by numerical AND egraph agreement before firing —
 *      zero unproven rewrites, cheap on <=64-token expressions;
 *   2. tree-pattern rewriter over a parsed AST: rejected — a second tree
 *      representation plus a re-printer must stay in lockstep with the
 *      proof_dag RPN dialect, and all nine rules are local windows anyway
 *      (no extra rule coverage on the measured corpus);
 *   3. egraph-saturation-only with cheapest extraction: rejected —
 *      extraction ties do not deterministically minimize TOKEN count, so
 *      the BPE gate would measure noise instead of real savings.
 *
 * The nine shipped rules (all three methods agree on each):
 *   R1 add_id_right : X 0 +  -> X
 *   R2 add_id_left  : 0 X +  -> X
 *   R3 sub_id_right : X 0 -  -> X
 *   R4 mul_id_right : X 1 *  -> X
 *   R5 mul_id_left  : 1 X *  -> X
 *   R6 mul_zero_r   : X 0 *  -> 0
 *   R7 mul_zero_l   : 0 X *  -> 0
 *   R8 self_sub     : X X -  -> 0
 *   R9 const_fold   : k1 k2 op -> k   (pure literal collapse)
 */

#define AO_MAX_TOKS 64   /* tokens in one expression                    */
#define AO_TOK_LEN  12   /* chars per serialized token                  */
#define AO_SAMPLES  64   /* numerical proof points per rewrite         */
#define AO_RULES    9    /* shipped rules                              */

typedef struct {
    char  text[AO_TOK_LEN];   /* literal or variable name              */
    int   is_num;             /* 1 = integer literal                    */
    int64_t val;              /* value when is_num                      */
} ao_tok_t;

typedef struct {
    ao_tok_t t[AO_MAX_TOKS];
    int      n;
} ao_expr_t;

typedef struct {
    const char *name;         /* R1..R9 identifier                      */
    const char *formula;      /* human-readable rewrite                 */
    uint32_t    fired;        /* times this rule fired in this run      */
    uint32_t    proved_num;   /* numerical proofs passed                */
    uint32_t    proved_eg;    /* egraph confirmations passed            */
    uint32_t    rejected;     /* candidate sites rejected by proof      */
} ao_rule_stat_t;

/* Parse a postfix expression ("a b + 0 +") into tokens.
 * Returns 1 on success, 0 on malformed input. */
int ao_parse(const char *rpn, ao_expr_t *out);

/* Serialize tokens back to a postfix string. Returns bytes written. */
int ao_format(const ao_expr_t *e, char *buf, size_t cap);

/* Parse a simple INFIX expression with + - * / and parentheses
 * (the dialect of the judge formula corpus "(3*x)/2 + 0").
 * Returns 1 on success. */
int ao_parse_infix(const char *s, ao_expr_t *out);

/* Run the full optimizer on one expression, in place.
 * Applies rules to fixpoint (max AO_MAX_TOKS*4 passes).
 * Returns the number of rule applications that survived BOTH proofs. */
int ao_optimize(ao_expr_t *e, uint32_t rule_hits[AO_RULES]);

/* Statistics + rule registry (for reporting / gate counting). */
const ao_rule_stat_t *ao_rules(int *count);

/* Reset all per-run counters (called at the start of an omega round). */
void ao_reset_stats(void);

/* Cumulative counters across every optimize call since reset. */
typedef struct {
    uint32_t exprs_in;        /* expressions presented                   */
    uint32_t exprs_shrunk;    /* expressions whose token count dropped   */
    uint32_t apps_total;      /* rule applications that fired            */
    uint32_t proofs_num;      /* numerical proofs executed               */
    uint32_t proofs_eg;       /* egraph confirmations executed           */
    uint32_t rejects_total;   /* candidate rewrites rejected by proof    */
    uint32_t toks_in;         /* total tokens before optimization       */
    uint32_t toks_out;        /* total tokens after optimization        */
} ao_run_stats_t;

void ao_get_stats(ao_run_stats_t *out);

#endif /* GENESIS_AST_OPT_H */
