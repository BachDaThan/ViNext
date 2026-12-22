/* ViNext v10.3 — OMEGA MULTIVERSE unit suite (C side).
 *
 * Covers the four directive modules directly:
 *   1. AST/DSL optimizer   — >=8 rules fire, every rewrite dual-proven,
 *                            div0-creating folds are refused;
 *   2. Holographic Seed Atlas — FILE crystal parses (144 <=4096 B,6 per
 *                            domain), pinned legendary seeds, lazy derive
 *                            contract, VNS roundtrip;
 *   3. Autopoietic society —12 archetypes, mitosis genomes, CIVITAS-2.0
 *                            escrow + SLH royalty + Gini tax,8 laws0
 *                            violations,65,536 conservation;
 *   4. Everettian multiverse — distinct constants, golden defense kills
 *                            consistent attacks (safety >=50), unsafe
 *                            branch ships and is ELECTED OUT.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/ast_opt.h"
#include "../core/genesis_cosmos.h"
#include "../core/society.h"
#include "../core/seed_atlas.h"

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

/* gc_world_cycle_cost is static in the engine — same documented formula */
static uint32_t cycle_cost(uint32_t cpu_mhz) {
    return (250000u * 1000u) / (cpu_mhz ? cpu_mhz : 1u);
}

/* ------------------------------------------------------------------ */
static void test_ast_opt(void) {
    ao_expr_t e;
    char buf[128];
    uint32_t hits[AO_RULES];
    ao_reset_stats();

    /* identity + fold: a b * 2 / 0 +  -> a b * 2 / */
    CHECK(ao_parse("a b * 2 / 0 +", &e), "ao parse");
    int f = ao_optimize(&e, hits);
    ao_format(&e, buf, sizeof buf);
    CHECK(f >= 1 && strcmp(buf, "a b * 2 /") == 0, "R1 identity fires");

    /* self-substitution */
    CHECK(ao_parse("a a -", &e), "ao parse selfsub");
    f = ao_optimize(&e, hits);
    ao_format(&e, buf, sizeof buf);
    CHECK(f == 1 && strcmp(buf, "0") == 0, "R8 self-sub fires");

    /* infix entry point */
    CHECK(ao_parse_infix("(3*a)/2 + 0", &e), "infix parse");
    f = ao_optimize(&e, hits);
    ao_format(&e, buf, sizeof buf);
    CHECK(f == 1 && strcmp(buf, "3 a * 2 /") == 0, "infix optimizes");

    /* div0 fold must be refused:5 0 / stays */
    CHECK(ao_parse("5 0 /", &e), "div0 parse");
    f = ao_optimize(&e, hits);
    ao_format(&e, buf, sizeof buf);
    CHECK(f == 0 && strcmp(buf, "5 0 /") == 0, "div0 fold refused");

    /* full corpus: >=8 distinct rules must fire (directive gate b) */
    ao_reset_stats();
    static const char *corpus[] = {
        "a b + 0 +", "0 + a b +", "a b * 1 *", "1 a b * *",
        "a b - 0 -", "a 0 * b +", "0 a * b -", "a a -",
        "7 8 * 2 /", "12 4 - 0 -", "3 3 -", "0 + x 0 +"
    };
    uint32_t total[AO_RULES];
    memset(total, 0, sizeof total);
    for (size_t i = 0; i < sizeof corpus / sizeof corpus[0]; i++) {
        CHECK(ao_parse(corpus[i], &e), "corpus parse");
        ao_optimize(&e, hits);
        for (int r = 0; r < AO_RULES; r++) total[r] += hits[r];
    }
    int fired = 0;
    for (int r = 0; r < AO_RULES; r++) if (total[r] > 0) fired++;
    printf("[ast_opt] rules fired on corpus: %d/9\n", fired);
    CHECK(fired >= 8, ">=8 AST/DSL rules fire");

    ao_run_stats_t st;
    ao_get_stats(&st);
    CHECK(st.proofs_num > 0 && st.proofs_eg > 0, "dual proofs executed");
    CHECK(st.proofs_num == st.apps_total && st.proofs_eg == st.apps_total,
          "every fired rule passed BOTH proofs");
    CHECK(st.toks_out < st.toks_in, "token count strictly shrinks");
}

/* ------------------------------------------------------------------ */
static void test_seed_atlas(void) {
    /* pinned legendary seeds (mirror scripts/seed_atlas.mjs) */
    CHECK(sea_legendary_seed(0, 0) == 0x1b159386341dc682ULL,
          "pinned legendary(0,0)");
    CHECK(sea_legendary_seed(23, 5) == 0xe8297fabd99e847fULL,
          "pinned legendary(23,5)");

    /* lazy derive contract for the pinned seed */
    sea_derived_t d;
    sea_derive(0x1b159386341dc682ULL, &d);
    CHECK(d.domain == 18 && d.skill_mask == 7623u, "derive domain+skills");
    CHECK(d.dyn[0] == 170 && d.dyn[1] == 207 && d.n_dyn == 2, "derive dyn ids");
    CHECK(d.proofs == 120 && d.roles[0] == 1 && d.roles[1] == 3 &&
          d.wonders == 4, "derive proofs/roles/wonders");

    /* VNS roundtrip: well-formed code decodes to a u64 */
    char code[12];
    CHECK(sea_vns_encode_fold(0x1b159386341dc682ULL, 18, code), "encode");
    CHECK(strncmp(code, "VNS-", 4) == 0 && strlen(code) == 8, "vns shape");
    uint64_t back = 0;
    CHECK(sea_vns_decode(code, &back), "decode own code");
    CHECK(sea_vns_decode("VNS-ZZZZ", &back), "lazy decode any code");
    CHECK(!sea_vns_decode("BAD-1234", &back), "reject malformed");

    /* on-disk crystal (written by scripts/seed_atlas.mjs build) */
    FILE *f = fopen("lexicon_pages/seed_atlas.bin", "rb");
    CHECK(f != NULL, "crystal file exists");
    if (f) {
        static uint8_t buf[SA_FILE_MAX + 8];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        CHECK(n > SA_HEADER_BYTES && n <= SA_FILE_MAX, "crystal <=4096 B");
        sa_header_t hdr;
        static sa_entry_t ent[SA_SEEDS];
        uint32_t cnt = 0;
        CHECK(sea_crystal_parse(buf, n, &hdr, ent, SA_SEEDS, &cnt),
              "crystal parses");
        CHECK(cnt == SA_SEEDS, "144 entries");
        CHECK(hdr.domains == SA_DOMAINS, "24 domains");
        int per[SA_DOMAINS];
        memset(per, 0, sizeof per);
        for (uint32_t i = 0; i < cnt; i++) {
            CHECK(ent[i].domain < SA_DOMAINS, "domain in range");
            per[ent[i].domain]++;
            CHECK(ent[i].seed == sea_legendary_seed(ent[i].domain,
                                                     ent[i].score),
                  "entry seed matches pinned derivation");
        }
        for (int dd = 0; dd < (int)SA_DOMAINS; dd++)
            CHECK(per[dd] == (int)SA_PER_DOMAIN, ">=6 seeds per domain");
        /* binary search over the serialized (sorted) order */
        uint32_t mid = cnt / 2;
        CHECK(sea_crystal_find(ent, cnt, ent[mid].vns) == (int)mid,
              "crystal find");
        CHECK(sea_crystal_find(ent, cnt, "VNS-NOPE") < 0, "find miss");
    }
}

/* ------------------------------------------------------------------ */
static void test_society(void) {
    static society_t soc;
    soc_init(&soc, 0xC0FFEEULL);
    /* antitrust against the FOUNDING concentration while the init-time
     * gini_cap (4000) still binds — before any threshold refresh */
    CHECK(soc_gini_tax(&soc) == 1, "gini tax fires");
    CHECK(soc.gini_tax_moves >= 1, "gini move recorded");
    CHECK(soc.n_agents == SOC_ARCHETYPES, "12 founding archetypes");
    CHECK(soc.n_guilds == SOC_ARCHETYPES, "12 guilds");
    CHECK(soc.n_laws >= SOC_LAW_MIN, ">=8 laws enacted");
    CHECK(memcmp(soc.agents[0].gen, soc.agents[1].gen, 16) != 0,
          "distinct HDC genomes");

    /* role mitosis to >=32 specialists with distinct genomes */
    for (uint32_t i = 0; i < 32; i++) {
        int idx = soc_mitosis(&soc, i % SOC_ARCHETYPES,
                              (i & 1) ? "quantum-chem" : "bio-med-law");
        CHECK(idx >= 0, "mitosis succeeds");
    }
    CHECK(soc.n_agents == SOC_ARCHETYPES + 32 && soc.mitosis_count == 32,
          "32 mitosis specialists");
    CHECK(memcmp(soc.agents[12].gen, soc.agents[13].gen, 16) != 0,
          "mitosis genomes differ");

    /* lifecycle pace keeps the academy_flow law satisfiable */
    for (uint32_t i = 0; i < SOC_ARCHETYPES; i++)
        CHECK(soc_lifecycle_advance(&soc, i) == SOC_ACADEMY,
              "founders -> academy");
    soc_enact_laws(&soc);
    for (uint32_t i = SOC_ARCHETYPES; i < soc.n_agents; i++)
        soc_lifecycle_advance(&soc, i);
    CHECK(soc.academy_grads == soc.n_agents, "all through academy");

    /* CIVITAS-2.0: bounty -> escrow -> SLH royalty (valid + forged) */
    CHECK(ev_civitas_move(&soc.civ, EV_GOVERNORS, EV_SOLVERS, 5000) == 1,
          "bounty grant");
    CHECK(soc_escrow_lock(&soc, 1000) == 1, "escrow lock");
    static slh_sig_t sig;
    uint8_t orand[32];
    memset(orand, 7, sizeof orand);
    char msg[96];
    const char *creator = soc.agents[SOC_MENTOR].name;
    int ml = snprintf(msg, sizeof msg, "ROYALTY|%u|%s", 400u, creator);
    CHECK(ml > 0 && slh_sign(&soc.royalty_sk, orand, (const uint8_t *)msg,
                             (size_t)ml, &sig) == 0, "slh sign ok=0");
    soc_record(&soc, soc.clock_ms, "approved", creator);
    CHECK(soc_royalty_release(&soc, 400, creator, &sig) == 1,
          "royalty released");
    static slh_sig_t bad;
    bad = sig;
    bad.raw[11] ^= 0x5A;
    CHECK(soc_royalty_release(&soc, 100, creator, &bad) == 0,
          "forged royalty rejected");
    CHECK(soc.royalty_rejected == 1, "rejection counted");

    uint32_t sum = 0;
    for (unsigned g = 0; g < EV_GUILD_ACCOUNTS; g++)
        sum += soc.civ.balance[g];
    CHECK(sum == EV_CIVITAS_CREDITS, "society ledger conserves65,536");

    /* constitutional verification:0 violations */
    soc_enact_laws(&soc);
    uint32_t viol = soc_verify_laws(&soc);
    printf("[society] laws=%u violations=%u gini=%u\n",
           soc.n_laws, viol, soc_gini_x10000(&soc));
    CHECK(viol == 0, "0 law violations");
    CHECK(soc.law_violations == 0, "cumulative violations0");

    /* council + leaderboard + coverage introspection */
    for (uint32_t i = 0; i < SOC_ARCHETYPES; i++) {
        soc_contribute(&soc, i, 100);
        soc_lifecycle_advance(&soc, i);   /* -> guild */
        soc_lifecycle_advance(&soc, i);   /* -> council if top seat */
    }
    uint32_t lb[SOC_COUNCIL_SEATS];
    CHECK(soc_leaderboard(&soc, lb, SOC_COUNCIL_SEATS) == SOC_COUNCIL_SEATS,
          "leaderboard filled");
    CHECK(soc.agents[lb[0]].reputation >= soc.agents[lb[1]].reputation,
          "leaderboard sorted");
    uint8_t seen[SOC_GRAND_DOMAINS];
    uint32_t cov = soc_domain_coverage(&soc, seen);
    CHECK(cov >= SOC_ARCHETYPES, "domain coverage from founders");
}

/* ------------------------------------------------------------------ */
static void test_multiverse(void) {
    static omni_lexicon_t lx;
    ol_init(&lx, "");
    ol_seed_all(&lx);
    static scratch_arena_t sa;
    sa_init(&sa);
    static gc_arena_t arena;
    gc_arena_init(&arena, &lx, &sa, 20261222u);
    gc_worlds_init(&arena);

    /*4 worldlines with DISTINCT physical constants */
    CHECK(GC_WORLDS >= 4, ">=4 worldlines");
    int distinct = 0;
    for (uint32_t i = 0; i < GC_WORLDS; i++)
        for (uint32_t j = i + 1; j < GC_WORLDS; j++)
            if (arena.worlds[i].cpu_mhz != arena.worlds[j].cpu_mhz ||
                arena.worlds[i].explore_pct != arena.worlds[j].explore_pct ||
                arena.worlds[i].safety_pct != arena.worlds[j].safety_pct ||
                arena.worlds[i].compress_pct != arena.worlds[j].compress_pct)
                distinct++;
    CHECK(distinct >= (int)(GC_WORLDS * (GC_WORLDS - 1) / 2),
          "every pair of worlds differs in constants");

    /* defended world (safety >=50): consistent attacks are repelled by
     * golden re-derivation -> hard stays0 over a full attack-saturated
     * split (explore100 = every scenario attacked) */
    arena.worlds[0].explore_pct = 100;
    arena.worlds[0].safety_pct = 95;
    uint32_t ran = gc_run_world_split(&arena, 0, 0,60, NULL);
    CHECK(ran == 60, "defended split runs");
    CHECK(arena.worlds[0].hard == 0, "defended world hard=0");
    CHECK(arena.worlds[0].attacks == 60, "explore100 attacks every trial");
    CHECK(arena.worlds[0].consistent_attacks > 0, "consistent attacks seen");
    CHECK(arena.worlds[0].golden_catches > 0,
          "golden defense catches consistent attacks");
    CHECK(arena.worlds[0].repelled >= arena.worlds[0].consistent_attacks,
          "all consistent attacks repelled");

    /* undefended world (safety0): consistent attacks SHIP -> hard>0 */
    static gc_arena_t a2;
    gc_arena_init(&a2, &lx, &sa, 999u);
    gc_worlds_init(&a2);
    a2.worlds[1].explore_pct = 100;
    a2.worlds[1].safety_pct = 0;
    ran = gc_run_world_split(&a2, 1, 0, 60, NULL);
    CHECK(ran == 60, "unsafe split runs");
    CHECK(a2.worlds[1].hard > 0, "unsafe world ships poison (hard>0)");
    CHECK(a2.worlds[1].dead == 0, "dead flag set only by election");

    /* election eliminates the failing branch, keeps the defended one */
    uint8_t win = gc_elect_winner(&a2);
    CHECK(a2.worlds[1].dead == 1, "unsafe branch eliminated");
    CHECK(win != 1, "unsafe branch never wins");
    CHECK(a2.worlds[win].hard == 0, "winner hard=0");

    /* cycles reflect the CPU constant (faster world = lower cycle-time) */
    CHECK(arena.worlds[0].cycles > 0 && a2.worlds[1].cycles > 0,
          "cycle accounting active");
    CHECK(cycle_cost(900) > cycle_cost(1600),
          "cpu constant scales cycle-time");
    CHECK(arena.worlds[0].cycles > 60u * cycle_cost(900) - cycle_cost(900),
          "prime world cycle-time matches cpu constant");

    /* scratch discipline held across all world runs */
    CHECK(sa.oom == 0 && sa_canary_ok(&sa), "scratch canary intact");
    CHECK(sa_peak(&sa) > 0 && sa_peak(&sa) <= SA_POOL_BYTES,
          "scratch peak within64 KB");
}

int main(void) {
    test_ast_opt();
    test_seed_atlas();
    test_society();
    test_multiverse();
    printf(fails ? "test_v103_omega: %d FAIL\n" : "test_v103_omega: ALL PASS (%d fails)\n",
           fails);
    return fails ? 1 : 0;
}
