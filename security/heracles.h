#ifndef VINEXT_HERACLES_H
#define VINEXT_HERACLES_H

#include "../ai_train/hdc_memory.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v4.0 — HERACLES-Style Provable CFG Self-Healing Verifier & Runtime
 *
 * Verifies "Healing Preservation" over a function's Omni-LIR control-flow graph:
 *  1. try/recover nesting depth is identical along every reachable edge into any label
 *     and returns to 0 at every function exit.
 *  2. Every fault-capable op (DIV, MOD, REQUIRE_CHK, HEAL_RAISE) either sits under
 *     try_depth > 0 (routed to its dominating recover handler) or is explicitly
 *     counted as an unguarded exit edge (strict mode requires 0 unguarded faults).
 *  3. Every recover handler is reachable from at least one try region and never
 *     underflows the handler stack.
 *
 * Runtime helper restores clean-state actor payload from the HFCL causal log.
 */
#define HERACLES_MAX_INSNS 4096
#define HERACLES_MAX_LBLS  1024

typedef enum {
    H_OK               = 0,
    H_ERR_UNBALANCED   = 1, /* try/recover depth mismatch across CFG edge or exit */
    H_ERR_UNDERFLOW    = 2, /* TRY_END when try_depth == 0 */
    H_ERR_UNGUARDED    = 3, /* fault op outside try when require_all_guarded=1 */
    H_ERR_BAD_TARGET   = 4, /* invalid or missing jump/recover label */
    H_ERR_OVERFLOW     = 5  /* nesting exceeds runtime 16-frame heal stack */
} heracles_status_t;

typedef struct {
    uint8_t op;  /* matches genesis Omni-LIR opcode numbering */
    int64_t arg;
} heracles_insn_t;

typedef struct {
    heracles_status_t status;
    int               max_try_depth;
    int               try_blocks;
    int               guarded_faults;
    int               unguarded_faults;
    int               fault_insn_idx;
    char              reason[128];
} heracles_report_t;

/* Verify Healing Preservation on a single function's Omni-LIR slice */
heracles_status_t heracles_cfg_verify(const heracles_insn_t *insns, int len,
                                      int require_all_guarded,
                                      heracles_report_t *rep_out);

/* Record a clean checkpoint into the HFCL causal actor log before entering try */
int heracles_checkpoint(vn_causal_log_t *log, const uint8_t actor_id[16],
                        const uint8_t device_id[16], const void *state, uint16_t len);

/* Recover from a fault: append ACT_HEAL record and restore last clean checkpoint */
int heracles_recover_from_log(vn_causal_log_t *log, const uint8_t actor_id[16],
                              const uint8_t device_id[16], int fault_code,
                              void *out_state, uint16_t cap, uint16_t *len_out);

#endif
