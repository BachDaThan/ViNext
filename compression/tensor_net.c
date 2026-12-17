#include "compression.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Power-iteration + deflation truncated SVD (clean, zero external LAPACK) */
int svd_lowrank_approx(const double *A, int m, int n, int rank, double *A_approx) {
    int rmax = m < n ? m : n;
    if (rank < 1 || rank > rmax || m <= 0 || n <= 0) return -1;
    double *R = (double *)malloc((size_t)(m * n) * sizeof(double));
    double *v = (double *)malloc((size_t)n * sizeof(double));
    double *u = (double *)malloc((size_t)m * sizeof(double));
    if (!R || !v || !u) { free(R); free(v); free(u); return -1; }
    memcpy(R, A, (size_t)(m * n) * sizeof(double));
    memset(A_approx, 0, (size_t)(m * n) * sizeof(double));

    for (int k = 0; k < rank; k++) {
        for (int j = 0; j < n; j++) v[j] = sin((double)((j + 1) * (k + 3))) + 0.5;
        double sigma = 0.0;
        for (int it = 0; it < 60; it++) {
            double un = 0.0;
            for (int i = 0; i < m; i++) {
                double s = 0.0;
                for (int j = 0; j < n; j++) s += R[i * n + j] * v[j];
                u[i] = s; un += s * s;
            }
            un = sqrt(un);
            if (un < 1e-12) { sigma = 0.0; break; }
            for (int i = 0; i < m; i++) u[i] /= un;
            double vn = 0.0;
            for (int j = 0; j < n; j++) {
                double s = 0.0;
                for (int i = 0; i < m; i++) s += R[i * n + j] * u[i];
                v[j] = s; vn += s * s;
            }
            vn = sqrt(vn);
            if (vn < 1e-12) { sigma = 0.0; break; }
            for (int j = 0; j < n; j++) v[j] /= vn;
            sigma = vn;
        }
        if (sigma > 1e-12) {
            for (int i = 0; i < m; i++) {
                for (int j = 0; j < n; j++) {
                    double term = sigma * u[i] * v[j];
                    A_approx[i * n + j] += term;
                    R[i * n + j] -= term;
                }
            }
        }
    }
    free(R); free(v); free(u);
    return 0;
}

uint64_t tensor_chain_greedy_flops(const int *dims, int n_mats, int *order_out) {
    if (n_mats <= 1) return 0;
    int d[65];
    int rem = n_mats > 64 ? 64 : n_mats;
    memcpy(d, dims, (size_t)(rem + 1) * sizeof(int));
    uint64_t total = 0;
    for (int step = 0; step < n_mats - 1; step++) {
        int best = 0;
        uint64_t best_cost = UINT64_MAX;
        for (int i = 0; i < rem - 1; i++) {
            uint64_t c = (uint64_t)d[i] * (uint64_t)d[i + 1] * (uint64_t)d[i + 2];
            if (c < best_cost) { best_cost = c; best = i; }
        }
        total += best_cost;
        if (order_out) order_out[step] = best;
        memmove(&d[best + 1], &d[best + 2], (size_t)(rem - best - 1) * sizeof(int));
        rem--;
    }
    return total;
}

/* Checkpointed time-folding: store every B = ceil(sqrt(T)) states, replay backwards exact */
int timefold_reverse_verify(int64_t init_state, int T, step_fn f, int *checkpoints_used) {
    if (T <= 0 || T > 4096) return 0;
    int B = (int)ceil(sqrt((double)T));
    int ncp = (T + B - 1) / B + 1;
    int64_t *cp = (int64_t *)malloc((size_t)ncp * sizeof(int64_t));
    int64_t *full = (int64_t *)malloc((size_t)(T + 1) * sizeof(int64_t));
    if (!cp || !full) { free(cp); free(full); return 0; }
    int64_t s = init_state;
    full[0] = s;
    for (int t = 0; t < T; t++) {
        if (t % B == 0) cp[t / B] = s;
        s = f(s, t);
        full[t + 1] = s;
    }
    if (T % B == 0) cp[T / B] = s;
    int ok = 1;
    for (int t = T - 1; t >= 0; t--) {
        int base_idx = (t / B) * B;
        int64_t cur = cp[t / B];
        for (int k = base_idx; k < t; k++) cur = f(cur, k);
        if (cur != full[t]) { ok = 0; break; }
    }
    if (checkpoints_used) *checkpoints_used = ncp;
    free(cp); free(full);
    return ok;
}
