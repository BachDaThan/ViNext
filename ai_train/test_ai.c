#include "ai_train.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static double quad_loss(const double *th, int dim, void *ctx) {
    const double *tgt = (const double *)ctx;
    double s = 0.0;
    for (int i = 0; i < dim; i++) { double d = th[i] - tgt[i]; s += d * d; }
    return s;
}

int main(void) {
    /* 1. Forward-Forward (zero backprop) on XOR */
    ff_net_t net;
    ff_init(&net, 2.0f);
    const float xs[4][2] = { {-1,-1}, {-1,1}, {1,-1}, {1,1} };
    const int ys[4] = { 0, 1, 1, 0 };
    for (int ep = 0; ep < 600; ep++) {
        for (int i = 0; i < 4; i++) {
            float pos[4] = { xs[i][0], xs[i][1], ys[i] ? -1.0f : 1.0f, ys[i] ? 1.0f : -1.0f };
            float neg[4] = { xs[i][0], xs[i][1], ys[i] ? 1.0f : -1.0f, ys[i] ? -1.0f : 1.0f };
            ff_train_step(&net, pos, 1, 0.02f);
            ff_train_step(&net, neg, 0, 0.02f);
        }
    }
    int correct = 0;
    for (int i = 0; i < 4; i++) if (ff_predict_xor(&net, xs[i][0], xs[i][1]) == ys[i]) correct++;
    assert(correct == 4);
    printf("[ai_train] Forward-Forward (0 backprop) XOR PASS (%d/4)\n", correct);

    /* 2. MeZO (O(1) gradient memory) */
    double th[8] = {0}, tgt[8] = { 1.5, -2.0, 0.5, 3.0, -1.0, 2.5, 0.25, -0.75 };
    double l0 = quad_loss(th, 8, tgt);
    double l1 = mezo_optimize(th, 8, quad_loss, tgt, 2000, 0.01, 1e-3, 777);
    assert(l1 < 0.05 && l1 < l0 * 0.01);
    printf("[ai_train] MeZO (O(1) mem) PASS (loss %.3f -> %.6f)\n", l0, l1);

    /* 3. One-Shot Dataset Distillation */
    float data[30 * 2], protos[3 * 2]; int labels[30];
    const float centers[3][2] = { {-5, 0}, {5, 0}, {0, 6} };
    for (int i = 0; i < 30; i++) {
        int c = i % 3; labels[i] = c;
        data[i * 2] = centers[c][0] + 0.2f * sinf((float)i);
        data[i * 2 + 1] = centers[c][1] + 0.2f * cosf((float)i);
    }
    oneshot_distill_centroids(data, labels, 30, 2, 3, protos);
    assert(oneshot_predict((float[]){-4.8f, 0.1f}, protos, 3, 2) == 0);
    assert(oneshot_predict((float[]){4.9f, -0.2f}, protos, 3, 2) == 1);
    assert(oneshot_predict((float[]){0.1f, 5.7f}, protos, 3, 2) == 2);
    printf("[ai_train] One-Shot Distillation PASS (30 -> 3 prototypes, 3/3)\n");

    /* 4. Binary HDC (2048-bit) associative memory + FlashDB CRC32 persistence */
    hdc_vec_t k_country, k_capital, v_vn, v_hn, v_jp, v_tk, pair1, pair2, mem, query;
    hdc_random(&k_country, 1); hdc_random(&k_capital, 2);
    hdc_random(&v_vn, 10); hdc_random(&v_hn, 11);
    hdc_random(&v_jp, 20); hdc_random(&v_tk, 21);
    hdc_bind(&v_vn, &v_hn, &pair1);
    hdc_bind(&v_jp, &v_tk, &pair2);
    hdc_vec_t pairs[2] = { pair1, pair2 };
    hdc_bundle(pairs, 2, &mem);
    hdc_bind(&mem, &v_vn, &query); /* unbind Vietnam -> expect Hanoi! */
    hdc_vec_t dict[4] = { v_vn, v_hn, v_jp, v_tk };
    int dist = 0;
    int hit = hdc_query_nearest(&query, dict, 4, &dist);
    assert(hit == 1 && dist < 800);

    const char *dbp = "build/test_hdc.fdb";
    remove(dbp);
    assert(flashdb_append(dbp, "hanoi", &v_hn) == 0);
    assert(flashdb_append(dbp, "tokyo", &v_tk) == 0);
    flashdb_rec_t recs[4];
    int nr = flashdb_load(dbp, recs, 4);
    assert(nr == 2 && strcmp(recs[0].key, "hanoi") == 0 && hdc_hamming(&recs[0].vec, &v_hn) == 0);
    printf("[ai_train] HDC-2048 + FlashDB CRC32 PASS (unbind hit=hanoi dist=%d/2048, %d recs)\n", dist, nr);
    return 0;
}
