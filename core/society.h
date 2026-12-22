#ifndef GENESIS_SOCIETY_H
#define GENESIS_SOCIETY_H

#include <stdint.h>

#include "evolve_engine.h"
#include "../security/security.h"

/* ViNext v10.3 — Autopoietic Fractal Society (directive item 3).
 *
 * 12 archetypes × ROLE MITOSIS: every specialist carries a16-byte HDC genome
 * (folded from dgm_behavior_signature over archetype + parent genome +
 * discipline features), so mitosis yields unbounded interdisciplinary
 * specialists bounded only by SOC_AGENT_MAX.
 *
 * Lifecycle: Born -> Academy (graduation counter) -> Guilds (domain
 * assignment) -> Federal Council (top-reputation seats).
 *
 * CIVITAS-2.0 ledger (ev_civitas_t,65,536 credits conserved):
 *   - escrow fund        : SOLVERS -> EV_ESCROW on bounty acceptance
 *   - SLH-DSA royalties  : ESCROW -> EV_PROPOSERS, released ONLY with a
 *                          valid SLH-DSA signature AND a fresh
 *                          mfotl `approved(creator)` event (ONCE[0,5000])
 *   - Gini antitrust tax : if the balance Gini exceeds the evolved cap,
 *                          tax the richest guild into the poorest
 *                          (ev_civitas reallocations counter)
 *   - Reputation ledger  : per-agent contributions, monotone, leaderboard
 *
 * DGM >=3 approaches compared for the mitosis genome:
 *   1. fold parent genome + discipline features through
 *      dgm_behavior_signature, keep first16 B (CHOSEN): real HDC
 *      geometry (similar disciplines -> near genomes, hamming usable);
 *   2. pure hash (splitmix over names): rejected — no HDC geometry, the
 *      holographic-similarity claim would be decorative;
 *   3. full2048-bit genome per agent: rejected —160 B x64 agents blows
 *      the population budget for a key only ever compared at16-byte
 *      granularity.
 *
 * Constitutional MFOTL: laws are DATA-DRIVEN (thresholds fitted from the
 * observed round), enacted into soc_law_t records, then re-verified every
 * round —8 laws minimum,0 violations tolerated.
 */

#define SOC_ARCHETYPES   12
#define SOC_AGENT_MAX    64        /* gate (c): >=32 mitosis specialists */
#define SOC_GUILD_MAX    16
#define SOC_LAW_MIN       8        /* gate (c): >=8 evolved laws         */
#define SOC_LAW_MAX      12
#define SOC_COUNCIL_SEATS 7

/* Kardashev Level I coverage list (24 grand domains — mirrors seed_atlas). */
#define SOC_GRAND_DOMAINS 24

enum soc_archetype {
    SOC_EXPLORER, SOC_PROPOSER, SOC_SOLVER, SOC_TOOLSMITH,
    SOC_JUDGE, SOC_ADVERSARY, SOC_SENTINEL, SOC_ECONOMIST,
    SOC_LEGISLATOR, SOC_ARCHIVIST, SOC_MENTOR, SOC_AUTOPHAGIST
};

enum soc_agent_state { SOC_BORN, SOC_ACADEMY, SOC_GUILD, SOC_COUNCIL };

typedef struct {
    char     name[24];
    uint8_t  gen[16];          /* HDC mitosis genome                    */
    uint8_t  archetype;        /* enum soc_archetype                    */
    uint8_t  state;            /* enum soc_agent_state                  */
    uint8_t  domain;           /* primary grand domain 0..23            */
    uint8_t  parent;           /* genesis agent or mitosis parent       */
    uint32_t reputation;       /* Danh Tiếng ledger (monotone)          */
    uint32_t contributions;
} soc_agent_t;

typedef struct {
    char     name[28];
    uint8_t  domain;
    uint32_t members;          /* agent indices, first SOC_GUILD_SLOTS  */
    uint32_t seats[8];
} soc_guild_t;

typedef struct {
    char     name[36];
    char     desc[72];         /* human-readable constitutional clause  */
    uint32_t threshold;        /* EVOLVED bound fitted from observation  */
    uint32_t observed;         /* what this round measured               */
    uint8_t  passed;
    uint8_t  reserved;
} soc_law_t;

typedef struct {
    ev_civitas_t civ;               /* CIVITAS-2.0 ledger (65,536)      */
    soc_agent_t  agents[SOC_AGENT_MAX];
    uint32_t     n_agents;
    soc_guild_t  guilds[SOC_GUILD_MAX];
    uint32_t     n_guilds;
    soc_law_t    laws[SOC_LAW_MAX];
    uint32_t     n_laws;
    uint32_t     mitosis_count;
    uint32_t     academy_grads;
    uint32_t     royalties_paid;
    uint32_t     royalty_rejected;  /* bad signature / stale approval    */
    uint32_t     gini_tax_moves;
    uint32_t     escrow_locked;
    uint32_t     escrow_released;
    uint32_t     law_violations;    /* cumulative failed verifications   */
    uint64_t     rng;
    uint64_t     clock_ms;     /* deterministic society clock (MFOTL ts) */
    char         last_creator[24]; /* target of the newest royalty order  */
    slh_pk_t     royalty_pk;        /* SLH-DSA royalty authorization key */
    slh_sk_t     royalty_sk;
    mfotl_mon_t  mon;               /* constitutional MFOTL event log    */
} society_t;

/* ---- lifecycle ---------------------------------------------------- */

/* Seed the12 founding archetypes + their guilds + CIVITAS ledger. */
void soc_init(society_t *s, uint64_t seed);

/* Role mitosis: derive a NEW specialist from a parent archetype and a
 * discipline string. Genome = first16 bytes of the parent's HDC behavior
 * signature folded with the discipline features. Returns agent index or -1
 * when the population cap is reached. */
int  soc_mitosis(society_t *s, uint32_t parent_idx, const char *discipline);

/* Born -> Academy -> Guild (auto-assign by domain) -> Council seats for
 * the top SOC_COUNCIL_SEATS reputations. Returns new state. */
int  soc_lifecycle_advance(society_t *s, uint32_t idx);

/* Contribute: bumps reputation + contributions (never decreases). */
void soc_contribute(society_t *s, uint32_t idx, uint32_t weight);

/* ---- CIVITAS-2.0 economy ------------------------------------------ */

/* Bounty acceptance: SOLVERS -> ESCROW (amount must be affordable). */
int  soc_escrow_lock(society_t *s, uint32_t amount);

/* Royalty release: ESCROW -> EV_PROPOSERS. Requires (1) a valid SLH-DSA
 * signature over "ROYALTY|amount|creator" and (2) a fresh mfotl
 * approved(creator) event inside ONCE[0,5000]. Returns1 on success;
 * increments royalty_rejected and does nothing on failure. */
int  soc_royalty_release(society_t *s, uint32_t amount, const char *creator,
                         const slh_sig_t *sig);

/* Antitrust: compute balance Gini; if above the evolved cap (stored in
 * laws), tax (gini - cap) worth of credits from the richest non-escrow
 * guild into the poorest. Returns1 if a move happened. */
int  soc_gini_tax(society_t *s);

/* Record a constitutional event into the MFOTL monitor. */
void soc_record(society_t *s, uint64_t ts_ms, const char *pred, const char *arg);

/* ---- constitutional MFOTL ------------------------------------------ */

/* Enact SOC_LAW_MIN laws with thresholds fitted from CURRENT observations
 * (data-driven evolution). Idempotent: laws are enacted once, then their
 * thresholds are refreshed each round. Returns n_laws. */
uint32_t soc_enact_laws(society_t *s);

/* Re-verify every enacted law against the current state. Returns the
 * number of violations (0 = constitutional order intact); each law gets
 * passed/observed/threshold filled in. */
uint32_t soc_verify_laws(society_t *s);

/* ---- introspection ------------------------------------------------- */

/* Balance Gini coefficient x10000 (0 = perfect equality). */
uint32_t soc_gini_x10000(const society_t *s);

/* Reputation leaderboard: agent indices sorted by reputation desc.
 * Returns count written. */
int  soc_leaderboard(const society_t *s, uint32_t *out_idx, int max);

/* Grand-domain coverage among live agents (for Kardashev Level I). */
uint32_t soc_domain_coverage(const society_t *s, uint8_t seen[SOC_GRAND_DOMAINS]);

#endif /* GENESIS_SOCIETY_H */
