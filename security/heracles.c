#include "heracles.h"
#include <stdio.h>
#include <string.h>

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
    char note[48];
    int nn = snprintf(note, sizeof(note), "heal_fault=%d:", fault_code);
    if (nn < 0) nn = 0;
    uint16_t total = rlen;
    if (rlen <= HDCMEM_MAX_PAYLOAD) {
        memcpy(heal_rec, restored, rlen);
    } else {
        total = HDCMEM_MAX_PAYLOAD;
        memcpy(heal_rec, restored, total);
    }
    (void)note;
    if (hdcmem_causal_append(log, actor_id, device_id, ACT_HEAL, heal_rec, total, NULL) != 0) {
        return -1;
    }
    uint16_t copy_n = total < cap ? total : cap;
    if (out_state && copy_n > 0) memcpy(out_state, restored, copy_n);
    if (len_out) *len_out = total;
    return 0;
}
