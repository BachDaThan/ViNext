#ifndef VINEXT_FACTIONS_H
#define VINEXT_FACTIONS_H

#include <stddef.h>
#include <stdint.h>

#include "society.h"
#include "genesis_cosmos.h"
#include "seed_atlas.h"

/* ViNext v10.4 — Red Queen Factions, Meritocratic Stratification and the
 * Ecological Crisis / Treaty Engine (directive items 1-3).
 *
 * FOUR ideological factions projected out of the society's HDC genomes:
 *   The Ascetics      — CPU-cycle speed + shortest machine-code bytes
 *   The Expansionists — dynamic-domain frontier (11..255) + bold trials
 *   The Wardens       — adversarial defense, MFOTL / SLH-DSA auditing
 *   The Synthesists   — blend opposing doctrines into hybrid solutions
 *
 * Red Queen Tournaments: >=12 recursive wars, each fought over CIVITAS
 * escrow stakes (zero-sum faction windows ON the escrow pool — the
 * civitas ledger itself never changes under faction play). Every war
 * forges a Synthesis Skill from THESIS (winner formula) + ANTITHESIS
 * (loser's re-verified proof fragments) through an E-Graph graft proven
 * by BOTH numerical sampling and eg_equiv, wrapped in an AND-OR Proof
 * DAG — a skill strictly richer than either side alone.
 *
 * Dynamic Meritocratic Stratification: Merit = CIVITAS contributions x
 * Reputation x IP-reuse, percentile-cut into four functional tiers
 * (Vanguard ~50% / Artisans ~30% / Archons ~15% / Omega Luminaries
 * ~5%). Social elevator: a Vanguard who forges a synthesis jumps to
 * Archon; one who repairs a mutated constitutional law jumps to Omega;
 * each rise displaces the least-merit member of the target tier.
 * Field duty: every 4th epoch rotates 20% of the top two tiers back to
 * the Vanguard line to prevent bureaucratization.
 *
 * Ecology: four living environment indices (compute headroom, noise
 * entropy, error epidemic, problem difficulty) measured from real
 * scenario batches each epoch; >=4 scripted-but-detected Black Swan
 * disasters (RAM drought to a 16 KB working set,12-language noise
 * storm, constitutional law mutation, compute famine) force Survival
 * Summits that sign >=3 MFOTL cross-faction treaties, each blending
 * one technology from ALL FOUR factions, SLH-DSA signed and verified.
 *
 * Balancing: stagnation tax (no breakthrough for5 cycles -> credits
 * skimmed to the smallest faction) and the Underdog Coalition (any
 * faction above45% of the war pool triggers a score bonus for the
 * other three, ending the run with no monopolist above50%).
 *
 * DGM >=3 approaches compared for faction projection:
 *   1. HDC genome vs4 standard vectors, argmax similarity (CHOSEN):
 *      uses the society's existing16-byte mitosis geometry, zero new
 *      state, deterministic on both C and report sides;
 *   2. archetype-id partitioning (explorers->expansionists etc.): rejected
 *      — the12 archetypes do not map cleanly onto4 doctrines and the
 *      mapping would be a hand-written lookup, not an emergent split;
 *   3. free-form clustering (k-means over genomes): rejected — needs
 *      iteration order + float tolerances, so it is not bit-deterministic
 *      under ASan/UBSan builds, and it cannot classify a single agent
 *      without the whole batch.
 *
 * DGM >=3 approaches compared for war scoring:
 *   1. accumulated doctrine evidence with theme emphasis (CHOSEN): every
 *      point of evidence is real work (ao rule firings, lexicon frontier
 *      scans, golden re-derivation audits, egraph merges) performed THIS
 *      run, so the leaderboard cannot be gamed by construction;
 *   2. pure RNG duel dice: rejected — "mathematical rules" would be
 *      theater, no connection to the civilization's actual state;
 *   3. full gc_arena replay per war (720 trials x12): rejected — the
 *      arena measures worldlines, not factions, and the cost would be
 *     12x the whole omega run for no extra signal.
 *
 * DGM >=3 approaches compared for the synthesis forge:
 *   1. egraph graft: S = A A - T ^ (antithesis evaluated then XORed
 *      with zero onto the thesis) proven by numerical sampling AND
 *      eg_equiv (x-x->0, x^0->x are shipped egraph identities), wrapped
 *      in an AND-OR proof DAG (CHOSEN) — guaranteed-sound, the loser's
 *      real formula is structurally embedded in the minted skill;
 *   2. anti-unification holes (eg_anti_unify): rejected — holes need a
 *      second instantiation pass and can produce under-specified terms
 *      that no judge can evaluate;
 *   3. string-level template splice: rejected — no proof obligation at
 *      all, would be exactly the "stub" the directive forbids.
 */

#define FAC_N             4
#define FAC_WAR_MAX       24
#define FAC_SYNTH_MAX     40
#define FAC_EVENT_MAX     96      /* promotion / duty history           */
#define FAC_DISASTER_MAX   8
#define FAC_TREATY_MAX     8
#define FAC_CHRON_MAX    128
#define FAC_EPOCHS       12       /* gate (c): >=12 wars                */
#define FAC_TIER_N        4       /* Vanguard / Artisan / Archon / Omega */
#define FAC_SHARE_PCT     45      /* underdog coalition threshold       */
#define FAC_MONOPOLY_PCT  50      /* no faction may END above this      */
#define FAC_STAGNATION    5       /* cycles without a breakthrough      */
#define FAC_DROUGHT_BYTES 16384u  /* Black Swan: scratch squeezed to16KB*/

typedef enum {
    FAC_ASCETIC = 0, FAC_EXPANSIONIST = 1,
    FAC_WARDEN = 2, FAC_SYNTHESIST = 3
} fac_id_t;

typedef struct {
    char     name[20];
    char     motto[56];
    uint8_t  proto[16];            /* HDC standard vector              */
    uint32_t members;
    uint32_t treasury;             /* zero-sum window on EV_ESCROW     */
    uint32_t territory;            /* atlas domains under this doctrine*/
    uint32_t evidence[4];          /* speed/frontier/defense/synthesis */
    uint32_t war_wins, wars;
    uint32_t royalties;
    uint32_t stagnation;           /* epochs since last breakthrough   */
    uint32_t taxes_paid, taxes_received;
} fac_faction_t;

typedef struct {
    uint8_t  cycle, a, b, theme, winner;
    uint32_t score_a, score_b, bet;
} fac_war_t;

typedef struct {
    char     name[40];
    char     formula[104];         /* T[thesis] ^ A[antithesis]        */
    uint8_t  faction, tier, agent, cycle;
    uint32_t fragments;            /* AND-OR proof nodes proven        */
} fac_synth_t;

typedef struct {
    uint8_t cycle, agent, from_tier, to_tier, cause;
    /* cause:0=synthesis 1=law-repair 2=field-duty                    */
} fac_event_t;

typedef struct {
    uint8_t  id, cycle, resolved;
    char     name[36];
    uint32_t detail;               /* measured bytes / violations / .. */
} fac_disaster_t;

typedef struct {
    uint8_t  cycle, disaster, verified, sig_ok;
    char     formula[76];          /* MFOTL obligation                 */
    char     vn_term[24];          /* blended tech microcode           */
} fac_treaty_t;

typedef struct {
    uint8_t  kind;                 /* 0=war 1=synth 2=promo 3=disaster
                                      4=treaty 5=coalition 6=duty
                                      7=stagnation 8=eco                */
    uint8_t  cycle;
    char     text[96];
} fac_chron_t;

typedef struct {
    fac_faction_t  fac[FAC_N];
    uint8_t        agent_fac[SOC_AGENT_MAX];
    uint8_t        tier[SOC_AGENT_MAX];
    uint8_t        duty_left[SOC_AGENT_MAX];
    uint8_t        prev_tier[SOC_AGENT_MAX];
    uint64_t       merit[SOC_AGENT_MAX];   /* incl. elevator bumps     */
    uint32_t       pool_total;             /* == civ.balance[EV_ESCROW]*/
    uint32_t       held[SOC_AGENT_MAX];    /* ip-reuse counters        */

    fac_war_t      war_recs[FAC_WAR_MAX];
    uint32_t       n_wars;
    fac_synth_t    synth[FAC_SYNTH_MAX];
    uint32_t       n_synth;
    fac_event_t    events[FAC_EVENT_MAX];
    uint32_t       n_events;
    fac_disaster_t dis[FAC_DISASTER_MAX];
    uint32_t       n_dis;
    fac_treaty_t   treaty[FAC_TREATY_MAX];
    uint32_t       n_treaty;
    fac_chron_t    chron[FAC_CHRON_MAX];
    uint32_t       n_chron;

    uint8_t        coalition_activated;
    uint8_t        territory[SA_DOMAINS];       /* doctrine map 0..3     */
    uint32_t       eco[FAC_EPOCHS][4];     /* indices x1000 per epoch   */
    uint32_t       drought_peak;           /* measured working set      */
    uint32_t       law_viol_peak;          /* mutation detection peak   */
    uint32_t       max_share_seen;         /* x100, coalition trigger   */
    uint32_t       final_share;            /* x100 leader at run end    */
    uint32_t       promotions, demotions, field_duties, swans, treaties;
    uint32_t       stagnation_taxes;
    uint32_t       cpu_famine_mhz;         /* detail of disaster4       */
    uint8_t        winner;                 /* elected worldline         */
    uint8_t        corpus_on;              /*1: chronicle -> BPE files  */
    uint64_t       rng;
} fac_state_t;

/* ---------------------------------------------------- projection ------ */

/* Faction of one HDC genome (argmax similarity to the4 standards). */
uint8_t fac_classify(const uint8_t gen[16]);

/* Atlas-domain doctrine map — PURE function shared with scripts
 * (seed_atlas.mjs mirror): territory[d] = splitmix64(SEED+d) & 3. */
uint8_t fac_domain_faction(uint32_t domain);

/* Classify every society member, seed equal escrow windows, compute the
 * doctrine territory map, stratify the first tier cut. Returns0. */
int  fac_init(fac_state_t *F, society_t *soc);

/* Merit percentile cut: Vanguard/Artisan/Archon/Omega ~=50/30/15/5. */
void fac_stratify(fac_state_t *F, society_t *soc);

/* Rotate ceil(20% of Archon+Omega) back to the Vanguard line. Returns
 * the number of citizens rotated (>=1 when the top tiers are nonempty). */
uint32_t fac_field_duty(fac_state_t *F, society_t *soc, uint8_t cycle);

/* One full Red Queen epoch: work -> evidence -> war -> synthesis forge
 * -> elevator -> ecology -> (disaster + survival summit + treaty).
 * Returns0 on success. */
int  fac_epoch(fac_state_t *F, society_t *soc, gc_arena_t *arena,
               omni_lexicon_t *lx, scratch_arena_t *sa, uint8_t cycle);

/* Full v10.4 program: FAC_EPOCHS epochs, then final share accounting.
 * Writes build/v10_factions_report.json. Returns0 on success. */
int  fac_run(fac_state_t *F, society_t *soc, gc_arena_t *arena,
             omni_lexicon_t *lx, scratch_arena_t *sa);

/* Stagnation levy: any faction with >= FAC_STAGNATION epochs without a
 * breakthrough pays treasury/5 into the smallest treasury (zero-sum
 * escrow windows). Returns the number of levies collected. */
uint32_t fac_stagnation_tax(fac_state_t *F, uint8_t cycle);

/* Leader share in percent x100 across treasury+war wins+royalties. */
uint32_t fac_max_share_x100(const fac_state_t *F);

/* Append the chronicle to the winner's verbose/wire BPE corpus. */
void fac_corpus_append(const fac_state_t *F, uint8_t winner);

/* Full report JSON (chronicle + counters). Returns length or <0. */
int  fac_report_json(const fac_state_t *F, char *buf, size_t cap);

#endif /* VINEXT_FACTIONS_H */
