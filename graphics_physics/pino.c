#include "gp.h"
#include <math.h>
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void fft_radix2(double *re, double *im, int n, int inverse) {
    if (!re || !im || n < 1 || (n & (n - 1)) != 0) return;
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
    if (n < 2 || (n & (n - 1)) != 0 || !isfinite(nu) || !isfinite(t_final) || nu < 0.0 || t_final < 0.0) {
        if (pde_err_out) *pde_err_out = 1e9;
        return 1e9;
    }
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

/* Orthonormal DCT-II basis. A spectral Laplacian prior suppresses quantization
 * harmonics while retaining low-frequency structure (the PINO data term). */
static const double DCT8[8][8] = {
    {0.353553390593274, 0.353553390593274, 0.353553390593274, 0.353553390593274, 0.353553390593274, 0.353553390593274, 0.353553390593274, 0.353553390593274},
    {0.490392640201615, 0.415734806151273, 0.277785116509801, 0.097545161008064, -0.097545161008064, -0.277785116509801, -0.415734806151273, -0.490392640201615},
    {0.461939766255643, 0.191341716182545, -0.191341716182545, -0.461939766255643, -0.461939766255643, -0.191341716182545, 0.191341716182545, 0.461939766255643},
    {0.415734806151273, -0.097545161008064, -0.490392640201615, -0.277785116509801, 0.277785116509801, 0.490392640201615, 0.097545161008064, -0.415734806151273},
    {0.353553390593274, -0.353553390593274, -0.353553390593274, 0.353553390593274, 0.353553390593274, -0.353553390593274, -0.353553390593274, 0.353553390593274},
    {0.277785116509801, -0.490392640201615, 0.097545161008064, 0.415734806151273, -0.415734806151273, -0.097545161008064, 0.490392640201615, -0.277785116509801},
    {0.191341716182545, -0.461939766255643, 0.461939766255643, -0.191341716182545, -0.191341716182545, 0.461939766255643, -0.461939766255643, 0.191341716182545},
    {0.097545161008064, -0.277785116509801, 0.415734806151273, -0.490392640201615, 0.490392640201615, -0.415734806151273, 0.277785116509801, -0.097545161008064}
};
static const double LAPLACIAN8[8] = {
    0.0, 0.038060233744357, 0.146446609406726, 0.308658283817455,
    0.5, 0.691341716182545, 0.853553390593274, 0.961939766255643
};

int pino_deblock_8x8(const uint8_t *src, size_t src_stride,
                     uint8_t *dst, size_t dst_stride, float strength) {
    if (!src || !dst || src_stride < 8u || dst_stride < 8u || !isfinite(strength)) return -1;
    if (strength < 0.0f) strength = 0.0f;
    if (strength > 2.0f) strength = 2.0f;
    double c[8][8] = {{0.0}};
    double edge = 0.0;
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            double p = (double)src[(size_t)y * src_stride + (size_t)x] - 127.5;
            if (x > 0) edge += fabs(p - ((double)src[(size_t)y * src_stride + (size_t)(x - 1)] - 127.5));
            if (y > 0) edge += fabs(p - ((double)src[(size_t)(y - 1) * src_stride + (size_t)x] - 127.5));
        }
    }
    /* The edge-aware term reduces smoothing on blocks with real directional detail. */
    double detail = edge / 112.0;
    double shrink = 1.0 / (1.0 + detail * 0.015);
    for (int v = 0; v < 8; v++) {
        for (int u = 0; u < 8; u++) {
            double sum = 0.0;
            for (int y = 0; y < 8; y++) {
                double by = DCT8[v][y];
                for (int x = 0; x < 8; x++) {
                    sum += DCT8[u][x] * by * ((double)src[(size_t)y * src_stride + (size_t)x] - 127.5);
                }
            }
            double freq = LAPLACIAN8[u] + LAPLACIAN8[v];
            double gain = 1.0 / (1.0 + (double)strength * 0.018 * freq * freq * shrink);
            double threshold = (double)strength * (0.35 + 0.22 * freq) * shrink;
            if (u + v >= 7 && fabs(sum) < threshold) sum = 0.0;
            c[v][u] = sum * gain;
        }
    }
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            double value = 127.5;
            for (int v = 0; v < 8; v++) {
                for (int u = 0; u < 8; u++) value += DCT8[v][y] * DCT8[u][x] * c[v][u];
            }
            long q = lrint(value);
            if (q < 0) q = 0;
            if (q > 255) q = 255;
            dst[(size_t)y * dst_stride + (size_t)x] = (uint8_t)q;
        }
    }
    return 0;
}
