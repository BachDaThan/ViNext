#include "targets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *buf; size_t len, cap; } wbuf_t;
static void wb(wbuf_t *w, uint8_t b) { if (w->len < w->cap) w->buf[w->len] = b; w->len++; }
static void wbytes(wbuf_t *w, const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) wb(w, p[i]); }
static void wuleb(wbuf_t *w, uint32_t v) {
    do {
        uint8_t b = (uint8_t)(v & 0x7fu);
        v >>= 7;
        if (v) b |= 0x80u;
        wb(w, b);
    } while (v);
}
static void wsleb(wbuf_t *w, int32_t v) {
    int more = 1;
    while (more) {
        uint8_t b = (uint8_t)(v & 0x7f);
        v >>= 7;
        if ((v == 0 && !(b & 0x40)) || (v == -1 && (b & 0x40))) more = 0;
        else b |= 0x80u;
        wb(w, b);
    }
}
static void wsec(wbuf_t *w, uint8_t id, const uint8_t *body, size_t blen) {
    wb(w, id); wuleb(w, (uint32_t)blen); wbytes(w, body, blen);
}

/* Emits a valid WebAssembly 1.0 module exporting:
 *   add(i32, i32) -> i32
 *   fib(i32) -> i32 (iterative)
 */
size_t emit_wasm_add_mul_fib(uint8_t *out, size_t cap) {
    wbuf_t w = { out, 0, cap };
    static const uint8_t magic[8] = { 0x00,'a','s','m', 0x01,0x00,0x00,0x00 };
    wbytes(&w, magic, 8);

    /* Type section (id=1): 0: (i32,i32)->i32, 1: (i32)->i32 */
    static const uint8_t types[] = { 2, 0x60,2,0x7f,0x7f,1,0x7f, 0x60,1,0x7f,1,0x7f };
    wsec(&w, 1, types, sizeof(types));

    /* Function section (id=3): fn0=type0, fn1=type1 */
    static const uint8_t funcs[] = { 2, 0, 1 };
    wsec(&w, 3, funcs, sizeof(funcs));

    /* Export section (id=7): "add"->0, "fib"->1 */
    static const uint8_t exps[] = {
        2,
        3,'a','d','d', 0x00, 0,
        3,'f','i','b', 0x00, 1
    };
    wsec(&w, 7, exps, sizeof(exps));

    /* Code section (id=10) */
    uint8_t f0[] = { 0, 0x20,0, 0x20,1, 0x6a, 0x0b }; /* local.get 0; local.get 1; i32.add; end */
    uint8_t f1_buf[128]; wbuf_t f1 = { f1_buf, 0, sizeof(f1_buf) };
    /* locals: 4 x i32 (1=a, 2=b, 3=i, 4=t) */
    wb(&f1, 1); wb(&f1, 4); wb(&f1, 0x7f);
    /* a=0; b=1; i=0 */
    wb(&f1, 0x41); wsleb(&f1, 0); wb(&f1, 0x21); wb(&f1, 1);
    wb(&f1, 0x41); wsleb(&f1, 1); wb(&f1, 0x21); wb(&f1, 2);
    wb(&f1, 0x41); wsleb(&f1, 0); wb(&f1, 0x21); wb(&f1, 3);
    /* block (void) loop (void) */
    wb(&f1, 0x02); wb(&f1, 0x40);
    wb(&f1, 0x03); wb(&f1, 0x40);
    /* br_if 1 (i >= n) */
    wb(&f1, 0x20); wb(&f1, 3); wb(&f1, 0x20); wb(&f1, 0); wb(&f1, 0x4e); wb(&f1, 0x0d); wb(&f1, 1);
    /* t = a + b; a = b; b = t; i = i + 1; br 0 */
    wb(&f1, 0x20); wb(&f1, 1); wb(&f1, 0x20); wb(&f1, 2); wb(&f1, 0x6a); wb(&f1, 0x21); wb(&f1, 4);
    wb(&f1, 0x20); wb(&f1, 2); wb(&f1, 0x21); wb(&f1, 1);
    wb(&f1, 0x20); wb(&f1, 4); wb(&f1, 0x21); wb(&f1, 2);
    wb(&f1, 0x20); wb(&f1, 3); wb(&f1, 0x41); wsleb(&f1, 1); wb(&f1, 0x6a); wb(&f1, 0x21); wb(&f1, 3);
    wb(&f1, 0x0c); wb(&f1, 0);
    wb(&f1, 0x0b); wb(&f1, 0x0b); /* end loop, end block */
    wb(&f1, 0x20); wb(&f1, 1); wb(&f1, 0x0b); /* return a */

    uint8_t cbuf[256]; wbuf_t cs = { cbuf, 0, sizeof(cbuf) };
    wb(&cs, 2);
    wuleb(&cs, (uint32_t)sizeof(f0)); wbytes(&cs, f0, sizeof(f0));
    wuleb(&cs, (uint32_t)f1.len);     wbytes(&cs, f1_buf, f1.len);
    wsec(&w, 10, cbuf, cs.len);
    return w.len <= cap ? w.len : 0;
}

int emit_c_kernel(const char *fn_name, char op, char *out, size_t cap) {
    if (op != '+' && op != '-' && op != '*') return -1;
    int n = snprintf(out, cap,
        "#include <stdint.h>\nint64_t %s(int64_t a, int64_t b) { return a %c b; }\n",
        fn_name, op);
    return (n > 0 && (size_t)n < cap) ? 0 : -1;
}

/* RV64I raw instruction encoders */
uint32_t rv64_add(int rd, int rs1, int rs2) {
    return 0x33u | ((uint32_t)(rd & 31) << 7) | ((uint32_t)(rs1 & 31) << 15) | ((uint32_t)(rs2 & 31) << 20);
}
uint32_t rv64_addi(int rd, int rs1, int imm12) {
    return 0x13u | ((uint32_t)(rd & 31) << 7) | ((uint32_t)(rs1 & 31) << 15) | (((uint32_t)imm12 & 0xfffu) << 20);
}
uint32_t rv64_ret(void) { return 0x00008067u; } /* jalr x0, x1, 0 */

/* AArch64 raw instruction encoders */
uint32_t aarch64_add_x(int rd, int rn, int rm) {
    return 0x8b000000u | ((uint32_t)(rm & 31) << 16) | ((uint32_t)(rn & 31) << 5) | (uint32_t)(rd & 31);
}
uint32_t aarch64_movz_x(int rd, uint16_t imm16) {
    return 0xd2800000u | ((uint32_t)imm16 << 5) | (uint32_t)(rd & 31);
}
uint32_t aarch64_ret(void) { return 0xd65f03c0u; }

size_t emit_elf64_stub(uint16_t e_machine, const uint32_t *insns, size_t count,
                       uint8_t *out, size_t cap) {
    size_t hdr = 64 + 56, code_sz = count * 4, total = hdr + code_sz;
    if (total > cap) return 0;
    memset(out, 0, hdr);
    out[0] = 0x7f; out[1] = 'E'; out[2] = 'L'; out[3] = 'F';
    out[4] = 2; out[5] = 1; out[6] = 1;
    out[16] = 2; /* ET_EXEC */
    out[18] = (uint8_t)(e_machine & 0xff); out[19] = (uint8_t)(e_machine >> 8);
    out[20] = 1;
    uint64_t entry = 0x400000ULL + hdr, phoff = 64, vaddr = 0x400000ULL, sz = total, align = 0x1000;
    memcpy(out + 24, &entry, 8); memcpy(out + 32, &phoff, 8);
    out[52] = 64; out[54] = 56; out[56] = 1;
    uint32_t pt_load = 1, pf_rx = 5;
    uint64_t zero = 0;
    memcpy(out + 64, &pt_load, 4); memcpy(out + 68, &pf_rx, 4);
    memcpy(out + 72, &zero, 8); memcpy(out + 80, &vaddr, 8); memcpy(out + 88, &vaddr, 8);
    memcpy(out + 96, &sz, 8); memcpy(out + 104, &sz, 8); memcpy(out + 112, &align, 8);
    for (size_t i = 0; i < count; i++) {
        uint32_t v = insns[i];
        out[hdr + i * 4 + 0] = (uint8_t)v;
        out[hdr + i * 4 + 1] = (uint8_t)(v >> 8);
        out[hdr + i * 4 + 2] = (uint8_t)(v >> 16);
        out[hdr + i * 4 + 3] = (uint8_t)(v >> 24);
    }
    return total;
}

int emit_verilog_alu(const char *mod_name, char op, char *out, size_t cap) {
    if (op != '+' && op != '-' && op != '*') return -1;
    int n = snprintf(out, cap,
        "// Synthesizable Verilog-2001 RTL emitted by INFINITE-GENESIS Co-Synthesis\n"
        "module %s (\n"
        "    input  wire               clk,\n"
        "    input  wire               rst,\n"
        "    input  wire               en,\n"
        "    input  wire signed [63:0] a,\n"
        "    input  wire signed [63:0] b,\n"
        "    output reg  signed [63:0] y,\n"
        "    output reg                valid\n"
        ");\n"
        "    always @(posedge clk) begin\n"
        "        if (rst) begin\n"
        "            y <= 64'sd0;\n"
        "            valid <= 1'b0;\n"
        "        end else begin\n"
        "            valid <= en;\n"
        "            if (en) y <= a %c b;\n"
        "        end\n"
        "    end\n"
        "endmodule\n", mod_name, op);
    return (n > 0 && (size_t)n < cap) ? 0 : -1;
}

/* Compact G.711 u-law audio codec (for standalone R1/ESP32 voice streaming) */
uint8_t ulaw_encode(int16_t pcm) {
    int sign = (pcm < 0) ? 0x80 : 0;
    int mag = sign ? -(int)pcm : (int)pcm;
    if (mag > 32635) mag = 32635;
    mag += 0x84;
    int exp = 7;
    for (int mask = 0x4000; (mag & mask) == 0 && exp > 0; mask >>= 1) exp--;
    int mant = (mag >> (exp + 3)) & 0x0f;
    return (uint8_t)~(sign | (exp << 4) | mant);
}

int16_t ulaw_decode(uint8_t u) {
    u = (uint8_t)~u;
    int sign = u & 0x80;
    int exp = (u >> 4) & 0x07;
    int mant = u & 0x0f;
    int mag = ((mant << 3) + 0x84) << exp;
    mag -= 0x84;
    return (int16_t)(sign ? -mag : mag);
}

int emit_firmware_bundle(const char *out_dir, const char *target_name) {
    char p[256];
    snprintf(p, sizeof(p), "%s/%s_main.c", out_dir, target_name);
    FILE *f = fopen(p, "wb");
    if (!f) return -1;
    fprintf(f,
        "/* INFINITE-GENESIS standalone firmware template (%s) */\n"
        "#include <stdint.h>\n"
        "int64_t genesis_entry(int64_t a, int64_t b) { return a + b; }\n"
        "#ifdef ESP_PLATFORM\n"
        "#include <stdio.h>\n"
        "void app_main(void) { printf(\"genesis-esp32: %%lld\\n\", (long long)genesis_entry(20, 22)); }\n"
        "#else\n"
        "int main(void) { return (int)(genesis_entry(20, 22) - 42); }\n"
        "#endif\n", target_name);
    fclose(f);
    snprintf(p, sizeof(p), "%s/baremetal.ld", out_dir);
    f = fopen(p, "wb");
    if (!f) return -1;
    fputs("ENTRY(_start)\nSECTIONS {\n  . = 0x400000;\n  .text : { *(.text*) *(.rodata*) }\n  .bss (NOLOAD) : { *(.bss*) }\n}\n", f);
    fclose(f);
    return 0;
}

const vn_regmap_t *emit_get_regmap(const char *arch) {
    static const vn_regmap_t RM_X64 = {
        "x86_64", 5, {3, 12, 13, 14, 15, 0, 0, 0},
        6, {8, 9, 10, 11, 6, 7, 0, 0},
        6, {7, 6, 2, 1, 8, 9, 0, 0}, 0, 5, 4
    };
    static const vn_regmap_t RM_ARM64 = {
        "aarch64", 8, {19, 20, 21, 22, 23, 24, 25, 26},
        6, {9, 10, 11, 12, 13, 14, 0, 0},
        8, {0, 1, 2, 3, 4, 5, 6, 7}, 0, 29, 31
    };
    static const vn_regmap_t RM_ARMV7 = {
        "armv7", 6, {4, 5, 6, 7, 8, 10, 0, 0},
        2, {12, 3, 0, 0, 0, 0, 0, 0},
        4, {0, 1, 2, 3, 0, 0, 0, 0}, 0, 11, 13
    };
    if (!arch) return &RM_X64;
    if (strcmp(arch, "aarch64") == 0 || strcmp(arch, "arm64") == 0) return &RM_ARM64;
    if (strcmp(arch, "armv7") == 0 || strcmp(arch, "armhf") == 0) return &RM_ARMV7;
    return &RM_X64;
}

/* ------------------------------------------------------------------ *
 * ViNext v11.0: richer 0-libc WebAssembly backend
 *
 * Emits a self-contained module (no imports) exporting:
 *   add(i32,i32)->i32, fib(i32)->i32, sum_n(i32)->i32, memory
 * The memory section makes the module usable as a bare compute capsule; the
 * code is still branch-structured but allocation-free and libc-free.
 * ------------------------------------------------------------------ */
size_t emit_wasm_kernel_v11(uint8_t *out, size_t cap) {
    wbuf_t w = { out, 0, cap };
    static const uint8_t magic[8] = { 0x00,'a','s','m', 0x01,0x00,0x00,0x00 };
    wbytes(&w, magic, 8);

    /* Type section: 0=(i32,i32)->i32, 1=(i32)->i32 */
    static const uint8_t types[] = {
        2,
        0x60, 2, 0x7f, 0x7f, 1, 0x7f,
        0x60, 1, 0x7f, 1, 0x7f
    };
    wsec(&w, 1, types, sizeof(types));

    /* Function section: add=type0, fib=type1, sum_n=type1 */
    static const uint8_t funcs[] = { 3, 0, 1, 1 };
    wsec(&w, 3, funcs, sizeof(funcs));

    /* Memory section: one 64 KiB page, no maximum */
    static const uint8_t mem[] = { 1, 0x00, 0x01 };
    wsec(&w, 5, mem, sizeof(mem));

    /* Export section */
    static const uint8_t exps[] = {
        4,
        3,'a','d','d',       0x00, 0,
        3,'f','i','b',       0x00, 1,
        5,'s','u','m','_','n', 0x00, 2,
        6,'m','e','m','o','r','y', 0x02, 0
    };
    wsec(&w, 7, exps, sizeof(exps));

    /* add(a,b) = a + b */
    static const uint8_t f_add[] = { 0, 0x20,0, 0x20,1, 0x6a, 0x0b };

    /* fib(n) iterative, 4 i32 locals */
    uint8_t f_fib[128];
    wbuf_t fb = { f_fib, 0, sizeof(f_fib) };
    wb(&fb, 1); wb(&fb, 4); wb(&fb, 0x7f);
    wb(&fb, 0x41); wsleb(&fb, 0); wb(&fb, 0x21); wb(&fb, 1);
    wb(&fb, 0x41); wsleb(&fb, 1); wb(&fb, 0x21); wb(&fb, 2);
    wb(&fb, 0x41); wsleb(&fb, 0); wb(&fb, 0x21); wb(&fb, 3);
    wb(&fb, 0x02); wb(&fb, 0x40);
    wb(&fb, 0x03); wb(&fb, 0x40);
    wb(&fb, 0x20); wb(&fb, 3); wb(&fb, 0x20); wb(&fb, 0); wb(&fb, 0x4e); wb(&fb, 0x0d); wb(&fb, 1);
    wb(&fb, 0x20); wb(&fb, 1); wb(&fb, 0x20); wb(&fb, 2); wb(&fb, 0x6a); wb(&fb, 0x21); wb(&fb, 4);
    wb(&fb, 0x20); wb(&fb, 2); wb(&fb, 0x21); wb(&fb, 1);
    wb(&fb, 0x20); wb(&fb, 4); wb(&fb, 0x21); wb(&fb, 2);
    wb(&fb, 0x20); wb(&fb, 3); wb(&fb, 0x41); wsleb(&fb, 1); wb(&fb, 0x6a); wb(&fb, 0x21); wb(&fb, 3);
    wb(&fb, 0x0c); wb(&fb, 0);
    wb(&fb, 0x0b); wb(&fb, 0x0b);
    wb(&fb, 0x20); wb(&fb, 1); wb(&fb, 0x0b);

    /* sum_n(n) = 0 + 1 + ... + (n-1), 2 i32 locals (sum, i) */
    uint8_t f_sum[128];
    wbuf_t fs = { f_sum, 0, sizeof(f_sum) };
    wb(&fs, 1); wb(&fs, 2); wb(&fs, 0x7f);
    wb(&fs, 0x41); wsleb(&fs, 0); wb(&fs, 0x21); wb(&fs, 1); /* sum = 0 */
    wb(&fs, 0x41); wsleb(&fs, 0); wb(&fs, 0x21); wb(&fs, 2); /* i = 0  */
    wb(&fs, 0x02); wb(&fs, 0x40);                            /* block */
    wb(&fs, 0x03); wb(&fs, 0x40);                            /* loop  */
    wb(&fs, 0x20); wb(&fs, 2); wb(&fs, 0x20); wb(&fs, 0); wb(&fs, 0x49); /* i < n (i32.lt_u) */
    wb(&fs, 0x45); wb(&fs, 0x0d); wb(&fs, 1);                /* eqz; br_if 1 */
    wb(&fs, 0x20); wb(&fs, 1); wb(&fs, 0x20); wb(&fs, 2); wb(&fs, 0x6a); wb(&fs, 0x21); wb(&fs, 1);
    wb(&fs, 0x20); wb(&fs, 2); wb(&fs, 0x41); wsleb(&fs, 1); wb(&fs, 0x6a); wb(&fs, 0x21); wb(&fs, 2);
    wb(&fs, 0x0c); wb(&fs, 0);                               /* br 0 */
    wb(&fs, 0x0b); wb(&fs, 0x0b);                            /* end loop, end block */
    wb(&fs, 0x20); wb(&fs, 1); wb(&fs, 0x0b);                /* local.get sum; end */

    uint8_t cbuf[320];
    wbuf_t cs = { cbuf, 0, sizeof(cbuf) };
    wb(&cs, 3);
    wuleb(&cs, (uint32_t)sizeof(f_add)); wbytes(&cs, f_add, sizeof(f_add));
    wuleb(&cs, (uint32_t)fb.len);        wbytes(&cs, f_fib, fb.len);
    wuleb(&cs, (uint32_t)fs.len);        wbytes(&cs, f_sum, fs.len);
    wsec(&w, 10, cbuf, cs.len);
    return w.len <= cap ? w.len : 0;
}
