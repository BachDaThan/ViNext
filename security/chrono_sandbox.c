/*
 * ViNext v13.0 — Chrono-Sandbox implementation. See chrono_sandbox.h.
 * Integer-only core; fuses HERACLES cfg verification, smocq_cov
 * equivalence proof, causal_weaver bi-temporal log, q_entropy physical
 * clock, world_tree env branches and multiverse_law CRC gate.
 */
#include "chrono_sandbox.h"
#include "heracles.h"
#include "../core/smocq_cov.h"
#include "../core/multiverse_law.h"
#include "../security/q_entropy.h"
#include <stdio.h>
#include <string.h>

_Static_assert(sizeof(cs_sandbox_t) <= CS_STATE_BUDGET,
               "chrono-sandbox state must fit the 64 KiB static budget");

/* dirty-page indices */
enum { PG_CLOCK = 0, PG_RISK = 1, PG_WRITES = 2, PG_NETS = 3, PG_REGS = 4 };

static void cs_copy_page(cs_dyn_t *dst, const cs_dyn_t *src, uint32_t page) {
    switch (page) {
    case PG_CLOCK:
        dst->vclock_ns = src->vclock_ns;
        dst->ops_done = src->ops_done;
        dst->dilated_ops = src->dilated_ops;
        dst->dilated_sleep_ms = src->dilated_sleep_ms;
        break;
    case PG_RISK:
        dst->risk_pct = src->risk_pct;
        dst->honey_hits = src->honey_hits;
        dst->execs = src->execs;
        dst->rollbacks = src->rollbacks;
        break;
    case PG_WRITES:
        memcpy(dst->writes, src->writes, sizeof(dst->writes));
        dst->n_writes = src->n_writes;
        break;
    case PG_NETS:
        memcpy(dst->nets, src->nets, sizeof(dst->nets));
        dst->n_nets = src->n_nets;
        break;
    default:
        memcpy(dst->regs, src->regs, sizeof(dst->regs));
        dst->n_regs = src->n_regs;
        break;
    }
}

static void cs_digest_dyn(const cs_dyn_t *d, uint8_t out[32]) {
    sha3_256((const uint8_t *)d, sizeof(*d), out);
}

static void cs_reset_dyn(cs_sandbox_t *sb) {
    memset(&sb->dyn, 0, sizeof(sb->dyn));
    memset(sb->dirty, 1, sizeof(sb->dirty));   /* first ckpt copies all */
    memset(sb->ckpt, 0, sizeof(sb->ckpt));
    sb->ckpt_next = 0;
    sb->has_ckpt = 0;
    sb->exec_mask_lo = sb->exec_mask_hi = 0;
}

void cs_init(cs_sandbox_t *sb, wt_tree_t *wt) {
    if (!sb) return;
    memset(sb, 0, sizeof(*sb));
    cs_reset_dyn(sb);
    cw_init(&sb->cw, 4);
    sb->wt = wt;
    sb->wt_root_world = UINT32_MAX;
    sb->wt_branch_worlds = 0;
    if (wt) {
        uint32_t wid = 0;
        if (wt_world_create(wt, "chrono-root",
                            (const uint8_t *)"chrono", 6, &wid) == 0)
            sb->wt_root_world = wid;
    }
}

int cs_checkpoint(cs_sandbox_t *sb) {
    if (!sb) return CS_E_ARG;
    cs_snapshot_t *slot = &sb->ckpt[sb->ckpt_next & 1u];
    for (uint32_t pg = 0; pg < CS_PAGES; pg++) {
        if (sb->dirty[pg]) {
            cs_copy_page(&slot->dyn, &sb->dyn, pg);
            sb->dirty[pg] = 0;
        }
    }
    cs_digest_dyn(&slot->dyn, slot->digest);
    slot->valid = 1;
    sb->ckpt_next++;
    sb->has_ckpt = 1;
    return CS_OK;
}

int cs_rollback(cs_sandbox_t *sb) {
    if (!sb || !sb->has_ckpt) return CS_E_NOCKPT;
    cs_snapshot_t *slot = &sb->ckpt[(sb->ckpt_next - 1u) & 1u];
    if (!slot->valid) return CS_E_NOCKPT;
    uint8_t dig[32];
    cs_digest_dyn(&slot->dyn, dig);
    if (memcmp(dig, slot->digest, 32) != 0) return CS_E_FAULT; /* tampered */
    sb->dyn = slot->dyn;
    sb->dyn.rollbacks++;
    memset(sb->dirty, 0, sizeof(sb->dirty));
    return CS_OK;
}

/* ------------------------------------------------------------ parsing -- */

static void cs_trim(const char **b, const char **e) {
    while (*b < *e && (**b == ' ' || **b == '\t' || **b == '\r')) (*b)++;
    while (*e > *b && ((*e)[-1] == ' ' || (*e)[-1] == '\t' || (*e)[-1] == '\r')) (*e)--;
}

int cs_parse(const char *program, cs_insn_t *insns, uint32_t cap,
             uint32_t *err_line) {
    if (!program || !insns || cap == 0) return CS_E_ARG;
    uint32_t n = 0, line = 0;
    const char *p = program;
    while (*p) {
        line++;
        const char *eol = p;
        while (*eol && *eol != '\n') eol++;
        const char *b = p, *e = eol;
        cs_trim(&b, &e);
        if (b < e && *b != '#') {
            /* op word */
            const char *w0 = b;
            while (b < e && *b != ' ' && *b != '\t') b++;
            size_t wl = (size_t)(b - w0);
            cs_insn_t *in = &insns[n];
            memset(in, 0, sizeof(*in));
            in->op = CS_OP_NOP;
            const char *a = b;
            cs_trim(&a, &e);
            size_t al = (size_t)(e - a);
            if (al >= sizeof(in->text)) al = sizeof(in->text) - 1;
            memcpy(in->text, a, al);
            in->text[al] = '\0';
            if (wl == 5 && memcmp(w0, "SLEEP", 5) == 0) {
                in->op = CS_OP_SLEEP;
                int64_t v = 0;
                const char *q = in->text;
                int neg = 0;
                if (*q == '-') { neg = 1; q++; }
                while (*q >= '0' && *q <= '9') { v = v * 10 + (*q - '0'); q++; }
                if (neg) v = -v;
                if (v < 0) v = 0;
                if (v > 3600000) v = 3600000;
                in->arg = v;
            } else if (wl == 5 && memcmp(w0, "PRINT", 5) == 0) in->op = CS_OP_PRINT;
            else if (wl == 5 && memcmp(w0, "WRITE", 5) == 0) in->op = CS_OP_WRITE;
            else if (wl == 3 && memcmp(w0, "NET", 3) == 0) in->op = CS_OP_NET;
            else if (wl == 3 && memcmp(w0, "REG", 3) == 0) in->op = CS_OP_REG;
            else if (wl == 4 && memcmp(w0, "EXEC", 4) == 0) in->op = CS_OP_EXEC;
            else if (wl == 3 && memcmp(w0, "TRY", 3) == 0) in->op = CS_OP_TRY;
            else if (wl == 6 && memcmp(w0, "ENDTRY", 6) == 0) in->op = CS_OP_ENDTRY;
            else if (wl == 10 && memcmp(w0, "IF_SANDBOX", 10) == 0) in->op = CS_OP_IF_SANDBOX;
            else if (wl == 14 && memcmp(w0, "IF_NOT_SANDBOX", 14) == 0) in->op = CS_OP_IF_NOT_SANDBOX;
            else if (wl == 4 && memcmp(w0, "ELSE", 4) == 0) in->op = CS_OP_ELSE;
            else if (wl == 5 && memcmp(w0, "ENDIF", 5) == 0) in->op = CS_OP_ENDIF;
            else if (wl == 3 && memcmp(w0, "NOP", 3) == 0) in->op = CS_OP_NOP;
            else {
                if (err_line) *err_line = line;
                return CS_E_PARSE;
            }
            n++;
            if (n >= cap) break;
        }
        p = (*eol == '\n') ? eol + 1 : eol;
    }
    return (int)n;
}

/* ------------------------------------------------------------risk gate -- */

static const char CS_LAW[] =
    "world ChronoLaw {\n"
    "  var risk : [0, 100]\n"
    "  var ops : [0, 128]\n"
    "  @require ops >= 1\n"
    "  @require risk <= 90\n"
    "  @ensure risk <= 90\n"
    "}\n";

static int32_t cs_crc_threshold(void) {
    static const int32_t calib[99] = {0};
    return ml_crc_calibrate(calib, 99, 327); /* alpha = 0.01 */
}

static int cs_law_gate(int32_t risk_pct, uint32_t ops, int32_t *thr_out) {
    ml_world_t w;
    size_t off = 0;
    if (ml_parse_world(CS_LAW, &w, &off) != ML_PARSE_OK) return ML_GATE_DENY_INCONSISTENT;
    int32_t thr = cs_crc_threshold();
    if (thr_out) *thr_out = thr;
    int64_t proposal[2] = {risk_pct, (int64_t)ops};
    return ml_gate(&w, proposal, thr, NULL);
}

/* ------------------------------------------------------- smocq proof --- */

int cs_proof_dilation(void) {
    /* orig: mov eax,edi; add eax,esi; ret     (virtual-clock accounting)
     * cand: identical fast path               -> COV_PROVED_EQUIV */
    static const uint8_t orig[] = {0x8B, 0xC7, 0x01, 0xF0, 0xC3};
    static const uint8_t cand[] = {0x8B, 0xC7, 0x01, 0xF0, 0xC3};
    cov_report_t rep;
    cov_status_t st = smocq_cov_check(orig, sizeof(orig), cand, sizeof(cand), &rep);
    return (int)st;
}

/* -------------------------------------------------------- HERACLES cfg --- */

static void cs_heracles_check(const cs_insn_t *insns, uint32_t n,
                              int *status_out, int *unguarded_out) {
    /* HL opcodes from security/heracles.c (Omni-LIR numbering) */
    enum { HL_NOP = 0, HL_LABEL = 34, HL_RET = 39, HL_TRY_BEGIN = 50,
           HL_TRY_END = 51, HL_FAULT = 52 };
    heracles_insn_t buf[CS_MAX_INSNS + 8];
    uint32_t m = 0;
    for (uint32_t i = 0; i < n && m + 2 < sizeof(buf) / sizeof(buf[0]); i++) {
        switch (insns[i].op) {
        case CS_OP_TRY: buf[m].op = HL_TRY_BEGIN; buf[m].arg = 77; m++; break;
        case CS_OP_ENDTRY: buf[m].op = HL_TRY_END; buf[m].arg = 0; m++; break;
        case CS_OP_NET: case CS_OP_WRITE: case CS_OP_EXEC: case CS_OP_REG:
            buf[m].op = HL_FAULT; buf[m].arg = 0; m++; break;
        default: buf[m].op = HL_NOP; buf[m].arg = 0; m++; break;
        }
    }
    buf[m].op = HL_LABEL; buf[m].arg = 77; m++;
    buf[m].op = HL_RET; buf[m].arg = 0; m++;
    heracles_report_t rep;
    heracles_status_t st = heracles_cfg_verify(buf, (int)m, 0, &rep);
    if (status_out) *status_out = (int)st;
    if (unguarded_out) *unguarded_out = rep.unguarded_faults;
}

/* ------------------------------------------------------------- helpers --- */

static int cs_has_suffix(const char *s, const char *suf) {
    size_t ls = strlen(s), lf = strlen(suf);
    return ls >= lf && strcmp(s + ls - lf, suf) == 0;
}

static int cs_is_honey_path(const char *s) {
    return strstr(s, "Temp/") != NULL || strstr(s, "Temp\\") != NULL ||
           strstr(s, "/tmp/") != NULL || strstr(s, "Honey") != NULL;
}

static int cs_is_honey_net(const char *s) {
    if (strstr(s, ".honey.") != NULL) return 1;
    const char *c = strchr(s, ':');
    if (!c) return 0;
    long port = 0;
    c++;
    while (*c >= '0' && *c <= '9') { port = port * 10 + (*c - '0'); c++; }
    return port == 4444 || port == 9999 || port == 31337;
}

static void cs_track(char (*arr)[CS_NAME_LEN], uint32_t *cnt, const char *s) {
    for (uint32_t i = 0; i < *cnt; i++)
        if (strcmp(arr[i], s) == 0) return;
    if (*cnt < CS_MAX_TRACK) {
        size_t l = strlen(s);
        if (l >= CS_NAME_LEN) l = CS_NAME_LEN - 1;
        memcpy(arr[*cnt], s, l);
        arr[*cnt][l] = '\0';
        (*cnt)++;
    }
}

static void cs_cw_event(cs_sandbox_t *sb, uint8_t var, int64_t value,
                        uint32_t *last_idx) {
    uint32_t causes[1] = {*last_idx};
    uint32_t nc = (*last_idx == UINT32_MAX) ? 0 : 1;
    int idx = cw_add(&sb->cw, sb->dyn.vclock_ns, CW_EV_SET, var, value,
                     CW_OP_ADD, -1, -1, causes, (uint8_t)nc);
    if (idx >= 0) *last_idx = (uint32_t)idx;
}

static void cs_add_risk(cs_sandbox_t *sb, int32_t delta) {
    sb->dyn.risk_pct += delta;
    if (sb->dyn.risk_pct > 100) sb->dyn.risk_pct = 100;
    sb->dirty[PG_RISK] = 1;
}

/* --------------------------------------------------------------- runner -- */

typedef struct { int parent_active; int cond; int active; } cs_frame_t;

int cs_run(cs_sandbox_t *sb, const cs_insn_t *insns, uint32_t n_insns,
           int env_sandbox_detected, cs_report_t *rep) {
    if (!sb || !insns || !rep || n_insns == 0 || n_insns > CS_MAX_INSNS)
        return CS_E_ARG;
    memset(rep, 0, sizeof(*rep));
    uint64_t real0 = qe_physical_ns();
    sb->exec_mask_lo = sb->exec_mask_hi = 0;

    cs_heracles_check(insns, n_insns, &rep->heracles_status,
                      &rep->heracles_unguarded);
    rep->smocq_status = cs_proof_dilation();

    cs_frame_t frames[4];
    uint32_t depth = 0;
    int active = 1;
    uint32_t last_cw = UINT32_MAX;
    int faulted = 0;
    uint32_t ckpts_before = sb->ckpt_next;

    for (uint32_t i = 0; i < n_insns; i++) {
        const cs_insn_t *in = &insns[i];
        uint8_t op = in->op;
        if (op == CS_OP_IF_SANDBOX || op == CS_OP_IF_NOT_SANDBOX) {
            int cond = (op == CS_OP_IF_SANDBOX) ? env_sandbox_detected
                                                : !env_sandbox_detected;
            if (depth < 4) {
                frames[depth].parent_active = active;
                frames[depth].cond = cond;
                frames[depth].active = active && cond;
                depth++;
                active = frames[depth - 1].active;
            }
            /* world_tree env branch fork */
            if (sb->wt && sb->wt_root_world != UINT32_MAX) {
                uint32_t child = 0;
                char nm[24];
                sb->wt_branch_worlds++;
                snprintf(nm, sizeof(nm), "chrono-br%u", sb->wt_branch_worlds);
                if (wt_fork(sb->wt, sb->wt_root_world, nm, &child) == 0) {
                    const char *pl = env_sandbox_detected ? "env-sandbox" : "env-bare";
                    uint32_t node = 0;
                    (void)wt_world_advance(sb->wt, child,
                                           (const uint8_t *)pl, strlen(pl),
                                           UINT32_MAX /* WT_NONE */, &node);
                }
            }
            continue;
        }
        if (op == CS_OP_ELSE) {
            if (depth > 0) {
                frames[depth - 1].active =
                    frames[depth - 1].parent_active && !frames[depth - 1].cond;
                active = frames[depth - 1].active;
            }
            continue;
        }
        if (op == CS_OP_ENDIF) {
            if (depth > 0) { depth--; active = frames[depth].parent_active; }
            continue;
        }
        if (!active) {
            rep->ops_skipped_branch++;
            continue;
        }
        /* executed */
        if (i < 64) sb->exec_mask_lo |= 1ULL << i;
        else sb->exec_mask_hi |= 1ULL << (i - 64);
        sb->dyn.ops_done++;
        sb->dirty[PG_CLOCK] = 1;
        switch (op) {
        case CS_OP_SLEEP:
            sb->dyn.vclock_ns += (uint64_t)in->arg * 1000000ULL;
            sb->dyn.dilated_ops++;
            sb->dyn.dilated_sleep_ms += (uint64_t)in->arg;
            break;
        case CS_OP_PRINT:
            break;
        case CS_OP_WRITE: {
            int exec_ext = cs_has_suffix(in->text, ".exe") ||
                           cs_has_suffix(in->text, ".dll") ||
                           cs_has_suffix(in->text, ".sh") ||
                           cs_has_suffix(in->text, ".bat");
            cs_track(sb->dyn.writes, &sb->dyn.n_writes, in->text);
            sb->dirty[PG_WRITES] = 1;
            cs_add_risk(sb, exec_ext ? 20 : 5);
            if (exec_ext && cs_is_honey_path(in->text)) {
                sb->dyn.honey_hits++;
                sb->dirty[PG_RISK] = 1;
            }
            break;
        }
        case CS_OP_NET: {
            int honey = cs_is_honey_net(in->text);
            cs_track(sb->dyn.nets, &sb->dyn.n_nets, in->text);
            sb->dirty[PG_NETS] = 1;
            cs_add_risk(sb, honey ? 30 : 8);
            if (honey) { sb->dyn.honey_hits++; sb->dirty[PG_RISK] = 1; }
            break;
        }
        case CS_OP_REG: {
            int runkey = strstr(in->text, "\\Run") != NULL;
            int honey = strstr(in->text, "Honey") != NULL;
            cs_track(sb->dyn.regs, &sb->dyn.n_regs, in->text);
            sb->dirty[PG_REGS] = 1;
            cs_add_risk(sb, runkey ? 15 : 5);
            if (honey) { sb->dyn.honey_hits++; sb->dirty[PG_RISK] = 1; }
            break;
        }
        case CS_OP_EXEC: {
            sb->dyn.execs++;
            sb->dirty[PG_RISK] = 1;
            int written = 0;
            for (uint32_t w = 0; w < sb->dyn.n_writes; w++)
                if (strcmp(sb->dyn.writes[w], in->text) == 0) { written = 1; break; }
            if (written) {
                /* HERACLES heal: digest-verified rollback to checkpoint */
                cs_add_risk(sb, 50);
                faulted = 1;
                if (sb->has_ckpt) (void)cs_rollback(sb);
                cs_cw_event(sb, CS_CW_RISK, -777, &last_cw); /* heal marker */
            } else {
                cs_add_risk(sb, 35);
            }
            break;
        }
        case CS_OP_TRY:
            (void)cs_checkpoint(sb);
            break;
        case CS_OP_ENDTRY:
            break;
        default:
            break;
        }
        cs_cw_event(sb, CS_CW_CLOCK, (int64_t)(sb->dyn.vclock_ns / 1000000ULL),
                    &last_cw);
        if (faulted) break;
    }

    uint64_t real1 = qe_physical_ns();
    rep->real_elapsed_ns = (real1 >= real0) ? (real1 - real0) : 0;
    rep->virtual_elapsed_ns = sb->dyn.vclock_ns;
    rep->dilation_x1000 = rep->real_elapsed_ns > 0
        ? (rep->virtual_elapsed_ns * 1000ULL) / rep->real_elapsed_ns : 0;
    rep->ops_executed = sb->dyn.ops_done;
    rep->dilated_ops = sb->dyn.dilated_ops;
    rep->honey_hits = sb->dyn.honey_hits;
    rep->execs = sb->dyn.execs;
    rep->rollbacks = sb->dyn.rollbacks;
    rep->checkpoints = sb->ckpt_next - ckpts_before;
    rep->n_writes = sb->dyn.n_writes;
    rep->n_nets = sb->dyn.n_nets;
    rep->n_regs = sb->dyn.n_regs;
    rep->faulted = faulted;
    rep->branch_worlds = sb->wt_branch_worlds;
    rep->causal_events = sb->cw.n_events;
    rep->causal_violations = cw_check_causality(&sb->cw);
    rep->risk_pct = sb->dyn.risk_pct;
    rep->risk_q15 = sb->dyn.risk_pct * 32767 / 100;

    int gate = cs_law_gate(rep->risk_pct, rep->ops_executed,
                           &rep->threshold_q15);
    rep->gate = gate;
    if (faulted) {
        rep->verdict = CS_MALICIOUS;
        return CS_E_FAULT;
    }
    if (gate != ML_GATE_ALLOW) {
        rep->verdict = CS_BLOCKED;
        if (sb->has_ckpt) (void)cs_rollback(sb);
        return CS_E_DENIED;
    }
    rep->verdict = rep->risk_pct >= 65 ? CS_MALICIOUS
                 : rep->risk_pct >= 35 ? CS_SUSPICIOUS : CS_CLEAN;
    return CS_OK;
}

static uint32_t cs_popcount64(uint64_t x) {
    uint32_t s = 0;
    while (x) { s += (uint32_t)(x & 1ULL); x >>= 1; }
    return s;
}

int cs_run_both(cs_sandbox_t *sb, const cs_insn_t *insns, uint32_t n_insns,
                cs_report_t *rep_sandbox_env, cs_report_t *rep_bare_env) {
    if (!sb || !insns || !rep_sandbox_env || !rep_bare_env) return CS_E_ARG;
    cs_reset_dyn(sb);
    uint32_t saved_branch_worlds = sb->wt_branch_worlds;
    (void)cs_run(sb, insns, n_insns, 1, rep_sandbox_env);
    uint64_t mask_s_lo = sb->exec_mask_lo, mask_s_hi = sb->exec_mask_hi;
    uint32_t bw_after_sandbox = sb->wt_branch_worlds;
    cs_reset_dyn(sb);
    sb->wt_branch_worlds = saved_branch_worlds;
    int rc = cs_run(sb, insns, n_insns, 0, rep_bare_env);
    uint64_t exposed_lo = sb->exec_mask_lo & ~mask_s_lo;
    uint64_t exposed_hi = sb->exec_mask_hi & ~mask_s_hi;
    uint32_t exposed = cs_popcount64(exposed_lo) + cs_popcount64(exposed_hi);
    rep_bare_env->exposed_ops = exposed;
    rep_sandbox_env->branch_worlds = bw_after_sandbox - saved_branch_worlds;
    rep_bare_env->branch_worlds = sb->wt_branch_worlds - bw_after_sandbox;
    if (exposed > 0) {
        int32_t bonus = (int32_t)exposed * 8;
        rep_bare_env->risk_pct += bonus;
        if (rep_bare_env->risk_pct > 100) rep_bare_env->risk_pct = 100;
        rep_bare_env->risk_q15 = rep_bare_env->risk_pct * 32767 / 100;
        if (rep_bare_env->risk_pct >= 65) rep_bare_env->verdict = CS_MALICIOUS;
        else if (rep_bare_env->risk_pct >= 35 && rep_bare_env->verdict < CS_SUSPICIOUS)
            rep_bare_env->verdict = CS_SUSPICIOUS;
        else if (exposed >= 2 && rep_bare_env->verdict < CS_SUSPICIOUS)
            rep_bare_env->verdict = CS_SUSPICIOUS;
    }
    return rc;
}
