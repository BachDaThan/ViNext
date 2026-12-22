#ifndef VINEXT_GENESIS_HERMES_H
#define VINEXT_GENESIS_HERMES_H

#include "../ai_train/omni_lexicon.h"
#include "../security/security.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.0 — Pillar 3: GENESIS-HERMES (ultra-light native agent layer)
 *
 * Compresses the closed-loop learning essence of a Hermes-style agent into
 * a C11 core that fits well under 1 MB RAM with ZERO malloc on the hot path:
 *
 *  1. Dialectic User Model — preference scores + an aggregate HDC 2048-bit
 *     user vector (FlashDB-compatible kinds live in hdc_memory.c; here we
 *     keep the session-resident dialectic state). `gh_context` pumps at
 *     most GH_CTX_BUDGET_TOKENS (~40) tokens of live context per chat turn.
 *
 *  2. Verified Numeric Skills — a solved procedure (RPN) is turned into an
 *     OMNI-LEXICON NUM-3 code ONLY after a three-way proof:
 *       (a) E-Graph congruence: canonical form is extracted from the same
 *           e-graph as the original (rewrite-closed, sound),
 *       (b) independent oracle: exhaustive bounded evaluation v0..v2 in
 *           [GH_EVAL_LO, GH_EVAL_HI] must agree on every point, and for
 *           affine forms a symbolic coefficient proof is used instead,
 *       (c) SMT difference-logic: the declared precondition box must be
 *           satisfiable and, for affine single/dual-variable skills, the
 *           result bound is PROVEN by refutation (dl_prove_diff).
 *     Every accepted skill stores an IEEE-CRC32 audit tag. Fail-closed:
 *     any failed gate mints nothing (no self-poisoning memory).
 *
 *  3. GENESIS-AMBIENT — zero-LLM-token habit shortcuts (ZTA tier of the
 *     hyper-router): event -> NUM-3 action wire, guarded by an MFOTL
 *     monitor. Sensitive actions (money_*, msg_*, ...) are hard-locked
 *     until an explicit confirmation lands inside the approval window.
 *     Idle autophagy (ol_autophagy) self-compresses the dictionary.
 *
 * DGM >=3 approaches compared for the context pump:
 *   1. full transcript resend      — ~1.5k tokens/turn: rejected (cost),
 *   2. RAG over FlashDB            — needs embeddings + malloc + ranker:
 *      rejected (weight, latency),
 *   3. ranked NUM-3 preference pump + 32-word HDC identity tag (CHOSEN):
 *      O(k) score scan, byte-stable, 0 malloc, ~40 tokens hard budget.
 */

#define GH_MAX_PREFS        48u
#define GH_MAX_HABITS       24u
#define GH_MAX_SKILLS       32u
#define GH_CTX_BUDGET_TOK   40u     /* hard token budget for gh_context   */
#define GH_EVT_MAX          40u
#define GH_WIRE_MAX         64u
#define GH_TERM_MAX         48u
#define GH_EVAL_LO          (-4)
#define GH_EVAL_HI          4
#define GH_PREF_SAT         32000   /* score ceiling (int16 headroom)     */

typedef enum {
    GH_OK       = 0,
    GH_NOMATCH  = -1,   /* no habit for this event (not an error)        */
    GH_DENY     = -2,   /* MFOTL lock: sensitive action not confirmed    */
    GH_INVALID  = -3
} gh_status_t;

typedef struct {
    uint8_t  domain;
    uint16_t concept, structure, param;
    int16_t  score;                 /* dialectic preference strength      */
} gh_pref_t;

typedef struct {
    char    event[GH_EVT_MAX];      /* prefix-matched ambient event       */
    char    wire[GH_WIRE_MAX];      /* NUM-3 action wire (0-token)        */
    char    action[24];             /* MFOTL policy action (write_file /
                                     * money_* / msg_* / net_send ...)    */
    uint8_t sensitive;              /* 1 = MFOTL confirmation required    */
} gh_habit_t;

typedef struct {
    uint16_t idx;                   /* omni_lexicon entry index          */
    uint32_t crc;                   /* IEEE-CRC32(canonical || oracle)    */
    uint8_t  proved;                /* 2 = symbolic, 1 = bounded oracle   */
    char     term[GH_TERM_MAX];
} gh_skill_t;

typedef struct {
    /* dialectic user model */
    hdc_vec_t  recent[16];          /* last-used entry vectors (ring)     */
    uint8_t    n_recent;
    gh_pref_t  prefs[GH_MAX_PREFS];
    size_t     n_prefs;
    uint64_t   observations;

    /* verified numeric skills */
    gh_skill_t skills[GH_MAX_SKILLS];
    size_t     n_skills;
    size_t     skills_rejected;

    /* GENESIS-AMBIENT */
    gh_habit_t habits[GH_MAX_HABITS];
    size_t     n_habits;
    uint64_t   ambient_denied;
    uint64_t   ambient_dispatched;
    mfotl_mon_t mon;
} genesis_hermes_t;

void gh_init(genesis_hermes_t *gh);

/* ---- 1. dialectic memory ---------------------------------------------- */
/* Record that the user/agent exercised a lexicon code; folds its HDC vector
 * into the dialectic identity and bumps its preference score. 0 = ok. */
int gh_observe_use(genesis_hermes_t *gh, const omni_lexicon_t *lx,
                   uint8_t domain, uint16_t con, uint16_t stru, uint16_t par);

/* Emit a <= GH_CTX_BUDGET_TOK token context line:
 *   gh1|p:<wire>+<score>,...|u:<8-hex>|n:<obs>
 * Returns bytes written (0 = nothing to say). Enforces the budget. */
size_t gh_context(const genesis_hermes_t *gh, const omni_lexicon_t *lx,
                  char *out, size_t cap);

/* ---- 2. verified numeric skills --------------------------------------- */
/* Evaluate RPN over vars[0..2]. 0 = ok, <0 = malformed / div0 / overflow. */
int gh_rpn_eval(const char *rpn, const int64_t vars[3], int64_t *out);

/* Full proof pipeline WITHOUT minting (pure verifier):
 *   canon_out <- E-Graph minimal form; *crc_out <- CRC32 audit tag;
 *   *proved   <- 2 symbolic (affine coeff proof) / 1 bounded oracle.
 * 0 = proven, <0 = rejected (fail-closed). */
int gh_skill_verify(const char *rpn, char *canon_out, size_t cap,
                    uint32_t *crc_out, uint8_t *proved);

/* Verify then mint into the lexicon (layer L_DRQ) as a NUM-3 code.
 * On success *wire_out (optional) receives the NUM-3 wire. 0 = ok. */
int gh_skill_mint(genesis_hermes_t *gh, omni_lexicon_t *lx,
                  const char *term, const char *gloss, const char *rpn,
                  char *wire_out, size_t wire_cap);

/* ---- 3. GENESIS-AMBIENT ------------------------------------------------ */
/* action: MFOTL policy name for sensitive habits (NULL -> "write_file").
 * Non-sensitive habits ignore it. */
int  gh_habit_add(genesis_hermes_t *gh, const char *event,
                  const char *wire, const char *action, int sensitive);
/* Dispatch a habit (prefix match). GH_OK writes the wire; GH_DENY when a
 * sensitive habit lacks a fresh MFOTL approval; GH_NOMATCH otherwise. */
gh_status_t gh_ambient_dispatch(genesis_hermes_t *gh, const char *event,
                                uint64_t now_ms, char *wire_out, size_t cap);
/* Record user confirmation into the MFOTL approval window. */
void gh_ambient_confirm(genesis_hermes_t *gh, uint64_t now_ms,
                        const char *target);
/* Idle-time dictionary self-cleanup. Returns merged codes. */
size_t gh_idle_autophagy(genesis_hermes_t *gh, omni_lexicon_t *lx,
                         size_t *pairs_checked);

#endif /* VINEXT_GENESIS_HERMES_H */
