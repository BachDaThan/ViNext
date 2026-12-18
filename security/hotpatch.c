#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "hotpatch.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__) && defined(__x86_64__)
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS 0x20
#endif
#define VN_HP_CAN_EXEC 1
#else
#define VN_HP_CAN_EXEC 0
#endif

static void patch_digest_msg(const vn_hotpatch_t *p, uint8_t out[44 + VN_HOTPATCH_MAX_CODE], size_t *len_out) {
    uint32_t m = p->magic, v = p->version, cl = p->code_len;
    out[0] = (uint8_t)m; out[1] = (uint8_t)(m >> 8); out[2] = (uint8_t)(m >> 16); out[3] = (uint8_t)(m >> 24);
    out[4] = (uint8_t)v; out[5] = (uint8_t)(v >> 8); out[6] = (uint8_t)(v >> 16); out[7] = (uint8_t)(v >> 24);
    out[8] = (uint8_t)cl; out[9] = (uint8_t)(cl >> 8); out[10] = (uint8_t)(cl >> 16); out[11] = (uint8_t)(cl >> 24);
    memcpy(out + 12, p->name, 32);
    if (cl > VN_HOTPATCH_MAX_CODE) cl = VN_HOTPATCH_MAX_CODE;
    if (cl > 0) memcpy(out + 44, p->code, cl);
    *len_out = 44u + cl;
}

int vn_hotpatch_sign(vn_hotpatch_t *p, const slh_sk_t *sk) {
    if (!p || !sk || p->code_len == 0 || p->code_len > VN_HOTPATCH_MAX_CODE) return -1;
    p->magic = VN_HOTPATCH_MAGIC;
    uint8_t msg[44 + VN_HOTPATCH_MAX_CODE];
    size_t mlen = 0;
    patch_digest_msg(p, msg, &mlen);
    return slh_sign(sk, NULL, msg, mlen, &p->sig);
}

int vn_hotpatch_verify_sig(const vn_hotpatch_t *p, const slh_pk_t *pk) {
    if (!p || !pk || p->magic != VN_HOTPATCH_MAGIC ||
        p->code_len == 0 || p->code_len > VN_HOTPATCH_MAX_CODE) return -1;
    uint8_t msg[44 + VN_HOTPATCH_MAX_CODE];
    size_t mlen = 0;
    patch_digest_msg(p, msg, &mlen);
    return slh_verify(pk, msg, mlen, &p->sig) == 1 ? 0 : -1;
}

/*
 * Strict allowlist/denylist x86-64 static validator for leaf hot-patch functions:
 * rejects privileged/syscall/interrupt/I/O/control-transfer escape opcodes and
 * requires termination with `ret` (0xc3). Paired with fork() isolation.
 */
static int hp_is_callee_saved_or_sp(uint8_t reg4) {
    /* SysV AMD64 callee-saved + stack pointer: rbx(3), rsp(4), rbp(5), r12..r15(12..15) */
    return reg4 == 3 || reg4 == 4 || reg4 == 5 || reg4 >= 12;
}

int vn_hotpatch_validate_x86_64(const uint8_t *code, size_t len, size_t *bad_off_out) {
    if (!code || len == 0 || len > VN_HOTPATCH_MAX_CODE) return -1;
    uint8_t insn_start[VN_HOTPATCH_MAX_CODE];
    size_t  jcc_tgt[VN_HOTPATCH_MAX_CODE];
    size_t  jcc_src[VN_HOTPATCH_MAX_CODE];
    size_t  njcc = 0;
    memset(insn_start, 0, len);
    size_t i = 0;
    int saw_ret = 0;
    while (i < len) {
        size_t start = i;
        insn_start[start] = 1;
        uint8_t rex = 0;
        uint8_t b = code[i++];
        /* Skip optional single REX prefix (0x40..0x4f) */
        if (b >= 0x40 && b <= 0x4f) {
            rex = b;
            if (i >= len) { if (bad_off_out) *bad_off_out = start; return -1; }
            b = code[i++];
        }
        uint8_t rex_r = (rex & 0x04) ? 8u : 0u;
        uint8_t rex_b = (rex & 0x01) ? 8u : 0u;
        /* Reject segment overrides & address-size prefix (no fs:/gs: TLS access) */
        if (b == 0x26 || b == 0x2e || b == 0x36 || b == 0x3e ||
            b == 0x64 || b == 0x65 || b == 0x67 || b == 0xf0) {
            if (bad_off_out) *bad_off_out = start;
            return -1;
        }
        if (b == 0xc3) { saw_ret = 1; continue; } /* ret */
        if (b == 0x90) { continue; }              /* nop */
        if (b == 0x99) { continue; }              /* cqo */
        /* Forbidden: int/int3/into/iret/hlt/cli/sti/in/out/call/jmp far/indirect */
        if (b == 0xcc || b == 0xcd || b == 0xce || b == 0xcf || b == 0xf4 ||
            b == 0xfa || b == 0xfb || b == 0x9a || b == 0xea || b == 0xe8 ||
            b == 0xe9 || b == 0xeb || b == 0xff || b == 0xfe ||
            (b >= 0xe4 && b <= 0xe7) || (b >= 0xec && b <= 0xef)) {
            if (bad_off_out) *bad_off_out = start;
            return -1;
        }
        /* Allow register-only ALU / mov / cmp / test with ModRM mod==11 */
        if (b == 0x01 || b == 0x03 || b == 0x09 || b == 0x0b ||
            b == 0x21 || b == 0x23 || b == 0x29 || b == 0x2b ||
            b == 0x31 || b == 0x33 || b == 0x39 || b == 0x3b ||
            b == 0x85 || b == 0x89 || b == 0x8b) {
            if (i >= len || (code[i] & 0xc0) != 0xc0) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            uint8_t modrm = code[i++];
            if (b != 0x39 && b != 0x3b && b != 0x85) {
                int dst_is_reg = (b == 0x03 || b == 0x0b || b == 0x23 || b == 0x2b || b == 0x33 || b == 0x8b);
                uint8_t dst = dst_is_reg ? (uint8_t)(((modrm >> 3) & 7u) | rex_r)
                                         : (uint8_t)((modrm & 7u) | rex_b);
                if (hp_is_callee_saved_or_sp(dst)) {
                    if (bad_off_out) *bad_off_out = start;
                    return -1;
                }
            }
            continue;
        }
        /* lea r, [r + disp / SIB] (never dereferences memory!) */
        if (b == 0x8d) {
            if (i >= len) { if (bad_off_out) *bad_off_out = start; return -1; }
            uint8_t modrm = code[i++];
            uint8_t dst = (uint8_t)(((modrm >> 3) & 7u) | rex_r);
            if (hp_is_callee_saved_or_sp(dst)) { if (bad_off_out) *bad_off_out = start; return -1; }
            uint8_t mod = modrm >> 6, rm = modrm & 7;
            if (mod == 3) { if (bad_off_out) *bad_off_out = start; return -1; }
            uint8_t sib_base = 0;
            if (rm == 4) {
                if (i >= len) { if (bad_off_out) *bad_off_out = start; return -1; }
                sib_base = code[i++] & 7;
            }
            if (mod == 0 && (rm == 5 || (rm == 4 && sib_base == 5))) i += 4;
            else if (mod == 1) i += 1;
            else if (mod == 2) i += 4;
            if (i > len) { if (bad_off_out) *bad_off_out = start; return -1; }
            continue;
        }
        /* ALU reg, imm8 (0x83) / shift reg, imm8 (0xc1) */
        if (b == 0x83 || b == 0xc1) {
            if (i + 1 >= len || (code[i] & 0xc0) != 0xc0) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            uint8_t modrm = code[i];
            if (!(b == 0x83 && ((modrm >> 3) & 7u) == 7u) &&
                hp_is_callee_saved_or_sp((uint8_t)((modrm & 7u) | rex_b))) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            i += 2;
            continue;
        }
        /* ALU/mov reg, imm32 (0x81, 0xc7, 0xb8..0xbf) */
        if (b == 0x81 || b == 0xc7) {
            if (i + 4 >= len || (code[i] & 0xc0) != 0xc0) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            uint8_t modrm = code[i];
            if (!(b == 0x81 && ((modrm >> 3) & 7u) == 7u) &&
                hp_is_callee_saved_or_sp((uint8_t)((modrm & 7u) | rex_b))) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            i += 5;
            continue;
        }
        if (b >= 0xb8 && b <= 0xbf) {
            if (hp_is_callee_saved_or_sp((uint8_t)((b - 0xb8u) | rex_b))) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            size_t imm_sz = (rex & 0x08) ? 8u : 4u;
            if (i + imm_sz > len) { if (bad_off_out) *bad_off_out = start; return -1; }
            i += imm_sz;
            continue;
        }
        /* unary neg/not (0xf7 /2, /3) */
        if (b == 0xf7) {
            if (i >= len || (code[i] & 0xc0) != 0xc0) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            uint8_t modrm = code[i++];
            uint8_t reg = (modrm >> 3) & 7;
            if ((reg != 2 && reg != 3) || hp_is_callee_saved_or_sp((uint8_t)((modrm & 7u) | rex_b))) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            continue;
        }
        /* imul r, r, imm8 (0x6b) / imm32 (0x69) */
        if (b == 0x6b || b == 0x69) {
            size_t imm_sz = (b == 0x6b) ? 1u : 4u;
            if (i + imm_sz >= len || (code[i] & 0xc0) != 0xc0) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            uint8_t dst = (uint8_t)(((code[i] >> 3) & 7u) | rex_r);
            if (hp_is_callee_saved_or_sp(dst)) { if (bad_off_out) *bad_off_out = start; return -1; }
            i += 1u + imm_sz;
            continue;
        }
        /* Two-byte 0x0f escapes: allow ONLY imul r,r (0xaf), cmovcc (0x40..0x4f), bswap (0xc8..0xcf) */
        if (b == 0x0f) {
            if (i >= len) { if (bad_off_out) *bad_off_out = start; return -1; }
            uint8_t b2 = code[i++];
            if (b2 == 0xaf || (b2 >= 0x40 && b2 <= 0x4f)) {
                if (i >= len || (code[i] & 0xc0) != 0xc0) {
                    if (bad_off_out) *bad_off_out = start;
                    return -1;
                }
                uint8_t dst = (uint8_t)(((code[i] >> 3) & 7u) | rex_r);
                if (hp_is_callee_saved_or_sp(dst)) { if (bad_off_out) *bad_off_out = start; return -1; }
                i++;
                continue;
            }
            if (b2 >= 0xc8 && b2 <= 0xcf) {
                if (hp_is_callee_saved_or_sp((uint8_t)((b2 - 0xc8u) | rex_b))) {
                    if (bad_off_out) *bad_off_out = start;
                    return -1;
                }
                continue;
            }
            if (bad_off_out) *bad_off_out = start;
            return -1;
        }
        /* Short forward conditional jump within patch bounds (0x70..0x7f) */
        if (b >= 0x70 && b <= 0x7f) {
            if (i >= len) { if (bad_off_out) *bad_off_out = start; return -1; }
            int8_t rel = (int8_t)code[i++];
            int64_t tgt = (int64_t)i + rel;
            if (rel < 0 || tgt < 0 || (size_t)tgt >= len) {
                if (bad_off_out) *bad_off_out = start;
                return -1;
            }
            jcc_src[njcc] = start;
            jcc_tgt[njcc] = (size_t)tgt;
            njcc++;
            continue;
        }
        if (bad_off_out) *bad_off_out = start;
        return -1;
    }
    if (!saw_ret || code[len - 1] != 0xc3) {
        if (bad_off_out) *bad_off_out = len - 1;
        return -1;
    }
    for (size_t k = 0; k < njcc; k++) {
        if (!insn_start[jcc_tgt[k]]) {
            if (bad_off_out) *bad_off_out = jcc_src[k];
            return -1;
        }
    }
    return 0;
}

void vn_hotpatch_slot_init(vn_hotpatch_slot_t *slot, vn_patch_fn2_t initial_fn) {
    if (!slot) return;
    memset(slot, 0, sizeof(*slot));
    uintptr_t p = 0;
    memcpy(&p, &initial_fn, sizeof(p));
    atomic_init(&slot->active_fn, p);
}

int64_t vn_hotpatch_call(const vn_hotpatch_slot_t *slot, int64_t a, int64_t b) {
    uintptr_t p = atomic_load_explicit(&slot->active_fn, memory_order_acquire);
    vn_patch_fn2_t fn = NULL;
    memcpy(&fn, &p, sizeof(fn));
    return fn ? fn(a, b) : 0;
}

vn_hp_status_t vn_hotpatch_apply(vn_hotpatch_slot_t *slot, const vn_hotpatch_t *patch,
                                 const slh_pk_t *trusted_pk,
                                 const vn_patch_probe_t *probes, size_t nprobes) {
    if (!slot || !patch || !trusted_pk) return HP_ERR_ARGS;
    if (vn_hotpatch_verify_sig(patch, trusted_pk) != 0) return HP_ERR_SIG;
    if (vn_hotpatch_validate_x86_64(patch->code, patch->code_len, NULL) != 0) return HP_ERR_SANDBOX_IL;

#if !VN_HP_CAN_EXEC
    (void)probes; (void)nprobes;
    return HP_ERR_UNSUPP;
#else
    size_t psz = 4096;
    void *page = mmap(NULL, psz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) return HP_ERR_MMAP;
    memcpy(page, patch->code, patch->code_len);
    /* Enforce strict W^X: drop write before granting execute */
    if (mprotect(page, psz, PROT_READ | PROT_EXEC) != 0) {
        munmap(page, psz);
        return HP_ERR_MMAP;
    }

    /* Isolated sandbox verification inside fork() child */
    if (probes && nprobes > 0) {
        pid_t pid = fork();
        if (pid < 0) { munmap(page, psz); return HP_ERR_PROBE; }
        if (pid == 0) {
            alarm(1);
            vn_patch_fn2_t fn = NULL;
            memcpy(&fn, &page, sizeof(fn));
            for (size_t i = 0; i < nprobes; i++) {
                if (fn(probes[i].a, probes[i].b) != probes[i].expected) _exit(1);
            }
            _exit(0);
        }
        int status = 0;
        if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            munmap(page, psz);
            return HP_ERR_PROBE;
        }
    }

    /* Atomic zero-restart pointer swap (retaining previous page for 1-step rollback) */
    if (slot->prev_page) munmap(slot->prev_page, slot->prev_size);
    slot->prev_page = slot->active_page;
    slot->prev_size = slot->active_size;
    slot->prev_fn = atomic_load_explicit(&slot->active_fn, memory_order_relaxed);
    slot->active_page = page;
    slot->active_size = psz;
    uintptr_t np = 0;
    memcpy(&np, &page, sizeof(np));
    atomic_store_explicit(&slot->active_fn, np, memory_order_release);
    slot->version = patch->version;
    slot->swaps++;
    return HP_OK;
#endif
}

int vn_hotpatch_rollback(vn_hotpatch_slot_t *slot) {
    if (!slot || slot->prev_fn == 0) return -1;
#if VN_HP_CAN_EXEC
    if (slot->active_page) munmap(slot->active_page, slot->active_size);
#endif
    slot->active_page = slot->prev_page;
    slot->active_size = slot->prev_size;
    atomic_store_explicit(&slot->active_fn, slot->prev_fn, memory_order_release);
    slot->prev_page = NULL;
    slot->prev_size = 0;
    slot->prev_fn = 0;
    slot->rollbacks++;
    return 0;
}

void vn_hotpatch_slot_free(vn_hotpatch_slot_t *slot) {
    if (!slot) return;
#if VN_HP_CAN_EXEC
    if (slot->active_page) munmap(slot->active_page, slot->active_size);
    if (slot->prev_page) munmap(slot->prev_page, slot->prev_size);
#endif
    memset(slot, 0, sizeof(*slot));
}
