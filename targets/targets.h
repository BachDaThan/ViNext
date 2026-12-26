#ifndef GENESIS_TARGETS_H
#define GENESIS_TARGETS_H

#include <stddef.h>
#include <stdint.h>

/* Pillar 16a: Real WebAssembly binary (.wasm) emitter (verified via Node.js WebAssembly) */
size_t emit_wasm_add_mul_fib(uint8_t *out, size_t cap);
/* v11.0: 0-libc module with memory, exporting add/fib/sum_n */
size_t emit_wasm_kernel_v11(uint8_t *out, size_t cap);

/* Pillar 16b: Portable C11 emitter */
int    emit_c_kernel(const char *fn_name, char op, char *out, size_t cap);

/* Pillar 16c: Raw RV64I & AArch64 instruction encoders + minimal ELF64 emitters */
uint32_t rv64_add(int rd, int rs1, int rs2);
uint32_t rv64_addi(int rd, int rs1, int imm12);
uint32_t rv64_ret(void);
uint32_t aarch64_add_x(int rd, int rn, int rm);
uint32_t aarch64_movz_x(int rd, uint16_t imm16);
uint32_t aarch64_ret(void);
size_t   emit_elf64_stub(uint16_t e_machine, const uint32_t *insns, size_t count,
                         uint8_t *out, size_t cap);

/* Pillar 17: Synthesizable Verilog-2001 RTL emitter */
int    emit_verilog_alu(const char *mod_name, char op, char *out, size_t cap);

/* Pillar 16d: Compact G.711 u-law audio codec + standalone firmware template emitter */
uint8_t ulaw_encode(int16_t pcm);
int16_t ulaw_decode(uint8_t u);
int     emit_firmware_bundle(const char *out_dir, const char *target_name);

/* Pillar 15: Lock-free SPSC Zero-Copy Ring Buffer (C11 _Atomic, cache-line padded) */
#define RT_RING_CAP 1024 /* power of 2 */
typedef struct {
    uint64_t seq;
    double   setpoint;
    double   measured;
} rt_frame_t;

typedef struct {
    _Alignas(64) _Atomic uint32_t head;
    _Alignas(64) _Atomic uint32_t tail;
    _Alignas(64) rt_frame_t slots[RT_RING_CAP];
} rt_spsc_t;

void rt_spsc_init(rt_spsc_t *q);
int  rt_spsc_push(rt_spsc_t *q, const rt_frame_t *f);
int  rt_spsc_pop(rt_spsc_t *q, rt_frame_t *f);
int  rt_run_benchmark(int frames, double *elapsed_ms_out, double *final_err_out);

/* TPDE / linear-scan physical register mapping tables (x86-64, ARM64, ARMv7) */
typedef struct {
    const char *arch;
    uint8_t     num_callee_saved;
    uint8_t     callee_saved[8];
    uint8_t     num_scratch;
    uint8_t     scratch[8];
    uint8_t     num_arg_regs;
    uint8_t     arg_regs[8];
    uint8_t     ret_reg;
    uint8_t     fp_reg;
    uint8_t     sp_reg;
} vn_regmap_t;

const vn_regmap_t *emit_get_regmap(const char *arch);

/* Pillars 20 & 21: ProofGrid local-loopback P2P micro-sharding + Freivalds + Merkle + CPU dispatch */
int  freivalds_verify_mod(const uint32_t *A, const uint32_t *B, const uint32_t *C,
                          int n, uint32_t mod, int rounds, uint64_t seed);
int  proofgrid_local_tcp_test(void);
void cpu_compute_dispatch(uint32_t workgroups, void (*kernel)(uint32_t gid, void *ctx), void *ctx);

#endif
