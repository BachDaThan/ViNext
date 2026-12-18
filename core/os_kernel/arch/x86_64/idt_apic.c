/*
 * ViNext-OS v8.0 — x86-64 Hardware Bring-Up: IDT, 8259 PIC, 10 kHz PIT, Local APIC, COM1, VGA
 * 100% freestanding C11 (0 libc).
 */
#include "../../kernel.h"

#define COM1_PORT 0x03F8u

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" :: "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t r;
    __asm__ volatile ("inb %1, %0" : "=a"(r) : "Nd"(port));
    return r;
}
static inline uint64_t rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}
static inline uint64_t rdmsr(uint32_t msr) {
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}
static inline void wrmsr(uint32_t msr, uint64_t val) {
    __asm__ volatile ("wrmsr" :: "a"((uint32_t)val), "d"((uint32_t)(val >> 32)), "c"(msr));
}
static inline void io_wait(void) { outb(0x80, 0); }

/* ---- 16550 Serial Console (COM1 115200 8N1) ---- */
static void com1_init(void) {
    /* Let firmware's last serial bytes finish transmitting before FIFO reset */
    for (uint32_t spin = 0; spin < 100000u; spin++) {
        if ((inb(COM1_PORT + 5) & 0x60u) == 0x60u) break;
    }
    outb(COM1_PORT + 1, 0x00); /* disable interrupts */
    outb(COM1_PORT + 3, 0x80); /* DLAB = 1 */
    outb(COM1_PORT + 0, 0x01); /* divisor 1 -> 115200 baud */
    outb(COM1_PORT + 1, 0x00);
    outb(COM1_PORT + 3, 0x03); /* 8N1 */
    outb(COM1_PORT + 2, 0x07); /* enable & clear 16550 FIFO */
    outb(COM1_PORT + 4, 0x03); /* DTR + RTS */
}

static void com1_putc(char c) {
    for (uint32_t spin = 0; spin < 100000u; spin++) {
        if (inb(COM1_PORT + 5) & 0x20u) break;
    }
    outb(COM1_PORT, (uint8_t)c);
}

/* ---- VGA Text Mode (80x25 at 0xB8000) ---- */
static void vga_clear(uint8_t attr) {
    volatile uint16_t *vga = (volatile uint16_t *)(uintptr_t)0xB8000ULL;
    uint16_t blank = ((uint16_t)attr << 8) | ' ';
    for (int i = 0; i < 80 * 25; i++) vga[i] = blank;
}

static void vga_puts_at(int row, int col, uint8_t attr, const char *s) {
    if (!s || row < 0 || row >= 25 || col < 0 || col >= 80) return;
    volatile uint16_t *vga = (volatile uint16_t *)(uintptr_t)0xB8000ULL;
    int pos = row * 80 + col;
    while (*s && pos < 80 * 25) {
        vga[pos++] = ((uint16_t)attr << 8) | (uint8_t)*s++;
    }
}

/* ---- 64-bit Interrupt Descriptor Table (256 entries) ---- */
typedef struct __attribute__((packed)) {
    uint16_t offset_lo;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_hi;
    uint32_t zero;
} idt_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} idt_ptr_t;

static idt_entry_t g_idt[256];
static volatile uint64_t g_irq0_ticks = 0;
static volatile uint64_t g_exceptions = 0;

extern void isr_stub_0(void);
extern void isr_stub_3(void);
extern void isr_stub_6(void);
extern void isr_stub_8(void);
extern void isr_stub_13(void);
extern void isr_stub_14(void);
extern void isr_stub_32(void);
extern void isr_stub_255(void);

static void idt_set_gate(int vec, void (*fn)(void), uint8_t attr) {
    uint64_t addr = (uint64_t)(uintptr_t)fn;
    g_idt[vec].offset_lo  = (uint16_t)(addr & 0xFFFFu);
    g_idt[vec].selector   = 0x08u; /* 64-bit kernel CS */
    g_idt[vec].ist        = 0u;
    g_idt[vec].type_attr  = attr;
    g_idt[vec].offset_mid = (uint16_t)((addr >> 16) & 0xFFFFu);
    g_idt[vec].offset_hi  = (uint32_t)((addr >> 32) & 0xFFFFFFFFu);
    g_idt[vec].zero       = 0u;
}

static void pic_remap_10khz_pit(void) {
    /* Remap 8259 PIC IRQs 0..15 -> IDT vectors 32..47 */
    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait();
    outb(0xA1, 0x28); io_wait();
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();
    /* Unmask only IRQ0 (timer), mask all others */
    outb(0x21, 0xFE);
    outb(0xA1, 0xFF);

    /* Program 8254 PIT channel 0 to 10 kHz (1193182 / 10000 = 119) */
    uint16_t div = 119u;
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(div & 0xFFu));
    outb(0x40, (uint8_t)((div >> 8) & 0xFFu));
}

static uint32_t lapic_enable(void) {
    uint32_t eax = 1, ebx = 0, ecx = 0, edx = 0;
    __asm__ volatile ("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    if (!(edx & (1u << 9))) return 0u; /* no on-chip APIC */
    uint64_t apic_msr = rdmsr(0x1Bu);
    if (!(apic_msr & (1ULL << 11))) {
        apic_msr |= (1ULL << 11); /* global enable */
        wrmsr(0x1Bu, apic_msr);
    }
    uint64_t base = apic_msr & 0xFFFFF000ULL;
    if (base < 0x40000000ULL) {
        /* Set Spurious Interrupt Vector Register (0xF0) = 0x1FF (enable + vec 255) */
        volatile uint32_t *svr = (volatile uint32_t *)(uintptr_t)(base + 0xF0ULL);
        *svr = 0x1FFu;
    }
    return 1u;
}

static void com1_puts_raw(const char *s) {
    while (*s) com1_putc(*s++);
}

static void com1_put_hex(uint64_t v) {
    for (int sh = 60; sh >= 0; sh -= 4) {
        int d = (int)((v >> sh) & 0xFu);
        com1_putc((char)(d < 10 ? ('0' + d) : ('a' + d - 10)));
    }
}

void x64_isr_handler(uint64_t vec, uint64_t err_code) {
    if (vec == 32ULL) {
        g_irq0_ticks++;
        outb(0x20, 0x20); /* EOI to master PIC */
        return;
    }
    if (vec == 255ULL) return;
    g_exceptions++;
    if (vec == 3ULL) return; /* #BP debug trap returns safely */
    if (g_exceptions > 1ULL) {
        com1_putc('!');
        for (;;) __asm__ volatile ("cli; hlt");
    }
    com1_puts_raw("\r\n[x64-exc] vec=0x");
    com1_put_hex(vec);
    com1_puts_raw(" err=0x");
    com1_put_hex(err_code);
    com1_puts_raw("\r\n");
    for (;;) __asm__ volatile ("cli; hlt");
}

static void idt_init(void) {
    for (int i = 0; i < 256; i++) idt_set_gate(i, isr_stub_255, 0x8Eu);
    idt_set_gate(0,  isr_stub_0,  0x8Eu);
    idt_set_gate(3,  isr_stub_3,  0x8Eu);
    idt_set_gate(6,  isr_stub_6,  0x8Eu);
    idt_set_gate(8,  isr_stub_8,  0x8Eu);
    idt_set_gate(13, isr_stub_13, 0x8Eu);
    idt_set_gate(14, isr_stub_14, 0x8Eu);
    idt_set_gate(32, isr_stub_32, 0x8Eu);
    idt_ptr_t p = { (uint16_t)(sizeof(g_idt) - 1u), (uint64_t)(uintptr_t)g_idt };
    __asm__ volatile ("lidt %0" :: "m"(p));
}

static uint64_t g_tsc0 = 0;
static uint64_t x64_read_us(void) {
    /* Approximate ~2 GHz TSC when PIT hasn't ticked; monotonically uses IRQ0 when active */
    uint64_t dt = rdtsc() - g_tsc0;
    uint64_t by_tsc = dt / 2000ULL;
    uint64_t by_pit = g_irq0_ticks * 100ULL;
    return by_pit > by_tsc ? by_pit : by_tsc;
}

static void x64_halt_once(void) {
    __asm__ volatile ("sti; hlt");
}

static kpt_page_t g_pt_pool[VINOS_MAX_PT_PAGES] __attribute__((aligned(4096)));

void kmain_x64(uint32_t magic, uint64_t mb_info) {
    (void)mb_info;
    g_tsc0 = rdtsc();
    com1_init();
    com1_puts_raw("\r\n");
    vga_clear(0x07);
    idt_init();
    pic_remap_10khz_pit();
    uint32_t apic_ok = lapic_enable();

    kplatform_t plat;
    kmemset(&plat, 0, sizeof(plat));
    plat.arch_name = "x86_64";
    plat.boot_proto = (magic == 0x36D76289u) ? "multiboot2"
                    : (magic == 0x2BADB002u) ? "multiboot1"
                    : "eltorito-x64";
    plat.putc = com1_putc;
    plat.read_us = x64_read_us;
    plat.vga_puts_at = vga_puts_at;
    plat.halt_once = x64_halt_once;
    plat.irq_vector_count = 256u;
    plat.irq_controller_ok = apic_ok ? 2u : 1u; /* 2=LAPIC+PIC, 1=PIC */

    vinos_kernel_main(&plat, g_pt_pool, VINOS_MAX_PT_PAGES);
}
