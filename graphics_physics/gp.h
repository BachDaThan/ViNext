#ifndef GENESIS_GP_H
#define GENESIS_GP_H

#include <stddef.h>
#include <stdint.h>

/* Pillar 13a: Zero-Polygon 3D SDF + Spatial-Hash Radiance Cache + SIREN Neural SDF */
typedef struct { float x, y, z; } vec3_t;

float sdf_scene(vec3_t p);
int   sdf_project_screen(vec3_t world_position, vec3_t camera_position,
                         float vertical_fov_degrees, int width, int height,
                         float *screen_x_out, float *screen_y_out, float *depth_out);
int   sdf_render_ppm(const char *path, int width, int height, uint64_t *cache_hits, uint64_t *cache_misses);
void  sdf_render_rgba(uint8_t *rgba, int width, int height,
                      float yaw, float pitch, float dist, float morph);
int   sdf_emit_wasm(const char *path);

#define SIREN_H 16
typedef struct {
    float w1[SIREN_H][3], b1[SIREN_H];
    float w2[SIREN_H], b2;
    float omega;
} siren_sdf_t;

void  siren_init(siren_sdf_t *net, float omega);
float siren_eval(const siren_sdf_t *net, vec3_t p);
float siren_train_sphere(siren_sdf_t *net, float radius, int steps, float lr);

/* Pillar 13b: Compact Neural Texture Compression (latent grid + shared MLP) */
#define NTC_TEX   32
#define NTC_GRID  8
#define NTC_CH    4
#define NTC_HID   12
typedef struct {
    int8_t grid[NTC_GRID][NTC_GRID][NTC_CH];
    float  grid_scale;
    float  w1[NTC_HID][NTC_CH], b1[NTC_HID];
    float  w2[3][NTC_HID], b2[3];
} ntc_model_t;

double ntc_compress_and_eval(const uint8_t rgb[NTC_TEX][NTC_TEX][3], ntc_model_t *m,
                             int epochs, double *ratio_out);

/* NTC 8x8x4 latent cache for one RGBA8 32x32 wallpaper/video tile. */
typedef struct {
    int8_t   latent[NTC_GRID * NTC_GRID * NTC_CH];
    float    scale[NTC_CH];
    uint32_t crc32;
} ntc_rgba_tile_t;
int ntc_pack_rgba_tile(const uint8_t rgba[NTC_TEX * NTC_TEX * 4], ntc_rgba_tile_t *packed);
int ntc_unpack_rgba_tile(const ntc_rgba_tile_t *packed, uint8_t rgba[NTC_TEX * NTC_TEX * 4]);

/* Pillar 13c: Radix-2 FFT + Spectral PINO Operator (1D Heat Equation du/dt = nu u_xx) */
void   fft_radix2(double *re, double *im, int n, int inverse);
double pino_heat_solve_and_verify(int n, double nu, double t_final, double *pde_err_out);
/* 8x8 orthonormal spectral PINO deblocking with edge-preserving coefficient shrinkage. */
int pino_deblock_8x8(const uint8_t *src, size_t src_stride,
                     uint8_t *dst, size_t dst_stride, float strength);

#endif
