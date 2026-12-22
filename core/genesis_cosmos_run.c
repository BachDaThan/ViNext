/* ViNext v10.1 — GENESIS-COSMOS CLI runner (links the arena engine). */
#define _POSIX_C_SOURCE 200809L
#include "genesis_cosmos.h"
#include "scratch_arena.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int arg_i(int argc, char **argv, const char *key) {
    for (int i = 1; i < argc - 1; i++)
        if (strcmp(argv[i], key) == 0) return i + 1;
    return -1;
}

int main(int argc, char **argv) {
    const char *mode = (argc > 1) ? argv[1] : "";
    const char *out = NULL;
    const char *corpus = NULL;
    int oi = arg_i(argc, argv, "--out");
    int ci = arg_i(argc, argv, "--corpus-prefix");
    if (oi > 0) out = argv[oi];
    if (ci > 0) corpus = argv[ci];

    int holdout_phase = (strcmp(mode, "holdout") == 0);
    int round_phase = (strcmp(mode, "round") == 0);
    int omega_phase = (strcmp(mode, "omega") == 0);
    if (!holdout_phase && !round_phase && !omega_phase) {
        fprintf(stderr,
                "usage: genesis_cosmos round|holdout|omega [--out F] "
                "[--corpus-prefix P]\n");
        return 2;
    }

    static omni_lexicon_t lx;
    ol_init(&lx, "");
    ol_seed_all(&lx);
    static scratch_arena_t sa;
    sa_init(&sa);

    /* ---- v10.3 OMEGA: multiverse + Kardashev + society + atlas ---- */
    if (omega_phase) {
        static gc_omega_stats_t st;
        int rc = gc_omega_run(&lx, &sa, &st);
        if (rc != 0) {
            fprintf(stderr, "[omega] run failed rc=%d\n", rc);
            return 100 + rc;
        }
        char j[8192];
        int n = snprintf(j, sizeof j,
            "{\"omega\":{\"winner\":%u,\"worlds_alive\":%u,"
            "\"worlds_dead\":%u,\"winner_trials\":%u,"
            "\"winner_hard\":%u,\"winner_loss\":%u,"
            "\"attacks_total\":%u,\"repelled_total\":%u,"
            "\"consistent_attacks\":%u,\"merged_domains\":%u,"
            "\"wormhole_ops\":%u,\"branches_merged\":%u,"
            "\"skills_new\":%u,\"kardashev_level\":%u,"
            "\"l1_domains\":%u,\"autophagy_pairs\":%u,"
            "\"autophagy_merged\":%u,\"cycles_r1\":%u,"
            "\"cycles_r2\":%u,\"vn_synthesized\":%u,"
            "\"bandit_updates\":%u,\"laws\":%u,"
            "\"law_violations\":%u,\"mind_nodes\":%u,"
            "\"mind_edges\":%u,\"agents\":%u,\"mitosis\":%u,"
            "\"specialists\":%u,\"academy_grads\":%u,"
            "\"royalties\":%u,\"royalty_rejected\":%u,"
            "\"gini_moves\":%u,\"escrow_locked\":%u,"
            "\"guilds\":%u,\"council_seats\":%u,"
            "\"ao_rules_fired\":%u,\"ao_exprs\":%u,"
            "\"ao_exprs_shrunk\":%u,\"ao_toks_in\":%u,"
            "\"ao_toks_out\":%u,\"sa_bytes\":%u,"
            "\"sa_entries\":%u,\"sa_find_ok\":%u,"
            "\"sa_derive_ns\":%u,\"civitas_conserved\":%u,"
            "\"arena_peak\":%u,\"scratch_ok\":%u,"
            "\"fac_wars\":%u,\"fac_synth\":%u,\"fac_promotions\":%u,"
            "\"fac_demotions\":%u,\"fac_field_duties\":%u,"
            "\"fac_swans\":%u,\"fac_treaties\":%u,"
            "\"fac_coalition\":%u,\"fac_max_share\":%u,"
            "\"fac_final_share\":%u,\"fac_tiers\":[%u,%u,%u,%u],"
            "\"fac_drought_peak\":%u,\"fac_law_viol_peak\":%u,\"hlm\":{\"events\":%u,\"groups\":%u,\"peak\":%u,\"sha_tests\":%u,\"sha_matches\":%u,\"expand_max_ns\":%u,\"tamper_rej\":%u,\"idx_fail_closed\":%u,\"woken\":%u,\"activations\":%u,\"bi_conflicts\":%u,\"bi_drifts\":%u,\"bi_backfills\":%u,\"nrt_conflicts\":%u,\"hot\":%u,\"const_bytes\":%u,\"store_bytes\":%u,\"wire_bytes\":%u,\"verbose_bytes\":%u,\"ratio\":%.4f}}}",
            st.winner, st.worlds_alive, st.worlds_dead,
            st.winner_trials, st.winner_hard, st.winner_loss,
            st.attacks_total, st.repelled_total, st.consistent_attacks,
            st.merged_domains, st.wormhole_ops, st.branches_merged,
            st.skills_new, st.kardashev_level,
            st.l1_domains, st.autophagy_pairs, st.autophagy_merged,
            st.cycles_r1, st.cycles_r2, st.vn_synthesized,
            st.bandit_updates, st.laws, st.law_violations,
            st.mind_nodes, st.mind_edges, st.agents, st.mitosis,
            st.specialists, st.academy_grads, st.royalties,
            st.royalty_rejected, st.gini_moves, st.escrow_locked,
            st.guilds, st.council_seats, st.ao_rules_fired,
            st.ao_exprs, st.ao_exprs_shrunk, st.ao_toks_in,
            st.ao_toks_out, st.sa_bytes, st.sa_entries, st.sa_find_ok,
            st.sa_derive_ns, st.civitas_conserved, st.arena_peak,
            st.scratch_ok,
            st.fac_wars, st.fac_synth, st.fac_promotions,
            st.fac_demotions, st.fac_field_duties,
            st.fac_swans, st.fac_treaties,
            st.fac_coalition, st.fac_max_share,
            st.fac_final_share,
            st.fac_tier_count[0], st.fac_tier_count[1],
            st.fac_tier_count[2], st.fac_tier_count[3],
            st.fac_drought_peak, st.fac_law_viol_peak,
            st.hlm_events, st.hlm_groups, st.hlm_peak, st.hlm_sha_tests,
            st.hlm_sha_matches, st.hlm_expand_max_ns, st.hlm_tamper_rej,
            st.hlm_idx_fail_closed, st.hlm_woken, st.hlm_activations,
            st.hlm_bi_conflicts, st.hlm_bi_drifts, st.hlm_bi_backfills,
            st.hlm_nrt_conflicts, st.hlm_hot, st.hlm_const_events,
            st.hlm_store_bytes, st.hlm_wire_bytes, st.hlm_verbose_bytes,
            st.hlm_ratio);
        if (n < 0 || (size_t)n >= sizeof j) return 199;
        if (out) {
            FILE *f = fopen(out, "w");
            if (!f) return 198;
            fprintf(f, "%s\n", j);
            fclose(f);
        }
        printf("%s\n", j);
        fprintf(stderr,
            "[omega] winner=W%u alive=%u dead=%u kardashev=%u "
            "domains=%u laws=%u viol=%u ao_rules=%u sa=%uB "
            "derive=%uns arena_peak=%uB\n",
            st.winner, st.worlds_alive, st.worlds_dead,
            st.kardashev_level, st.merged_domains, st.laws,
            st.law_violations, st.ao_rules_fired, st.sa_bytes,
            st.sa_derive_ns, st.arena_peak);
        return 0;
    }
    static gc_arena_t arena;
    gc_arena_init(&arena, &lx, &sa, 20261222u);

    /* Phase 1: public split — 3 economy epochs over the 240 exercises
     * (deterministic set; epochs give the conformal gate n >= 459 for
     * its 99% Clopper-Pearson upper bound). Corpus written epoch 0 only. */
    uint32_t ran = 0;
    for (int e = 0; e < 3; e++)
        ran += gc_run_split(&arena, 0, GC_PUBLIC,
                            (round_phase && e == 0) ? corpus : NULL);
    if (ran == 0) { fprintf(stderr, "public split produced 0 trials\n"); return 4; }

    /* Invention: skills + dynamic domains from proven patterns */
    uint32_t skills = 0, domains = 0;
    gc_invent(&arena, &skills, &domains);

    /* Phase 2 (holdout mode only): hidden80 AFTER invention gates */
    if (holdout_phase) {
        uint32_t hran = 0;
        for (int e = 0; e < 6; e++)
            hran += gc_run_split(&arena, 1, GC_HOLDOUT, NULL);
        if (hran == 0) { fprintf(stderr, "holdout produced 0 trials\n"); return 5; }
    }

    /* Sanity: the five-role economy conserves 65,536 credits */
    uint32_t sum = 0;
    for (unsigned g = 0; g < EV_GUILD_ACCOUNTS; g++)
        sum += arena.civ.balance[g];
    if (sum != EV_CIVITAS_CREDITS) {
        fprintf(stderr, "civitas conservation violated: %u\n", sum);
        return 6;
    }
    /* Sanity: scratch arena never exhausted, canary intact */
    if (sa.oom != 0 || !sa_canary_ok(&sa)) {
        fprintf(stderr, "scratch arena oom=%u canary=%d peak=%u\n",
                sa.oom, sa_canary_ok(&sa), sa_peak(&sa));
        return 7;
    }

    char report[16384];   /* base report + full inventory roster */
    int w = gc_report_json(&arena, report, sizeof(report));
    if (w < 0) return 8;
    if (out) {
        FILE *f = fopen(out, "w");
        if (!f) return 9;
        fprintf(f, "%s\n", report);
        fclose(f);
    }
    printf("%s\n", report);
    fprintf(stderr,
            "[cosmos] mode=%s trials=%u hard=%u attacks=%u/%u repelled "
            "skills=%u domains=%u qd %.4f->%.4f arena_peak=%uB\n",
            mode, arena.trials, arena.hard_failures, arena.attacks,
            arena.attacks_repelled, arena.skills_minted, arena.domains_added,
            (double)arena.qd_baseline, (double)gc_qd(&arena), sa_peak(&sa));
    return 0;
}
