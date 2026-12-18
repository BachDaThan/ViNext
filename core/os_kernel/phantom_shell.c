/*
 * ViNext-OS v8.0 — Bare-Metal Phantom Shell (Edition 1; Edition 2 ABI marker only)
 * Renders directly to VGA text-mode (0xB8000 on x86-64) and serial UART.
 * Zero libc, boots straight from kernel init in < 0.5s.
 */
#include "kernel.h"

void vinos_phantom_render(const kstate_t *ks) {
    if (!ks) return;
    const kplatform_t *p = &ks->plat;
    uint64_t boot_us = (ks->boot_ready_us >= ks->boot_start_us)
                           ? (ks->boot_ready_us - ks->boot_start_us)
                           : 0ULL;

    if (p->vga_puts_at) {
        p->vga_puts_at(0, 0, 0x1F, "  ViNext-OS v8.0 Genesis-Reality | Phantom Shell (Bare-Metal, Edition 1)   ");
        p->vga_puts_at(2, 2, 0x0B, "[MMU-CAP]  4-level paging + W^X + SipHash-128 Zero-Trust Capabilities: ACTIVE");
        p->vga_puts_at(3, 2, 0x0A, "[SCHED]    10 kHz RT Hybrid Fixed-Prio + EDF + Priority Inheritance:   ACTIVE");
        p->vga_puts_at(4, 2, 0x0E, "[HERACLES] Isolated Drivers: uart16550 virtio_blk virtio_net virtio_gpu hid  ");
        p->vga_puts_at(5, 2, 0x0D, "[POSIX]    Capability-gated ABI + Strict W^X mmap + SLH-DSA OTA Core:  READY ");
        p->vga_puts_at(6, 2, 0x0B, "[EDITION]  ABI 0x02010001 / feature contract 0x1f; Launcher is userspace");
        p->vga_puts_at(7, 2, 0x0F, "Edition 1 kernel shell ready; Edition 2 algorithms remain userspace-only.");
    }

    kputs(p, "\r\n====================================================================\r\n");
    kputs(p, "  ViNext-OS "); kputs(p, VINOS_VERSION);
    kputs(p, " — Phantom Shell (Edition 1; Edition 2 ABI marker only)\r\n");
    kputs(p, "====================================================================\r\n");
    kputs(p, "[edition] os="); kput_u64(p, VN_PHANTOM_OS_EDITION);
    kputs(p, " launcher="); kput_u64(p, ks->phantom_launcher_edition);
    kputs(p, " abi=0x"); kput_hex64(p, ks->phantom_edition_abi);
    kputs(p, " feature_contract=0x"); kput_hex64(p, ks->phantom_feature_contract);
    kputs(p, "\r\n");
    kputs(p, "[boot] arch="); kputs(p, p->arch_name ? p->arch_name : "unknown");
    kputs(p, " proto="); kputs(p, p->boot_proto ? p->boot_proto : "unknown");
    kputs(p, " boot_us="); kput_u64(p, boot_us);
    kputs(p, " irq_vecs="); kput_u64(p, p->irq_vector_count);
    kputs(p, "\r\n[mmu]  mapped_pages="); kput_u64(p, ks->mmu.mapped_pages);
    kputs(p, " wx_blocked="); kput_u64(p, ks->mmu.wx_violations);
    kputs(p, " cap_denied="); kput_u64(p, ks->mmu.cap_denials);
    kputs(p, " honey_hits="); kput_u64(p, ks->auth.honey_hits);
    kputs(p, "\r\n[rt]   tick_hz="); kput_u64(p, VINOS_TICK_HZ);
    kputs(p, " tasks="); kput_u64(p, ks->sched.task_count);
    kputs(p, " ticks="); kput_u64(p, ks->sched.tick);
    kputs(p, " switches="); kput_u64(p, ks->sched.switches);
    kputs(p, " pi_boosts="); kput_u64(p, ks->sched.pi_boosts);
    kputs(p, "\r\n[drv]  isolated="); kput_u64(p, ks->driver_count);
    kputs(p, " [");
    for (uint32_t i = 0; i < ks->driver_count; i++) {
        if (i) kputs(p, ",");
        kputs(p, ks->drivers[i].name);
    }
    kputs(p, "]\r\n");
    if (ks->fdt.valid) {
        kputs(p, "[fdt]  nodes="); kput_u64(p, ks->fdt.node_count);
        kputs(p, " mem_base="); kput_hex64(p, ks->fdt.mem_base);
        kputs(p, " mem_size="); kput_hex64(p, ks->fdt.mem_size);
        kputs(p, " pl011="); kput_u64(p, ks->fdt.has_pl011);
        kputs(p, " virtio="); kput_u64(p, ks->fdt.has_virtio_mmio);
        kputs(p, "\r\n");
    }
    kputs(p, "[abi]  syscalls_ok="); kput_u64(p, ks->syscalls_ok);
    kputs(p, " denied="); kput_u64(p, ks->syscalls_denied);
    kputs(p, " self_check=0x"); kput_hex64(p, ks->self_check_mask);
    kputs(p, "\r\nVINEXT_OS_BOOT_READY arch=");
    kputs(p, p->arch_name ? p->arch_name : "unknown");
    kputs(p, " shell=phantom_shell libc=0\r\n");
}
