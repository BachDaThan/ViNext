/* ViNext v10.5 — Red Queen Factions / Stratification / Ecology unit
 * suite (C side). Covers the three new directive modules directly:
 *   1. core/factions.{h,c} — projection (4 factions, pure territory
 *      map), Red Queen wars (>=12), synthesis forges (>=16, dual-proven
 *      egraph + AND-OR DAG), social mobility (>=8 promotions AND
 *      >=8 displacements, >=4 field-duty rounds), stagnation tax,
 *      Underdog Coalition (triggered >45%, ends <=50% monopoly);
 *   2. Ecological engine —4 living indices, >=4 Black Swans all
 *      resolved (16 KB drought measured, entropy crossing, law
 *      mutation detected+repaired, cpu famine), >=3 MFOTL treaties
 *      verified ONCE[0,5000] AND SLH-DSA signed (verify ==1);
 *   3. Crystal v10.5 — FAR1 + HLM1 trailers: attach/parse/
 *      checksum roundtrip, corrupted trailer rejected.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/factions.h"
#include "../core/genesis_cosmos.h"
#include "../core/society.h"
#include "../core/seed_atlas.h"
#include "../core/hlm_dag.h"

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

/* ------------------------------------------------ projection ---------- */
static void test_projection(void) {
    /* pure territory map: deterministic, covers all4 doctrines */
    uint8_t t0[SA_DOMAINS], cnt[FAC_N];
    memset(cnt, 0, sizeof cnt);
    for (uint32_t d = 0; d < SA_DOMAINS; d++) {
        t0[d] = fac_domain_faction(d);
        CHECK(t0[d] < FAC_N, "territory faction in range");
        cnt[t0[d]]++;
        CHECK(fac_domain_faction(d) == t0[d], "territory deterministic");
    }
    for (uint8_t f = 0; f < FAC_N; f++)
        CHECK(cnt[f] > 0, "every faction holds atlas territory");

    /* classification: identical genomes -> identical faction */
    uint8_t g[16];
    for (int i = 0; i < 16; i++) g[i] = (uint8_t)(i * 17 + 3);
    CHECK(fac_classify(g) == fac_classify(g), "classify deterministic");
    CHECK(fac_classify(g) < FAC_N, "classify in range");
}

/* ---------------------------------------- minimal society fixture ----- */
static void fill_society(society_t *soc) {
    memset(soc, 0, sizeof *soc);
    soc_init(soc, 0xFAC104ull);
    /* grow to a realistic population via mitosis (bounded) */
    for (uint32_t i = 0; i < SOC_ARCHETYPES + 16u &&
                         soc->n_agents < SOC_AGENT_MAX; i++) {
        char disc[32];
        snprintf(disc, sizeof disc, "facet#%u", (unsigned)i);
        soc_mitosis(soc, i % SOC_ARCHETYPES, disc);
    }
}

static void test_stratification(void) {
    static society_t soc;
    static fac_state_t F;
    fill_society(&soc);
    CHECK(soc.n_agents >= 20, "fixture has >=20 citizens");

    CHECK(fac_init(&F, &soc) == 0, "fac_init");
    /* all four factions fielded */
    for (uint8_t f = 0; f < FAC_N; f++)
        CHECK(F.fac[f].members > 0, "faction non-empty after projection");

    /* escrow window invariant at init */
    uint32_t pool = 0;
    for (uint8_t f = 0; f < FAC_N; f++) pool += F.fac[f].treasury;
    CHECK(pool == soc.civ.balance[EV_ESCROW],
          "treasury windows sum to ESCROW at init");

    /* percentile tiers: every citizen placed, counts near50/30/15/5 */
    fac_stratify(&F, &soc);
    uint32_t tc[4] = {0, 0, 0, 0};
    for (uint32_t i = 0; i < soc.n_agents; i++) {
        CHECK(F.tier[i] < 4, "tier in range");
        tc[F.tier[i]]++;
    }
    uint32_t n = soc.n_agents;
    CHECK(tc[0] >= n / 3u, "Vanguard is the plurality (~50%)");
    CHECK(tc[3] >= 1 && tc[3] <= n / 4u, "Omega top slice present");
    CHECK(tc[1] >= n / 8u && tc[2] >= 1, "Artisan + Archon slices");

    /* field duty: rotates >=20% of the top tiers, keeps Omega alive */
    uint32_t before = 0;
    for (uint32_t i = 0; i < soc.n_agents; i++)
        if (F.tier[i] >= 2) before++;
    uint32_t moved = fac_field_duty(&F, &soc, 3);
    CHECK(moved >= 1, "field duty rotates someone");
    CHECK(moved * 5u >= before, "field duty >=20% of top tiers");
    uint32_t omega = 0, vanguard_duty = 0;
    for (uint32_t i = 0; i < soc.n_agents; i++) {
        if (F.tier[i] == 3) omega++;
        if (F.duty_left[i] > 0 && F.tier[i] == 0) vanguard_duty++;
    }
    CHECK(omega >= 1, "Omega tier survives the rotation");
    CHECK(vanguard_duty == moved, "rotated citizens sit on Vanguard line");
    uint32_t duty_events = 0;
    for (uint32_t e = 0; e < F.n_events; e++)
        if (F.events[e].cause == 2) duty_events++;
    CHECK(duty_events == moved, "duty events recorded");
}

/* ------------------------------------------------ stagnation levy ----- */
static void test_stagnation_tax(void) {
    static fac_state_t F;
    memset(&F, 0, sizeof F);
    /* faction0 solvent + stagnant; faction3 poorest */
    F.fac[0].treasury = 300;
    F.fac[1].treasury = 150;
    F.fac[2].treasury = 100;
    F.fac[3].treasury = 50;
    F.pool_total = 600;
    F.fac[0].stagnation = FAC_STAGNATION;
    uint32_t before_small = F.fac[3].treasury;
    uint32_t got = fac_stagnation_tax(&F, 7);
    CHECK(got == 1, "levy collected after5 stagnant cycles");
    CHECK(F.fac[0].treasury == 300 - 60, "stagnant faction debited1/5");
    CHECK(F.fac[3].treasury == before_small + 60,
          "poorest faction credited");
    CHECK(F.stagnation_taxes == 1, "levy counter bumped");
    CHECK(F.fac[0].stagnation == 0, "stagnation reset after levy");
    CHECK(F.n_chron >= 1 && F.chron[F.n_chron - 1].kind == 7,
          "levy chronicled (kind7)");
    uint32_t pool = 0;
    for (uint8_t f = 0; f < FAC_N; f++) pool += F.fac[f].treasury;
    CHECK(pool == F.pool_total, "levy is zero-sum on the escrow windows");
    /* solvent + fresh faction pays nothing */
    F.fac[1].stagnation = 0;
    CHECK(fac_stagnation_tax(&F, 8) == 0, "no levy without stagnation");
}

/* ------------------------------------------------ crystal trailer ----- */
static void test_crystal_trailer(void) {
    static sa_entry_t ent[SA_SEEDS];
    static uint8_t buf[SA_FILE_MAX];
    for (uint32_t i = 0; i < SA_SEEDS; i++) {
        uint32_t d = i / SA_PER_DOMAIN, k = i % SA_PER_DOMAIN;
        memset(&ent[i], 0, sizeof ent[i]);
        ent[i].seed = sea_legendary_seed(d, k);
        ent[i].domain = (uint8_t)d;
        ent[i].kind = (uint8_t)(i % 5u);
        ent[i].score = (uint16_t)k;
        sea_vns_encode_fold(ent[i].seed, ent[i].domain, ent[i].vns);
    }
    for (uint32_t i = 1; i < SA_SEEDS; i++) {
        sa_entry_t key = ent[i];
        uint32_t j = i;
        while (j > 0 && strcmp(ent[j - 1].vns, key.vns) > 0) {
            ent[j] = ent[j - 1]; j--;
        }
        ent[j] = key;
    }
    sa_header_t hdr;
    memset(&hdr, 0, sizeof hdr);
    hdr.stamp = 0x10500001ull;              /* v10.5: FAR1 + HLM1 */
    int len = sea_crystal_build(buf, sizeof buf, &hdr, ent, SA_SEEDS);
    CHECK(len == SA_HEADER_BYTES + SA_SEEDS * SA_ENTRY_BYTES, "base build");

    uint8_t terr[SA_DOMAINS], terr2[SA_DOMAINS];
    for (uint32_t d = 0; d < SA_DOMAINS; d++)
        terr[d] = fac_domain_faction(d);
    int with = sea_crystal_attach_terr(buf, sizeof buf, (uint32_t)len, terr);
    CHECK(with == len + (int)SA_TERR_BYTES, "trailer attached (+36 B)");
    CHECK((uint32_t)with <= SA_FILE_MAX, "with-trailer <=4096");

    CHECK(sea_crystal_terr(buf, (size_t)with, terr2), "trailer parses");
    CHECK(memcmp(terr, terr2, SA_DOMAINS) == 0, "territory roundtrip");

    sa_header_t rh;
    static sa_entry_t back[SA_SEEDS];
    uint32_t n = 0;
    CHECK(sea_crystal_parse(buf, (size_t)with, &rh, back, SA_SEEDS, &n),
          "parse accepts trailer length");
    CHECK(n == SA_SEEDS && memcmp(ent, back, sizeof ent) == 0,
          "entries intact with trailer");
    CHECK(rh.stamp == 0x10500001ull, "v10.5 stamp");

    /* corrupted trailer must be rejected */
    buf[with - 1] ^= 0xFFu;
    CHECK(!sea_crystal_terr(buf, (size_t)with, terr2),
          "corrupt checksum rejected");
    CHECK(!sea_crystal_parse(buf, (size_t)with, &rh, back, SA_SEEDS, &n),
          "parse rejects corrupt trailer");
    buf[with - 1] ^= 0xFFu;
    CHECK(sea_crystal_terr(buf, (size_t)with, terr2), "restored OK");

    /* ---- v10.5 HLM1 root trailer (FAR1 + HLM1 = 92 B) ---- */
    uint8_t hroot[32], hroot2[32];
    hlm_descriptor_root(SA_HLM_EVENTS, SA_HLM_GROUPS, SA_HLM_HOT, hroot);
    uint32_t nl = sea_crystal_attach_hlm(buf, sizeof buf, (uint32_t)with,
                                         hroot, SA_HLM_EVENTS,
                                         SA_HLM_GROUPS, SA_HLM_HOT);
    CHECK(nl == (uint32_t)with + SA_HLM_BYTES, "HLM1 attached (+56 B)");
    CHECK(nl <= SA_FILE_MAX, "FAR1+HLM1 <=4096");
    uint32_t ev = 0, gp = 0, ht = 0;
    CHECK(sea_crystal_hlm(buf, nl, hroot2, &ev, &gp, &ht),
          "HLM1 parses + checksum");
    CHECK(ev == SA_HLM_EVENTS && gp == SA_HLM_GROUPS && ht == SA_HLM_HOT,
          "HLM1 contract counters");
    CHECK(memcmp(hroot, hroot2, 32) == 0, "HLM1 root roundtrip");
    CHECK(sea_crystal_parse(buf, nl, &rh, back, SA_SEEDS, &n),
          "parse accepts FAR1+HLM1");
    CHECK(rh.stamp == 0x10500001ull, "v10.5 stamp through full trailer");
    CHECK(sea_crystal_terr(buf, nl, terr2) &&
          memcmp(terr, terr2, SA_DOMAINS) == 0,
          "FAR1 still locates before HLM1");
    /* corrupt the HLM block -> both the block and parse must reject */
    buf[nl - 1] ^= 0xFFu;
    CHECK(!sea_crystal_hlm(buf, nl, hroot2, &ev, &gp, &ht),
          "corrupt HLM1 rejected");
    CHECK(!sea_crystal_parse(buf, nl, &rh, back, SA_SEEDS, &n),
          "parse rejects corrupt HLM1");
    buf[nl - 1] ^= 0xFFu;
    CHECK(sea_crystal_hlm(buf, nl, hroot2, &ev, &gp, &ht),
          "HLM1 restored OK");
}

/* ------------------------------------------------ full faction run ----- */
static void test_faction_run(void) {
    static omni_lexicon_t lx;
    static scratch_arena_t sa;
    static gc_arena_t arena;
    static society_t soc;
    static fac_state_t F;

    memset(&lx, 0, sizeof lx);
    ol_seed_all(&lx);
    sa_init(&sa);
    gc_arena_init(&arena, &lx, &sa, 0xFAC1042026ull);
    gc_worlds_init(&arena);
    /* one public epoch so worlds/attacks/QD are live */
    if (gc_run_world_split(&arena, 0, 0, GC_PUBLIC, NULL) == 0) {
        CHECK(0, "warmup split");
        return;
    }
    arena.winner = gc_elect_winner(&arena);

    fill_society(&soc);
    soc_enact_laws(&soc);
    CHECK(soc_verify_laws(&soc) == 0, "laws clean before factions");

    CHECK(fac_run(&F, &soc, &arena, &lx, &sa) == 0, "fac_run rc=0");

    /* ---- gate (c) counters ---- */
    CHECK(F.n_wars >= 12, ">=12 Red Queen wars");
    CHECK(F.n_synth >= 16, ">=16 synthesis skills forged");
    CHECK(F.promotions >= 8, ">=8 social promotions");
    CHECK(F.demotions >= 8, ">=8 social displacements");
    uint32_t duty_rounds = 0;
    uint8_t seen[FAC_EPOCHS + 1];
    memset(seen, 0, sizeof seen);
    for (uint32_t e = 0; e < F.n_events; e++)
        if (F.events[e].cause == 2 && F.events[e].cycle <= FAC_EPOCHS &&
            !seen[F.events[e].cycle]) {
            seen[F.events[e].cycle] = 1;
            duty_rounds++;
        }
    CHECK(duty_rounds >= 4, ">=4 field-duty rounds");
    CHECK(F.swans >= 4, ">=4 Black Swan disasters");
    CHECK(F.n_treaty >= 3, ">=3 cross-faction treaties");
    CHECK(F.coalition_activated == 1, "Underdog Coalition activated");
    CHECK(F.max_share_seen > FAC_SHARE_PCT, "share crossed45% threshold");
    CHECK(F.final_share <= FAC_MONOPOLY_PCT, "ends with no monopolist >50%");

    /* ---- every treaty: MFOTL verified + SLH-DSA verified ---- */
    for (uint32_t i = 0; i < F.n_treaty; i++) {
        CHECK(F.treaty[i].verified == 1, "treaty MFOTL ONCE[0,5000]");
        CHECK(F.treaty[i].sig_ok == 1, "treaty SLH-DSA verify==1");
        CHECK(F.treaty[i].vn_term[0] != '\0', "treaty has blended .vn");
    }

    /* ---- disasters: all recorded and resolved ---- */
    CHECK(F.n_dis >= 4, "disasters recorded (n_dis)");
    for (uint32_t i = 0; i < F.n_dis; i++)
        CHECK(F.dis[i].resolved == 1, "disaster resolved");
    CHECK(F.drought_peak > 0 && F.drought_peak <= FAC_DROUGHT_BYTES,
          "drought working set measured <=16KB");
    CHECK(F.law_viol_peak >= 1, "law mutation detected");
    CHECK(F.cpu_famine_mhz > 0 && F.cpu_famine_mhz < 900,
          "compute famine halved the winner CPU");

    /* ---- ecology indices alive + famine visible ---- */
    int cpu_dip = 0;
    for (uint8_t c = 0; c < FAC_EPOCHS; c++) {
        CHECK(F.eco[c][0] <= 1000 && F.eco[c][1] <= 1000 &&
              F.eco[c][2] <= 1000 && F.eco[c][3] <= 1000,
              "eco indices within [0,1000]");
        if (c > 0 && F.eco[c][0] < F.eco[0][0]) cpu_dip = 1;
    }
    CHECK(cpu_dip, "compute index dipped under the famine");

    /* ---- economy invariants survived the whole phase ---- */
    uint32_t pool = 0;
    for (uint8_t f = 0; f < FAC_N; f++) pool += F.fac[f].treasury;
    CHECK(pool == soc.civ.balance[EV_ESCROW],
          "escrow windows conserved after12 epochs");
    uint32_t sum = 0;
    for (unsigned g = 0; g < EV_GUILD_ACCOUNTS; g++)
        sum += soc.civ.balance[g];
    CHECK(sum == EV_CIVITAS_CREDITS, "CIVITAS65,536 conserved");
    CHECK(soc_verify_laws(&soc) == 0, "constitution intact after repair");
    CHECK(soc.law_violations == 0,
          "cumulative constitutional audit unpoisoned");
    CHECK(sa.oom == 0 && sa_canary_ok(&sa), "scratch canary intact");

    /* ---- synthesis records carry name+formula+faction+tier ---- */
    uint32_t with_t0 = 0;
    for (uint32_t i = 0; i < F.n_synth; i++) {
        CHECK(F.synth[i].name[0] != '\0', "synthesis named");
        CHECK(strchr(F.synth[i].formula, '^') != NULL,
              "synthesis formula carries the graft");
        CHECK(F.synth[i].faction < FAC_N, "synthesis faction in range");
        CHECK(F.synth[i].tier < FAC_TIER_N, "synthesis tier in range");
        CHECK(F.synth[i].fragments >= 3, "AND-OR proof nodes proven");
        if (F.synth[i].tier <= 1) with_t0++;
    }
    CHECK(with_t0 >= 8, ">=8 forges credited to frontline tiers");

    /* ---- minted skills exist in the lexicon ---- */
    uint32_t found_syn = 0;
    for (size_t e = 0; e < lx.count; e++)
        if (strncmp(lx.entries[e].term, "syn", 3) == 0 ||
            strncmp(lx.entries[e].term, "treaty", 6) == 0)
            found_syn++;
    CHECK(found_syn >= F.n_synth, "lexicon carries the forged skills");

    /* ---- report JSON written and parses as an object ---- */
    FILE *f = fopen("build/v10_factions_raw.json", "r");
    CHECK(f != NULL, "raw report written");
    if (f) {
        char head[64];
        size_t got = fread(head, 1, sizeof head - 1, f);
        head[got] = '\0';
        CHECK(strncmp(head, "{\"factions\":", 12) == 0,
              "report is the factions object");
        fclose(f);
    }
}

int main(void) {
    test_projection();
    test_stratification();
    test_stagnation_tax();
    test_crystal_trailer();
    test_faction_run();
    printf(fails ? "test_v104_factions: %d FAIL\n"
                 : "test_v104_factions: ALL PASS (%d fails)\n", fails);
    return fails ? 1 : 0;
}
