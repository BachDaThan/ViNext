/*
 * ViNext v13.0 — VHSR router + code mode implementation.
 * See core/vhsr_router.h for the design contract. Zero malloc, zero
 * float; the only crypto used is the in-tree FIPS 202 SHA3-256 and
 * FIPS 205 SLH-DSA via security/q_entropy.c receipt helpers.
 */
#include "vhsr_router.h"
#include "multiverse_law.h"
#include "../security/q_entropy.h"
#include <string.h>
#include <time.h>

static uint64_t vhsr_mix64(uint64_t x) {
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27; x *= 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}


/* Monotonic-ish nanosecond stamp for route timing (C11 timespec_get;
 * the scan it brackets is pure integer work, so this stays honest). */
static uint64_t vhsr_now_ns(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) == 0) return qe_physical_ns();
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int vhsr_is_tok(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}
static char vhsr_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

/* Deterministic 2048-bit hypervector for one token: FNV-1a hash feeds
 * a splitmix64 stream, one 64-bit word per HDC word slot. */
static void vhsr_token_vec(const char *tok, size_t len, hs_hv_t *out) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)(uint8_t)vhsr_lower(tok[i]);
        h *= 1099511628211ULL;
    }
    uint64_t s = vhsr_mix64(h ^ 0x9e3779b97f4a7c15ULL) | 1ULL;
    for (uint32_t w = 0; w < HS_HDC_WORDS; w++) {
        s += 0x9e3779b97f4a7c15ULL;
        out->w[w] = vhsr_mix64(s);
    }
}

void vhsr_encode_text(const char *text, hs_hv_t *out) {
    uint16_t cnt[HS_HDC_BITS];
    hs_hv_t tv;
    memset(cnt, 0, sizeof(cnt));
    memset(out, 0, sizeof(*out));
    if (!text) return;
    uint32_t ntok = 0;
    const char *p = text;
    while (*p) {
        while (*p && !vhsr_is_tok(*p)) p++;
        if (!*p) break;
        const char *t0 = p;
        while (*p && vhsr_is_tok(*p)) p++;
        size_t len = (size_t)(p - t0);
        if (len == 0) continue;
        vhsr_token_vec(t0, len, &tv);
        /* bag-of-tokens bundle: no position permute, so word ORDER in
         * the query does not matter (tool routing is a matching task,
         * not a phrase task); first-token tie-break still applies. */
        uint32_t shift = 0;
        for (uint32_t w = 0; w < HS_HDC_WORDS; w++) {
            uint64_t x = tv.w[w];
            uint32_t base = w * 64u;
            while (x) {
                uint32_t b = (uint32_t)(__builtin_ctzll(x));
                cnt[(base + b + shift) & (HS_HDC_BITS - 1u)]++;
                x &= x - 1;
            }
        }
        ntok++;
        if (ntok >= 4096u) break;
    }
    if (ntok == 0) return;
    for (uint32_t w = 0; w < HS_HDC_WORDS; w++) {
        uint64_t word = 0;
        for (uint32_t b = 0; b < 64u; b++) {
            uint32_t idx = w * 64u + b;
            uint16_t c = cnt[idx];
            int bit;
            if (c * 2u > ntok) bit = 1;
            else if (c * 2u < ntok) bit = 0;
            else bit = (int)((vhsr_mix64(0xc0ffee123456789ULL + w) >> b) & 1ULL); /* fixed tie vector: order-free */
            if (bit) word |= 1ULL << b;
        }
        out->w[w] = word;
    }
}

static void vhsr_copy(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    if (cap == 0) return;
    while (src && src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

int vhsr_register_scoped(vhsr_registry_t *reg, const char *name,
                         const char *keywords, uint32_t scope_mask) {
    if (!reg || !name || !name[0]) return VHSR_E_ARG;
    if (reg->n_tools >= VHSR_MAX_TOOLS) return VHSR_E_FULL;
    vhsr_entry_t *e = &reg->tools[reg->n_tools];
    vhsr_copy(e->name, sizeof(e->name), name);
    vhsr_copy(e->keywords, sizeof(e->keywords), keywords ? keywords : "");
    e->scope_mask = scope_mask;
    /* fingerprint from name + keywords (name tokens weighted first) */
    char buf[VHSR_NAME_LEN + VHSR_KEYWORDS_LEN + 2];
    size_t ni = strlen(e->name), ki = strlen(e->keywords);
    memcpy(buf, e->name, ni);
    buf[ni] = ' ';
    memcpy(buf + ni + 1, e->keywords, ki);
    buf[ni + 1 + ki] = '\0';
    vhsr_encode_text(buf, &e->vec);
    reg->n_tools++;
    return VHSR_OK;
}

int vhsr_register(vhsr_registry_t *reg, const char *name, const char *keywords) {
    return vhsr_register_scoped(reg, name, keywords, 0u);
}

int vhsr_set_scope(vhsr_registry_t *reg, uint32_t idx, uint32_t scope_mask) {
    if (!reg || idx >= reg->n_tools) return VHSR_E_ARG;
    reg->tools[idx].scope_mask = scope_mask;
    return VHSR_OK;
}

int vhsr_scope_permitted(uint32_t tool_scope, uint32_t allowed_mask) {
    /* Nothing declared -> legacy entry, keep routing (v13 pins). */
    if (tool_scope == 0u) return 1;
    /* Every declared capability must be inside the caller's mask. */
    return (tool_scope & ~allowed_mask) == 0u;
}

uint32_t vhsr_find(const vhsr_registry_t *reg, const char *name) {
    if (!reg || !name) return UINT32_MAX;
    for (uint32_t i = 0; i < reg->n_tools; i++)
        if (strcmp(reg->tools[i].name, name) == 0) return i;
    return UINT32_MAX;
}


#if defined(__x86_64__)
#pragma GCC target("popcnt")
static uint32_t vhsr_hamming_fast(const hs_hv_t *a, const hs_hv_t *b) {
    uint32_t s = 0;
    for (uint32_t w = 0; w < HS_HDC_WORDS; w++)
        s += (uint32_t)__builtin_popcountll(a->w[w] ^ b->w[w]);
    return s;
}
#elif defined(__aarch64__)
static uint32_t vhsr_hamming_fast(const hs_hv_t *a, const hs_hv_t *b) {
    uint32_t s = 0;
    for (uint32_t w = 0; w < HS_HDC_WORDS; w++)
        s += (uint32_t)__builtin_popcountll(a->w[w] ^ b->w[w]);
    return s;
}
#endif

vhsr_route_t vhsr_route(const vhsr_registry_t *reg, const char *query) {
    vhsr_route_t r;
    memset(&r, 0, sizeof(r));
    hs_hv_t qv;
    vhsr_encode_text(query ? query : "", &qv);
    uint64_t t0 = vhsr_now_ns();
    uint32_t best_idx[VHSR_TOPK] = {0, 0, 0};
    uint32_t best_ham[VHSR_TOPK];
    for (uint32_t k = 0; k < VHSR_TOPK; k++) best_ham[k] = UINT32_MAX;
    uint32_t n = reg ? reg->n_tools : 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t h;
#if defined(__x86_64__) || defined(__aarch64__)
        h = vhsr_hamming_fast(&qv, &reg->tools[i].vec);
#else
        h = hs_hdc_hamming(&qv, &reg->tools[i].vec);
#endif
        /* insertion into the small top-k list, ascending */
        uint32_t pos = VHSR_TOPK;
        for (uint32_t k = 0; k < VHSR_TOPK; k++)
            if (h < best_ham[k]) { pos = k; break; }
        if (pos < VHSR_TOPK) {
            for (uint32_t k = VHSR_TOPK - 1; k > pos; k--) {
                best_ham[k] = best_ham[k - 1];
                best_idx[k] = best_idx[k - 1];
            }
            best_ham[pos] = h;
            best_idx[pos] = i;
        }
    }
    r.n = n < VHSR_TOPK ? n : VHSR_TOPK;
    for (uint32_t k = 0; k < r.n; k++) { r.idx[k] = best_idx[k]; r.ham[k] = best_ham[k]; }
    uint64_t t1 = vhsr_now_ns();
    r.elapsed_ns = (t1 >= t0) ? (t1 - t0) : 0;
    return r;
}

/* v14.2 adaptive routing: pre-flight scope gate, then ascending Hamming
 * ranking, then a dynamic Top-K window (3 when rank-1 is confident,
 * 5 when the query is ambiguous). 0 malloc, 0 float. */
vhsr_route_t vhsr_route_adaptive(const vhsr_registry_t *reg,
                                 const char *query,
                                 uint32_t allowed_scope_mask,
                                 uint32_t confidence_threshold) {
    vhsr_route_t r;
    memset(&r, 0, sizeof(r));
    if (confidence_threshold == 0u) confidence_threshold = VHSR_CONF_HAM;
    if (allowed_scope_mask == 0u) allowed_scope_mask = SCOPE_READONLY;
    r.confidence_threshold = confidence_threshold;
    r.scope_allowed_mask = allowed_scope_mask;

    hs_hv_t qv;
    vhsr_encode_text(query ? query : "", &qv);
    uint64_t t0 = vhsr_now_ns();

    uint32_t best_idx[VHSR_TOPK_WIDE];
    uint32_t best_ham[VHSR_TOPK_WIDE];
    for (uint32_t k = 0; k < VHSR_TOPK_WIDE; k++) {
        best_idx[k] = 0;
        best_ham[k] = UINT32_MAX;
    }
    uint32_t n = reg ? reg->n_tools : 0;
    uint32_t survivors = 0;
    for (uint32_t i = 0; i < n; i++) {
        /* ---- pre-flight scope gate: filter BEFORE ranking ---- */
        if (!vhsr_scope_permitted(reg->tools[i].scope_mask,
                                  allowed_scope_mask)) {
            r.scope_rejected++;
            continue;
        }
        survivors++;
        uint32_t h;
#if defined(__x86_64__) || defined(__aarch64__)
        h = vhsr_hamming_fast(&qv, &reg->tools[i].vec);
#else
        h = hs_hdc_hamming(&qv, &reg->tools[i].vec);
#endif
        uint32_t pos = VHSR_TOPK_WIDE;
        for (uint32_t k = 0; k < VHSR_TOPK_WIDE; k++)
            if (h < best_ham[k]) { pos = k; break; }
        if (pos < VHSR_TOPK_WIDE) {
            for (uint32_t k = VHSR_TOPK_WIDE - 1; k > pos; k--) {
                best_ham[k] = best_ham[k - 1];
                best_idx[k] = best_idx[k - 1];
            }
            best_ham[pos] = h;
            best_idx[pos] = i;
        }
    }

    uint32_t fill = survivors < VHSR_TOPK_WIDE ? survivors : VHSR_TOPK_WIDE;
    for (uint32_t k = 0; k < fill; k++) {
        r.idx[k] = best_idx[k];
        r.ham[k] = best_ham[k];
    }
    /* dynamic window: confident rank-1 -> Top-3, ambiguous -> Top-5 */
    if (fill > 0u && best_ham[0] > confidence_threshold) r.widened = 1u;
    uint32_t window = r.widened ? VHSR_TOPK_WIDE : VHSR_TOPK_CONF;
    r.n = fill < window ? fill : window;
    if (fill > 0u) {
        uint32_t d = best_ham[0] >= HS_HDC_BITS ? 0u
                                                : (HS_HDC_BITS - best_ham[0]);
        r.confidence_q15 = (uint32_t)(((uint64_t)d * 32767ULL) / HS_HDC_BITS);
    }
    uint64_t t1 = vhsr_now_ns();
    r.elapsed_ns = (t1 >= t0) ? (t1 - t0) : 0;
    return r;
}

/* ---- v14.2 per-tool capability map (pre-flight scope gate datums) ----
 * DGM >=3 approaches compared before writing this table:
 *   1. Scope inferred from the query text (keyword matching): REJECTED
 *      - a user asking "delete my file" would grant itself the scope its
 *      own prompt asked for; the gate must be data, not prompt-derived.
 *   2. A scope registry built from the live MCP descriptors in JS:
 *      REJECTED - the C11 router must stay standalone (used by the CLI,
 *      the v13 tool and the code-mode path without node), and a JS-side
 *      table could diverge from the C table that ranks.
 *   3. A static per-name capability table compiled into the router
 *      (this): CHOSEN - single source of truth next to the registry,
 *      zero runtime cost, auditable in one screen. Unknown names fall
 *      back to SCOPE_READONLY (never a wider capability than declared:
 *      the conservative default for a name nobody classified yet).
 * Faction read: Ascetics kept the table one bitmask per entry (no strings
 * at route time); Expansionists wanted scopes to compose additively
 * (bitmask OR does); Wardens required "unknown != permitted"; Synthesists
 * folded the table into vhsr_scope_of() so both registries share it.
 */
uint32_t vhsr_scope_of(const char *name) {
    if (!name || !name[0]) return SCOPE_READONLY;
    /* ---- network egress drivers (declared for future tools; a
     *      registry entry that reaches the network must carry this) ---- */
    if (strcmp(name, "vinext_pkg_install") == 0) return SCOPE_NET | SCOPE_FS_WRITE;
    /* ---- host write / delete surface (persists outside a temp dir) ---- */
    if (strcmp(name, "vinext_frontier_query") == 0) return SCOPE_FS_WRITE;
    if (strcmp(name, "vinext_frontier_distill") == 0) return SCOPE_FS_WRITE | SCOPE_CRYPTO;
    /* ---- crypto / signing ---- */
    if (strcmp(name, "vinext_qdice") == 0) return SCOPE_CRYPTO;
    if (strcmp(name, "vinext_multiverse_law") == 0) return SCOPE_CRYPTO;
    /* ---- browser surface ---- */
    if (strcmp(name, "vinext_browser_act") == 0) return SCOPE_BROWSER;
    /* ---- execution / sandbox (spawns or emulates a program) ---- */
    if (strcmp(name, "compile_vinext") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "run_vinext") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "evolve_optimize") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "vinext_auto_repair") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "vinext_bench_c") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "vinext_vericode_check") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "vinext_emit_target") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "vinext_code_mode") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "vinext_chrono_sandbox") == 0) return SCOPE_SANDBOX;
    if (strcmp(name, "vinext_hardware_compile") == 0) return SCOPE_SANDBOX;
    /* ---- human-gated sensitive action (commits / rolls back state) ---- */
    if (strcmp(name, "vinext_approve_action") == 0)
        return SCOPE_FS_WRITE | SCOPE_SANDBOX;
    /* Everything else in the registry is pure compute / observation. */
    return SCOPE_READONLY;
}

/* Default registry: mirrors mcp/server.mjs TOOLS order (33 legacy +
 * 4 v13 additions at the end). Keywords are routing hints only. */
uint32_t vhsr_build_default(vhsr_registry_t *reg) {
    static const char *const names[VHSR_MAX_TOOLS] = {
        "compile_vinext", "run_vinext", "parse_multilingual",
        "evolve_optimize", "verify_diff_bound", "hash_blake3",
        "vinext_ast_slice", "vinext_export_gbnf", "vinext_auto_repair",
        "vinext_fmt_wire", "vinext_vericode_check", "vinext_bench_c",
        "vinext_emit_target", "vinext_kg_query", "vinext_pkg_search",
        "vinext_anti_unify", "vinext_frontier_query",
        "vinext_frontier_distill", "vinext_meta_objective",
        "vinext_omega_status", "vinext_os_status",
        "vinext_hardware_compile", "vinext_wetware_encode",
        "vinext_quantum_matter", "vinext_num_pipe",
        "vinext_history_top3", "vinext_soma_pulse", "vinext_qdice",
        "vinext_vacuum_sea", "vinext_hyper_space", "vinext_world_tree",
        "vinext_causal_weaver", "vinext_multiverse_law",
        "vinext_route", "vinext_code_mode", "vinext_file_scan",
        "vinext_chrono_sandbox",
    };
    static const char *const kw[VHSR_MAX_TOOLS] = {
        "compile source vietnamese multilingual native elf",
        "run execute vinext program output",
        "parse translate vietnamese multilingual anchor",
        "evolve optimize fuzz gems fast json",
        "verify diff bound smt proof interval",
        "hash blake3 sha3 digest text hex",
        "ast slice function source range extract",
        "export gbnf grammar llm constrained",
        "auto repair fix cayley graph equation",
        "format wire num3 soma pulse checksum",
        "vericode check require ensure proof certificate",
        "benchmark bench token savings bpe tokens",
        "emit target backend wasm elf pe binary",
        "knowledge graph kg query entities",
        "package search registry capability catalog",
        "anti unify pattern generalization egraph",
        "frontier query knowledge latest verified",
        "frontier distill rule witness verified claim",
        "meta objective fitness weights telemetry",
        "omega status version tools ready binaries",
        "os status kernel iso drivers ready",
        "hardware compile substrate photonic thermo modes gate",
        "wetware encode neural spike mea aer",
        "quantum matter vqe qec molecule photonic",
        "num pipe token codec route encode decode",
        "history top3 session similar hdc kolmogorov",
        "soma pulse interoception body wire encode decode",
        "quantum dice roll entropy physical tamper receipt slh",
        "vacuum sea zx mps qubit quantum simulation bell ghz",
        "hyper space octonion conformal geometric algebra hdc",
        "world tree branch fork cow merkle dag worlds",
        "causal weaver whatif counterfactual causality temporal",
        "multiverse law world rules smt conformal gate gwp sign",
        "route routing top3 similar tools defer loading context",
        "code mode programmatic tool calling program steps receipt",
        "file scan malware polyglot entropy guard suspicious",
        "chrono sandbox time travel honeypot rollback emulation",
    };
    if (!reg) return 0;
    memset(reg, 0, sizeof(*reg));
    for (uint32_t i = 0; i < 37u; i++)
        (void)vhsr_register_scoped(reg, names[i], kw[i], vhsr_scope_of(names[i]));
    return reg->n_tools;
}

/* v14.0 registry: the 37 tools above + the three OMEGA SOVEREIGN
 * tools (secret shield, approval gate, browser actuator) = 40. The
 * v13 surface (37) stays untouched for byte-stable v13 pins. */
uint32_t vhsr_build_default_v14(vhsr_registry_t *reg) {
    static const char *const names[] = {
        "vinext_secret_redact",
        "vinext_approve_action",
        "vinext_browser_act",
    };
    static const char *const kw[] = {
        "secret redact pii shield api key bearer token mask wire safe",
        "approve action human gate pending challenge verhoeff nonce rollback money msg exec shell",
        "browser act dom set of mark toon compress prompt injection firewall hidden isolate",
    };
    if (!reg) return 0;
    (void)vhsr_build_default(reg);
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        (void)vhsr_register_scoped(reg, names[i], kw[i],
                                   vhsr_scope_of(names[i]));
    return reg->n_tools;
}

/* ------------------------------------------------------------- code mode - */

/* Built-in world law for code-mode programs (multiverse-law DSL). */
static const char VHSR_LAW[] =
    "world CodeMode {\n"
    "  var risk : [0, 100]\n"
    "  var steps : [0, 8]\n"
    "  @require steps >= 1\n"
    "  @require risk <= 90\n"
    "  @ensure risk <= 90\n"
    "}\n";

/* Per-tool intrinsic risk (percent). Unknown tools are maximally risky. */
static int32_t vhsr_step_risk(const vhsr_registry_t *reg, const char *tool) {
    if (vhsr_find(reg, tool) == UINT32_MAX) return 95;
    if (strcmp(tool, "vinext_route") == 0) return 2;
    if (strcmp(tool, "vinext_code_mode") == 0) return 30;
    if (strcmp(tool, "vinext_qdice") == 0) return 6;
    if (strcmp(tool, "vinext_file_scan") == 0) return 25;
    if (strcmp(tool, "vinext_chrono_sandbox") == 0) return 45;
    if (strcmp(tool, "evolve_optimize") == 0) return 20;
    if (strcmp(tool, "run_vinext") == 0) return 15;
    return 8;
}

int vhsr_code_exec(const vhsr_registry_t *reg, const char *program,
                   vhsr_exec_fn exec_fn, void *ctx,
                   const uint8_t seed48[48], vhsr_code_report_t *rep) {
    if (!reg || !program || !rep) return VHSR_E_ARG;
    memset(rep, 0, sizeof(*rep));
    size_t plen = strlen(program);
    if (plen > VHSR_PROG_BYTES) return VHSR_E_PROG;
    sha3_256((const uint8_t *)program, plen, rep->program_digest);

    /* ---- pass 1: parse steps, accumulate law proposal risk ---- */
    char step_tool[VHSR_MAX_STEPS][VHSR_NAME_LEN];
    char step_args[VHSR_MAX_STEPS][128];
    uint32_t nsteps = 0;
    int32_t risk = 0;
    const char *p = program;
    while (*p && nsteps < VHSR_MAX_STEPS) {
        const char *eol = p;
        while (*eol && *eol != '\n') eol++;
        /* trim [p,eol) */
        const char *b = p, *e = eol;
        while (b < e && (*b == ' ' || *b == '\t' || *b == '\r')) b++;
        while (e > b && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
        if (b < e && *b != '#') {
            /* optional leading "call" keyword */
            if ((size_t)(e - b) >= 5 && memcmp(b, "call ", 5) == 0) b += 5;
            while (b < e && (*b == ' ' || *b == '\t')) b++;
            size_t tl = 0;
            while (b + tl < e && vhsr_is_tok(b[tl]) && tl + 1 < VHSR_NAME_LEN) tl++;
            size_t cn = 0;
            while (cn < tl && cn + 1 < VHSR_NAME_LEN) { step_tool[nsteps][cn] = b[cn]; cn++; }
            step_tool[nsteps][cn] = '\0';
            const char *a = b + tl;
            while (a < e && (*a == ' ' || *a == '\t')) a++;
            size_t an = 0;
            while (a < e && an + 1 < sizeof(step_args[nsteps])) step_args[nsteps][an++] = *a++;
            step_args[nsteps][an] = '\0';
            if (cn > 0) {
                risk += vhsr_step_risk(reg, step_tool[nsteps]);
                nsteps++;
            }
        }
        p = (*eol == '\n') ? eol + 1 : eol;
    }
    rep->steps_seen = nsteps;
    if (risk > 100) risk = 100;
    rep->risk_pct = risk;
    rep->risk_q15 = risk * 32767 / 100;

    /* ---- law vetting: dual SMT + CRC gate (alpha = 0.01) ---- */
    ml_world_t w;
    size_t off = 0;
    int prc = ml_parse_world(VHSR_LAW, &w, &off);
    if (prc != ML_PARSE_OK) { rep->gate = ML_GATE_DENY_INCONSISTENT; return VHSR_E_DENIED; }
    ml_verdict_t vd = ml_verify_world(&w);
    rep->require_sat = vd.require_sat;
    /* CRC calibration on compliant reference traces: at alpha=0.01 the
     * conformal quantile of an all-zero compliant score set is 0, so
     * ANY law violation (score > 0) denies the program. */
    static const int32_t calib[99] = {0};
    rep->threshold_q15 = ml_crc_calibrate(calib, 99, VHSR_CRC_ALPHA_Q15);
    int64_t proposal[2];
    proposal[0] = risk;      /* var 0: risk  */
    proposal[1] = (int64_t)nsteps; /* var 1: steps */
    int32_t score = 0;
    rep->gate = ml_gate(&w, proposal, rep->threshold_q15, &score);
    (void)score;
    if (!vd.require_sat || rep->gate != ML_GATE_ALLOW || nsteps == 0) {
        rep->steps_rejected = nsteps;
        vhsr_copy(rep->final, sizeof(rep->final),
                  "DENIED by multiverse-law gate (CRC alpha=0.01): nothing executed");
        return VHSR_E_DENIED;
    }

    /* ---- pass 2: execute through the dispatch callback ---- */
    uint8_t out_digest[32];
    memset(out_digest, 0, sizeof(out_digest));
    sha3_256((const uint8_t *)"", 0, out_digest); /* joint output hash seed */
    for (uint32_t i = 0; i < nsteps; i++) {
        char out[VHSR_STEP_OUT];
        out[0] = '\0';
        int rc = 0;
        if (exec_fn) rc = exec_fn(ctx, step_tool[i], step_args[i], out, sizeof(out));
        else vhsr_copy(out, sizeof(out), step_tool[i]); /* deferred record */
        if (rc != 0) {
            rep->steps_rejected++;
            vhsr_copy(rep->final, sizeof(rep->final), out[0] ? out : "STEP-FAILED");
            return VHSR_E_STEP;
        }
        rep->steps_ok++;
        /* fold output into the joint digest: H = SHA3(H || out) */
        uint8_t buf[32 + VHSR_STEP_OUT];
        memcpy(buf, out_digest, 32);
        size_t ol = strlen(out);
        memcpy(buf + 32, out, ol);
        sha3_256(buf, 32 + ol, out_digest);
        vhsr_copy(rep->final, sizeof(rep->final), out);
    }
    memcpy(rep->output_digest, out_digest, 32);

    /* ---- VNM1-style SLH-DSA receipt over the run ---- */
    if (seed48) {
        slh_pk_t pk; slh_sk_t sk;
        qe_receipt_keygen(seed48, &pk, &sk);
        memcpy(rep->pk, pk.raw, SLH_PK_BYTES);
        qe_receipt_t r;
        memset(&r, 0, sizeof(r));
        memcpy(r.magic, QE_RECEIPT_MAGIC, 4);
        r.seq = rep->steps_ok;
        r.sides = reg->n_tools;
        r.result = (uint32_t)(out_digest[0] | (out_digest[1] << 8) |
                              (out_digest[2] << 16) | ((uint32_t)out_digest[3] << 24));
        memcpy(r.chain_tip, rep->program_digest, 32);
        memcpy(r.entropy_digest, rep->output_digest, 32);
        slh_sig_t sig;
        if (qe_receipt_sign(&sk, &r, &sig) == 0) {
            qe_receipt_serialize(&r, rep->receipt_ser, sizeof(rep->receipt_ser));
            memcpy(rep->sig, sig.raw, SLH_SIG_BYTES);
            rep->receipt_ok = 1;
        }
        memset(&sk, 0, sizeof(sk));
    }
    return VHSR_OK;
}
