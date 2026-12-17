#include "ai_train.h"
#include <string.h>

static uint64_t splitmix64(uint64_t *x) {
    uint64_t z = (*x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

static void perturb_inplace(double *theta, int dim, double scale, uint64_t seed) {
    uint64_t s = seed;
    for (int i = 0; i < dim; i++) {
        double z = (splitmix64(&s) & 1ULL) ? 1.0 : -1.0;
        theta[i] += scale * z;
    }
}

double mezo_optimize(double *theta, int dim, mezo_loss_fn loss, void *ctx,
                     int steps, double lr, double eps, uint64_t seed) {
    uint64_t master = seed;
    for (int st = 0; st < steps; st++) {
        uint64_t step_seed = splitmix64(&master);
        /* O(1) extra memory: mutate theta in-place by +eps*z, -2*eps*z, +eps*z */
        perturb_inplace(theta, dim, +eps, step_seed);
        double lp = loss(theta, dim, ctx);
        perturb_inplace(theta, dim, -2.0 * eps, step_seed);
        double lm = loss(theta, dim, ctx);
        perturb_inplace(theta, dim, +eps, step_seed);
        double proj_grad = (lp - lm) / (2.0 * eps);
        perturb_inplace(theta, dim, -lr * proj_grad, step_seed);
    }
    return loss(theta, dim, ctx);
}

void oneshot_distill_centroids(const float *data, const int *labels, int n, int dim,
                               int n_classes, float *protos_out) {
    memset(protos_out, 0, (size_t)(n_classes * dim) * sizeof(float));
    int cnt[64] = {0};
    for (int i = 0; i < n; i++) {
        int c = labels[i];
        if (c < 0 || c >= n_classes || c >= 64) continue;
        cnt[c]++;
        for (int d = 0; d < dim; d++) protos_out[c * dim + d] += data[i * dim + d];
    }
    for (int c = 0; c < n_classes && c < 64; c++) {
        if (cnt[c] > 0) {
            float inv = 1.0f / (float)cnt[c];
            for (int d = 0; d < dim; d++) protos_out[c * dim + d] *= inv;
        }
    }
}

int oneshot_predict(const float *x, const float *protos, int n_classes, int dim) {
    int best = 0; float bd = 1e30f;
    for (int c = 0; c < n_classes; c++) {
        float d = 0.0f;
        for (int j = 0; j < dim; j++) {
            float diff = x[j] - protos[c * dim + j];
            d += diff * diff;
        }
        if (d < bd) { bd = d; best = c; }
    }
    return best;
}
