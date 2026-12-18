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

/* ==========================================================================
 * ViNext-OS v8.0 — HERACLES Isolated Driver Supervisor (< 1 ms self-restart)
 * ========================================================================== */
#define HERACLES_MAX_DRIVERS      16
#define HERACLES_DRV_STATE_MAX    256
#define HERACLES_DRV_MMIO_SIM_MAX 256

typedef enum {
    HDRV_OK            = 0,
    HDRV_ERR_PARAM     = -1,
    HDRV_ERR_FULL      = -2,
    HDRV_ERR_BOUNDS    = -3, /* MMIO/DMA out-of-bounds or integer overflow blocked */
    HDRV_ERR_ALIGN     = -4, /* Unaligned MMIO access blocked */
    HDRV_ERR_FAULT     = -5, /* Driver faulted, contained, and restarted from checkpoint */
    HDRV_ERR_QUARANT   = -6  /* Circuit breaker tripped (too many restarts) */
} hdrv_status_t;

typedef int (*heracles_drv_step_fn)(uint8_t *state, size_t state_len, void *ctx);

typedef struct {
    char     name[32];
    uint8_t  actor_id[16];
    uint64_t mmio_base;
    uint64_t mmio_len;
    uint64_t dma_base;
    uint64_t dma_len;
    uint8_t  mmio_regs[HERACLES_DRV_MMIO_SIM_MAX];
    uint8_t  state[HERACLES_DRV_STATE_MAX];
    uint8_t  ckpt[HERACLES_DRV_STATE_MAX];
    size_t   state_len;
    uint8_t  ckpt_sha3[32];
    uint32_t fault_count;
    uint32_t restart_count;
    uint32_t max_restarts;
    uint32_t mmio_violations;
    uint32_t dma_violations;
    int      last_signal;
    uint64_t last_restart_ns;
    uint64_t max_restart_ns;
    uint8_t  quarantined;
    uint8_t  active;
} heracles_drv_domain_t;

typedef struct {
    heracles_drv_domain_t domains[HERACLES_MAX_DRIVERS];
    uint32_t              count;
    vn_causal_log_t      *causal_log; /* optional HFCL log for durable ACT_HEAL records */
    uint8_t               device_id[16];
    uint32_t              total_faults;
    uint32_t              total_restarts;
    uint32_t              total_bounds_blocked;
} heracles_drv_sup_t;

void          heracles_drv_sup_init(heracles_drv_sup_t *sup, vn_causal_log_t *log,
                                    const uint8_t device_id[16]);
int           heracles_drv_register(heracles_drv_sup_t *sup, const char *name,
                                    uint64_t mmio_base, uint64_t mmio_len,
                                    uint64_t dma_base, uint64_t dma_len,
                                    const void *init_state, size_t state_len,
                                    uint32_t max_restarts);
hdrv_status_t heracles_drv_checkpoint(heracles_drv_sup_t *sup, int id);
hdrv_status_t heracles_drv_mmio_write32(heracles_drv_sup_t *sup, int id, uint64_t addr, uint32_t val);
hdrv_status_t heracles_drv_mmio_read32(heracles_drv_sup_t *sup, int id, uint64_t addr, uint32_t *val_out);
hdrv_status_t heracles_drv_dma_check(heracles_drv_sup_t *sup, int id, uint64_t addr, uint64_t len);
/* Executes step_fn inside signal+returncode containment. On fault, restores ckpt in < 1 ms. */
hdrv_status_t heracles_drv_call(heracles_drv_sup_t *sup, int id, heracles_drv_step_fn fn, void *ctx);
hdrv_status_t heracles_drv_reset_breaker(heracles_drv_sup_t *sup, int id);

#endif
