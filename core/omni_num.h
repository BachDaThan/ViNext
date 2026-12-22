#ifndef VINEXT_OMNI_NUM_H
#define VINEXT_OMNI_NUM_H

#include "../ai_train/ai_train.h"
#include "../security/security.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v9.0 OMNI-SYNTHESIS — NUM-3 Lossless Structural Isomorphism Wire
 * ---------------------------------------------------------------------------
 * Maps Logic/Code AST, Natural Language (VI/EN/JA/KO), 3D SDF graphics,
 * Formant audio, and Life/IoT payloads onto clustered decimal coordinate
 * strings whose clusters are 1-3 digits wide (one token on every mainstream
 * global tokenizer: GPT o200k, Claude, Gemini, DeepSeek, Qwen).
 *
 *   [Domain 0..15].[Concept 000..999].[Structure 000..999].[Param 000..999]
 *        .[Checksum Verhoeff 00..99][~LLL.NNN.d1.d2....dN]
 *
 * The optional payload section carries an arbitrary byte string losslessly:
 *   LLL = payload byte length (001..999)
 *   NNN = number of base-1000 clusters (exactly 3 digits each)
 *   d_i = one base-1000 digit of the big-endian base-256 -> base-1000
 *         conversion of the payload bytes (leading clusters may be "000")
 *
 * Integrity: the two-digit checksum is a *chained* Verhoeff double check
 * (dihedral group D5) over every decimal digit of the wire, so single-digit
 * edits, insertions, deletions and transpositions are rejected.
 *
 * Domain map (v9.0):
 *   0 Logic / Code AST        1 Life (100 schedule, 200 finance, 300 style,
 *                                400 health, 500 IoT)   2 Natural language
 *   3 3D SDF graphics         4 Formant audio            5..15 reserved
 *
 * Hyper-router (4 tiers, all static RAM, 0 malloc):
 *   T0 ZTA bypass        greeting dictionary / verified NUM-3 codes decode
 *                        in place with 0 LLM tokens.
 *   T1 Out-of-context    oversized raw payloads park in a local static buffer;
 *      handle H:000..999 the AI only manipulates the short numeric handle.
 *   T2 Latent-HDC        a 2048-bit HDC vector tunnels straight through while
 *      tunnel            an MFOTL monitor (security/mfotl_media.c) audits the
 *                        context tag and fails closed on cross-context
 *                        poisoning / recent secret reads.
 *   T3 Creative          novel requests with no local answer awaken the
 *      awakening         frontier AI (never hallucinated locally).
 */

#define ON_WIRE_MAX        4096u
#define ON_PAYLOAD_MAX     999u   /* LLL is 3 decimal digits */
#define ON_DOMAIN_COUNT    256u   /* v10.0: 0..15 static + 11..255 dynamic slots */

typedef enum {
    ON_DOMAIN_LOGIC  = 0,  /* Logic / Code AST */
    ON_DOMAIN_LIFE   = 1,  /* Life: schedule 100, finance 200, style 300, health 400, IoT 500 */
    ON_DOMAIN_NL     = 2,  /* Natural language VI/EN/JA/KO */
    ON_DOMAIN_SDF    = 3,  /* 3D SDF graphics */
    ON_DOMAIN_AUDIO  = 4,  /* Formant audio */
    ON_DOMAIN_TELEMETRY = 5,
    ON_DOMAIN_ROBOTICS  = 6,
    ON_DOMAIN_KG        = 7,
    ON_DOMAIN_SKILL     = 8,
    ON_DOMAIN_RECEIPT   = 9,
    ON_DOMAIN_OS        = 10,
    ON_DOMAIN_QUANTUM   = 11,
    ON_DOMAIN_WETWARE   = 12,
    ON_DOMAIN_MATTER    = 13,
    ON_DOMAIN_FUSION    = 14,
    ON_DOMAIN_RESERVED  = 15
} on_domain_t;

typedef struct {
    uint8_t  domain;                       /* 0..255 (v10.0) */
    uint16_t concept, structure, param;    /* 0..999 each */
    uint8_t  payload[ON_PAYLOAD_MAX];
    size_t   payload_len;                  /* 0 = header-only wire */
} on_code_t;

/* ---- Verhoeff dihedral-group D5 checksum (chained double digit) ---- */
uint8_t on_verhoeff_digit(const char *digits, size_t n);          /* 0..9, 0xFF on bad input */
int     on_verhoeff_valid(const char *digits, size_t n);          /* whole string incl. check digit */

/* ---- Lossless NUM-3 codec ---- */
int  on_encode(const on_code_t *c, char *out, size_t cap);         /* 0 = ok */
int  on_decode(const char *wire, on_code_t *out);                  /* verifies checksum, 0 = ok */
int  on_verify(const char *wire);                                  /* 1 = structurally valid + checksum */
int  on_encode_bytes(uint8_t domain, uint16_t concept, uint16_t structure,
                     uint16_t param, const void *bytes, size_t len,
                     char *out, size_t cap);
/* Decode payload as text into out (NUL-terminated). Returns payload len or -1. */
int  on_decode_text(const char *wire, char *out, size_t cap);

/* Rough local token estimate used for 0-token accounting (ASCII ~4 chars/tok). */
uint64_t on_est_tokens(size_t bytes);

/* ---- 4-tier hyper-router ---- */
#define ON_DICT_MAX       48
#define ON_HANDLE_MAX     32
#define ON_HANDLE_BYTES   512
#define ON_T1_TEXT_MIN    224u   /* characters that force T1 parking */
#define ON_T1_BLOB_MIN    96u    /* raw bytes that force T1 parking */

typedef enum {
    ON_T0_BYPASS     = 0,
    ON_T1_HANDLE     = 1,
    ON_T2_HDC_TUNNEL = 2,
    ON_T3_CREATIVE   = 3
} on_tier_t;

typedef struct {
    char key[64];    /* dictionary phrase or verified NUM-3 wire */
    char reply[160]; /* local canned answer served with 0 LLM tokens */
} on_dict_entry_t;

typedef struct {
    uint16_t id;                 /* handle id 0..999 ("H:%03u") */
    uint16_t len;
    uint8_t  used;
    uint64_t last_touch;
    uint8_t  data[ON_HANDLE_BYTES];
} on_handle_slot_t;

/* ---- EVOLVE-BLOCK: meta-harness bandit over tool-calling strategies --- */
#define ON_BLOCK_MAX    8u
#define ON_STRAT_MAX    4u
#define ON_BLOCK_ID_MAX 16u

typedef struct {
    char     id[ON_BLOCK_ID_MAX];
    uint16_t ok[ON_STRAT_MAX];    /* successes per strategy             */
    uint16_t fail[ON_STRAT_MAX];  /* failures per strategy              */
    uint8_t  n_strat;             /* 2..ON_STRAT_MAX                    */
    uint8_t  active;              /* currently selected strategy        */
    uint8_t  epsilon_pct;         /* exploration rate 0..100            */
    uint8_t  round_robin;         /* exploration cursor                 */
} on_block_t;

typedef struct {
    on_dict_entry_t   dict[ON_DICT_MAX];
    size_t            dict_len;
    on_handle_slot_t  handles[ON_HANDLE_MAX];
    uint16_t          next_handle;
    mfotl_mon_t       audit;      /* MFOTL behavioural monitor (fail-closed) */
    uint64_t          now_ms;
    char              context[24];/* current context tag (cross-context guard) */
    uint64_t          t0_hits, t1_hits, t2_hits, t3_hits, t2_denied;
    uint64_t          tokens_saved;
    on_block_t        blocks[ON_BLOCK_MAX];  /* EVOLVE-BLOCK registry    */
    uint8_t           n_blocks;
} hyper_router_t;

typedef struct {
    const char    *text;       /* optional request text */
    const void    *blob;       /* optional raw payload */
    size_t         blob_len;
    const hdc_vec_t *hdc;      /* optional 2048-bit latent vector */
    const char    *origin_ctx; /* optional source context of the HDC (T2 guard) */
    uint64_t       now_ms;     /* event time for the MFOTL audit window */
} on_request_t;

typedef struct {
    on_tier_t tier;
    char      handle[12];      /* "H:042" when tier == T1 */
    char      local_reply[176];/* served locally when tier == T0 */
    int       audit_ok;        /* T2: 1 = MFOTL allowed the tunnel */
    int       awaken;          /* T3: 1 = escalate to frontier AI */
    uint64_t  tokens_saved;
} on_route_t;

void      hyper_router_init(hyper_router_t *r);
int       hyper_router_add_entry(hyper_router_t *r, const char *key, const char *reply);
void      hyper_router_set_context(hyper_router_t *r, const char *ctx, uint64_t now_ms);
on_tier_t hyper_router_route(hyper_router_t *r, const on_request_t *req, on_route_t *out);
/* Fetch a parked T1 payload back by handle ("H:042" or "042"). NULL if absent. */
const on_handle_slot_t *hyper_router_handle(const hyper_router_t *r, const char *handle);

/* ---- EVOLVE-BLOCK meta-harness (v10.1) --------------------------------
 * DGM >=3 approaches compared for the outer-loop strategy selector:
 *   1. epsilon-greedy over per-strategy success counts (CHOSEN): O(1)
 *      update, deterministic with an injected rng, fail-closed on ties
 *      (exploit the incumbent, never flip on zero evidence),
 *   2. UCB1 optimism: rejected — unbounded bonus on tiny counts lets an
 *      adversarial early failure lock exploration for thousands of pulls,
 *   3. Thompson sampling (Beta): rejected — needs a PRNG stream inside
 *      the hot router and is untestable bit-deterministically under ASan.
 */
int  hyper_router_block_add(hyper_router_t *r, const char *id,
                            uint8_t n_strat, uint8_t epsilon_pct);
/* Observe the outcome of one execution of a strategy inside a block;
 * re-selects `active` epsilon-greedily. 0 = ok. */
int  hyper_router_block_observe(hyper_router_t *r, const char *id,
                                uint8_t strat, int ok, uint64_t rng);
/* Laplace-smoothed empirical best (pure query, no mutation). */
int  hyper_router_block_best(const hyper_router_t *r, const char *id,
                             uint8_t *strat_out);
/* Current active strategy (what the harness should call next). */
int  hyper_router_block_active(const hyper_router_t *r, const char *id,
                               uint8_t *strat_out);

#endif
