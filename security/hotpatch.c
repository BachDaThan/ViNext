#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "hotpatch.h"
#include "../compression/compression.h"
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

/* ---- ViNext v6.0 Omega: Binary Differential Delta OTA (COPY/ADD + LZ77+rANS + SLH-DSA) ---- */
static void d_put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t d_get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint32_t d_hash4(const uint8_t *p) {
    uint32_t v = d_get32(p);
    return (v * 2654435761u) >> 18; /* 14-bit table (16384 slots) */
}

static void delta_hdr_msg(const vn_delta_hdr_t *h, uint8_t msg[116]) {
    d_put32(msg + 0, h->magic);
    d_put32(msg + 4, h->version);
    d_put32(msg + 8, h->base_len);
    d_put32(msg + 12, h->target_len);
    d_put32(msg + 16, h->ops_comp_len);
    memcpy(msg + 20, h->base_sha3, 32);
    memcpy(msg + 52, h->target_sha3, 32);
    memcpy(msg + 84, h->ops_sha3, 32);
}

static int ct_eq32(const uint8_t a[32], const uint8_t b[32]) {
    uint8_t d = 0;
    for (int i = 0; i < 32; i++) d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0;
}

size_t vn_delta_encode(const uint8_t *base, size_t base_len,
                       const uint8_t *target, size_t target_len,
                       uint8_t *ops_comp_out, size_t ops_cap,
                       vn_delta_hdr_t *hdr_out) {
    if ((!base && base_len > 0) || (!target && target_len > 0) || !ops_comp_out || !hdr_out) return 0;
    if (base_len > 16u * 1024u * 1024u || target_len > 16u * 1024u * 1024u) return 0;

    enum { HT_SZ = 16384, MIN_MATCH = 8 };
    int32_t *ht = (int32_t *)malloc(HT_SZ * sizeof(int32_t));
    size_t raw_cap = target_len * 2u + 64u;
    uint8_t *raw = (uint8_t *)malloc(raw_cap);
    if (!ht || !raw) { free(ht); free(raw); return 0; }
    for (int i = 0; i < HT_SZ; i++) ht[i] = -1;
    for (size_t i = 0; i + 4 <= base_len; i++) {
        ht[d_hash4(base + i)] = (int32_t)i;
    }

    size_t rp = 0;
    size_t tp = 0;
    size_t lit_start = 0;
    while (tp < target_len) {
        size_t best_off = 0, best_len = 0;
        /* Fast same-offset alignment check (catches small in-place binary edits cleanly) */
        if (tp < base_len && base[tp] == target[tp]) {
            size_t l = 0;
            while (tp + l < base_len && tp + l < target_len && base[tp + l] == target[tp + l]) l++;
            if (l >= MIN_MATCH) { best_off = tp; best_len = l; }
        }
        /* Rolling 4-byte hash lookup for shifted copies */
        if (best_len < MIN_MATCH && tp + 4 <= target_len) {
            int32_t cand = ht[d_hash4(target + tp)];
            if (cand >= 0) {
                size_t co = (size_t)cand;
                size_t l = 0;
                while (co + l < base_len && tp + l < target_len && base[co + l] == target[tp + l]) l++;
                if (l >= MIN_MATCH) { best_off = co; best_len = l; }
            }
        }
        if (best_len >= MIN_MATCH) {
            if (tp > lit_start) {
                size_t ll = tp - lit_start;
                if (rp + 5 + ll > raw_cap) { free(ht); free(raw); return 0; }
                raw[rp++] = 1u; /* ADD */
                d_put32(raw + rp, (uint32_t)ll); rp += 4;
                memcpy(raw + rp, target + lit_start, ll); rp += ll;
            }
            if (rp + 9 > raw_cap) { free(ht); free(raw); return 0; }
            raw[rp++] = 2u; /* COPY */
            d_put32(raw + rp, (uint32_t)best_off); rp += 4;
            d_put32(raw + rp, (uint32_t)best_len); rp += 4;
            tp += best_len;
            lit_start = tp;
        } else {
            tp++;
        }
    }
    if (tp > lit_start) {
        size_t ll = tp - lit_start;
        if (rp + 5 + ll > raw_cap) { free(ht); free(raw); return 0; }
        raw[rp++] = 1u; /* ADD */
        d_put32(raw + rp, (uint32_t)ll); rp += 4;
        memcpy(raw + rp, target + lit_start, ll); rp += ll;
    }

    size_t clen = lz77_rans_compress(raw, rp, ops_comp_out, ops_cap, NULL);
    free(ht);
    free(raw);
    if (clen == 0) return 0;

    memset(hdr_out, 0, sizeof(*hdr_out));
    hdr_out->magic = VN_DELTA_MAGIC;
    hdr_out->version = 1u;
    hdr_out->base_len = (uint32_t)base_len;
    hdr_out->target_len = (uint32_t)target_len;
    hdr_out->ops_comp_len = (uint32_t)clen;
    sha3_256(base, base_len, hdr_out->base_sha3);
    sha3_256(target, target_len, hdr_out->target_sha3);
    sha3_256(ops_comp_out, clen, hdr_out->ops_sha3);
    return clen;
}

int vn_delta_sign(vn_delta_hdr_t *hdr, const slh_sk_t *sk) {
    if (!hdr || !sk || hdr->magic != VN_DELTA_MAGIC) return -1;
    uint8_t msg[116];
    delta_hdr_msg(hdr, msg);
    return slh_sign(sk, NULL, msg, sizeof(msg), &hdr->sig);
}

int vn_delta_verify_apply(const vn_delta_hdr_t *hdr, const slh_pk_t *pk,
                          const uint8_t *base, size_t base_len,
                          const uint8_t *ops_comp, size_t ops_comp_len,
                          uint8_t *target_out, size_t target_cap) {
    if (!hdr || !pk || !ops_comp || (!base && base_len > 0) || !target_out) return -1;
    if (hdr->magic != VN_DELTA_MAGIC || hdr->version != 1u) return -2;
    if (hdr->base_len != base_len || hdr->ops_comp_len != ops_comp_len) return -2;
    if (hdr->target_len > target_cap || hdr->target_len > 16u * 1024u * 1024u) return -2;

    uint8_t msg[116];
    delta_hdr_msg(hdr, msg);
    if (slh_verify(pk, msg, sizeof(msg), &hdr->sig) != 1) return -3;

    uint8_t h_base[32], h_ops[32];
    sha3_256(base, base_len, h_base);
    sha3_256(ops_comp, ops_comp_len, h_ops);
    if (!ct_eq32(h_base, hdr->base_sha3) || !ct_eq32(h_ops, hdr->ops_sha3)) return -4;

    size_t raw_cap = (size_t)hdr->target_len * 2u + 64u;
    uint8_t *raw = (uint8_t *)malloc(raw_cap);
    uint8_t *stage = (uint8_t *)malloc((size_t)hdr->target_len + 1u);
    if (!raw || !stage) { free(raw); free(stage); return -5; }

    size_t rlen = lz77_rans_decompress(ops_comp, ops_comp_len, raw, raw_cap);
    if (rlen == 0 && hdr->target_len > 0) { free(raw); free(stage); return -6; }

    size_t rp = 0, op = 0;
    while (rp < rlen) {
        uint8_t tag = raw[rp++];
        if (tag == 1u) {
            if (rp + 4 > rlen) { free(raw); free(stage); return -7; }
            uint32_t ll = d_get32(raw + rp); rp += 4;
            if (rp + ll > rlen || op + ll > hdr->target_len) { free(raw); free(stage); return -7; }
            memcpy(stage + op, raw + rp, ll);
            rp += ll; op += ll;
        } else if (tag == 2u) {
            if (rp + 8 > rlen) { free(raw); free(stage); return -7; }
            uint32_t off = d_get32(raw + rp); rp += 4;
            uint32_t cl = d_get32(raw + rp); rp += 4;
            if ((uint64_t)off + (uint64_t)cl > base_len || op + cl > hdr->target_len) {
                free(raw); free(stage); return -7;
            }
            memcpy(stage + op, base + off, cl);
            op += cl;
        } else {
            free(raw); free(stage); return -7;
        }
    }
    free(raw);
    if (op != hdr->target_len) { free(stage); return -8; }

    uint8_t h_tgt[32];
    sha3_256(stage, op, h_tgt);
    if (!ct_eq32(h_tgt, hdr->target_sha3)) { free(stage); return -9; }

    /* Atomic commit only after every cryptographic & structural check passes */
    if (op > 0) memcpy(target_out, stage, op);
    free(stage);
    return 0;
}
