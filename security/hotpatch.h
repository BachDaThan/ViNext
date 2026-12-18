#ifndef VINEXT_HOTPATCH_H
#define VINEXT_HOTPATCH_H

#include "security.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v4.0 — Runtime Hot-Patch Sandbox (SLH-DSA + Static Verifier + W^X + fork)
 *
 * Emits or accepts x86-64 machine-code patches in RAM, verifies:
 *  1. FIPS 205 SLH-DSA-SHAKE-128f signature against trusted public key.
 *  2. Static x86-64 sandbox validator (no syscall/int/hlt/cli/sti/in/out/wrmsr,
 *     no indirect call/jmp, ends in ret `0xc3`, pure register-safe leaf code).
 *  3. Isolated child-process sandbox execution (fork + alarm timeout) on probe
 *     vectors, mapping code strictly W^X (PROT_READ|PROT_WRITE -> PROT_READ|PROT_EXEC).
 *  4. Atomic pointer swap into a live dispatch slot with instant rollback (0 restart).
 */
#define VN_HOTPATCH_MAGIC    0x50484e56u /* "VNHP" */
#define VN_HOTPATCH_MAX_CODE 2048

typedef int64_t (*vn_patch_fn2_t)(int64_t, int64_t);

typedef struct {
    uint32_t  magic;
    uint32_t  version;
    uint32_t  code_len;
    char      name[32];
    uint8_t   code[VN_HOTPATCH_MAX_CODE];
    slh_sig_t sig;
} vn_hotpatch_t;

typedef struct {
    int64_t a, b, expected;
} vn_patch_probe_t;

typedef struct {
    _Atomic uintptr_t active_fn;
    void             *active_page;
    size_t            active_size;
    void             *prev_page;
    size_t            prev_size;
    uintptr_t         prev_fn;
    uint32_t          version;
    uint32_t          swaps;
    uint32_t          rollbacks;
} vn_hotpatch_slot_t;

typedef enum {
    HP_OK             = 0,
    HP_ERR_ARGS       = 1,
    HP_ERR_SIG        = 2,
    HP_ERR_SANDBOX_IL = 3, /* forbidden opcode (syscall/int/hlt/etc.) */
    HP_ERR_MMAP       = 4,
    HP_ERR_PROBE      = 5, /* child sandbox crashed, timed out, or wrong output */
    HP_ERR_UNSUPP     = 6  /* non-x86-64 host */
} vn_hp_status_t;

int            vn_hotpatch_sign(vn_hotpatch_t *p, const slh_sk_t *sk);
int            vn_hotpatch_verify_sig(const vn_hotpatch_t *p, const slh_pk_t *pk);
int            vn_hotpatch_validate_x86_64(const uint8_t *code, size_t len, size_t *bad_off_out);

void           vn_hotpatch_slot_init(vn_hotpatch_slot_t *slot, vn_patch_fn2_t initial_fn);
vn_hp_status_t vn_hotpatch_apply(vn_hotpatch_slot_t *slot, const vn_hotpatch_t *patch,
                                 const slh_pk_t *trusted_pk,
                                 const vn_patch_probe_t *probes, size_t nprobes);
int64_t        vn_hotpatch_call(const vn_hotpatch_slot_t *slot, int64_t a, int64_t b);
int            vn_hotpatch_rollback(vn_hotpatch_slot_t *slot);
void           vn_hotpatch_slot_free(vn_hotpatch_slot_t *slot);

#endif
