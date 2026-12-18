#ifndef VINEXT_SMOCQ_COV_H
#define VINEXT_SMOCQ_COV_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v4.0 — Smocq-CoV Bounded Machine-Instruction Equivalence Checker
 *
 * Symbolically executes two x86-64 leaf instruction sequences into our versioned
 * e-graph (over symbolic inputs rdi=v0, rsi=v1, rdx=v2, rcx=v3, r8=v4, r9=v5),
 * runs equality saturation, and checks whether their `rax` output (and callee-saved
 * registers + rsp) inhabit the exact same e-class.
 *
 *  - COV_PROVED_EQUIV:   exact equivalence in e-graph (0 runtime guard overhead)
 *  - COV_GUARD_INSERTED: unproved (e.g., unsupported branch/opcode); caller can emit
 *                        a lightweight runtime comparison/fallback guard wrapper
 *  - COV_REFUTED:        concrete symbolic evaluation proved divergence (a, b, orig != cand)
 *
 * Scope caveat: handles straight-line x86-64 ALU/LEA/MOV/SHIFT subset; not full Coq/CompCert.
 */
typedef enum {
    COV_PROVED_EQUIV   = 0,
    COV_GUARD_INSERTED = 1,
    COV_REFUTED        = 2
} cov_status_t;

typedef struct {
    cov_status_t status;
    int          orig_insns;
    int          cand_insns;
    int          egraph_merges;
    int          guards_needed;
    int64_t      cex_rdi;
    int64_t      cex_rsi;
    int64_t      cex_orig;
    int64_t      cex_cand;
    char         reason[128];
} cov_report_t;

cov_status_t smocq_cov_check(const uint8_t *orig, size_t orig_len,
                             const uint8_t *cand, size_t cand_len,
                             cov_report_t *rep_out);

/*
 * Emit a guarded x86-64 wrapper calling absolute pointers `cand_fn` and `orig_fn`:
 *   if (cand(rdi, rsi) != orig(rdi, rsi)) return orig_val;
 *   return cand_val;
 */
int smocq_cov_emit_guard_wrapper(uintptr_t orig_addr, uintptr_t cand_addr,
                                 uint8_t *out, size_t cap, size_t *len_out);

#endif
