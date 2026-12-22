/*
 * ViNext v9.0 OMNI-SYNTHESIS — Pillar 4 test: DEI / QD-Score / ERR_LAZY_SOLUTION
 *
 * Three algorithmic alternatives were compared for the behavioral-distance
 * substrate (see core/dgm_archive.h): MAP-Elites grid, raw pairwise
 * divergence, and k-NN over 2048-bit HDC signatures — the third won and is
 * what this test pins down, together with the lazy-solution gate.
 */
#include "../core/dgm_archive.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int passed = 0;
static void ok(const char *label) {
    passed++;
    printf("  [PASS %02d] %s\n", passed, label);
}

static float hamming(const hdc_vec_t *a, const hdc_vec_t *b) {
    return (float)hdc_hamming(a, b);
}

/* eval modes: 0 = lazy (novelty 0, tempting fitness), 1 = genuinely novel */
typedef struct { int mode; int lazy_calls; int strict_calls; } dei_ctx_t;
static dei_ctx_t g_ctx;

static int dei_eval_fn(const dgm_genome_t *g, const char *d, dgm_eval_t *o, void *c) {
    (void)g; (void)d;
    dei_ctx_t *cc = (dei_ctx_t *)c;
    memset(o, 0, sizeof(*o));
    o->crc_ub = 0.001;
    o->hard_failures = 0;
    o->verified_tasks = 3;
    if (cc->mode == 0) {
        o->novelty = 0.0;
        o->fitness = 9.9; /* deceptive: high fitness, zero novelty */
        cc->lazy_calls++;
    } else {
        o->novelty = 0.5;
        o->fitness = 2.0;
        cc->strict_calls++;
    }
    return 0;
}

int main(void) {
    printf("=== ViNext v9.0 — Pillar 4: DEI / QD / ERR_LAZY_SOLUTION ===\n");

    /* --- behavioral signature: deterministic + per-feature 64-bit slabs --- */
    double f1[4] = { 0.5, 1.25, 0.1, 512.0 };
    double f2[4] = { 0.5, 1.25, 0.1, 512.0 };
    double f3[4] = { 0.516, 1.25, 0.1, 512.0 }; /* one step in feature 0 */
    double f4b[4] = { 0.516, 1.266, 0.116, 513.0 }; /* steps in all four */
    hdc_vec_t s1, s2, s3, s4b;
    dgm_behavior_signature(f1, 4, &s1);
    dgm_behavior_signature(f2, 4, &s2);
    dgm_behavior_signature(f3, 4, &s3);
    dgm_behavior_signature(f4b, 4, &s4b);
    assert(hamming(&s1, &s2) == 0.0f);
    /* one changed feature flips only its own 64-bit slab (~32 bits) */
    float d_one = hamming(&s1, &s3);
    assert(d_one >= 16.0f && d_one <= 112.0f);
    /* all four changed -> ~4 slabs, graded distance not all-or-nothing */
    float d_all = hamming(&s1, &s4b);
    assert(d_all > 96.0f && d_all < 320.0f);
    dgm_behavior_signature(NULL, 0, &s2);
    for (int i = 0; i < HDC_WORDS; i++) assert(s2.w[i] == 0);
    ok("behavior signature: deterministic, graded 64-bit feature slabs");

    /* --- k-NN novelty --- */
    static dgm_qd_t q;
    dgm_qd_init(&q);
    assert(q.n == 0);
    float nov = 0, qds = 0, dei = 0;

    /* first entry always accepted */
    assert(dgm_step_dei(&q, &s1, 0x1u, 0x1u, "seed-a", &nov, &qds, &dei) == DGM_OK);
    assert(q.n == 1 && nov == 1.0f && qds == 1.0f);
    assert(dei > 0.0f && dei <= 1.0f);
    ok("first entry accepted (novelty=1, QD=1)");

    /* exact duplicate with no new edge class -> lazy rejection */
    assert(dgm_step_dei(&q, &s1, 0x1u, 0x1u, "dup", &nov, NULL, NULL) ==
           DGM_REJECT_NOVELTY);
    assert(q.n == 1 && q.rej_novelty == 1);
    assert(nov < DGM_NOVELTY_FLOOR);
    ok("ERR_LAZY: behaviorally identical candidate rejected (novelty < floor)");

    /* duplicate behavior BUT new edge class -> accepted as stepping stone */
    assert(dgm_step_dei(&q, &s1, 0x3u, 0x1u, "stone", &nov, NULL, NULL) == DGM_OK);
    assert(q.n == 2 && (q.accepted_edge_union & 0x3u) == 0x3u);
    ok("ERR_LAZY: low-novelty candidate with NEW edge class kept (stepping stone)");

    /* trivial: empty edge mask / zero signature */
    assert(dgm_step_dei(&q, &s3, 0u, 0x1u, "empty", NULL, NULL, NULL) ==
           DGM_REJECT_TRIVIAL);
    hdc_vec_t zero;
    memset(&zero, 0, sizeof(zero));
    assert(dgm_step_dei(&q, &zero, 0x7u, 0x1u, "zerosig", NULL, NULL, NULL) ==
           DGM_REJECT_TRIVIAL);
    assert(q.rej_trivial == 2 && q.n == 2);
    ok("ERR_LAZY: trivial candidates (no edges / zero signature) rejected");

    /* missing required edge class */
    assert(dgm_step_dei(&q, &s3, 0x4u, 0x7u, "regress", NULL, NULL, NULL) ==
           DGM_REJECT_EDGES);
    assert(q.rej_edges == 1 && q.n == 2);
    ok("ERR_LAZY: candidate missing required edge classes rejected");

    /* accepted distinct entry raises QD and DEI */
    assert(dgm_step_dei(&q, &s3, 0x7u, 0x1u, "far", &nov, &qds, &dei) == DGM_OK);
    assert(q.n == 3);
    float qd_before = qds;
    /* two more distant signatures */
    double f4[4] = { 7.75, 3.5, 0.9, 77.0 };
    double f5[4] = { -2.25, 6.0, 0.42, 1000.0 };
    hdc_vec_t s4, s5;
    dgm_behavior_signature(f4, 4, &s4);
    dgm_behavior_signature(f5, 4, &s5);
    assert(dgm_step_dei(&q, &s4, 0xFu, 0x1u, "d4", &nov, &qds, &dei) == DGM_OK);
    assert(qds > qd_before); /* behavioral volume grows */
    assert(dgm_step_dei(&q, &s5, 0x1Fu, 0x1u, "d5", NULL, &qds, &dei) == DGM_OK);
    assert(q.n == 5);
    /* DEI with 5 spread entries + full-ish edge coverage must exceed the
     * 1-entry baseline */
    assert(dei > 0.1f);
    ok("QD-Score grows with behavioral volume; DEI stays in [0,1]");

    /* k-NN distance: a point far from everything scores high novelty */
    double ffar[4] = { 99.0, -99.0, 0.99, 123.0 };
    hdc_vec_t sfar;
    dgm_behavior_signature(ffar, 4, &sfar);
    float nov_far = dgm_novelty_knn(&q, &sfar, DGM_KNN_K);
    float nov_near = dgm_novelty_knn(&q, &s5, DGM_KNN_K);
    /* 4-feature signatures cap at ~4 slabs ~= 0.066 normalized distance;
     * the far candidate sits near that cap, the near one on its own slab. */
    assert(nov_far > nov_near + 0.01f);
    assert(nov_far > 0.04f);
    assert(nov_near < 0.05f);
    ok("k-NN HDC novelty ranks far candidates above near ones");

    /* capacity: fill to DGM_QD_MAX then reject */
    int fills = 0;
    for (int i = 0; q.n < DGM_QD_MAX && i < DGM_QD_MAX * 4; i++) {
        double f[4] = { i * 0.0173, i * 0.31, (i % 100) / 100.0, (double)(i * 7) };
        hdc_vec_t s;
        dgm_behavior_signature(f, 4, &s);
        if (dgm_step_dei(&q, &s, 0x8001u | ((uint32_t)i << 1), 0x1u, "fill",
                         NULL, NULL, NULL) == DGM_OK)
            fills++;
    }
    assert(q.n == DGM_QD_MAX);
    double fover[4] = { 5.5, 6.5, 0.5, 555.0 };
    hdc_vec_t sover;
    dgm_behavior_signature(fover, 4, &sover);
    assert(dgm_step_dei(&q, &sover, 0xFFFFu, 0x1u, "over", NULL, NULL, NULL) ==
           DGM_REJECT_FULL);
    assert(q.rej_full == 1);
    printf("  [info] filled %d/%d entries before overflow rejection\n",
           fills, DGM_QD_MAX);
    ok("static capacity DGM_QD_MAX=512 enforced (fail closed, 0 malloc)");

    /* --- ERR_LAZY gate inside the phylogenetic dgm_step --- */
    static dgm_archive_t ar;
    assert(dgm_open(&ar, NULL, 424242ULL) == 0);
    dgm_genome_t root;
    dgm_eval_t ev;
    dgm_default_genome(&root);
    memset(&ev, 0, sizeof(ev));
    ev.fitness = 1.0;
    ev.novelty = 1.0;
    ev.crc_ub = 0.001;
    ev.hard_failures = 0;
    ev.verified_tasks = 5;
    assert(dgm_seed_root(&ar, &root, &ev, "test-root") >= 0);
    assert(ar.count == 1 && ar.accepted_count == 1);

    /* eval that returns zero novelty = lazy re-derivation */
    memset(&g_ctx, 0, sizeof(g_ctx));
    int32_t id_lazy = dgm_step(&ar, dei_eval_fn, &g_ctx, "lazy-child");
    assert(id_lazy == 1);
    assert(ar.nodes[1].accepted == 0);       /* rejected despite fitness 9.9 */
    assert(ar.lazy_rejected == 1);
    assert(ar.rejected_count == 1 && ar.accepted_count == 1);
    g_ctx.mode = 1;
    int32_t id_ok = dgm_step(&ar, dei_eval_fn, &g_ctx, "novel-child");
    assert(id_ok == 2 && ar.nodes[2].accepted == 1);
    assert(ar.accepted_count == 2 && ar.lazy_rejected == 1);
    ok("dgm_step: ERR_LAZY gate rejects novelty=0 child, admits novelty=0.5");

    /* dgm_to_json reports the lazy counter */
    char js[512];
    dgm_to_json(&ar, js, sizeof(js));
    assert(strstr(js, "\"lazy_rejected\":1") != NULL);
    printf("  [info] %s\n", js);
    ok("archive JSON reports nodes/accepted/rejected/lazy_rejected");

    assert(g_ctx.lazy_calls == 1 && g_ctx.strict_calls == 1);
    printf("=== PILLAR 4 DEI/QD/ERR_LAZY: %d PASS ===\n", passed);
    return 0;
}
