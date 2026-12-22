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
    if (!holdout_phase && !round_phase) {
        fprintf(stderr,
                "usage: genesis_cosmos round|holdout [--out F] "
                "[--corpus-prefix P]\n");
        return 2;
    }

    static omni_lexicon_t lx;
    ol_init(&lx, "");
    ol_seed_all(&lx);
    static scratch_arena_t sa;
    sa_init(&sa);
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
