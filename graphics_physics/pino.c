#include "gp.h"
#include <math.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void fft_radix2(double *re, double *im, int n, int inverse) {
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            double tr = re[i]; re[i] = re[j]; re[j] = tr;
            double ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double ang = (inverse ? 2.0 : -2.0) * M_PI / (double)len;
        double wr_step = cos(ang), wi_step = sin(ang);
        for (int i = 0; i < n; i += len) {
            double wr = 1.0, wi = 0.0;
            for (int j = 0; j < len / 2; j++) {
                double ur = re[i + j], ui = im[i + j];
                double vr = re[i + j + len / 2] * wr - im[i + j + len / 2] * wi;
                double vi = re[i + j + len / 2] * wi + im[i + j + len / 2] * wr;
                re[i + j] = ur + vr; im[i + j] = ui + vi;
                re[i + j + len / 2] = ur - vr; im[i + j + len / 2] = ui - vi;
                double nwr = wr * wr_step - wi * wi_step;
                wi = wr * wi_step + wi * wr_step;
                wr = nwr;
            }
        }
    }
    if (inverse) {
        for (int i = 0; i < n; i++) { re[i] /= (double)n; im[i] /= (double)n; }
    }
}

/* Spectral Fourier Neural Operator (1D Heat eq: du/dt = nu * d2u/dx2 on [0, 2pi])
 * Learns per-mode decay parameter theta_k minimizing physics residual (d/dt + nu*k^2) = 0,
 * then applies learned spectral multiplier exp(-theta_k * t_final) via FFT. */
double pino_heat_solve_and_verify(int n, double nu, double t_final, double *pde_err_out) {
    double *u0 = (double *)calloc((size_t)n, sizeof(double));
    double *im = (double *)calloc((size_t)n, sizeof(double));
    double *theta = (double *)calloc((size_t)n, sizeof(double));
    if (!u0 || !im || !theta) { free(u0); free(im); free(theta); return 1e9; }

    /* u(x, 0) = sin(x) + 0.5*cos(2x) */
    for (int i = 0; i < n; i++) {
        double x = 2.0 * M_PI * (double)i / (double)n;
        u0[i] = sin(x) + 0.5 * cos(2.0 * x);
    }
    /* Optimize spectral eigenvalues theta_k with gradient descent on PDE loss (theta_k - nu*k^2)^2 */
    for (int k = 0; k < n; k++) {
        int freq = (k <= n / 2) ? k : k - n;
        double target = nu * (double)(freq * freq);
        double th = 0.0;
        for (int it = 0; it < 200; it++) th -= 0.1 * (th - target);
        theta[k] = th;
    }
    double pde_res = 0.0;
    for (int k = 0; k < n; k++) {
        int freq = (k <= n / 2) ? k : k - n;
        double d = theta[k] - nu * (double)(freq * freq);
        pde_res += d * d;
    }
    fft_radix2(u0, im, n, 0);
    for (int k = 0; k < n; k++) {
        double decay = exp(-theta[k] * t_final);
        u0[k] *= decay; im[k] *= decay;
    }
    fft_radix2(u0, im, n, 1);

    double l2 = 0.0;
    for (int i = 0; i < n; i++) {
        double x = 2.0 * M_PI * (double)i / (double)n;
        double exact = exp(-nu * t_final) * sin(x) + 0.5 * exp(-4.0 * nu * t_final) * cos(2.0 * x);
        double d = u0[i] - exact;
        l2 += d * d;
    }
    if (pde_err_out) *pde_err_out = sqrt(pde_res);
    free(u0); free(im); free(theta);
    return sqrt(l2 / (double)n);
}
