/*
 * ViNext v13.0 — Chrono-Sandbox: time-travel detonation chamber.
 *
 * Fuses five existing cores inside one caller-static state budget
 * (cs_sandbox_t <= 64 KiB, hard-asserted):
 *   HERACLES  — the sandbox program is translated to an Omni-LIR slice
 *               and heracles_cfg_verify proves the try/recover guard
 *               structure (fault ops NET/WRITE/EXEC must sit under TRY);
 *               checkpoint/rollback follows the HERACLES clean-state
 *               restore discipline (digest-verified snapshot restore).
 *   smocq_cov — the virtual-clock ("time-dilation") accounting fast
 *               path is proven equivalent to the reference arithmetic
 *               with smocq_cov_check (COV_PROVED_EQUIV recorded).
 *   causal_weaver — every executed op is appended to a bi-temporal
 *               causal log (valid = virtual clock, tx = q_entropy
 *               physical clock); rollbacks append heal events, the log
 *               itself is append-only like HFCL.
 *   q_entropy — physical timestamps bracket the run (real elapsed vs
 *               dilated virtual elapsed) and stamp causal transactions.
 *   world_tree — environment branches (sandbox-detected or not) fork
 *               worlds in a caller-owned wt_tree_t (separate shared
 *               pool, not counted in the 64 KiB sandbox state).
 *   multiverse_law — final risk gate: dual-SMT consistent law +
 *               CRC alpha=0.01 threshold; DENY_RISK forces a rollback.
 *
 * Mechanisms:
 *   Time-Dilation: SLEEP ops advance the virtual clock instantly
 *     (anti sandbox-evasion sleeps cost ~0 real time); the report
 *     carries virtual elapsed, real elapsed and the dilation ratio.
 *   Honey-Twin: virtual Temp files, Run-key registry entries and
 *     honeypot network endpoints (ports 4444/9999/31337, *.honey.*)
 *     exist only in RAM; touching them raises honey_hits + risk.
 *   Env branching: IF_SANDBOX / IF_NOT_SANDBOX blocks; running the
 *     program under both environments exposes payloads hidden behind
 *     VM/sandbox checks (cs_run_both diffs the executed-op masks).
 *   CoW rollback: dynamic state is split into 5 pages; checkpoints
 *     copy only dirty pages into a digest-sealed snapshot slot and
 *     rollback restores atomically after digest verification.
 *
 * Program format (one op per line, '#' comments):
 *   SLEEP <ms> | PRINT <word> | WRITE <path> | NET <host>[:<port>]
 *   REG <key> | EXEC <path> | TRY | ENDTRY |
 *   IF_SANDBOX | IF_NOT_SANDBOX | ELSE | ENDIF
 *
 * DGM >=3 approaches compared:
 *   1. Real VM/QEMU detonation: REJECTED here - heavyweight, needs
 *      images/devices, not embeddable in the 0-libc core budget.
 *   2. ptrace/seccomp syscall tracing on the host: REJECTED - hostage
 *      to kernel availability, cannot virtualise time, unsafe.
 *   3. In-memory virtual-op interpreter (this module): CHOSEN -
 *      deterministic, 0 process/syscall footprint, both-env branch
 *      diff + dilation built in, reuses the five cores above.
 */
#ifndef VINEXT_CHRONO_SANDBOX_H
#define VINEXT_CHRONO_SANDBOX_H

#include <stddef.h>
#include <stdint.h>
#include "../core/causal_weaver.h"
#include "../core/world_tree.h"

#define CS_MAX_INSNS   128u
#define CS_MAX_TRACK   16u
#define CS_NAME_LEN    48u
#define CS_PAGES       5u
#define CS_STATE_BUDGET 65536u

enum { CS_OK = 0, CS_E_ARG = -1, CS_E_PARSE = -2, CS_E_FAULT = -3,
       CS_E_DENIED = -4, CS_E_NOCKPT = -5 };

enum {
    CS_OP_NOP = 0, CS_OP_SLEEP, CS_OP_PRINT, CS_OP_WRITE, CS_OP_NET,
    CS_OP_REG, CS_OP_EXEC, CS_OP_TRY, CS_OP_ENDTRY,
    CS_OP_IF_SANDBOX, CS_OP_IF_NOT_SANDBOX, CS_OP_ELSE, CS_OP_ENDIF
};

enum { CS_CLEAN = 0, CS_SUSPICIOUS = 1, CS_MALICIOUS = 2, CS_BLOCKED = 3 };

/* Causal log variable slots. */
enum { CS_CW_CLOCK = 0, CS_CW_RISK = 1, CS_CW_OPS = 2, CS_CW_HONEY = 3 };

typedef struct {
    uint8_t  op;
    int64_t  arg;                    /* SLEEP ms                         */
    char     text[CS_NAME_LEN];      /* path / host / token              */
} cs_insn_t;

/* One CoW page image inside a checkpoint slot. */
typedef struct {
    uint64_t vclock_ns;
    uint64_t ops_done;
    uint32_t dilated_ops;
    uint64_t dilated_sleep_ms;
    int32_t  risk_pct;
    uint32_t honey_hits;
    uint32_t execs;
    uint32_t rollbacks;
    char     writes[CS_MAX_TRACK][CS_NAME_LEN];
    uint32_t n_writes;
    char     nets[CS_MAX_TRACK][CS_NAME_LEN];
    uint32_t n_nets;
    char     regs[CS_MAX_TRACK][CS_NAME_LEN];
    uint32_t n_regs;
} cs_dyn_t;

typedef struct {
    cs_dyn_t dyn;
    uint8_t  digest[32];             /* SHA3-256 over dyn snapshot       */
    int      valid;
} cs_snapshot_t;

typedef struct {
    /* dynamic (page-split for CoW; grouped in cs_dyn_t for hashing) */
    cs_dyn_t dyn;
    uint8_t  dirty[CS_PAGES];        /* per-page dirty flags             */
    cs_snapshot_t ckpt[2];
    uint32_t ckpt_next;              /* ring slot for the next checkpoint */
    int      has_ckpt;
    /* causal audit log (append-only across rollbacks) */
    cw_engine_t cw;
    /* environment-branch worlds (caller-owned tree, may be NULL) */
    wt_tree_t *wt;
    uint32_t   wt_root_world;
    uint32_t   wt_branch_worlds;
    /* executed-op mask of the last run (insn indices 0..127) */
    uint64_t   exec_mask_lo, exec_mask_hi;
} cs_sandbox_t;

typedef struct {
    uint8_t  verdict;                /* CS_CLEAN/SUSPICIOUS/MALICIOUS/BLOCKED */
    int32_t  risk_pct;
    int32_t  risk_q15;
    int32_t  threshold_q15;          /* CRC alpha=0.01 threshold         */
    int      gate;                   /* ML_GATE_*                        */
    uint32_t ops_executed;
    uint32_t ops_skipped_branch;
    uint32_t dilated_ops;
    uint64_t virtual_elapsed_ns;
    uint64_t real_elapsed_ns;
    uint64_t dilation_x1000;         /* virtual*1000 / real              */
    uint32_t honey_hits;
    uint32_t execs;
    uint32_t rollbacks;
    uint32_t checkpoints;
    uint32_t n_writes, n_nets, n_regs;
    uint32_t exposed_ops;            /* run_both: ops only in bare env   */
    int      heracles_status;        /* heracles_cfg_verify status       */
    int      heracles_unguarded;     /* unguarded fault ops outside TRY  */
    int      smocq_status;           /* cov_status_t of dilation proof   */
    uint32_t causal_events;
    uint32_t causal_violations;
    uint32_t branch_worlds;          /* world_tree forks made            */
    int      faulted;                /* EXEC of a written file healed    */
} cs_report_t;

/* Initialise sandbox state (zeroes dyn + causal log, optionally roots a
 * world_tree world named "chrono-root" when wt != NULL). */
void cs_init(cs_sandbox_t *sb, wt_tree_t *wt);

/* Parse a program into insns[] (capacity CS_MAX_INSNS). Returns count
 * or CS_E_PARSE (with *err_line set when non-NULL). */
int cs_parse(const char *program, cs_insn_t *insns, uint32_t cap,
             uint32_t *err_line);

/* Run a parsed program under one environment (env_sandbox_detected
 * 0/1). Fills rep. Returns CS_OK, CS_E_FAULT (healed EXEC fault),
 * CS_E_DENIED (CRC gate; rolled back when a checkpoint exists). */
int cs_run(cs_sandbox_t *sb, const cs_insn_t *insns, uint32_t n_insns,
           int env_sandbox_detected, cs_report_t *rep);

/* Run both environments; rep_bare gets exposed_ops = ops executed only
 * in the bare environment (hidden payload signature). */
int cs_run_both(cs_sandbox_t *sb, const cs_insn_t *insns, uint32_t n_insns,
                cs_report_t *rep_sandbox_env, cs_report_t *rep_bare_env);

/* Manual CoW checkpoint / rollback (digest-verified). */
int cs_checkpoint(cs_sandbox_t *sb);
int cs_rollback(cs_sandbox_t *sb);

/* smocq equivalence proof of the dilation accounting (fast path vs
 * reference): returns cov_status_t (0 = COV_PROVED_EQUIV). */
int cs_proof_dilation(void);

#endif /* VINEXT_CHRONO_SANDBOX_H */
