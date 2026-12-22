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

/* ------------------------------------------------ multiverse (v10.3) --
 * Everettian multiverse: GC_WORLDS >=4 worldlines run ALTERNATELY inside
 * the one shared <=64 KB scratch arena (each world holds only constants +
 * counters — the arena, QD archive and lexicon stay singular). Every
 * worldline carries its OWN physical constants:
 *   cpu_mhz      — simulated CPU speed (cycle accounting per trial),
 *   compress_pct — token-compression aggressiveness (wire verbosity),
 *   explore_pct  — adventurousness (adversary attack cadence),
 *   safety_pct   — tightness of the defense-in-depth golden re-derivation.
 *
 * The Golden Defense (safety_pct >= 50): before a trial ships, the system
 * re-derives the scenario from its id (gc_make_scenario) and compares the
 * (a, b, c) triple — a CONSISTENT attack (the adversary swaps in another
 * scenario's self-consistent triple, which passes any per-judge check) is
 * caught pre-trial and repelled. Worlds below the threshold ship such
 * attacks; the conformal layer then records hard_failures > 0 and the
 * branch is ELIMINATED in the winner election (dead branches never gate).
 *
 * DGM >=3 approaches compared for worldline isolation:
 *   1. constants+counters per world with ONE shared arena/QD/lexicon
 *      (CHOSEN): fits the <=64 KB scratch discipline — worlds alternate
 *      through the same arena using scoped scratch staging per trial;
 *   2. a full gc_arena_t per world: rejected — the QD archive alone is
 *      ~130 KB, x4 worlds busts static RAM by an order of magnitude;
 *   3. process-level worlds (fork/exec): rejected — no fork exists in
 *      the freestanding core and the wormhole would need a wire protocol
 *      instead of direct struct merges.
 */
#define GC_WORLDS           4u

typedef struct {
    char     name[12];
    uint32_t cpu_mhz;
    uint8_t  compress_pct;
    uint8_t  explore_pct;
    uint8_t  safety_pct;
    /* per-world accounting (arena totals are the sum) */
    uint64_t rng;
    uint32_t trials, hard, loss;
    uint32_t attacks, repelled, consistent_attacks, golden_catches;
    uint32_t cycles;             /* simulated CPU cycles (cpu-scaled)   */
    uint32_t situations;         /* distinct zero-shot situations hit   */
    uint8_t  situ_seen[GC_ZERO_SHOT];
    uint16_t skills_seen;        /* bitmask over the14 judge kinds      */
    uint32_t wire_bytes, verbose_bytes;
    uint8_t  dead;               /* hard > 0 -> eliminated branch        */
    uint32_t score;              /* winner-election composite           */
} gc_world_t;

/* Kardashev-Ω ascension evidence (levels I..V). */
typedef struct {
    uint8_t  level;              /* highest level fully evidenced       */
    /* I — coverage of all24 grand domains (lexicon + society agents)   */
    uint32_t l1_domains;
    /* II — autophagy CPU/self-code optimization                        */
    uint32_t autophagy_pairs, autophagy_merged;
    uint32_t cycles_r1, cycles_r2; /* per-trial efficiency across epochs */
    /* III — self-generated .vn microcode for unseen domains            */
    uint32_t vn_synthesized;
    /* IV — EVOLVE-BLOCK self-edit + cross-universe MFOTL laws          */
    uint32_t bandit_updates, laws, law_violations;
    /* V — Holographic Omega Mind (HDC hypergraph distillation)         */
    uint32_t mind_nodes, mind_edges;
} gc_kardashev_t;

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

    /* multiverse (v10.3):4 worldlines + wormhole bookkeeping */
    gc_world_t worlds[GC_WORLDS];
    uint8_t    winner;               /* elected worldline index         */
    uint32_t   wormhole_ops;         /* bridge records written          */
    uint32_t   consistent_shipped;   /* consistent attacks that shipped */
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

/* =================== multiverse / wormhole (v10.3) =================== */

/* Initialize the4 worldlines with their distinct physical constants. */
void gc_worlds_init(gc_arena_t *a);

/* Run ONE scenario inside worldline wid (alternate execution in the
 * shared arena). holdout selects the id space for golden re-derivation.
 * Returns1 = CRC trial recorded,0 = repelled (attack stopped). */
int  gc_run_world(gc_arena_t *a, gc_scenario_t *s, int *loss_out,
                  uint8_t wid, int holdout);

/* Run `count` scenario ids through worldline wid. prefix (optional)
 * writes the world's verbose/wire corpora for BPE measurement.
 * Returns trials executed. */
uint32_t gc_run_world_split(gc_arena_t *a, uint8_t wid, int holdout,
                            uint32_t count, const char *prefix);

/* Elect the winning worldline: dead branches (hard > 0) are excluded;
 * score = skills*100 + situations*50 + (hard==0 ?1000 :0). Ties go to
 * the lower index (prime incumbency). Returns the winner index. */
uint8_t  gc_elect_winner(gc_arena_t *a);

/* Wormhole Bridge over HDC FlashDB v2 (hdcmem): migrate the winner's
 * dynamic domains into the prime lexicon (df_ingest), trade its NUM-3
 * compression tech, and record every operation to the bridge db.
 * Dead branches are recorded as eliminated. Returns ops written, -1 on
 * bridge failure. */
int  gc_wormhole_merge(gc_arena_t *a, hdcmem_db_t *bridge);

/* Append one record to the open bridge db (role migrations etc.). */
int  gc_wormhole_note(gc_arena_t *a, hdcmem_db_t *bridge, const char *text);

/* Evaluate the Kardashev-Ω ladder level (I..V) from multiverse +
 * autophagy + synthesis + society + mind evidence. Society is passed
 * opaquely as a void* to keep the header free of society.h. */
uint8_t  gc_kardashev_evaluate(gc_arena_t *a, const void *society,
                               gc_kardashev_t *out);

/* Full OMEGA run:4 worldlines -> winner -> wormhole -> Kardashev ->
 * society -> ast-opt corpus -> seed-atlas timing. Fills st with every
 * number the report gate needs. Returns0 on success. */
typedef struct {
    /* multiverse */
    uint32_t worlds_alive, worlds_dead, winner;
    uint32_t winner_trials, winner_hard, winner_loss;
    uint32_t attacks_total, repelled_total, consistent_attacks;
    uint32_t merged_domains, wormhole_ops, branches_merged;
    uint32_t skills_new;              /* NUM-3 skills minted this run   */
    /* kardashev */
    uint8_t  kardashev_level;
    uint32_t l1_domains, autophagy_pairs, autophagy_merged;
    uint32_t cycles_r1, cycles_r2, vn_synthesized;
    uint32_t bandit_updates, bandit_flipped, laws, law_violations;
    uint32_t mind_nodes, mind_edges;
    /* society */
    uint32_t agents, mitosis, specialists, academy_grads;
    uint32_t royalties, royalty_rejected, gini_moves, escrow_locked;
    uint32_t guilds, council_seats;
    /* ast/DSL optimization */
    uint32_t ao_rules_fired, ao_exprs, ao_exprs_shrunk;
    uint32_t ao_toks_in, ao_toks_out;
    /* seed atlas */
    uint32_t sa_bytes, sa_entries, sa_find_ok;
    uint32_t sa_derive_ns;             /* average derive latency         */
    /* economy / scratch */
    uint32_t civitas_conserved, arena_peak, scratch_ok;
    /* v10.4 Red Queen factions + ecology */
    uint32_t fac_wars, fac_synth, fac_promotions, fac_demotions;
    uint32_t fac_field_duties, fac_swans, fac_treaties;
    uint32_t fac_coalition, fac_max_share, fac_final_share;
    uint32_t fac_tier_count[4];       /* Vanguard..Omega at run end   */
    uint32_t fac_drought_peak, fac_law_viol_peak;
    /* ---- v10.5 HLM-DAG long session (phase5c) ---- */
    uint32_t hlm_events;        /* ingested leaves (>=5000)            */
    uint32_t hlm_groups;        /* warm nodes (ceil/8)                 */
    uint32_t hlm_peak;          /* measured peak RAM incl. transient   */
    uint32_t hlm_sha_tests;     /* gate (c): random-leaf SHA proofs    */
    uint32_t hlm_sha_matches;   /* ... byte + SHA identical            */
    uint32_t hlm_expand_max_ns; /* worst hlm_expand latency            */
    uint32_t hlm_tamper_rej;    /* event-byte tamper rejected          */
    uint32_t hlm_idx_fail_closed; /* index tamper -> reopen fails      */
    uint32_t hlm_woken;         /* leaves woken by activation          */
    uint32_t hlm_activations;   /* hlm_activate runs                   */
    uint32_t hlm_bi_conflicts;  /* HLM bi-temporal conflicts           */
    uint32_t hlm_bi_drifts;     /* ingest-time drifts (must be 0)      */
    uint32_t hlm_bi_backfills;  /* out-of-order event times            */
    uint32_t hlm_nrt_conflicts; /* omni_narrative window conflicts     */
    uint32_t hlm_hot;           /* hot turns kept verbatim (5)         */
    uint32_t hlm_const_events;  /* MFOTL constitution leaves           */
    uint32_t hlm_store_bytes;   /* .bin cold store size                */
    uint32_t hlm_wire_bytes;    /* HLM1 wire dump size                 */
    uint32_t hlm_verbose_bytes; /* verbose JSONL corpus size           */
    double   hlm_ratio;         /* cold codec out/in                   */
} gc_omega_stats_t;

int  gc_omega_run(omni_lexicon_t *lx, scratch_arena_t *sa,
                  gc_omega_stats_t *st);

#endif /* VINEXT_GENESIS_COSMOS_H */
