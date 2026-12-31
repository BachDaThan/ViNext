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
#define VHSR_TOPK        3u       /* v13.0 fixed Top-3 (byte-stable)         */
#define VHSR_TOPK_CONF   3u       /* v14.2: confident route returns Top-3    */
#define VHSR_TOPK_WIDE   5u       /* v14.2: ambiguous route widens to Top-5  */
#define VHSR_CONF_HAM    700u     /* v14.2 default confidence threshold (of
                                     * 2048 bits: rank-1 Hamming <= 700 = the
                                     * query is specific enough for Top-3; a
                                     * larger distance means the query is
                                     * ambiguous and the window widens)      */
#define VHSR_MAX_STEPS   8u
#define VHSR_PROG_BYTES  16384u   /* static code-mode program budget (16 KiB) */
#define VHSR_STEP_OUT    512u
#define VHSR_CRC_ALPHA_Q15 327    /* alpha = 0.01 in Q15 (32767 * 0.01) */

/* ---- v14.2 Pre-Flight Scope Gate ----------------------------------------
 * Every registry entry carries the capability mask of what the tool can
 * touch. `vhsr_route_adaptive()` drops any tool whose execution would
 * leave `allowed_scope_mask` BEFORE any ranking happens, so a read-only
 * caller never even sees a write/delete tool in its Top-K. Semantics
 * mirror the in-tree capability vocabulary:
 *   SCOPE_NET       network egress (fetch / search / remote pack ops)
 *   SCOPE_FS_WRITE  writes or deletes files / leaves the sandbox stub
 *   SCOPE_CRYPTO    signs / handles keys or secret material
 *   SCOPE_BROWSER   drives a browser surface or renders untrusted DOM
 *   SCOPE_SANDBOX   executes / emulates sandboxed or native programs
 *   SCOPE_READONLY  compute-only, observation-only (default class)
 */
#define SCOPE_NET       (1u << 0)
#define SCOPE_FS_WRITE  (1u << 1)
#define SCOPE_CRYPTO    (1u << 2)
#define SCOPE_BROWSER   (1u << 3)
#define SCOPE_SANDBOX   (1u << 4)
#define SCOPE_READONLY  (1u << 5)

enum {
    VHSR_OK        =  0,
    VHSR_E_ARG     = -1,
    VHSR_E_FULL    = -2,   /* registry capacity reached                  */
    VHSR_E_PROG    = -3,   /* program exceeds the 16 KiB static budget   */
    VHSR_E_DENIED  = -4,   /* multiverse-law gate denied the program     */
    VHSR_E_STEP    = -5,   /* a dispatch step failed                     */
    VHSR_E_SCOPE   = -6    /* pre-flight scope gate blocked the route    */
};

typedef struct {
    char     name[VHSR_NAME_LEN];
    char     keywords[VHSR_KEYWORDS_LEN];
    uint32_t scope_mask;             /* SCOPE_* capabilities of the tool */
    hs_hv_t  vec;                    /* HDC-2048 tool fingerprint        */
} vhsr_entry_t;

typedef struct {
    vhsr_entry_t tools[VHSR_MAX_TOOLS];
    uint32_t     n_tools;
} vhsr_registry_t;

/* Route result: ascending Hamming distance.
 * v13.0 users read idx[0..n-1] with n <= VHSR_TOPK (3) — unchanged.
 * v14.2 grows the arrays to the widest adaptive window (Top-5) so a
 * widened route never needs a second result struct, and adds the
 * confidence / scope telemetry filled by vhsr_route_adaptive(). */
typedef struct {
    uint32_t idx[VHSR_TOPK_WIDE];
    uint32_t ham[VHSR_TOPK_WIDE];
    uint32_t n;                      /* hits returned: 3 (confident) or 5
                                      * (ambiguous); 0 = scope denied      */
    uint64_t elapsed_ns;             /* encode + scan, physical clock      */
    /* ---- v14.2 adaptive window telemetry ---- */
    uint32_t confidence_q15;         /* 32767 = certain, 0 = no signal     */
    uint32_t confidence_threshold;   /* threshold used for the decision    */
    uint32_t scope_allowed_mask;     /* mask the gate ran with             */
    uint32_t scope_rejected;         /* tools filtered before ranking      */
    uint32_t widened;                /* 1 when Top-5 was chosen            */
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
 * fingerprint. Returns VHSR_E_FULL at capacity. Scope mask = 0 (unknown,
 * treated as "no declared capability" by the gate). */
int vhsr_register(vhsr_registry_t *reg, const char *name, const char *keywords);

/* v14.2: register one tool together with its SCOPE_* capability mask.
 * The mask is OR'd into the entry and is what the pre-flight scope gate
 * filters on. */
int vhsr_register_scoped(vhsr_registry_t *reg, const char *name,
                         const char *keywords, uint32_t scope_mask);

/* v14.2: override the scope mask of an already-registered tool (index
 * from vhsr_find()). Returns VHSR_OK or VHSR_E_ARG. */
int vhsr_set_scope(vhsr_registry_t *reg, uint32_t idx, uint32_t scope_mask);

/* v14.2: does this entry's scope mask fit the caller's allowed mask?
 * A tool with scope_mask == 0 (nothing declared) is always permitted so
 * legacy registrations keep routing; a declared tool must have every
 * capability bit inside `allowed`. SCOPE_READONLY tools are permitted
 * only when the caller also allows SCOPE_READONLY (verify-only tools are
 * still filtered out of a sandbox-only mask). */
int vhsr_scope_permitted(uint32_t tool_scope, uint32_t allowed_mask);

/* v14.2: canonical capability mask for a tool name (single source of
 * truth for both default registries). Unknown names -> SCOPE_READONLY. */
uint32_t vhsr_scope_of(const char *name);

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

/* v14.2 adaptive routing with a pre-flight scope gate:
 *   1. drop every entry whose scope_mask leaves `allowed_scope_mask`
 *      (vhsr_scope_permitted) BEFORE any ranking;
 *   2. rank the survivors by ascending Hamming distance;
 *   3. if the rank-1 hit has ham <= confidence_threshold return exactly
 *      VHSR_TOPK_CONF (3) hits; otherwise the query is ambiguous and the
 *      window widens to VHSR_TOPK_WIDE (5) hits so a target sitting at
 *      rank 4-5 is never missed;
 *   4. confidence_q15 = (2048 - ham1) * 32767 / 2048 (0 when no hit).
 * Pass confidence_threshold = 0 to use VHSR_CONF_HAM (700).
 * Pass allowed_scope_mask = 0 to use the safe read-only default
 * (SCOPE_READONLY), i.e. a mask that never permits a declared
 * write/crypto/browser/net/sandbox capability.
 * The result arrays hold the widest window (VHSR_TOPK_WIDE = 5) and
 * `n` is the number of hits actually returned (3 confident, 5 widened,
 * 0 when the scope gate rejected every tool). idx[0..2] are therefore
 * identical to the v13.0 Top-3 for confident queries. 0 malloc, 0 float,
 * physical-clock timing. */
vhsr_route_t vhsr_route_adaptive(const vhsr_registry_t *reg,
                                 const char *query,
                                 uint32_t allowed_scope_mask,
                                 uint32_t confidence_threshold);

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
