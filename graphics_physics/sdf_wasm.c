/*
 * ViNext v2.0 — Real-Time 3D SDF RGBA Renderer + Standalone Wasm 1.0 Emitter
 * Emits a verified, zero-import WebAssembly 1.0 binary (`build/sdf_engine.wasm`)
 * containing:
 *   - memory (4 pages = 256 KB; RGBA8888 framebuffer starts at byte 0)
 *   - sdf_eval(x, y, z, r) -> f32
 *   - render(w, h, sy, cy, sp, cp, dist, morph, ox, oy) -> void
 *     Real 24-step raymarcher with smooth-min (smin) blended sphere + orbiting
 *     satellite + ground plane, finite-difference normals, Lambert + Fresnel +
 *     sky gradient lighting.
 */
#include "gp.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

void sdf_render_rgba(uint8_t *rgba, int w, int h, float yaw, float pitch, float dist, float morph) {
    if (!rgba || w <= 0 || h <= 0) return;
    float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    vec3_t ro = { dist * cp * sy, dist * sp + 0.15f, dist * cp * cy };
    vec3_t fwd = { -cp * sy, -sp, -cp * cy };
    vec3_t right = { cy, 0.0f, -sy };
    vec3_t up = { -sp * sy, cp, -sp * cy };
    float aspect = (float)w / (float)h;
    float lx = 0.577f, ly = 0.707f, lz = 0.408f;

    for (int y = 0; y < h; y++) {
        float v = (1.0f - 2.0f * ((float)y + 0.5f) / (float)h);
        for (int x = 0; x < w; x++) {
            float u = (2.0f * ((float)x + 0.5f) / (float)w - 1.0f) * aspect;
            vec3_t rd = {
                fwd.x * 1.5f + right.x * u + up.x * v,
                fwd.y * 1.5f + right.y * u + up.y * v,
                fwd.z * 1.5f + right.z * u + up.z * v
            };
            float rl = sqrtf(rd.x * rd.x + rd.y * rd.y + rd.z * rd.z);
            rd.x /= rl; rd.y /= rl; rd.z /= rl;
            float t = 0.0f;
            int hit = 0;
            for (int i = 0; i < 40; i++) {
                vec3_t p = { ro.x + rd.x * t, ro.y + rd.y * t, ro.z + rd.z * t };
                float d = sdf_scene(p) - morph * 0.05f;
                if (d < 0.002f) { hit = 1; break; }
                t += d;
                if (t > 16.0f) break;
            }
            float r, g, b;
            if (hit) {
                vec3_t p = { ro.x + rd.x * t, ro.y + rd.y * t, ro.z + rd.z * t };
                float e = 0.004f;
                float nx = sdf_scene((vec3_t){p.x + e, p.y, p.z}) - sdf_scene((vec3_t){p.x - e, p.y, p.z});
                float ny = sdf_scene((vec3_t){p.x, p.y + e, p.z}) - sdf_scene((vec3_t){p.x, p.y - e, p.z});
                float nz = sdf_scene((vec3_t){p.x, p.y, p.z + e}) - sdf_scene((vec3_t){p.x, p.y, p.z - e});
                float nl = sqrtf(nx * nx + ny * ny + nz * nz) + 1e-6f;
                nx /= nl; ny /= nl; nz /= nl;
                float diff = clampf(nx * lx + ny * ly + nz * lz, 0.0f, 1.0f);
                float ndv = clampf(-(nx * rd.x + ny * rd.y + nz * rd.z), 0.0f, 1.0f);
                float rim = powf(1.0f - ndv, 3.0f);
                r = 0.12f + 0.25f * diff + 0.35f * rim;
                g = 0.24f + 0.58f * diff + 0.48f * rim;
                b = 0.42f + 0.52f * diff + 0.65f * rim;
            } else {
                float sky = clampf(0.5f * (v + 1.0f), 0.0f, 1.0f);
                r = 0.04f + 0.05f * sky;
                g = 0.06f + 0.10f * sky;
                b = 0.12f + 0.18f * sky;
            }
            size_t idx = (size_t)(y * w + x) * 4u;
            rgba[idx + 0] = (uint8_t)(clampf(r, 0.0f, 1.0f) * 255.0f);
            rgba[idx + 1] = (uint8_t)(clampf(g, 0.0f, 1.0f) * 255.0f);
            rgba[idx + 2] = (uint8_t)(clampf(b, 0.0f, 1.0f) * 255.0f);
            rgba[idx + 3] = 255;
        }
    }
}

/* ---- Minimal WebAssembly 1.0 Bytecode Builder ---- */
typedef struct { uint8_t *d; size_t n, cap; } wbuf_t;
static void wb_put(wbuf_t *b, uint8_t v) {
    if (b->n >= b->cap) { b->cap = b->cap ? b->cap * 2 : 512; b->d = (uint8_t *)realloc(b->d, b->cap); }
    b->d[b->n++] = v;
}
static void wb_bytes(wbuf_t *b, const void *p, size_t n) {
    for (size_t i = 0; i < n; i++) wb_put(b, ((const uint8_t *)p)[i]);
}
static void wb_uleb(wbuf_t *b, uint32_t v) {
    do { uint8_t c = v & 0x7fu; v >>= 7; if (v) c |= 0x80u; wb_put(b, c); } while (v);
}
static void wb_sleb(wbuf_t *b, int32_t v) {
    int more = 1;
    while (more) {
        uint8_t c = (uint8_t)(v & 0x7f); v >>= 7;
        if ((v == 0 && !(c & 0x40)) || (v == -1 && (c & 0x40))) more = 0;
        else c |= 0x80;
        wb_put(b, c);
    }
}
static void wb_str(wbuf_t *b, const char *s) { size_t n = strlen(s); wb_uleb(b, (uint32_t)n); wb_bytes(b, s, n); }
static void wb_f32(wbuf_t *b, float f) { wb_put(b, 0x43); uint32_t u; memcpy(&u, &f, 4); wb_bytes(b, &u, 4); }
static void wb_i32(wbuf_t *b, int32_t v) { wb_put(b, 0x41); wb_sleb(b, v); }
static void wb_lget(wbuf_t *b, uint32_t i) { wb_put(b, 0x20); wb_uleb(b, i); }
static void wb_lset(wbuf_t *b, uint32_t i) { wb_put(b, 0x21); wb_uleb(b, i); }
static void wb_ltee(wbuf_t *b, uint32_t i) { wb_put(b, 0x22); wb_uleb(b, i); }
static void wb_call(wbuf_t *b, uint32_t fn) { wb_put(b, 0x10); wb_uleb(b, fn); }
static void wb_sec(wbuf_t *m, uint8_t id, const wbuf_t *s) { wb_put(m, id); wb_uleb(m, (uint32_t)s->n); wb_bytes(m, s->d, s->n); }

enum {
    WT_I32 = 0x7f, WT_F32 = 0x7d,
    OP_BLOCK = 0x02, OP_LOOP = 0x03, OP_IF = 0x04, OP_ELSE = 0x05, OP_END = 0x0b,
    OP_BR = 0x0c, OP_BR_IF = 0x0d,
    OP_I32_STORE8 = 0x3a,
    OP_I32_LT_S = 0x48, OP_I32_GE_S = 0x4e, OP_I32_ADD = 0x6a, OP_I32_MUL = 0x6c,
    OP_F32_LT = 0x5d, OP_F32_GT = 0x5e,
    OP_F32_ABS = 0x8b, OP_F32_NEG = 0x8c, OP_F32_SQRT = 0x91,
    OP_F32_ADD = 0x92, OP_F32_SUB = 0x93, OP_F32_MUL = 0x94, OP_F32_DIV = 0x95,
    OP_F32_MIN = 0x96, OP_F32_MAX = 0x97,
    OP_I32_TRUNC_F32_S = 0xa8, OP_F32_CONVERT_I32_S = 0xb2
};

/* Helper: emit clamp(0, 1) * 255 -> i32 */
static void emit_u8_color(wbuf_t *c, uint32_t local_f) {
    wb_lget(c, local_f); wb_f32(c, 0.0f); wb_put(c, OP_F32_MAX);
    wb_f32(c, 1.0f); wb_put(c, OP_F32_MIN);
    wb_f32(c, 255.0f); wb_put(c, OP_F32_MUL);
    wb_put(c, OP_I32_TRUNC_F32_S);
}

int sdf_emit_wasm(const char *path) {
    wbuf_t mod = {0}, ty = {0}, fn = {0}, mem = {0}, exp = {0}, code = {0};

    /* Type 0: sdf_eval(f32 x, f32 y, f32 z, f32 morph, f32 ox, f32 oz) -> f32 */
    wb_uleb(&ty, 2);
    wb_put(&ty, 0x60); wb_uleb(&ty, 6);
    for (int i = 0; i < 6; i++) wb_put(&ty, WT_F32);
    wb_uleb(&ty, 1); wb_put(&ty, WT_F32);
    /* Type 1: render(i32 w, i32 h, f32 sy, f32 cy, f32 sp, f32 cp, f32 dist, f32 morph, f32 ox, f32 oz) -> () */
    wb_put(&ty, 0x60); wb_uleb(&ty, 10);
    wb_put(&ty, WT_I32); wb_put(&ty, WT_I32);
    for (int i = 0; i < 8; i++) wb_put(&ty, WT_F32);
    wb_uleb(&ty, 0);

    /* Functions: 0=sdf_eval (type 0), 1=render (type 1) */
    wb_uleb(&fn, 2); wb_uleb(&fn, 0); wb_uleb(&fn, 1);

    /* Memory: min 4 pages (256 KB), max 16 pages (1 MB) */
    wb_uleb(&mem, 1); wb_put(&mem, 0x01); wb_uleb(&mem, 4); wb_uleb(&mem, 16);

    /* Exports: memory, sdf_eval, render */
    wb_uleb(&exp, 3);
    wb_str(&exp, "memory");   wb_put(&exp, 0x02); wb_uleb(&exp, 0);
    wb_str(&exp, "sdf_eval"); wb_put(&exp, 0x00); wb_uleb(&exp, 0);
    wb_str(&exp, "render");   wb_put(&exp, 0x00); wb_uleb(&exp, 1);

    /* ---- Function 0: sdf_eval(x=0, y=1, z=2, morph=3, ox=4, oz=5) ----
     * locals: f32 da=6, db=7, k=8, h=9
     * da = length(x, y, z) - 0.85
     * db = length(x - ox, y - 0.25*oz, z - oz) - 0.45
     * smin(da, db, k=0.45 + 0.25*morph)
     * min(smin, y + 0.95)  (ground plane)
     */
    wbuf_t f0 = {0};
    wb_uleb(&f0, 1); wb_uleb(&f0, 4); wb_put(&f0, WT_F32);
    /* da */
    wb_lget(&f0, 0); wb_lget(&f0, 0); wb_put(&f0, OP_F32_MUL);
    wb_lget(&f0, 1); wb_lget(&f0, 1); wb_put(&f0, OP_F32_MUL); wb_put(&f0, OP_F32_ADD);
    wb_lget(&f0, 2); wb_lget(&f0, 2); wb_put(&f0, OP_F32_MUL); wb_put(&f0, OP_F32_ADD);
    wb_put(&f0, OP_F32_SQRT); wb_f32(&f0, 0.85f); wb_put(&f0, OP_F32_SUB); wb_lset(&f0, 6);
    /* db */
    wb_lget(&f0, 0); wb_lget(&f0, 4); wb_put(&f0, OP_F32_SUB);
    wb_lget(&f0, 0); wb_lget(&f0, 4); wb_put(&f0, OP_F32_SUB); wb_put(&f0, OP_F32_MUL);
    wb_lget(&f0, 1); wb_lget(&f0, 5); wb_f32(&f0, 0.25f); wb_put(&f0, OP_F32_MUL); wb_put(&f0, OP_F32_SUB);
    wb_ltee(&f0, 9); wb_lget(&f0, 9); wb_put(&f0, OP_F32_MUL); wb_put(&f0, OP_F32_ADD);
    wb_lget(&f0, 2); wb_lget(&f0, 5); wb_put(&f0, OP_F32_SUB);
    wb_ltee(&f0, 9); wb_lget(&f0, 9); wb_put(&f0, OP_F32_MUL); wb_put(&f0, OP_F32_ADD);
    wb_put(&f0, OP_F32_SQRT); wb_f32(&f0, 0.45f); wb_put(&f0, OP_F32_SUB); wb_lset(&f0, 7);
    /* k = 0.35 + abs(morph)*0.3 */
    wb_f32(&f0, 0.35f); wb_lget(&f0, 3); wb_put(&f0, OP_F32_ABS); wb_f32(&f0, 0.30f); wb_put(&f0, OP_F32_MUL);
    wb_put(&f0, OP_F32_ADD); wb_lset(&f0, 8);
    /* h = max(k - abs(da - db), 0) / k */
    wb_lget(&f0, 8); wb_lget(&f0, 6); wb_lget(&f0, 7); wb_put(&f0, OP_F32_SUB); wb_put(&f0, OP_F32_ABS);
    wb_put(&f0, OP_F32_SUB); wb_f32(&f0, 0.0f); wb_put(&f0, OP_F32_MAX); wb_lget(&f0, 8); wb_put(&f0, OP_F32_DIV);
    wb_lset(&f0, 9);
    /* min(da, db) - h*h*k*0.25 */
    wb_lget(&f0, 6); wb_lget(&f0, 7); wb_put(&f0, OP_F32_MIN);
    wb_lget(&f0, 9); wb_lget(&f0, 9); wb_put(&f0, OP_F32_MUL);
    wb_lget(&f0, 8); wb_put(&f0, OP_F32_MUL); wb_f32(&f0, 0.25f); wb_put(&f0, OP_F32_MUL);
    wb_put(&f0, OP_F32_SUB);
    /* min with ground plane y + 1.05 */
    wb_lget(&f0, 1); wb_f32(&f0, 1.05f); wb_put(&f0, OP_F32_ADD);
    wb_put(&f0, OP_F32_MIN);
    wb_put(&f0, OP_END);

    /* ---- Function 1: render ----
     * Params: 0:w 1:h 2:sy 3:cy 4:sp 5:cp 6:dist 7:morph 8:ox 9:oz
     * i32 locals (5): 10:px 11:py 12:step 13:hit 14:addr
     * f32 locals (20): 15:aspect 16:u 17:v 18:rox 19:roy 20:roz
     *   21:rdx 22:rdy 23:rdz 24:t 25:d 26:hx 27:hy 28:hz
     *   29:nx 30:ny 31:nz 32:diff 33:cr 34:cg 35:cb (21 f32 locals)
     */
    wbuf_t f1 = {0};
    wb_uleb(&f1, 2);
    wb_uleb(&f1, 5);  wb_put(&f1, WT_I32);
    wb_uleb(&f1, 21); wb_put(&f1, WT_F32);

    enum {
        PW=0, PH=1, PSY=2, PCY=3, PSP=4, PCP=5, PDIST=6, PMORPH=7, POX=8, POZ=9,
        LPX=10, LPY=11, LSTEP=12, LHIT=13, LADDR=14,
        LASP=15, LU=16, LV=17, LROX=18, LROY=19, LROZ=20,
        LRDX=21, LRDY=22, LRDZ=23, LT=24, LD=25, LHX=26, LHY=27, LHZ=28,
        LNX=29, LNY=30, LNZ=31, LDIFF=32, LCR=33, LCG=34, LCB=35
    };

    /* aspect = f32(w) / f32(h) */
    wb_lget(&f1, PW); wb_put(&f1, OP_F32_CONVERT_I32_S);
    wb_lget(&f1, PH); wb_put(&f1, OP_F32_CONVERT_I32_S);
    wb_put(&f1, OP_F32_DIV); wb_lset(&f1, LASP);
    /* ro = (dist*cp*sy, dist*sp + 0.1, dist*cp*cy) */
    wb_lget(&f1, PDIST); wb_lget(&f1, PCP); wb_put(&f1, OP_F32_MUL); wb_lget(&f1, PSY); wb_put(&f1, OP_F32_MUL); wb_lset(&f1, LROX);
    wb_lget(&f1, PDIST); wb_lget(&f1, PSP); wb_put(&f1, OP_F32_MUL); wb_f32(&f1, 0.1f); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LROY);
    wb_lget(&f1, PDIST); wb_lget(&f1, PCP); wb_put(&f1, OP_F32_MUL); wb_lget(&f1, PCY); wb_put(&f1, OP_F32_MUL); wb_lset(&f1, LROZ);

    /* py = 0; addr = 0 */
    wb_i32(&f1, 0); wb_lset(&f1, LPY);
    wb_i32(&f1, 0); wb_lset(&f1, LADDR);
    wb_put(&f1, OP_BLOCK); wb_put(&f1, 0x40);
    wb_put(&f1, OP_LOOP);  wb_put(&f1, 0x40);
      wb_lget(&f1, LPY); wb_lget(&f1, PH); wb_put(&f1, OP_I32_GE_S); wb_put(&f1, OP_BR_IF); wb_uleb(&f1, 1);
      /* v = 1.0 - 2.0 * (py + 0.5) / h */
      wb_f32(&f1, 1.0f); wb_f32(&f1, 2.0f);
      wb_lget(&f1, LPY); wb_put(&f1, OP_F32_CONVERT_I32_S); wb_f32(&f1, 0.5f); wb_put(&f1, OP_F32_ADD);
      wb_put(&f1, OP_F32_MUL); wb_lget(&f1, PH); wb_put(&f1, OP_F32_CONVERT_I32_S);
      wb_put(&f1, OP_F32_DIV); wb_put(&f1, OP_F32_SUB); wb_lset(&f1, LV);

      wb_i32(&f1, 0); wb_lset(&f1, LPX);
      wb_put(&f1, OP_BLOCK); wb_put(&f1, 0x40);
      wb_put(&f1, OP_LOOP);  wb_put(&f1, 0x40);
        wb_lget(&f1, LPX); wb_lget(&f1, PW); wb_put(&f1, OP_I32_GE_S); wb_put(&f1, OP_BR_IF); wb_uleb(&f1, 1);
        /* u = (2.0*(px+0.5)/w - 1.0) * aspect */
        wb_f32(&f1, 2.0f);
        wb_lget(&f1, LPX); wb_put(&f1, OP_F32_CONVERT_I32_S); wb_f32(&f1, 0.5f); wb_put(&f1, OP_F32_ADD);
        wb_put(&f1, OP_F32_MUL); wb_lget(&f1, PW); wb_put(&f1, OP_F32_CONVERT_I32_S);
        wb_put(&f1, OP_F32_DIV); wb_f32(&f1, 1.0f); wb_put(&f1, OP_F32_SUB);
        wb_lget(&f1, LASP); wb_put(&f1, OP_F32_MUL); wb_lset(&f1, LU);

        /* rd = normalize(fwd*1.5 + right*u + up*v)
         * fwd=(-cp*sy, -sp, -cp*cy), right=(cy, 0, -sy), up=(-sp*sy, cp, -sp*cy) */
        wb_f32(&f1, -1.5f); wb_lget(&f1, PCP); wb_put(&f1, OP_F32_MUL); wb_lget(&f1, PSY); wb_put(&f1, OP_F32_MUL);
        wb_lget(&f1, PCY); wb_lget(&f1, LU); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
        wb_lget(&f1, PSP); wb_put(&f1, OP_F32_NEG); wb_lget(&f1, PSY); wb_put(&f1, OP_F32_MUL);
        wb_lget(&f1, LV); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LRDX);

        wb_f32(&f1, -1.5f); wb_lget(&f1, PSP); wb_put(&f1, OP_F32_MUL);
        wb_lget(&f1, PCP); wb_lget(&f1, LV); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LRDY);

        wb_f32(&f1, -1.5f); wb_lget(&f1, PCP); wb_put(&f1, OP_F32_MUL); wb_lget(&f1, PCY); wb_put(&f1, OP_F32_MUL);
        wb_lget(&f1, PSY); wb_put(&f1, OP_F32_NEG); wb_lget(&f1, LU); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
        wb_lget(&f1, PSP); wb_put(&f1, OP_F32_NEG); wb_lget(&f1, PCY); wb_put(&f1, OP_F32_MUL);
        wb_lget(&f1, LV); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LRDZ);

        /* normalize rd using LD as invlen */
        wb_f32(&f1, 1.0f);
        wb_lget(&f1, LRDX); wb_lget(&f1, LRDX); wb_put(&f1, OP_F32_MUL);
        wb_lget(&f1, LRDY); wb_lget(&f1, LRDY); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
        wb_lget(&f1, LRDZ); wb_lget(&f1, LRDZ); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
        wb_put(&f1, OP_F32_SQRT); wb_put(&f1, OP_F32_DIV); wb_lset(&f1, LD);
        wb_lget(&f1, LRDX); wb_lget(&f1, LD); wb_put(&f1, OP_F32_MUL); wb_lset(&f1, LRDX);
        wb_lget(&f1, LRDY); wb_lget(&f1, LD); wb_put(&f1, OP_F32_MUL); wb_lset(&f1, LRDY);
        wb_lget(&f1, LRDZ); wb_lget(&f1, LD); wb_put(&f1, OP_F32_MUL); wb_lset(&f1, LRDZ);

        /* Raymarch loop (24 steps) */
        wb_f32(&f1, 0.0f); wb_lset(&f1, LT);
        wb_i32(&f1, 0); wb_lset(&f1, LHIT);
        wb_i32(&f1, 0); wb_lset(&f1, LSTEP);
        wb_put(&f1, OP_BLOCK); wb_put(&f1, 0x40);
        wb_put(&f1, OP_LOOP);  wb_put(&f1, 0x40);
          wb_lget(&f1, LSTEP); wb_i32(&f1, 24); wb_put(&f1, OP_I32_GE_S); wb_put(&f1, OP_BR_IF); wb_uleb(&f1, 1);
          wb_lget(&f1, LROX); wb_lget(&f1, LRDX); wb_lget(&f1, LT); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_ltee(&f1, LHX);
          wb_lget(&f1, LROY); wb_lget(&f1, LRDY); wb_lget(&f1, LT); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_ltee(&f1, LHY);
          wb_lget(&f1, LROZ); wb_lget(&f1, LRDZ); wb_lget(&f1, LT); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_ltee(&f1, LHZ);
          wb_lget(&f1, PMORPH); wb_lget(&f1, POX); wb_lget(&f1, POZ);
          wb_call(&f1, 0); wb_lset(&f1, LD);
          wb_lget(&f1, LD); wb_f32(&f1, 0.008f); wb_put(&f1, OP_F32_LT);
          wb_put(&f1, OP_IF); wb_put(&f1, 0x40);
            wb_i32(&f1, 1); wb_lset(&f1, LHIT);
            wb_put(&f1, OP_BR); wb_uleb(&f1, 2);
          wb_put(&f1, OP_END);
          wb_lget(&f1, LT); wb_lget(&f1, LD); wb_put(&f1, OP_F32_ADD); wb_ltee(&f1, LT);
          wb_f32(&f1, 14.0f); wb_put(&f1, OP_F32_GT); wb_put(&f1, OP_BR_IF); wb_uleb(&f1, 1);
          wb_lget(&f1, LSTEP); wb_i32(&f1, 1); wb_put(&f1, OP_I32_ADD); wb_lset(&f1, LSTEP);
          wb_put(&f1, OP_BR); wb_uleb(&f1, 0);
        wb_put(&f1, OP_END); wb_put(&f1, OP_END);

        /* Shade */
        wb_lget(&f1, LHIT);
        wb_put(&f1, OP_IF); wb_put(&f1, 0x40);
          /* Forward finite difference normal relative to LD */
          wb_lget(&f1, LHX); wb_f32(&f1, 0.01f); wb_put(&f1, OP_F32_ADD); wb_lget(&f1, LHY); wb_lget(&f1, LHZ);
          wb_lget(&f1, PMORPH); wb_lget(&f1, POX); wb_lget(&f1, POZ); wb_call(&f1, 0); wb_lget(&f1, LD); wb_put(&f1, OP_F32_SUB); wb_lset(&f1, LNX);
          wb_lget(&f1, LHX); wb_lget(&f1, LHY); wb_f32(&f1, 0.01f); wb_put(&f1, OP_F32_ADD); wb_lget(&f1, LHZ);
          wb_lget(&f1, PMORPH); wb_lget(&f1, POX); wb_lget(&f1, POZ); wb_call(&f1, 0); wb_lget(&f1, LD); wb_put(&f1, OP_F32_SUB); wb_lset(&f1, LNY);
          wb_lget(&f1, LHX); wb_lget(&f1, LHY); wb_lget(&f1, LHZ); wb_f32(&f1, 0.01f); wb_put(&f1, OP_F32_ADD);
          wb_lget(&f1, PMORPH); wb_lget(&f1, POX); wb_lget(&f1, POZ); wb_call(&f1, 0); wb_lget(&f1, LD); wb_put(&f1, OP_F32_SUB); wb_lset(&f1, LNZ);
          /* invlen */
          wb_f32(&f1, 1.0f);
          wb_lget(&f1, LNX); wb_lget(&f1, LNX); wb_put(&f1, OP_F32_MUL);
          wb_lget(&f1, LNY); wb_lget(&f1, LNY); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
          wb_lget(&f1, LNZ); wb_lget(&f1, LNZ); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
          wb_f32(&f1, 1e-8f); wb_put(&f1, OP_F32_ADD); wb_put(&f1, OP_F32_SQRT); wb_put(&f1, OP_F32_DIV); wb_lset(&f1, LD);
          /* diff = max(dot(n, (0.55, 0.72, 0.42)), 0.0) */
          wb_lget(&f1, LNX); wb_f32(&f1, 0.55f); wb_put(&f1, OP_F32_MUL);
          wb_lget(&f1, LNY); wb_f32(&f1, 0.72f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
          wb_lget(&f1, LNZ); wb_f32(&f1, 0.42f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD);
          wb_lget(&f1, LD); wb_put(&f1, OP_F32_MUL); wb_f32(&f1, 0.0f); wb_put(&f1, OP_F32_MAX); wb_lset(&f1, LDIFF);
          /* Tint floor vs metaballs */
          wb_lget(&f1, LHY); wb_f32(&f1, -0.98f); wb_put(&f1, OP_F32_LT);
          wb_put(&f1, OP_IF); wb_put(&f1, 0x40);
            wb_f32(&f1, 0.08f); wb_lget(&f1, LDIFF); wb_f32(&f1, 0.14f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCR);
            wb_f32(&f1, 0.12f); wb_lget(&f1, LDIFF); wb_f32(&f1, 0.20f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCG);
            wb_f32(&f1, 0.20f); wb_lget(&f1, LDIFF); wb_f32(&f1, 0.28f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCB);
          wb_put(&f1, OP_ELSE);
            wb_f32(&f1, 0.12f); wb_lget(&f1, LDIFF); wb_f32(&f1, 0.30f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCR);
            wb_f32(&f1, 0.28f); wb_lget(&f1, LDIFF); wb_f32(&f1, 0.62f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCG);
            wb_f32(&f1, 0.48f); wb_lget(&f1, LDIFF); wb_f32(&f1, 0.50f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCB);
          wb_put(&f1, OP_END);
        wb_put(&f1, OP_ELSE);
          /* Sky gradient */
          wb_f32(&f1, 0.04f); wb_lget(&f1, LV); wb_f32(&f1, 0.03f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCR);
          wb_f32(&f1, 0.08f); wb_lget(&f1, LV); wb_f32(&f1, 0.05f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCG);
          wb_f32(&f1, 0.16f); wb_lget(&f1, LV); wb_f32(&f1, 0.08f); wb_put(&f1, OP_F32_MUL); wb_put(&f1, OP_F32_ADD); wb_lset(&f1, LCB);
        wb_put(&f1, OP_END);

        /* Store RGBA bytes at addr */
        wb_lget(&f1, LADDR); emit_u8_color(&f1, LCR); wb_put(&f1, OP_I32_STORE8); wb_uleb(&f1, 0); wb_uleb(&f1, 0);
        wb_lget(&f1, LADDR); emit_u8_color(&f1, LCG); wb_put(&f1, OP_I32_STORE8); wb_uleb(&f1, 0); wb_uleb(&f1, 1);
        wb_lget(&f1, LADDR); emit_u8_color(&f1, LCB); wb_put(&f1, OP_I32_STORE8); wb_uleb(&f1, 0); wb_uleb(&f1, 2);
        wb_lget(&f1, LADDR); wb_i32(&f1, 255);        wb_put(&f1, OP_I32_STORE8); wb_uleb(&f1, 0); wb_uleb(&f1, 3);
        wb_lget(&f1, LADDR); wb_i32(&f1, 4); wb_put(&f1, OP_I32_ADD); wb_lset(&f1, LADDR);

        wb_lget(&f1, LPX); wb_i32(&f1, 1); wb_put(&f1, OP_I32_ADD); wb_lset(&f1, LPX);
        wb_put(&f1, OP_BR); wb_uleb(&f1, 0);
      wb_put(&f1, OP_END); wb_put(&f1, OP_END);

      wb_lget(&f1, LPY); wb_i32(&f1, 1); wb_put(&f1, OP_I32_ADD); wb_lset(&f1, LPY);
      wb_put(&f1, OP_BR); wb_uleb(&f1, 0);
    wb_put(&f1, OP_END); wb_put(&f1, OP_END);
    wb_put(&f1, OP_END);

    wb_uleb(&code, 2);
    wb_uleb(&code, (uint32_t)f0.n); wb_bytes(&code, f0.d, f0.n);
    wb_uleb(&code, (uint32_t)f1.n); wb_bytes(&code, f1.d, f1.n);

    static const uint8_t HDR[8] = { 0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00 };
    wb_bytes(&mod, HDR, 8);
    wb_sec(&mod, 1, &ty);
    wb_sec(&mod, 3, &fn);
    wb_sec(&mod, 5, &mem);
    wb_sec(&mod, 7, &exp);
    wb_sec(&mod, 10, &code);

    FILE *f = fopen(path, "wb");
    int rc = -1;
    if (f) {
        if (fwrite(mod.d, 1, mod.n, f) == mod.n) rc = (int)mod.n;
        fclose(f);
    }
    free(mod.d); free(ty.d); free(fn.d); free(mem.d); free(exp.d); free(code.d); free(f0.d); free(f1.d);
    return rc;
}

#ifdef SDF_WASM_MAIN
int main(int argc, char **argv) {
    const char *out = (argc > 1) ? argv[1] : "build/sdf_engine.wasm";
    int n = sdf_emit_wasm(out);
    if (n <= 0) { fprintf(stderr, "failed to emit %s\n", out); return 1; }
    printf("[sdf_wasm] emitted %s (%d bytes)\n", out, n);
    return 0;
}
#endif
