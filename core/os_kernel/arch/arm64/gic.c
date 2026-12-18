/*
 * ViNext-OS v8.0 — ARM64 Hardware Bring-Up: PL011 UART, GICv2, ARM Generic Timer, FDT
 * Targets QEMU `virt` machine (PL011 @ 0x09000000, GICD @ 0x08000000, GICC @ 0x08010000).
 * 100% freestanding C11 (0 libc).
 */
#include "../../kernel.h"

#define PL011_BASE 0x09000000ULL
#define PL011_DR   ((volatile uint32_t *)(uintptr_t)(PL011_BASE + 0x00))
#define PL011_FR   ((volatile uint32_t *)(uintptr_t)(PL011_BASE + 0x18))

#define GICD_BASE  0x08000000ULL
#define GICC_BASE  0x08010000ULL
#define GICD_CTLR  ((volatile uint32_t *)(uintptr_t)(GICD_BASE + 0x000))
#define GICD_TYPER ((volatile uint32_t *)(uintptr_t)(GICD_BASE + 0x004))
#define GICC_CTLR  ((volatile uint32_t *)(uintptr_t)(GICC_BASE + 0x000))
#define GICC_PMR   ((volatile uint32_t *)(uintptr_t)(GICC_BASE + 0x004))

static void pl011_putc(char c) {
    for (uint32_t i = 0; i < 100000u; i++) {
        if (!(*PL011_FR & (1u << 5))) break; /* TXFF clear */
    }
    *PL011_DR = (uint32_t)(uint8_t)c;
}

static uint64_t g_cnt0 = 0;
static uint64_t g_cntfrq = 62500000ULL;

static uint64_t read_cntpct(void) {
    uint64_t v;
    __asm__ volatile ("mrs %0, cntpct_el0" : "=r"(v));
    return v;
}

static uint64_t arm64_read_us(void) {
    uint64_t dt = read_cntpct() - g_cnt0;
    uint64_t f = g_cntfrq ? g_cntfrq : 1000000ULL;
    return (dt * 1000000ULL) / f;
}

static void arm64_halt_once(void) {
    __asm__ volatile ("wfi");
}

static uint32_t gicv2_init(uint32_t *lines_out) {
    uint32_t typer = *GICD_TYPER;
    uint32_t lines = ((typer & 0x1Fu) + 1u) * 32u;
    if (lines_out) *lines_out = lines;
    *GICD_CTLR = 1u;    /* Enable Group 0 distributor */
    *GICC_PMR  = 0xFFu; /* Allow all interrupt priorities */
    *GICC_CTLR = 1u;    /* Enable CPU interface */
    return 1u;
}

static kpt_page_t g_arm64_pt_pool[VINOS_MAX_PT_PAGES] __attribute__((aligned(4096)));

void kmain_arm64(uint64_t dtb_ptr) {
    uint64_t frq = 0;
    __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(frq));
    if (frq > 0) g_cntfrq = frq;
    g_cnt0 = read_cntpct();

    /* Program ARM Generic Timer comparator for 10 kHz (masked until EL1 handler enabled) */
    uint64_t step = g_cntfrq / VINOS_TICK_HZ;
    if (step == 0) step = 1;
    __asm__ volatile ("msr cntp_tval_el0, %0" :: "r"(step));

    uint32_t gic_lines = 0;
    uint32_t gic_ok = gicv2_init(&gic_lines);

    kplatform_t plat;
    kmemset(&plat, 0, sizeof(plat));
    plat.arch_name = "arm64";
    plat.boot_proto = "arm64-linux-image-fdt";
    plat.putc = pl011_putc;
    plat.read_us = arm64_read_us;
    plat.vga_puts_at = NULL;
    plat.halt_once = arm64_halt_once;
    plat.irq_vector_count = gic_lines ? gic_lines : 128u;
    plat.irq_controller_ok = gic_ok;
    plat.dtb_ptr = (const void *)(uintptr_t)dtb_ptr;

    vinos_kernel_main(&plat, g_arm64_pt_pool, VINOS_MAX_PT_PAGES);
}
