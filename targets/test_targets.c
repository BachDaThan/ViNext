#include "targets.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void sq_kernel(uint32_t gid, void *ctx) {
    uint32_t *arr = (uint32_t *)ctx;
    arr[gid] = gid * gid;
}

int main(void) {
    /* 1. Wasm binary emitter */
    uint8_t wasm[512];
    size_t wl = emit_wasm_add_mul_fib(wasm, sizeof(wasm));
    assert(wl > 32 && wasm[0] == 0x00 && wasm[1] == 'a' && wasm[2] == 's' && wasm[3] == 'm');
    FILE *f = fopen("build/emitted_kernel.wasm", "wb");
    assert(f != NULL);
    fwrite(wasm, 1, wl, f); fclose(f);

    /* 2. C + Verilog + RV64I + AArch64 + ELF64 stubs */
    char cbuf[256], vbuf[1024];
    assert(emit_c_kernel("add_i64", '+', cbuf, sizeof(cbuf)) == 0);
    assert(strstr(cbuf, "return a + b;") != NULL);
    assert(emit_verilog_alu("genesis_add64", '+', vbuf, sizeof(vbuf)) == 0);
    assert(strstr(vbuf, "module genesis_add64") != NULL && strstr(vbuf, "y <= a + b;") != NULL);
    f = fopen("build/genesis_add64.v", "wb");
    assert(f != NULL); fputs(vbuf, f); fclose(f);

    uint32_t rv[2] = { rv64_add(10, 10, 11), rv64_ret() }; /* add a0, a0, a1; ret */
    assert(rv[0] == 0x00b50533u && rv[1] == 0x00008067u);
    uint8_t elf[256];
    assert(emit_elf64_stub(243, rv, 2, elf, sizeof(elf)) == 128); /* EM_RISCV */
    uint32_t arm[2] = { aarch64_add_x(0, 0, 1), aarch64_ret() };
    assert(arm[0] == 0x8b010000u && arm[1] == 0xd65f03c0u);
    assert(emit_elf64_stub(183, arm, 2, elf, sizeof(elf)) == 128); /* EM_AARCH64 */

    /* 3. u-law codec + firmware bundle */
    int16_t pcm = 12340;
    int16_t dec = ulaw_decode(ulaw_encode(pcm));
    assert(abs(dec - pcm) < 300);
    mkdir("build/fw", 0755);
    assert(emit_firmware_bundle("build/fw", "esp32") == 0);
    assert(emit_firmware_bundle("build/fw", "phicomm_r1") == 0);

    /* 4. Hard real-time lock-free SPSC robotics loop */
    double ms = 0.0, err = 0.0;
    assert(rt_run_benchmark(50000, &ms, &err) == 0);
    printf("[targets] Wasm(%zuB)+C+Verilog+RV64+AArch64+uLaw+FW PASS\n", wl);
    printf("[targets] RT SPSC 50k frames (10kHz PID) PASS (%.2f ms = %.1f kHz, final_err=%.4f)\n",
           ms, 50000.0 / (ms > 0.001 ? ms : 0.001), err);

    /* 5. CPU compute dispatch (headless wgpu fallback) */
    uint32_t grid[256] = {0};
    cpu_compute_dispatch(256, sq_kernel, grid);
    for (uint32_t i = 0; i < 256; i++) assert(grid[i] == i * i);

    /* 6. ProofGrid local TCP + Freivalds + SLH-DSA-SHAKE-128f verification */
    assert(proofgrid_local_tcp_test() == 0);
    printf("[targets] ProofGrid local-loopback (Freivalds 2^-64 + SLH-DSA-SHAKE-128f PQ sig + tamper reject) PASS\n");
    return 0;
}
