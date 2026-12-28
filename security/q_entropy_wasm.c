/*
 * ViNext v12.0 — standalone Wasm 1.0 emitter for the qdice core.
 *
 * Follows the repository's sdf_wasm.c pattern: a small C program that
 * writes raw WebAssembly bytecode for a zero-import, zero-libc module.
 * The module is REAL executable logic (not a placeholder):
 *
 *   memory (1 page, exported)
 *   qdice_mix64(x: i64) -> i64
 *       splitmix64 finalizer (the same mixer discipline as the native
 *       stream expander).
 *   qdice_lemire32(r: i32, bound: i32) -> i32
 *       Lemire's fast unbiased mapping; returns the 0-based face or -1
 *       when the word must be rejected and redrawn.
 *   qdice_roll_stream(seed: i64, sides: i32, out_ptr: i32, n: i32,
 *                     consumed_ptr: i32) -> i32
 *       Expands `seed` by golden-gamma stepping + mix64, rolls n faces
 *       (1-based) into linear memory at out_ptr, writes the consumed
 *       draw count at consumed_ptr, returns 1 (0 on bad sides).
 *   qdice_health_stuck(ptr: i32, n: i32) -> i32
 *       NIST-style stuck test over i64 samples at `ptr`: returns 1 when
 *       the 3rd-derivative stream looks like jitter, 0 when frozen
 *       (fail-closed arm of the native health gate).
 *
 * Build:  make dist/vinext_qdice.wasm     (gcc-built emitter, < 30 KB out)
 * The native CLI (vinext qdice) remains the signing authority; this
 * capsule carries the portable roll/health core for embedders.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *d; size_t n, cap; } wbuf_t;

static void wb_put(wbuf_t *b, uint8_t v) {
    if (b->n >= b->cap) {
        b->cap = b->cap ? b->cap * 2 : 512;
        b->d = (uint8_t *)realloc(b->d, b->cap);
    }
    b->d[b->n++] = v;
}
static void wb_bytes(wbuf_t *b, const void *p, size_t n) {
    for (size_t i = 0; i < n; i++) wb_put(b, ((const uint8_t *)p)[i]);
}
static void wb_uleb(wbuf_t *b, uint32_t v) {
    do { uint8_t c = (uint8_t)(v & 0x7fu); v >>= 7; if (v) c |= 0x80u; wb_put(b, c); } while (v);
}
static void wb_sleb(wbuf_t *b, int64_t v) {
    int more = 1;
    while (more) {
        uint8_t c = (uint8_t)(v & 0x7f);
        v >>= 7;
        if ((v == 0 && !(c & 0x40)) || (v == -1 && (c & 0x40))) more = 0;
        else c |= 0x80;
        wb_put(b, c);
    }
}
static void wb_str(wbuf_t *b, const char *s) {
    size_t n = strlen(s);
    wb_uleb(b, (uint32_t)n);
    wb_bytes(b, s, n);
}
static void wb_sec(wbuf_t *m, uint8_t id, const wbuf_t *s) {
    wb_put(m, id);
    wb_uleb(m, (uint32_t)s->n);
    wb_bytes(m, s->d, s->n);
}

/* opcodes */
enum {
    OP_BLOCK = 0x02, OP_LOOP = 0x03, OP_IF = 0x04, OP_ELSE = 0x05, OP_END = 0x0b,
    OP_BR = 0x0c, OP_BR_IF = 0x0d, OP_RETURN = 0x0f,
    OP_CALL = 0x10,
    OP_DROP = 0x1a,
    OP_LGET = 0x20, OP_LSET = 0x21, OP_LTEE = 0x22,
    OP_I32_LOAD = 0x28, OP_I64_LOAD = 0x29,
    OP_I32_STORE = 0x36, OP_I64_STORE = 0x37,
    OP_I32_CONST = 0x41, OP_I64_CONST = 0x42,
    OP_I32_EQZ = 0x45, OP_I32_LT_S = 0x48, OP_I32_LT_U = 0x49,
    OP_I32_GT_S = 0x4a, OP_I32_LE_S = 0x4c, OP_I32_GE_S = 0x4e,
    OP_I64_LT_S = 0x53,
    OP_I32_ADD = 0x6a, OP_I32_SUB = 0x6b, OP_I32_MUL = 0x6c,
    OP_I32_AND = 0x71, OP_I32_OR = 0x72, OP_I32_XOR = 0x73,
    OP_I32_SHR_S = 0x75, OP_I32_SHR_U = 0x76,
    OP_I64_ADD = 0x7c, OP_I64_SUB = 0x7d, OP_I64_MUL = 0x7e,
    OP_I64_SHL = 0x86, OP_I64_SHR_S = 0x87, OP_I64_SHR_U = 0x88,
    OP_I64_XOR = 0x85,
    OP_I64_EXTEND_I32_U = 0xad,
    OP_I32_WRAP_I64 = 0xa7,
    OP_I64_REM_U = 0x82,
    WT_I32 = 0x7f, WT_I64 = 0x7e
};

static void e_i32(wbuf_t *b, int32_t v) { wb_put(b, OP_I32_CONST); wb_sleb(b, v); }
static void e_i64(wbuf_t *b, int64_t v) { wb_put(b, OP_I64_CONST); wb_sleb(b, v); }
static void e_lget(wbuf_t *b, uint32_t i) { wb_put(b, OP_LGET); wb_uleb(b, i); }
static void e_lset(wbuf_t *b, uint32_t i) { wb_put(b, OP_LSET); wb_uleb(b, i); }
static void e_ltee(wbuf_t *b, uint32_t i) { wb_put(b, OP_LTEE); wb_uleb(b, i); }
static void e_call(wbuf_t *b, uint32_t f) { wb_put(b, OP_CALL); wb_uleb(b, f); }
static void e_load8(wbuf_t *b, uint8_t op) { wb_put(b, op); wb_uleb(b, 0); wb_uleb(b, 0); }
static void e_store(wbuf_t *b, uint8_t op) { wb_put(b, op); wb_uleb(b, 0); wb_uleb(b, 0); }

#define MIX_A ((int64_t)0xbf58476d1ce4e5b9LL)
#define MIX_B ((int64_t)0x94d049bb133111ebLL)
#define GOLDEN ((int64_t)0x9e3779b97f4a7c15LL)

/* function 0: mix64(x) -> i64 ; locals: 1:z(i64) */
static void emit_mix64(wbuf_t *f) {
    wb_uleb(f, 1); wb_uleb(f, 1); wb_put(f, WT_I64);
    /* z = x */
    e_lget(f, 0); e_lset(f, 1);
    /* z = (z ^ (z >> 30)) * A */
    e_lget(f, 1); e_lget(f, 1); e_i64(f, 30); wb_put(f, OP_I64_SHR_U);
    wb_put(f, OP_I64_XOR); e_i64(f, MIX_A); wb_put(f, OP_I64_MUL);
    e_lset(f, 1);
    /* z = (z ^ (z >> 27)) * B */
    e_lget(f, 1); e_lget(f, 1); e_i64(f, 27); wb_put(f, OP_I64_SHR_U);
    wb_put(f, OP_I64_XOR); e_i64(f, MIX_B); wb_put(f, OP_I64_MUL);
    e_lset(f, 1);
    /* return z ^ (z >> 31) */
    e_lget(f, 1);
    e_lget(f, 1); e_i64(f, 31); wb_put(f, OP_I64_SHR_U);
    wb_put(f, OP_I64_XOR);
    wb_put(f, OP_END);
}

/* function 1: lemire32(r, bound) -> i32 face0 or -1
 * locals: 2:m(i64) 3:l(i32) 4:t(i32) */
static void emit_lemire(wbuf_t *f) {
    wb_uleb(f, 2); wb_uleb(f, 1); wb_put(f, WT_I64);
    wb_uleb(f, 2); wb_put(f, WT_I32);
    /* if bound <= 0 return -1 */
    e_lget(f, 1); e_i32(f, 0); wb_put(f, OP_I32_LE_S);
    wb_put(f, OP_IF); wb_put(f, 0x40);
    e_i32(f, -1); wb_put(f, OP_RETURN);
    wb_put(f, OP_END);
    /* m = (i64)r * (i64)bound */
    e_lget(f, 0); wb_put(f, OP_I64_EXTEND_I32_U);
    e_lget(f, 1); wb_put(f, OP_I64_EXTEND_I32_U);
    wb_put(f, OP_I64_MUL); e_lset(f, 2);
    /* l = (i32)m */
    e_lget(f, 2); wb_put(f, OP_I32_WRAP_I64); e_lset(f, 3);
    /* if l < bound { t = (2^32) mod bound; if l < t return -1 } */
    e_lget(f, 3); e_lget(f, 1); wb_put(f, OP_I32_LT_U);
    wb_put(f, OP_IF); wb_put(f, 0x40);
    /* t = ((1 << 32) rem_u bound) as i32 */
    e_i64(f, 1); e_i64(f, 32); wb_put(f, OP_I64_SHL);
    e_lget(f, 1); wb_put(f, OP_I64_EXTEND_I32_U);
    wb_put(f, OP_I64_REM_U);
    wb_put(f, OP_I32_WRAP_I64); e_lset(f, 4);
    e_lget(f, 3); e_lget(f, 4); wb_put(f, OP_I32_LT_U);
    wb_put(f, OP_IF); wb_put(f, 0x40);
    e_i32(f, -1); wb_put(f, OP_RETURN);
    wb_put(f, OP_END);
    wb_put(f, OP_END);
    /* return (i32)(m >> 32) */
    e_lget(f, 2); e_i64(f, 32); wb_put(f, OP_I64_SHR_U);
    wb_put(f, OP_I32_WRAP_I64);
    wb_put(f, OP_END);
}

/* function 2: roll_stream(seed:i64, sides:i32, out_ptr:i32, n:i32,
 *                          consumed_ptr:i32) -> i32 (1 ok, 0 bad sides)
 * locals: 5:state(i64) 6:i(i32) 7:draws(i32) 8:face(i32) 9:w(i32) 10:m(i64) */
static void emit_roll_stream(wbuf_t *f) {
    wb_uleb(f, 2);
    wb_uleb(f, 2); wb_put(f, WT_I64);
    wb_uleb(f, 4); wb_put(f, WT_I32);
    /* if sides < 2 || sides > 1000 return 0 */
    e_lget(f, 1); e_i32(f, 2); wb_put(f, OP_I32_LT_S);
    e_lget(f, 1); e_i32(f, 1000); wb_put(f, OP_I32_GT_S);
    wb_put(f, OP_I32_OR);
    wb_put(f, OP_IF); wb_put(f, 0x40);
    e_i32(f, 0); wb_put(f, OP_RETURN);
    wb_put(f, OP_END);
    /* state = seed; i = 0; draws = 0 */
    e_lget(f, 0); e_lset(f, 5);
    e_i32(f, 0); e_lset(f, 7);
    e_i32(f, 0); e_lset(f, 8);
    wb_put(f, OP_BLOCK); wb_put(f, 0x40);
    wb_put(f, OP_LOOP); wb_put(f, 0x40);
    /* if i >= n break */
    e_lget(f, 7); e_lget(f, 3); wb_put(f, OP_I32_GE_S);
    wb_put(f, OP_BR_IF); wb_uleb(f, 1);
    /* inner rejection loop */
    wb_put(f, OP_BLOCK); wb_put(f, 0x40);
    wb_put(f, OP_LOOP); wb_put(f, 0x40);
    /* state += GOLDEN; draws++ */
    e_lget(f, 5); e_i64(f, GOLDEN); wb_put(f, OP_I64_ADD); e_lset(f, 5);
    e_lget(f, 8); e_i32(f, 1); wb_put(f, OP_I32_ADD); e_lset(f, 8);
    /* w = (i32)(mix64(state) >> 32) ^ (i32)mix64(state)  [same value twice
     * is useless; use hi^lo of one mix] */
    e_lget(f, 5); e_call(f, 0); e_lset(f, 6);
    e_lget(f, 6); e_i64(f, 32); wb_put(f, OP_I64_SHR_U);
    wb_put(f, OP_I32_WRAP_I64);
    e_lget(f, 6); wb_put(f, OP_I32_WRAP_I64);
    wb_put(f, OP_I32_XOR); e_lset(f, 10);
    /* face = lemire32(w, sides) */
    e_lget(f, 10); e_lget(f, 1); e_call(f, 1); e_lset(f, 9);
    /* if face >= 0 break inner */
    e_lget(f, 9); e_i32(f, 0); wb_put(f, OP_I32_GE_S);
    wb_put(f, OP_BR_IF); wb_uleb(f, 1);
    wb_put(f, OP_BR); wb_uleb(f, 0);
    wb_put(f, OP_END); wb_put(f, OP_END);
    /* store face+1 at out_ptr + 4*i */
    e_lget(f, 2); e_lget(f, 7); e_i32(f, 4); wb_put(f, OP_I32_MUL);
    wb_put(f, OP_I32_ADD);
    e_lget(f, 9); e_i32(f, 1); wb_put(f, OP_I32_ADD);
    e_store(f, OP_I32_STORE);
    /* i++ */
    e_lget(f, 7); e_i32(f, 1); wb_put(f, OP_I32_ADD); e_lset(f, 7);
    wb_put(f, OP_BR); wb_uleb(f, 0);
    wb_put(f, OP_END); wb_put(f, OP_END);
    /* *consumed_ptr = draws; return 1 */
    e_lget(f, 4); e_lget(f, 8); e_store(f, OP_I32_STORE);
    e_i32(f, 1);
    wb_put(f, OP_END);
}

/* function 3: health_stuck(ptr:i32, n:i32) -> i32 (1 healthy, 0 frozen)
 * locals: 2:i(i32) 3:run(i32) 4:zeros(i32) 5:d3(i64)
 * reads i64 samples at ptr + 8*k */
static void emit_health(wbuf_t *f) {
    wb_uleb(f, 2);
    wb_uleb(f, 3); wb_put(f, WT_I32);
    wb_uleb(f, 1); wb_put(f, WT_I64);
    /* if n < 8 return 0 */
    e_lget(f, 1); e_i32(f, 8); wb_put(f, OP_I32_LT_S);
    wb_put(f, OP_IF); wb_put(f, 0x40);
    e_i32(f, 0); wb_put(f, OP_RETURN);
    wb_put(f, OP_END);
    e_i32(f, 3); e_lset(f, 2);          /* i = 3 */
    e_i32(f, 0); e_lset(f, 3);          /* run = 0 */
    e_i32(f, 0); e_lset(f, 4);          /* zeros = 0 */
    wb_put(f, OP_BLOCK); wb_put(f, 0x40);
    wb_put(f, OP_LOOP); wb_put(f, 0x40);
    e_lget(f, 2); e_lget(f, 1); wb_put(f, OP_I32_GE_S);
    wb_put(f, OP_BR_IF); wb_uleb(f, 1);
    /* d3 = s[i] - 3 s[i-1] + 3 s[i-2] - s[i-3] */
    e_lget(f, 0); e_lget(f, 2); e_i32(f, 8); wb_put(f, OP_I32_MUL);
    wb_put(f, OP_I32_ADD); e_load8(f, OP_I64_LOAD);
    e_lget(f, 0); e_lget(f, 2); e_i32(f, 1); wb_put(f, OP_I32_SUB);
    e_i32(f, 8); wb_put(f, OP_I32_MUL); wb_put(f, OP_I32_ADD);
    e_load8(f, OP_I64_LOAD); e_i64(f, 3); wb_put(f, OP_I64_MUL);
    wb_put(f, OP_I64_SUB);
    e_lget(f, 0); e_lget(f, 2); e_i32(f, 2); wb_put(f, OP_I32_SUB);
    e_i32(f, 8); wb_put(f, OP_I32_MUL); wb_put(f, OP_I32_ADD);
    e_load8(f, OP_I64_LOAD); e_i64(f, 3); wb_put(f, OP_I64_MUL);
    wb_put(f, OP_I64_ADD);
    e_lget(f, 0); e_lget(f, 2); e_i32(f, 3); wb_put(f, OP_I32_SUB);
    e_i32(f, 8); wb_put(f, OP_I32_MUL); wb_put(f, OP_I32_ADD);
    e_load8(f, OP_I64_LOAD);
    wb_put(f, OP_I64_SUB);
    e_lset(f, 5);
    /* if d3 == 0 { zeros++; run++; if run >= 4 return 0 } else run = 0 */
    e_lget(f, 5); e_i64(f, 0); wb_put(f, 0x51 /* i64.eq */);
    wb_put(f, OP_IF); wb_put(f, 0x40);
    e_lget(f, 4); e_i32(f, 1); wb_put(f, OP_I32_ADD); e_lset(f, 4);
    e_lget(f, 3); e_i32(f, 1); wb_put(f, OP_I32_ADD); e_ltee(f, 3);
    e_i32(f, 4); wb_put(f, OP_I32_GE_S);
    wb_put(f, OP_IF); wb_put(f, 0x40);
    e_i32(f, 0); wb_put(f, OP_RETURN);
    wb_put(f, OP_END);          /* end inner if (run>=4) */
    wb_put(f, OP_ELSE);         /* else of the d3==0 if   */
    e_i32(f, 0); e_lset(f, 3);
    wb_put(f, OP_END);
    /* i++ */
    e_lget(f, 2); e_i32(f, 1); wb_put(f, OP_I32_ADD); e_lset(f, 2);
    wb_put(f, OP_BR); wb_uleb(f, 0);
    wb_put(f, OP_END); wb_put(f, OP_END);
    /* zeros * 8 > (n - 3) ? frozen : healthy */
    e_lget(f, 4); e_i32(f, 8); wb_put(f, OP_I32_MUL);
    e_lget(f, 1); e_i32(f, 3); wb_put(f, OP_I32_SUB);
    wb_put(f, OP_I32_GT_S);
    wb_put(f, OP_IF); wb_put(f, 0x7f);
    e_i32(f, 0);
    wb_put(f, OP_ELSE);
    e_i32(f, 1);
    wb_put(f, OP_END);
    wb_put(f, OP_END);
}

int qdice_emit_wasm(const char *path) {
    wbuf_t mod = {0}, ty = {0}, fn = {0}, mem = {0}, exp = {0}, code = {0};
    /* Types:
     * 0: (i64)->i64            mix64
     * 1: (i32,i32)->i32        lemire32
     * 2: (i64,i32,i32,i32,i32)->i32 roll_stream
     * 3: (i32,i32)->i32        health_stuck                     */
    wb_uleb(&ty, 4);
    wb_put(&ty, 0x60); wb_uleb(&ty, 1); wb_put(&ty, WT_I64);
    wb_uleb(&ty, 1); wb_put(&ty, WT_I64);
    wb_put(&ty, 0x60); wb_uleb(&ty, 2);
    wb_put(&ty, WT_I32); wb_put(&ty, WT_I32);
    wb_uleb(&ty, 1); wb_put(&ty, WT_I32);
    wb_put(&ty, 0x60); wb_uleb(&ty, 5);
    wb_put(&ty, WT_I64);
    for (int i = 0; i < 4; i++) wb_put(&ty, WT_I32);
    wb_uleb(&ty, 1); wb_put(&ty, WT_I32);
    wb_put(&ty, 0x60); wb_uleb(&ty, 2);
    wb_put(&ty, WT_I32); wb_put(&ty, WT_I32);
    wb_uleb(&ty, 1); wb_put(&ty, WT_I32);

    /* Functions 0..3 with types 0,1,2,3 */
    wb_uleb(&fn, 4);
    wb_uleb(&fn, 0); wb_uleb(&fn, 1); wb_uleb(&fn, 2); wb_uleb(&fn, 3);

    /* Memory: min 1 page, max 4 pages */
    wb_uleb(&mem, 1); wb_put(&mem, 0x01); wb_uleb(&mem, 1); wb_uleb(&mem, 4);

    /* Exports: memory, qdice_mix64, qdice_lemire32, qdice_roll_stream,
     * qdice_health_stuck */
    wb_uleb(&exp, 5);
    wb_str(&exp, "memory");             wb_put(&exp, 0x02); wb_uleb(&exp, 0);
    wb_str(&exp, "qdice_mix64");       wb_put(&exp, 0x00); wb_uleb(&exp, 0);
    wb_str(&exp, "qdice_lemire32");    wb_put(&exp, 0x00); wb_uleb(&exp, 1);
    wb_str(&exp, "qdice_roll_stream"); wb_put(&exp, 0x00); wb_uleb(&exp, 2);
    wb_str(&exp, "qdice_health_stuck");wb_put(&exp, 0x00); wb_uleb(&exp, 3);

    wbuf_t f0 = {0}, f1 = {0}, f2 = {0}, f3 = {0};
    emit_mix64(&f0);
    emit_lemire(&f1);
    emit_roll_stream(&f2);
    emit_health(&f3);

    wb_uleb(&code, 4);
    wb_uleb(&code, (uint32_t)f0.n); wb_bytes(&code, f0.d, f0.n);
    wb_uleb(&code, (uint32_t)f1.n); wb_bytes(&code, f1.d, f1.n);
    wb_uleb(&code, (uint32_t)f2.n); wb_bytes(&code, f2.d, f2.n);
    wb_uleb(&code, (uint32_t)f3.n); wb_bytes(&code, f3.d, f3.n);

    static const uint8_t HDR[8] = {0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00};
    wb_bytes(&mod, HDR, 8);
    wb_sec(&mod, 1, &ty);
    wb_sec(&mod, 3, &fn);
    wb_sec(&mod, 5, &mem);
    wb_sec(&mod, 7, &exp);
    wb_sec(&mod, 10, &code);

    FILE *fp = fopen(path, "wb");
    int rc = -1;
    if (fp) {
        if (fwrite(mod.d, 1, mod.n, fp) == mod.n) rc = (int)mod.n;
        fclose(fp);
    }
    free(mod.d); free(ty.d); free(fn.d); free(mem.d); free(exp.d);
    free(code.d); free(f0.d); free(f1.d); free(f2.d); free(f3.d);
    return rc;
}

#ifdef QWASM_MAIN
int main(int argc, char **argv) {
    const char *out = (argc > 1) ? argv[1] : "dist/vinext_qdice.wasm";
    int n = qdice_emit_wasm(out);
    if (n <= 0) { fprintf(stderr, "[qdice_wasm] failed to emit %s\n", out); return 1; }
    printf("[qdice_wasm] emitted %s (%d bytes, 0 imports)\n", out, n);
    return 0;
}
#endif
