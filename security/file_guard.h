/*
 * ViNext v13.0 — VAZE (ViNext Anti-malware Zero-scan Engine): offline
 * file guard for downloaded files.
 *
 * Pipeline (all integer, 0 malloc, bounded static state):
 *   1. Sniff magic vs extension hint: format spoofing detection
 *      (.pdf/.jpg/.zip/.md/.png/...).
 *   2. Deep embedded-payload scan: PE (MZ + e_lfanew -> "PE\0\0"),
 *      ELF, DEX, shebang/script tags anywhere in the body, appended
 *      ZIP end-of-central-directory (polyglot carriers).
 *   3. Sliding-block Shannon entropy in Q16 fixed point (256 B blocks,
 *      128 B step): packed/encrypted/stego regions stand out as
 *      near-8.0 bit/byte blocks. (Approach comparison: the float
 *      shannon_entropy_bpb() in compression/entropy.c was REJECTED for
 *      this core because the v13 C11 discipline is 0-float; a Q16
 *      integer log2 table gives identical decisions.)
 *   4. MalHDC-2048 structural fingerprint (hyper_space HDC bundle over
 *      64 sampled chunks) compared against a known-bad fingerprint
 *      table built from canonical PE/ELF/DEX/script templates.
 *   5. CAPA-style behaviour rules (static rule table): every matched
 *      rule contributes risk; verdict CLEAN/SUSPICIOUS/MALICIOUS.
 *   6. SHA3-256 digest of the whole file + optional SLH-DSA-SHAKE-128f
 *      sidecar verification, and VNM1 receipts for the scan report.
 *   7. Bilingual (VI/EN) step-by-step explanation rendering.
 *
 * DGM >=3 approaches compared:
 *   1. Signature AV database / cloud lookup: REJECTED - no egress,
 *      stale by construction, unbounded memory.
 *   2. Full emulation detonator: REJECTED at this layer - chrono_sandbox
 *      (security/chrono_sandbox.c) owns behavioural detonation; VAZE is
 *      the cheap static gate in front of it.
 *   3. Static magic+entropy+MalHDC+rules (this module): CHOSEN -
 *      deterministic, <1 ms on scanner-sized inputs, 0 allocations.
 */
#ifndef VINEXT_FILE_GUARD_H
#define VINEXT_FILE_GUARD_H

#include <stddef.h>
#include <stdint.h>
#include "../core/hyper_space.h"

#define FG_ENTROPY_BLOCK   256u
#define FG_ENTROPY_STEP    128u
#define FG_MALHDC_SAMPLES  64u
#define FG_MAX_KNOWN       8u

enum { FG_OK = 0, FG_E_ARG = -1 };

/* Sniffed / extension file kinds. */
enum {
    FG_KIND_UNKNOWN = 0, FG_KIND_PDF, FG_KIND_JPG, FG_KIND_PNG,
    FG_KIND_ZIP, FG_KIND_PE, FG_KIND_ELF, FG_KIND_DEX,
    FG_KIND_SCRIPT, FG_KIND_TEXT, FG_KIND_MD
};

/* Finding flags (bitmask). */
enum {
    FG_F_EXT_MISMATCH   = 1u << 0,  /* extension disagrees with magic   */
    FG_F_EMBED_PE       = 1u << 1,
    FG_F_EMBED_ELF      = 1u << 2,
    FG_F_EMBED_DEX      = 1u << 3,
    FG_F_EMBED_SCRIPT   = 1u << 4,
    FG_F_POLYGLOT       = 1u << 5,  /* two formats in one body          */
    FG_F_HIGH_ENTROPY   = 1u << 6,  /* a block above FG_ENTROPY_HI_Q16  */
    FG_F_APPENDED_ZIP   = 1u << 7,  /* EOCD present                     */
    FG_F_KNOWN_MATCH    = 1u << 8   /* MalHDC close to a known template */
};

#define FG_ENTROPY_HI_Q16  491520u   /* 7.5 bits/byte in Q16             */
#define FG_KNOWN_HAM_MAX   700u      /* hamming <= this = known family   */

enum { FG_CLEAN = 0, FG_SUSPICIOUS = 1, FG_MALICIOUS = 2 };

typedef struct {
    uint8_t  kind_sniff;
    uint8_t  kind_ext;
    uint32_t flags;
    uint32_t rule_mask;              /* bit i -> CAPA rule i+1 matched   */
    uint32_t n_pe, n_elf, n_dex, n_script;
    int64_t  first_pe_off, first_elf_off, first_dex_off, first_script_off;
    uint32_t entropy_max_q16;
    uint32_t entropy_mean_q16;
    uint32_t entropy_blocks;
    uint32_t entropy_hi_blocks;
    int32_t  risk_pct;               /* 0..100                           */
    int32_t  risk_q15;
    uint8_t  verdict;                /* FG_CLEAN / FG_SUSPICIOUS / FG_MALICIOUS */
    uint8_t  digest[32];             /* SHA3-256 of the scanned body     */
    hs_hv_t  malhdc;                 /* structural fingerprint           */
    int32_t  nearest_known;          /* template index, -1 = none close  */
    uint32_t nearest_ham;
    uint64_t elapsed_ns;             /* measured scan wall time          */
} fg_report_t;

/* Scan a memory image. ext_hint is the file extension without dot
 * ("pdf", "jpg", ...; NULL/"" = unknown). 0-malloc, reentrant. */
int fg_scan(const uint8_t *buf, size_t len, const char *ext_hint,
            fg_report_t *rep);

/* Extension -> kind (case-insensitive, leading dot allowed). */
uint8_t fg_kind_from_ext(const char *ext);

/* MalHDC-2048 fingerprint of a body (also used for the known table). */
void fg_fingerprint(const uint8_t *buf, size_t len, hs_hv_t *out);

/* Build/compare against the canonical known-bad template table.
 * Returns the nearest template index and *ham_out, or -1 when the
 * closest template is farther than FG_KNOWN_HAM_MAX. */
int32_t fg_nearest_known(const hs_hv_t *fp, uint32_t *ham_out);

/* Q16 Shannon entropy of one block (65536 = 1 bit/byte; max 524288). */
uint32_t fg_entropy_q16(const uint8_t *buf, size_t len);

/* Human explanation, lang 0 = Viet, 1 = English. Writes a NUL-terminated
 * multi-line report; returns bytes written (cap-bounded). */
int fg_explain(const fg_report_t *rep, int lang, char *out, size_t cap);

/* SLH-DSA sidecar verification over the scanned body (FIPS 205).
 * Returns 1 = valid signature, 0 = invalid. */
int fg_verify_sidecar(const uint8_t pk32[32], const uint8_t *sig,
                      const uint8_t *buf, size_t len);

/* VNM1 receipt for a scan report, signed SLH-DSA from a 48-byte seed.
 * receipt_ser receives the 84-byte VNM1 record, pk_out the public key,
 * sig_out the SLH_SIG_BYTES signature. Returns FG_OK on success. */
int fg_receipt_sign(const fg_report_t *rep, const uint8_t seed48[48],
                    uint8_t receipt_ser[84], uint8_t pk_out[32],
                    uint8_t *sig_out);

#endif /* VINEXT_FILE_GUARD_H */
