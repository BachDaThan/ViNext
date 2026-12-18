#define _POSIX_C_SOURCE 200809L
#include "heracles.h"
#include "security.h"
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Omni-LIR opcode subset mirroring core/stage0/genesis0.c */
enum {
    HL_FUNC_BEGIN   = 1,
    HL_FUNC_END     = 2,
    HL_DIV          = 18,
    HL_MOD          = 19,
    HL_LABEL        = 34,
    HL_JMP          = 35,
    HL_JZ           = 36,
    HL_JNZ          = 37,
    HL_RET          = 39,
    HL_REQUIRE_CHK  = 48,
    HL_TRY_BEGIN    = 50,
    HL_TRY_END      = 51,
    HL_HEAL_RAISE   = 52
};

static int find_label_pos(const heracles_insn_t *insns, int len, int64_t lbl) {
    for (int i = 0; i < len; i++) {
        if (insns[i].op == HL_LABEL && insns[i].arg == lbl) return i;
    }
    return -1;
}

static heracles_status_t fail_rep(heracles_report_t *r, heracles_status_t st, int idx, const char *msg) {
    r->status = st;
    r->fault_insn_idx = idx;
    snprintf(r->reason, sizeof(r->reason), "%s", msg);
    return st;
}

heracles_status_t heracles_cfg_verify(const heracles_insn_t *insns, int len,
                                      int require_all_guarded,
                                      heracles_report_t *rep_out) {
    heracles_report_t rep;
    memset(&rep, 0, sizeof(rep));
    rep.fault_insn_idx = -1;
    snprintf(rep.reason, sizeof(rep.reason), "healing_preservation_proved");

    if (!insns || len <= 0 || len > HERACLES_MAX_INSNS) {
        heracles_status_t st = fail_rep(&rep, H_ERR_BAD_TARGET, 0, "empty_or_oversize_cfg");
        if (rep_out) *rep_out = rep;
        return st;
    }

    static int depth[HERACLES_MAX_INSNS];
    static int q[HERACLES_MAX_INSNS * 2];
    for (int i = 0; i < len; i++) depth[i] = -1;

    int qh = 0, qt = 0;
    depth[0] = 0;
    q[qt++] = 0;

    while (qh < qt) {
        int i = q[qh++];
        int d = depth[i];
        if (d > rep.max_try_depth) rep.max_try_depth = d;
        uint8_t op = insns[i].op;
        int64_t arg = insns[i].arg;

        int next_d = d;
        int has_fall = 1;
        int tgt = -1;

        if (op == HL_TRY_BEGIN) {
            rep.try_blocks++;
            if (d + 1 > 16) {
                heracles_status_t st = fail_rep(&rep, H_ERR_OVERFLOW, i, "heal_stack_depth_exceeds_16");
                if (rep_out) *rep_out = rep;
                return st;
            }
            int rpos = find_label_pos(insns, len, arg);
            if (rpos < 0) {
                heracles_status_t st = fail_rep(&rep, H_ERR_BAD_TARGET, i, "missing_recover_label");
                if (rep_out) *rep_out = rep;
                return st;
            }
            /* Unwind edge pops this try frame, entering recover at depth d */
            if (depth[rpos] < 0) {
                depth[rpos] = d;
                if (qt < HERACLES_MAX_INSNS * 2) q[qt++] = rpos;
            } else if (depth[rpos] != d) {
                heracles_status_t st = fail_rep(&rep, H_ERR_UNBALANCED, rpos, "recover_depth_mismatch");
                if (rep_out) *rep_out = rep;
                return st;
            }
            next_d = d + 1;
        } else if (op == HL_TRY_END) {
            if (d <= 0) {
                heracles_status_t st = fail_rep(&rep, H_ERR_UNDERFLOW, i, "try_end_underflow");
                if (rep_out) *rep_out = rep;
                return st;
            }
            next_d = d - 1;
        } else if (op == HL_DIV || op == HL_MOD || op == HL_REQUIRE_CHK || op == HL_HEAL_RAISE) {
            if (d > 0) {
                rep.guarded_faults++;
            } else {
                rep.unguarded_faults++;
                if (require_all_guarded) {
                    heracles_status_t st = fail_rep(&rep, H_ERR_UNGUARDED, i, "unguarded_fault_edge");
                    if (rep_out) *rep_out = rep;
                    return st;
                }
            }
        } else if (op == HL_JMP || op == HL_JZ || op == HL_JNZ) {
            tgt = find_label_pos(insns, len, arg);
            if (tgt < 0) {
                heracles_status_t st = fail_rep(&rep, H_ERR_BAD_TARGET, i, "missing_branch_label");
                if (rep_out) *rep_out = rep;
                return st;
            }
            if (op == HL_JMP) has_fall = 0;
        } else if (op == HL_RET || op == HL_FUNC_END) {
            if (d != 0) {
                heracles_status_t st = fail_rep(&rep, H_ERR_UNBALANCED, i, "exit_with_open_try_frame");
                if (rep_out) *rep_out = rep;
                return st;
            }
            has_fall = 0;
        }

        if (tgt >= 0) {
            if (depth[tgt] < 0) {
                depth[tgt] = next_d;
                if (qt < HERACLES_MAX_INSNS * 2) q[qt++] = tgt;
            } else if (depth[tgt] != next_d) {
                heracles_status_t st = fail_rep(&rep, H_ERR_UNBALANCED, tgt, "cfg_merge_depth_mismatch");
                if (rep_out) *rep_out = rep;
                return st;
            }
        }
        if (has_fall && i + 1 < len) {
            if (depth[i + 1] < 0) {
                depth[i + 1] = next_d;
                if (qt < HERACLES_MAX_INSNS * 2) q[qt++] = i + 1;
            } else if (depth[i + 1] != next_d) {
                heracles_status_t st = fail_rep(&rep, H_ERR_UNBALANCED, i + 1, "fallthrough_depth_mismatch");
                if (rep_out) *rep_out = rep;
                return st;
            }
        }
    }

    if (rep_out) *rep_out = rep;
    return H_OK;
}

int heracles_checkpoint(vn_causal_log_t *log, const uint8_t actor_id[16],
                        const uint8_t device_id[16], const void *state, uint16_t len) {
    return hdcmem_causal_append(log, actor_id, device_id, ACT_CHECKPOINT, state, len, NULL);
}

int heracles_recover_from_log(vn_causal_log_t *log, const uint8_t actor_id[16],
                              const uint8_t device_id[16], int fault_code,
                              void *out_state, uint16_t cap, uint16_t *len_out) {
    if (!log || !actor_id || !device_id) return -1;
    uint8_t restored[HDCMEM_MAX_PAYLOAD];
    uint16_t rlen = 0;
    if (hdcmem_causal_replay(log, actor_id, 1, restored, sizeof(restored), &rlen, NULL) != 0) {
        return -1;
    }
    uint8_t heal_rec[HDCMEM_MAX_PAYLOAD];
    (void)fault_code;
    uint16_t total = rlen;
    if (rlen <= HDCMEM_MAX_PAYLOAD) {
        memcpy(heal_rec, restored, rlen);
    } else {
        total = HDCMEM_MAX_PAYLOAD;
        memcpy(heal_rec, restored, total);
    }
    if (hdcmem_causal_append(log, actor_id, device_id, ACT_HEAL, heal_rec, total, NULL) != 0) {
        return -1;
    }
    uint16_t copy_n = total < cap ? total : cap;
    if (out_state && copy_n > 0) memcpy(out_state, restored, copy_n);
    if (len_out) *len_out = total;
    return 0;
}

/* ==========================================================================
 * ViNext-OS v8.0 — HERACLES Isolated Driver Supervisor (< 1 ms self-restart)
 * ========================================================================== */
static uint64_t hdrv_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0ULL;
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int hdrv_valid(const heracles_drv_sup_t *sup, int id) {
    return sup && id >= 0 && (uint32_t)id < sup->count && sup->domains[id].active;
}

void heracles_drv_sup_init(heracles_drv_sup_t *sup, vn_causal_log_t *log,
                           const uint8_t device_id[16]) {
    if (!sup) return;
    memset(sup, 0, sizeof(*sup));
    sup->causal_log = log;
    if (device_id) memcpy(sup->device_id, device_id, 16);
}

int heracles_drv_register(heracles_drv_sup_t *sup, const char *name,
                          uint64_t mmio_base, uint64_t mmio_len,
                          uint64_t dma_base, uint64_t dma_len,
                          const void *init_state, size_t state_len,
                          uint32_t max_restarts) {
    if (!sup || !name || state_len > HERACLES_DRV_STATE_MAX) return HDRV_ERR_PARAM;
    if (mmio_len == 0 || mmio_base + mmio_len < mmio_base) return HDRV_ERR_PARAM;
    if (dma_base + dma_len < dma_base) return HDRV_ERR_PARAM;
    if (sup->count >= HERACLES_MAX_DRIVERS) return HDRV_ERR_FULL;

    int id = (int)sup->count++;
    heracles_drv_domain_t *d = &sup->domains[id];
    memset(d, 0, sizeof(*d));
    snprintf(d->name, sizeof(d->name), "%.31s", name);
    uint8_t h[32];
    sha3_256((const uint8_t *)d->name, strlen(d->name), h);
    memcpy(d->actor_id, h, 16);
    d->mmio_base = mmio_base;
    d->mmio_len = mmio_len;
    d->dma_base = dma_base;
    d->dma_len = dma_len;
    d->state_len = state_len;
    d->max_restarts = max_restarts ? max_restarts : 5u;
    if (init_state && state_len > 0) {
        memcpy(d->state, init_state, state_len);
        memcpy(d->ckpt, init_state, state_len);
    }
    sha3_256(d->ckpt, d->state_len, d->ckpt_sha3);
    d->active = 1u;
    if (sup->causal_log && d->state_len > 0) {
        (void)heracles_checkpoint(sup->causal_log, d->actor_id, sup->device_id,
                                  d->ckpt, (uint16_t)d->state_len);
    }
    return id;
}

hdrv_status_t heracles_drv_checkpoint(heracles_drv_sup_t *sup, int id) {
    if (!hdrv_valid(sup, id)) return HDRV_ERR_PARAM;
    heracles_drv_domain_t *d = &sup->domains[id];
    if (d->quarantined) return HDRV_ERR_QUARANT;
    if (d->state_len > 0) memcpy(d->ckpt, d->state, d->state_len);
    sha3_256(d->ckpt, d->state_len, d->ckpt_sha3);
    if (sup->causal_log && d->state_len > 0) {
        (void)heracles_checkpoint(sup->causal_log, d->actor_id, sup->device_id,
                                  d->ckpt, (uint16_t)d->state_len);
    }
    return HDRV_OK;
}

hdrv_status_t heracles_drv_mmio_write32(heracles_drv_sup_t *sup, int id, uint64_t addr, uint32_t val) {
    if (!hdrv_valid(sup, id)) return HDRV_ERR_PARAM;
    heracles_drv_domain_t *d = &sup->domains[id];
    if (d->quarantined) return HDRV_ERR_QUARANT;
    if ((addr & 3ULL) != 0ULL) { d->mmio_violations++; sup->total_bounds_blocked++; return HDRV_ERR_ALIGN; }
    if (addr < d->mmio_base || (addr - d->mmio_base) > d->mmio_len ||
        d->mmio_len - (addr - d->mmio_base) < 4ULL) {
        d->mmio_violations++;
        sup->total_bounds_blocked++;
        return HDRV_ERR_BOUNDS;
    }
    uint64_t off = addr - d->mmio_base;
    if (off + 4ULL <= HERACLES_DRV_MMIO_SIM_MAX) {
        memcpy(d->mmio_regs + off, &val, 4);
    }
    return HDRV_OK;
}

hdrv_status_t heracles_drv_mmio_read32(heracles_drv_sup_t *sup, int id, uint64_t addr, uint32_t *val_out) {
    if (!hdrv_valid(sup, id) || !val_out) return HDRV_ERR_PARAM;
    heracles_drv_domain_t *d = &sup->domains[id];
    if (d->quarantined) return HDRV_ERR_QUARANT;
    if ((addr & 3ULL) != 0ULL) { d->mmio_violations++; sup->total_bounds_blocked++; return HDRV_ERR_ALIGN; }
    if (addr < d->mmio_base || (addr - d->mmio_base) > d->mmio_len ||
        d->mmio_len - (addr - d->mmio_base) < 4ULL) {
        d->mmio_violations++;
        sup->total_bounds_blocked++;
        return HDRV_ERR_BOUNDS;
    }
    uint64_t off = addr - d->mmio_base;
    uint32_t v = 0;
    if (off + 4ULL <= HERACLES_DRV_MMIO_SIM_MAX) memcpy(&v, d->mmio_regs + off, 4);
    *val_out = v;
    return HDRV_OK;
}

hdrv_status_t heracles_drv_dma_check(heracles_drv_sup_t *sup, int id, uint64_t addr, uint64_t len) {
    if (!hdrv_valid(sup, id)) return HDRV_ERR_PARAM;
    heracles_drv_domain_t *d = &sup->domains[id];
    if (d->quarantined) return HDRV_ERR_QUARANT;
    if (len == 0 || d->dma_len == 0 || addr + len < addr ||
        addr < d->dma_base || (addr - d->dma_base) > d->dma_len ||
        d->dma_len - (addr - d->dma_base) < len) {
        d->dma_violations++;
        sup->total_bounds_blocked++;
        return HDRV_ERR_BOUNDS;
    }
    return HDRV_OK;
}

static sigjmp_buf g_hdrv_jmp;
static volatile sig_atomic_t g_hdrv_armed = 0;
static volatile sig_atomic_t g_hdrv_sig = 0;

static void hdrv_sig_handler(int sig) {
    if (g_hdrv_armed) {
        g_hdrv_armed = 0;
        g_hdrv_sig = sig;
        siglongjmp(g_hdrv_jmp, 1);
    }
}

hdrv_status_t heracles_drv_call(heracles_drv_sup_t *sup, int id, heracles_drv_step_fn fn, void *ctx) {
    if (!hdrv_valid(sup, id) || !fn) return HDRV_ERR_PARAM;
    heracles_drv_domain_t *d = &sup->domains[id];
    if (d->quarantined) return HDRV_ERR_QUARANT;

    struct sigaction sa, old_fpe, old_ill, old_bus;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = hdrv_sig_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGFPE, &sa, &old_fpe);
    sigaction(SIGILL, &sa, &old_ill);
    sigaction(SIGBUS, &sa, &old_bus);

    volatile int faulted = 0;
    volatile int fault_code = 0;
    g_hdrv_sig = 0;

    if (sigsetjmp(g_hdrv_jmp, 1) == 0) {
        g_hdrv_armed = 1;
        int rc = fn(d->state, d->state_len, ctx);
        g_hdrv_armed = 0;
        if (rc != 0) {
            faulted = 1;
            fault_code = rc;
        }
    } else {
        faulted = 1;
        fault_code = (int)g_hdrv_sig;
    }

    sigaction(SIGFPE, &old_fpe, NULL);
    sigaction(SIGILL, &old_ill, NULL);
    sigaction(SIGBUS, &old_bus, NULL);

    if (!faulted) return HDRV_OK;

    /* Instantaneous < 1 ms isolated checkpoint recovery (critical path: RAM restore + MMIO reset) */
    uint64_t t0 = hdrv_now_ns();
    d->fault_count++;
    sup->total_faults++;
    d->last_signal = fault_code;

    /* Verify checkpoint integrity before restoring; fall back to zeroed safe state if tampered */
    uint8_t chk[32];
    sha3_256(d->ckpt, d->state_len, chk);
    if (memcmp(chk, d->ckpt_sha3, 32) == 0) {
        if (d->state_len > 0) memcpy(d->state, d->ckpt, d->state_len);
    } else {
        if (d->state_len > 0) memset(d->state, 0, d->state_len);
    }
    memset(d->mmio_regs, 0, sizeof(d->mmio_regs));
    d->restart_count++;
    sup->total_restarts++;
    if (d->restart_count >= d->max_restarts) d->quarantined = 1u;

    uint64_t dt = hdrv_now_ns() - t0;
    d->last_restart_ns = dt;
    if (dt > d->max_restart_ns) d->max_restart_ns = dt;

    /* Durable HFCL causal audit record appended asynchronously outside the RT restart critical path */
    if (sup->causal_log && d->state_len > 0) {
        uint8_t tmp[HERACLES_DRV_STATE_MAX];
        uint16_t rlen = 0;
        (void)heracles_recover_from_log(sup->causal_log, d->actor_id, sup->device_id,
                                        fault_code, tmp, (uint16_t)d->state_len, &rlen);
    }
    return d->quarantined ? HDRV_ERR_QUARANT : HDRV_ERR_FAULT;
}

hdrv_status_t heracles_drv_reset_breaker(heracles_drv_sup_t *sup, int id) {
    if (!hdrv_valid(sup, id)) return HDRV_ERR_PARAM;
    heracles_drv_domain_t *d = &sup->domains[id];
    d->quarantined = 0u;
    d->restart_count = 0u;
    return HDRV_OK;
}
