/*
 * ViNext-OS v8.0 — RISC-V 64 Hardware Bring-Up (QEMU virt NS16550A @ 0x10000000 + FDT)
 */
#include "../../kernel.h"

#define UART0_BASE 0x10000000ULL
#define UART0_THR  ((volatile uint8_t *)(uintptr_t)(UART0_BASE + 0))
#define UART0_LSR  ((volatile uint8_t *)(uintptr_t)(UART0_BASE + 5))

static void rv64_putc(char c) {
    for (uint32_t i = 0; i < 100000u; i++) {
        if (*UART0_LSR & 0x20u) break;
    }
    *UART0_THR = (uint8_t)c;
}

static uint64_t g_t0 = 0;
static uint64_t read_time_csr(void) {
    uint64_t v = 0;
    __asm__ volatile ("rdtime %0" : "=r"(v));
    return v;
}
static uint64_t rv64_read_us(void) {
    /* QEMU virt timebase is 10 MHz */
    return (read_time_csr() - g_t0) / 10ULL;
}
static void rv64_halt_once(void) { __asm__ volatile ("wfi"); }

static kpt_page_t g_rv64_pt_pool[VINOS_MAX_PT_PAGES] __attribute__((aligned(4096)));

void kmain_rv64(uint64_t hartid, uint64_t dtb_ptr) {
    (void)hartid;
    g_t0 = read_time_csr();
    kplatform_t plat;
    kmemset(&plat, 0, sizeof(plat));
    plat.arch_name = "riscv64";
    plat.boot_proto = "rv64-opensbi-fdt";
    plat.putc = rv64_putc;
    plat.read_us = rv64_read_us;
    plat.halt_once = rv64_halt_once;
    plat.irq_vector_count = 64u;
    plat.irq_controller_ok = 1u;
    plat.dtb_ptr = (const void *)(uintptr_t)dtb_ptr;
    vinos_kernel_main(&plat, g_rv64_pt_pool, VINOS_MAX_PT_PAGES);
}
