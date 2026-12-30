/*
 * ViNext v13.0 — VHSR (ViNext Hyper-Space Router): HDC-2048 hypervector
 * routing over the whole MCP tool surface + Programmatic Tool Calling
 * ("code mode") with multiverse-law vetting and SLH-DSA receipts.
 *
 * Routing: every registered MCP tool is hashed into a 2048-bit
 * hypervector (hyper_space HDC primitive) from its name + keyword
 * stream: each token becomes a deterministic PRNG hypervector and all
 * token vectors are majority-bundled (bag of tokens, order-free). A natural-language query is encoded the same
 * way; Top-k routing = smallest Hamming distance over the table.
 * The table lives in caller-provided static storage (no malloc); a
 * route costs 37 * 32 popcounts after one query encode.
 *
 * Code mode: a .vn program (<= VHSR_PROG_BYTES, caller's static
 * buffer) of `call <tool> [args]` steps executed sequentially through
 * a caller-supplied dispatch callback. Before anything runs, the
 * whole program is vetted by a multiverse-law world (dual-theory SMT
 * consistency + CRC gate at alpha = 0.01); a denied program executes
 * nothing. The run ends with a VNM1-style receipt (qe_receipt_t)
 * signed SLH-DSA-SHAKE-128f over the program digest + output digest,
 * verifiable by anyone holding the 32-byte public key.
 *
 * DGM >=3 approaches compared (AGENTS.md mandate):
 *   1. TF-IDF / cosine over float vectors: REJECTED - float banned in
 *      the C11 core, needs a mutable corpus across the language border.
 *   2. Embedding model call (remote LLM): REJECTED - network egress,
 *      non-deterministic, unusable offline / in the sandbox capsule.
 *   3. HDC-2048 integer hypervectors (this module): CHOSEN - zero
 *      float, fixed static table, deterministic, <1k popcounts/route,
 *      and the same primitive the rest of the tree already trusts.
 *
 * Zero-allocation: all state in caller structs / small stack frames;
 * hot working set = registry table (caller static) + 4 KiB counters.
 */
#ifndef VINEXT_VHSR_ROUTER_H
#define VINEXT_VHSR_ROUTER_H

#include <stddef.h>
#include <stdint.h>
#include "hyper_space.h"
#include "../security/security.h"   /* slh_pk_t / slh_sig_t */

#define VHSR_MAX_TOOLS   64u
#define VHSR_NAME_LEN    48u
#define VHSR_KEYWORDS_LEN 128u
#define VHSR_TOPK        3u
#define VHSR_MAX_STEPS   8u
#define VHSR_PROG_BYTES  16384u   /* static code-mode program budget (16 KiB) */
#define VHSR_STEP_OUT    512u
#define VHSR_CRC_ALPHA_Q15 327    /* alpha = 0.01 in Q15 (32767 * 0.01) */

enum {
    VHSR_OK        =  0,
    VHSR_E_ARG     = -1,
    VHSR_E_FULL    = -2,   /* registry capacity reached                  */
    VHSR_E_PROG    = -3,   /* program exceeds the 16 KiB static budget   */
    VHSR_E_DENIED  = -4,   /* multiverse-law gate denied the program     */
    VHSR_E_STEP    = -5    /* a dispatch step failed                     */
};

typedef struct {
    char     name[VHSR_NAME_LEN];
    char     keywords[VHSR_KEYWORDS_LEN];
    hs_hv_t  vec;                    /* HDC-2048 tool fingerprint        */
} vhsr_entry_t;

typedef struct {
    vhsr_entry_t tools[VHSR_MAX_TOOLS];
    uint32_t     n_tools;
} vhsr_registry_t;

/* Route result: up to VHSR_TOPK hits, ascending Hamming distance. */
typedef struct {
    uint32_t idx[VHSR_TOPK];
    uint32_t ham[VHSR_TOPK];
    uint32_t n;                      /* hits filled (<= VHSR_TOPK)         */
    uint64_t elapsed_ns;             /* encode + scan, physical clock      */
} vhsr_route_t;

/* Code-mode dispatch callback: run one step, write a short textual
 * result into out[cap]. Returns 0 on success. */
typedef int (*vhsr_exec_fn)(void *ctx, const char *tool, const char *args,
                            char *out, size_t cap);

typedef struct {
    uint32_t steps_seen;
    uint32_t steps_ok;
    uint32_t steps_rejected;
    int32_t  risk_pct;               /* cumulative law proposal risk 0..100 */
    int32_t  risk_q15;               /* same, Q15                          */
    int32_t  threshold_q15;          /* CRC threshold (alpha = 0.01)       */
    int      gate;                   /* ML_GATE_* verdict                  */
    int      require_sat;            /* @require dual-SMT consistency      */
    char     final[VHSR_STEP_OUT];   /* last step output (or denial note)  */
    uint8_t  program_digest[32];     /* SHA3-256 of the program text       */
    uint8_t  output_digest[32];      /* SHA3-256 of concatenated outputs   */
    uint8_t  receipt_ser[84];        /* serialized VNM1-style record       */
    uint8_t  sig[SLH_SIG_BYTES];     /* SLH-DSA signature over the record  */
    uint8_t  pk[SLH_PK_BYTES];       /* SLH-DSA public key for the receipt */
    int      receipt_ok;             /* 1 when sign produced a record      */
} vhsr_code_report_t;

/* ------------------------------------------------------------- registry -- */
/* Register one tool: copies name/keywords and builds its HDC-2048
 * fingerprint. Returns VHSR_E_FULL at capacity. */
int vhsr_register(vhsr_registry_t *reg, const char *name, const char *keywords);

/* Build the default registry mirroring mcp/server.mjs (37 tools after
 * v13.0: 33 pre-existing + vinext_route / vinext_code_mode /
 * vinext_file_scan / vinext_chrono_sandbox). Returns tool count. */
uint32_t vhsr_build_default(vhsr_registry_t *reg);

/* v14.0 OMEGA SOVEREIGN registry: build_default + vinext_secret_redact
 * / vinext_approve_action / vinext_browser_act = 40 tools. */
uint32_t vhsr_build_default_v14(vhsr_registry_t *reg);

/* Encode free text into an HDC-2048 hypervector (token PRNG vectors,
 * position-permuted, majority bundle). Empty text -> zero vector. */
void vhsr_encode_text(const char *text, hs_hv_t *out);

/* Index of `name` in the registry, or UINT32_MAX when absent. */
uint32_t vhsr_find(const vhsr_registry_t *reg, const char *name);

/* Top-3 routing of a natural-language query. *elapsed_ns in the result
 * is measured with the q_entropy physical clock (honest wall time on
 * the host; callers must not hard-code a <1 us claim). */
vhsr_route_t vhsr_route(const vhsr_registry_t *reg, const char *query);

/* ------------------------------------------------------------- code mode - */
/* Vet + execute a code-mode program.
 *   program     : steps separated by '\n', each `call <tool> [args]`
 *                 or `<tool> [args]`; '#' lines are comments.
 *   exec_fn/ctx : dispatch callback (NULL -> steps are recorded as
 *                 deferred, output text = the tool name).
 *   seed48      : when non-NULL, the run receipt is SLH-DSA signed
 *                 with the key derived from these 48 bytes and the
 *                 public key reported in rep->pk; when NULL the
 *                 receipt fields stay zero (receipt_ok = 0).
 * Returns VHSR_OK only when the law gate allowed the program and
 * every step succeeded. On VHSR_E_DENIED nothing was executed. */
int vhsr_code_exec(const vhsr_registry_t *reg, const char *program,
                   vhsr_exec_fn exec_fn, void *ctx,
                   const uint8_t seed48[48],
                   vhsr_code_report_t *rep);

#endif /* VINEXT_VHSR_ROUTER_H */
