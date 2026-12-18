#include "smocq_cov.h"
#include "egraph.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    int reg[16];     /* e-class id per x86-64 GPR */
    int insns;
    int unsupported;
} sym_state_t;

static void sym_init(egraph_t *eg, sym_state_t *st) {
    memset(st, 0, sizeof(*st));
    for (int r = 0; r < 16; r++) st->reg[r] = eg_add_var(eg, r);
}

static uint32_t rd32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int sym_exec(egraph_t *eg, const uint8_t *code, size_t len, sym_state_t *st) {
    size_t i = 0;
    while (i < len) {
        uint8_t rex = 0;
        if (code[i] >= 0x40 && code[i] <= 0x4f) {
            rex = code[i++];
            if (i >= len) { st->unsupported = 1; return -1; }
        }
        int rex_w = (rex >> 3) & 1;
        int rex_r = (rex >> 2) & 1;
        int rex_x = (rex >> 1) & 1;
        int rex_b = rex & 1;
        uint8_t op = code[i++];
        st->insns++;

        if (op == 0xc3) return 0; /* ret */
        if (op == 0x90) continue; /* nop */

        /* mov r, imm32 / movabs r, imm64 */
        if (op >= 0xb8 && op <= 0xbf) {
            int dst = (op & 7) | (rex_b << 3);
            if (rex_w) {
                if (i + 8 > len) { st->unsupported = 1; return -1; }
                uint64_t v = (uint64_t)rd32_le(code + i) | ((uint64_t)rd32_le(code + i + 4) << 32);
                st->reg[dst] = eg_add_const(eg, (int64_t)v);
                i += 8;
            } else {
                if (i + 4 > len) { st->unsupported = 1; return -1; }
                uint32_t v = rd32_le(code + i);
                st->reg[dst] = eg_add_const(eg, (int64_t)v);
                i += 4;
            }
            continue;
        }
        /* mov/add/sub/and/or/xor r/m, r (0x89, 0x01, 0x29, 0x21, 0x09, 0x31) */
        if (op == 0x89 || op == 0x01 || op == 0x29 || op == 0x21 || op == 0x09 || op == 0x31) {
            if (i >= len || (code[i] & 0xc0) != 0xc0) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            int src = ((m >> 3) & 7) | (rex_r << 3);
            int dst = (m & 7) | (rex_b << 3);
            if (op == 0x89) st->reg[dst] = st->reg[src];
            else if (op == 0x01) st->reg[dst] = eg_add(eg, EN_ADD, 0, st->reg[dst], st->reg[src]);
            else if (op == 0x29) st->reg[dst] = eg_add(eg, EN_SUB, 0, st->reg[dst], st->reg[src]);
            else if (op == 0x21) st->reg[dst] = eg_add(eg, EN_AND, 0, st->reg[dst], st->reg[src]);
            else if (op == 0x09) st->reg[dst] = eg_add(eg, EN_OR,  0, st->reg[dst], st->reg[src]);
            else if (op == 0x31) st->reg[dst] = eg_add(eg, EN_XOR, 0, st->reg[dst], st->reg[src]);
            continue;
        }
        /* mov/add/sub r, r/m (0x8b, 0x03, 0x2b) */
        if (op == 0x8b || op == 0x03 || op == 0x2b) {
            if (i >= len || (code[i] & 0xc0) != 0xc0) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            int dst = ((m >> 3) & 7) | (rex_r << 3);
            int src = (m & 7) | (rex_b << 3);
            if (op == 0x8b) st->reg[dst] = st->reg[src];
            else if (op == 0x03) st->reg[dst] = eg_add(eg, EN_ADD, 0, st->reg[dst], st->reg[src]);
            else st->reg[dst] = eg_add(eg, EN_SUB, 0, st->reg[dst], st->reg[src]);
            continue;
        }
        /* lea r, [base + index*scale + disp] */
        if (op == 0x8d && rex_w) {
            if (i >= len) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            int mod = m >> 6, dst = ((m >> 3) & 7) | (rex_r << 3), rm = m & 7;
            if (mod == 3) { st->unsupported = 1; return -1; }
            int expr = eg_add_const(eg, 0);
            int need_disp32_no_base = 0;
            if (rm == 4) {
                if (i >= len) { st->unsupported = 1; return -1; }
                uint8_t sib = code[i++];
                int scale = 1 << (sib >> 6);
                int idx = ((sib >> 3) & 7) | (rex_x << 3);
                int base = (sib & 7) | (rex_b << 3);
                if (mod == 0 && (sib & 7) == 5) need_disp32_no_base = 1;
                else expr = st->reg[base];
                if (idx != 4) {
                    int term = (scale == 1) ? st->reg[idx]
                                            : eg_add(eg, EN_MUL, 0, st->reg[idx], eg_add_const(eg, scale));
                    expr = eg_add(eg, EN_ADD, 0, expr, term);
                }
            } else if (mod == 0 && rm == 5) {
                st->unsupported = 1; return -1; /* RIP-relative */
            } else {
                expr = st->reg[rm | (rex_b << 3)];
            }
            if (mod == 1) {
                if (i >= len) { st->unsupported = 1; return -1; }
                int8_t d = (int8_t)code[i++];
                if (d != 0) expr = eg_add(eg, EN_ADD, 0, expr, eg_add_const(eg, d));
            } else if (mod == 2 || need_disp32_no_base) {
                if (i + 4 > len) { st->unsupported = 1; return -1; }
                int32_t d = (int32_t)rd32_le(code + i); i += 4;
                if (d != 0) expr = eg_add(eg, EN_ADD, 0, expr, eg_add_const(eg, d));
            }
            st->reg[dst] = expr;
            continue;
        }
        /* ALU r, imm8 (0x83) */
        if (op == 0x83) {
            if (i + 1 >= len || (code[i] & 0xc0) != 0xc0) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            int8_t imm = (int8_t)code[i++];
            int dst = (m & 7) | (rex_b << 3);
            int sub = (m >> 3) & 7;
            int ic = eg_add_const(eg, imm);
            if (sub == 0) st->reg[dst] = eg_add(eg, EN_ADD, 0, st->reg[dst], ic);
            else if (sub == 5) st->reg[dst] = eg_add(eg, EN_SUB, 0, st->reg[dst], ic);
            else if (sub == 4) st->reg[dst] = eg_add(eg, EN_AND, 0, st->reg[dst], ic);
            else if (sub == 1) st->reg[dst] = eg_add(eg, EN_OR,  0, st->reg[dst], ic);
            else if (sub == 6) st->reg[dst] = eg_add(eg, EN_XOR, 0, st->reg[dst], ic);
            else { st->unsupported = 1; return -1; }
            continue;
        }
        /* Shift r, imm8 (0xc1: /4 shl, /7 sar) */
        if (op == 0xc1) {
            if (i + 1 >= len || (code[i] & 0xc0) != 0xc0) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            uint8_t imm = code[i++] & 63u;
            int dst = (m & 7) | (rex_b << 3);
            int sub = (m >> 3) & 7;
            int ic = eg_add_const(eg, imm);
            if (sub == 4) st->reg[dst] = eg_add(eg, EN_SHL, 0, st->reg[dst], ic);
            else if (sub == 7) st->reg[dst] = eg_add(eg, EN_SHR, 0, st->reg[dst], ic);
            else { st->unsupported = 1; return -1; }
            continue;
        }
        /* imul r, r, imm8 (0x6b) */
        if (op == 0x6b) {
            if (i + 1 >= len || (code[i] & 0xc0) != 0xc0) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            int8_t imm = (int8_t)code[i++];
            int dst = ((m >> 3) & 7) | (rex_r << 3);
            int src = (m & 7) | (rex_b << 3);
            st->reg[dst] = eg_add(eg, EN_MUL, 0, st->reg[src], eg_add_const(eg, imm));
            continue;
        }
        /* neg r (0xf7 /3) / not r (0xf7 /2) */
        if (op == 0xf7) {
            if (i >= len || (code[i] & 0xc0) != 0xc0) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            int dst = (m & 7) | (rex_b << 3);
            int sub = (m >> 3) & 7;
            if (sub == 3) st->reg[dst] = eg_add(eg, EN_NEG, 0, st->reg[dst], -1);
            else if (sub == 2) st->reg[dst] = eg_add(eg, EN_XOR, 0, st->reg[dst], eg_add_const(eg, -1));
            else { st->unsupported = 1; return -1; }
            continue;
        }
        /* mov r, imm32 (0xc7 /0) */
        if (op == 0xc7) {
            if (i + 4 >= len || (code[i] & 0xc0) != 0xc0 || ((code[i] >> 3) & 7) != 0) {
                st->unsupported = 1; return -1;
            }
            int dst = (code[i++] & 7) | (rex_b << 3);
            int32_t imm = (int32_t)rd32_le(code + i); i += 4;
            st->reg[dst] = eg_add_const(eg, imm);
            continue;
        }
        /* 0x0f 0xaf: imul r, r */
        if (op == 0x0f && i < len && code[i] == 0xaf) {
            i++;
            if (i >= len || (code[i] & 0xc0) != 0xc0) { st->unsupported = 1; return -1; }
            uint8_t m = code[i++];
            int dst = ((m >> 3) & 7) | (rex_r << 3);
            int src = (m & 7) | (rex_b << 3);
            st->reg[dst] = eg_add(eg, EN_MUL, 0, st->reg[dst], st->reg[src]);
            continue;
        }
        st->unsupported = 1;
        return -1;
    }
    return 0;
}

static int64_t eval_eclass(egraph_t *eg, int cid, const int64_t env[16], int depth, int *ok) {
    if (depth > 32 || !*ok) { *ok = 0; return 0; }
    cid = eg_find(eg, cid);
    int ni = -1;
    eg_extract_cost(eg, cid, &ni);
    if (ni < 0) { *ok = 0; return 0; }
    enode_t n = eg->cur.nodes[ni];
    if (n.op == EN_CONST) return n.imm;
    if (n.op == EN_VAR) return (n.imm >= 0 && n.imm < 16) ? env[n.imm] : 0;
    int64_t a = eval_eclass(eg, n.c0, env, depth + 1, ok);
    if (n.op == EN_NEG) return (int64_t)(0ULL - (uint64_t)a);
    int64_t b = eval_eclass(eg, n.c1, env, depth + 1, ok);
    uint64_t ua = (uint64_t)a, ub = (uint64_t)b;
    switch (n.op) {
    case EN_ADD: return (int64_t)(ua + ub);
    case EN_SUB: return (int64_t)(ua - ub);
    case EN_MUL: return (int64_t)(ua * ub);
    case EN_AND: return a & b;
    case EN_OR:  return a | b;
    case EN_XOR: return a ^ b;
    case EN_SHL: return (int64_t)(ua << (ub & 63u));
    case EN_SHR: return (a < 0) ? (int64_t)(~((~ua) >> (ub & 63u))) : (int64_t)(ua >> (ub & 63u));
    default: *ok = 0; return 0;
    }
}

cov_status_t smocq_cov_check(const uint8_t *orig, size_t orig_len,
                             const uint8_t *cand, size_t cand_len,
                             cov_report_t *rep_out) {
    cov_report_t rep;
    memset(&rep, 0, sizeof(rep));
    if (!orig || !cand || orig_len == 0 || cand_len == 0) {
        rep.status = COV_GUARD_INSERTED;
        rep.guards_needed = 1;
        snprintf(rep.reason, sizeof(rep.reason), "empty_input");
        if (rep_out) *rep_out = rep;
        return rep.status;
    }

    egraph_t eg;
    eg_init(&eg);
    eg.strict_modular = 1;
    sym_state_t so, sc;
    sym_init(&eg, &so);
    sym_init(&eg, &sc);
    int ro = sym_exec(&eg, orig, orig_len, &so);
    int rc = sym_exec(&eg, cand, cand_len, &sc);
    rep.orig_insns = so.insns;
    rep.cand_insns = sc.insns;

    if (ro != 0 || rc != 0) {
        rep.status = COV_GUARD_INSERTED;
        rep.guards_needed = 1;
        snprintf(rep.reason, sizeof(rep.reason), "unsupported_opcode_or_branch_guard_required");
        if (rep_out) *rep_out = rep;
        return rep.status;
    }

    rep.egraph_merges = eg_saturate(&eg, 8);
    /* Verify callee-saved registers & rsp preserved */
    static const int cs[] = { 3, 4, 5, 12, 13, 14, 15 };
    for (int k = 0; k < 7; k++) {
        int r = cs[k];
        if (!eg_equiv(&eg, so.reg[r], sc.reg[r])) {
            rep.status = COV_REFUTED;
            rep.guards_needed = 1;
            snprintf(rep.reason, sizeof(rep.reason), "callee_saved_reg_%d_clobbered", r);
            if (rep_out) *rep_out = rep;
            return rep.status;
        }
    }
    if (eg_equiv(&eg, so.reg[0], sc.reg[0])) {
        rep.status = COV_PROVED_EQUIV;
        snprintf(rep.reason, sizeof(rep.reason), "egraph_symbolic_equivalence_proved");
        if (rep_out) *rep_out = rep;
        return rep.status;
    }
    /* Differential concrete probe on extracted symbolic ASTs to refute inequalities */
    static const int64_t vals[] = { 0, 1, -1, 2, 7, -13, 42, 1024, 0x12345678LL };
    for (size_t i = 0; i < 9; i++) {
        for (size_t j = 0; j < 9; j++) {
            int64_t env[16]; memset(env, 0, sizeof(env));
            env[7] = vals[i]; /* rdi */
            env[6] = vals[j]; /* rsi */
            env[2] = 3;       /* rdx */
            int ok1 = 1, ok2 = 1;
            int64_t vo = eval_eclass(&eg, so.reg[0], env, 0, &ok1);
            int64_t vc = eval_eclass(&eg, sc.reg[0], env, 0, &ok2);
            if (ok1 && ok2 && vo != vc) {
                rep.status = COV_REFUTED;
                rep.cex_rdi = vals[i]; rep.cex_rsi = vals[j];
                rep.cex_orig = vo; rep.cex_cand = vc;
                snprintf(rep.reason, sizeof(rep.reason), "concrete_divergence_found");
                if (rep_out) *rep_out = rep;
                return rep.status;
            }
        }
    }
    rep.status = COV_GUARD_INSERTED;
    rep.guards_needed = 1;
    snprintf(rep.reason, sizeof(rep.reason), "not_proved_within_egraph_fuel_guard_inserted");
    if (rep_out) *rep_out = rep;
    return rep.status;
}

static void put64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (i * 8));
}

int smocq_cov_emit_guard_wrapper(uintptr_t orig_addr, uintptr_t cand_addr,
                                 uint8_t *out, size_t cap, size_t *len_out) {
    /*
     * SysV AMD64 wrapper (rdi, rsi):
     *   push rbx; push r12; push r13   (3 pushes -> 16-byte aligned RSP!)
     *   mov rbx, rdi; mov r12, rsi
     *   movabs rax, cand_addr; call rax
     *   mov r13, rax
     *   mov rdi, rbx; mov rsi, r12
     *   movabs rax, orig_addr; call rax
     *   cmp rax, r13
     *   cmove rax, r13                 (returns orig on mismatch, cand when equal)
     *   pop r13; pop r12; pop rbx; ret
     */
    if (!out || cap < 64) return -1;
    size_t p = 0;
    out[p++] = 0x53;                                     /* push rbx */
    out[p++] = 0x41; out[p++] = 0x54;                    /* push r12 */
    out[p++] = 0x41; out[p++] = 0x55;                    /* push r13 */
    out[p++] = 0x48; out[p++] = 0x89; out[p++] = 0xfb;   /* mov rbx, rdi */
    out[p++] = 0x49; out[p++] = 0x89; out[p++] = 0xf4;   /* mov r12, rsi */
    out[p++] = 0x48; out[p++] = 0xb8; put64(out + p, (uint64_t)cand_addr); p += 8;
    out[p++] = 0xff; out[p++] = 0xd0;                    /* call rax */
    out[p++] = 0x49; out[p++] = 0x89; out[p++] = 0xc5;   /* mov r13, rax */
    out[p++] = 0x48; out[p++] = 0x89; out[p++] = 0xdf;   /* mov rdi, rbx */
    out[p++] = 0x4c; out[p++] = 0x89; out[p++] = 0xe6;   /* mov rsi, r12 */
    out[p++] = 0x48; out[p++] = 0xb8; put64(out + p, (uint64_t)orig_addr); p += 8;
    out[p++] = 0xff; out[p++] = 0xd0;                    /* call rax */
    out[p++] = 0x4c; out[p++] = 0x39; out[p++] = 0xe8;   /* cmp rax, r13 */
    out[p++] = 0x49; out[p++] = 0x0f; out[p++] = 0x44; out[p++] = 0xc5; /* cmove rax, r13 */
    out[p++] = 0x41; out[p++] = 0x5d;                    /* pop r13 */
    out[p++] = 0x41; out[p++] = 0x5c;                    /* pop r12 */
    out[p++] = 0x5b;                                     /* pop rbx */
    out[p++] = 0xc3;                                     /* ret */
    if (len_out) *len_out = p;
    return 0;
}
