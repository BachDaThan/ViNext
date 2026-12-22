#ifndef VINEXT_GENESIS_COSMOS_H
#define VINEXT_GENESIS_COSMOS_H

#include "../ai_train/omni_lexicon.h"
#include "../core/domain_functor.h"
#include "../core/dgm_archive.h"
#include "../core/evolve_engine.h"
#include "../core/omni_num.h"
#include "../core/scratch_arena.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.1 — GENESIS-COSMOS: self-evolving civilization arena
 *
 * Five co-evolving roles on the GENESIS-CIVITAS economy (65,536 credits,
 * conservation enforced by ev_civitas_move):
 *   Proposer  — frames tasks (fee GOVERNORS -> PROPOSERS at epoch start),
 *   Solver    — computes answers, verifies before accepting,
 *   Toolsmith — forges a judge tool the first time a pattern is used,
 *   Adversary — poisons a share of prompts; a poisoned prompt that the
 *               judge catches is REPELLED (not counted as a trial),
 *   Judge     — final re-verification; only judge-accepted answers become
 *               CRC trials (hard_failures stay 0 by construction).
 *
 * Coverage: 14 domains — 13 named (Math-Logic .. Agriculture-IoT) plus
 * the zero-shot carrier (40 novel situations that synthesize dynamic
 * domains 11..255 through the category-theory functor), >=10 languages
 * plus text-slang variants. 240 public exercises + 80 hidden holdout.
 *
 * DGM >=3 approaches compared for scenario synthesis:
 *   1. deterministic template x seed generator (CHOSEN): bit-identical
 *      replay, no catalog to drift, holdout derived from a disjoint
 *      index space the public loop never touches,
 *   2. static catalog tables: rejected — 320 x localized strings in RAM
 *      busts the 64 KB scratch discipline and invites silent edits,
 *   3. PRNG-scrambled prompts: rejected — non-reproducible benchmarks
 *      break conformal exchangeability between rounds.
 *
 * 0 malloc on the hot path: arena + static tables only.
 */

#define GC_LANGS            10u
#define GC_DOMAINS          14u      /* 13 named + 1 zero-shot carrier  */
#define GC_ROLES             5u
#define GC_PUBLIC          240u
#define GC_HOLDOUT          80u
#define GC_ZERO_SHOT        40u
#define GC_PROMPT_MAX      104u
#define GC_SLUG_MAX         20u

typedef enum {
    GCJ_SMT = 0,        /* Difference-Logic claim re-proved            */
    GCJ_ARITH = 1,      /* integer identity                             */
    GCJ_HASH = 2,       /* SHA3-256 digest match                        */
    GCJ_ASYM = 3,       /* complexity bound check                       */
    GCJ_WIRE = 4,       /* NUM-3 encode/decode round-trip               */
    GCJ_QUIZ = 5,       /* computed answer key                          */
    GCJ_SAD = 6,        /* game reflex: cooldown readiness              */
    GCJ_GATE = 7,       /* narrative anti-resurrection gate             */
    GCJ_CIVITAS = 8,    /* economy conservation move                    */
    GCJ_MFOTL = 9,      /* policy verdict replay                        */
    GCJ_VITALS = 10,    /* healthcare threshold                         */
    GCJ_SENSOR = 11,    /* agriculture/IoT threshold                    */
    GCJ_AFFINE = 12,    /* affine skill oracle check                    */
    GCJ_ZEROSHOT = 13   /* dynamic-domain synthesis verdict             */
} gc_judge_t;

typedef struct {
    uint16_t id;
    uint8_t  domain;                 /* 0..13                           */
    uint8_t  lang;                   /* 0..9                            */
    uint8_t  zero_shot;              /* 1 = synthesizes domain 11..255  */
    uint16_t situ;                   /* zero-shot situation index       */
    uint8_t  slang;                  /* 1 = text-slang variant          */
    char     slug[GC_SLUG_MAX];
    char     prompt[GC_PROMPT_MAX];
    gc_judge_t judge;
    int64_t  a, b, c;                /* judge-specific operands         */
} gc_scenario_t;

typedef struct {
    ev_civitas_t civ;                /* 65,536-credit ledger            */
    dgm_qd_t     qd;                 /* behavioral archive + QD score   */
    hyper_router_t router;           /* EVOLVE-BLOCK strategy registry  */
    scratch_arena_t *arena;          /* shared <=64 KB scratch          */
    omni_lexicon_t  *lx;             /* lexicon receiving new skills    */
    df_spec_t        specs[GC_ZERO_SHOT]; /* zero-shot state graphs     */
    uint8_t          spec_used[GC_ZERO_SHOT];

    uint8_t          tools_used[14];      /* per-arena tool-forged flags */

    /* run accounting */
    uint32_t trials, hard_failures, loss_sum;
    uint32_t attacks, attacks_repelled;
    uint32_t skills_minted, domains_added;
    uint32_t public_ran, holdout_ran;
    uint32_t tools_forged;
    uint64_t rng;
    float    qd_baseline;            /* QD at round start (init round)  */
} gc_arena_t;

void gc_arena_init(gc_arena_t *a, omni_lexicon_t *lx, scratch_arena_t *sa,
                   uint64_t seed);

/* Deterministic scenario synthesis (holdout=0 public / 1 hidden). */
void gc_make_scenario(gc_scenario_t *s, uint16_t idx, int holdout);

/* Localized prompt (+ optional slang) — fills s->prompt/slug. */
void gc_render_prompt(gc_scenario_t *s);

/* Public judge entry (used by tests for poison-regression checks). */
int  gc_judge_scenario(const gc_arena_t *a, const gc_scenario_t *s);

/* Execute the five-role economy + judge for ONE scenario.
 * Returns 1 = trial accepted (loss appended), 0 = repelled/skipped. */
int  gc_run_scenario(gc_arena_t *a, gc_scenario_t *s, int *loss_out);

/* Run a whole split; writes corpus files (verbose JSON vs NUM-3 wire)
 * when corpus_prefix != NULL. Returns trials executed. */
uint32_t gc_run_split(gc_arena_t *a, int holdout, uint32_t count,
                      const char *corpus_prefix);

/* Invention pass: mint skills for judge patterns proven this run and
 * synthesize dynamic domains for new zero-shot situations. Returns
 * skills_minted delta + domains delta via out params. */
void gc_invent(gc_arena_t *a, uint32_t *skills_out, uint32_t *domains_out);

/* QD score / baseline helpers (dgm_qd_score wrapper). */
float gc_qd(const gc_arena_t *a);

/* One JSON line report (trials/hard/crc fields + cosmos extras) into
 * out; conforms to scripts/conformal_gate.mjs --world schema plus the
 * cosmos metrics. Returns length. */
int  gc_report_json(const gc_arena_t *a, char *out, size_t cap);

#endif /* VINEXT_GENESIS_COSMOS_H */
