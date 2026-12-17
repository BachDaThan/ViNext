#include "gp.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    uint64_t hits = 0, misses = 0;
    assert(sdf_render_ppm("build/sdf_render.ppm", 96, 64, &hits, &misses) == 0);
    assert(hits > 0 && misses > 0);
    printf("[graphics_physics] SDF raymarcher + Radiance Cache PASS (96x64 PPM, hits=%llu, misses=%llu)\n",
           (unsigned long long)hits, (unsigned long long)misses);

    siren_sdf_t net;
    siren_init(&net, 2.0f);
    float rmse = siren_train_sphere(&net, 0.5f, 12000, 0.01f);
    assert(rmse < 0.08f);
    printf("[graphics_physics] SIREN Neural SDF PASS (sphere RMSE=%.4f)\n", rmse);

    uint8_t tex[NTC_TEX][NTC_TEX][3];
    for (int y = 0; y < NTC_TEX; y++)
        for (int x = 0; x < NTC_TEX; x++) {
            float u = (float)x / (float)(NTC_TEX - 1), v = (float)y / (float)(NTC_TEX - 1);
            tex[y][x][0] = (uint8_t)(u * 255.0f);
            tex[y][x][1] = (uint8_t)(v * 255.0f);
            tex[y][x][2] = (uint8_t)((0.5f + 0.5f * sinf((u + v) * 6.28318f)) * 255.0f);
        }
    ntc_model_t ntc;
    double ratio = 0.0;
    double psnr = ntc_compress_and_eval(tex, &ntc, 45, &ratio);
    assert(psnr > 22.0 && ratio >= 8.0);
    printf("[graphics_physics] Neural Texture Compression PASS (grid ratio=%.1fx, PSNR=%.2f dB)\n", ratio, psnr);

    double pde_err = 0.0;
    double l2 = pino_heat_solve_and_verify(64, 0.25, 0.5, &pde_err);
    assert(l2 < 1e-6 && pde_err < 1e-5);
    printf("[graphics_physics] Spectral PINO (FFT 1D heat eq) PASS (L2=%.2e, PDE_res=%.2e)\n", l2, pde_err);
    return 0;
}
