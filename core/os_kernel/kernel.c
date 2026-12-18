/*
 * ViNext-OS v8.0 — Shared Freestanding Microkernel Entry & String Primitives
 * Zero libc. Shared across x86-64, ARM64, RISC-V 64, and host ASan verification.
 */
#include "kernel.h"

void *kmemset(void *dst, int c, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    uint8_t v = (uint8_t)c;
    for (size_t i = 0; i < n; i++) p[i] = v;
    return dst;
}

void *kmemcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

#ifdef VINOS_FREESTANDING
/* Freestanding GCC/Clang (notably AArch64 -mgeneral-regs-only) may emit implicit calls
 * to memset/memcpy/memmove/memcmp for aggregate copies/zeroing even under -fno-builtin.
 * Compiled with -fno-tree-loop-distribute-patterns so these never recurse into themselves.
 */
void *memset(void *dst, int c, size_t n) {
    volatile uint8_t *p = (volatile uint8_t *)dst;
    uint8_t v = (uint8_t)c;
    for (size_t i = 0; i < n; i++) p[i] = v;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const volatile uint8_t *s = (const volatile uint8_t *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const volatile uint8_t *s = (const volatile uint8_t *)src;
    if ((uintptr_t)d < (uintptr_t)s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else {
        for (size_t i = n; i > 0; i--) d[i - 1u] = s[i - 1u];
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) {
        if (x[i] != y[i]) return (int)x[i] - (int)y[i];
    }
    return 0;
}
#endif

size_t kstrlen(const char *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

int kstrcmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

int kstrncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || a[i] == 0) return (int)(uint8_t)a[i] - (int)(uint8_t)b[i];
    }
    return 0;
}

void kstrlcpy(char *dst, const char *src, size_t cap) {
    if (!dst || cap == 0) return;
    size_t i = 0;
    if (src) {
        while (i + 1u < cap && src[i]) { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

void kputs(const kplatform_t *p, const char *s) {
    if (!p || !p->putc || !s) return;
    while (*s) p->putc(*s++);
}

void kput_u64(const kplatform_t *p, uint64_t v) {
    char buf[24];
    int i = 0;
    if (v == 0) { if (p && p->putc) p->putc('0'); return; }
    while (v > 0 && i < 23) { buf[i++] = (char)('0' + (v % 10ULL)); v /= 10ULL; }
    while (i > 0) { if (p && p->putc) p->putc(buf[--i]); }
}

void kput_hex64(const kplatform_t *p, uint64_t v) {
    static const char hx[] = "0123456789abcdef";
    int started = 0;
    for (int sh = 60; sh >= 0; sh -= 4) {
        uint8_t d = (uint8_t)((v >> sh) & 0xFu);
        if (d || started || sh == 0) {
            started = 1;
            if (p && p->putc) p->putc(hx[d]);
        }
    }
}

static void register_driver(kstate_t *ks, const char *name, uint64_t base, uint64_t len, uint32_t id) {
    if (ks->driver_count >= VINOS_MAX_DRIVERS) return;
    kdrv_slot_t *d = &ks->drivers[ks->driver_count++];
    kmemset(d, 0, sizeof(*d));
    kstrlcpy(d->name, name, sizeof(d->name));
    d->mmio_base = base;
    d->mmio_len = len;
    d->cap = kcap_mint(&ks->auth, 100ULL + id, base, len, KCAP_READ | KCAP_WRITE | KCAP_MMIO | KCAP_IRQ, 0);
    d->healthy = 1u;
}

int vinos_kernel_init(kstate_t *ks, const kplatform_t *plat, kpt_page_t *pt_pool, uint32_t pt_cap) {
    if (!ks || !plat || !pt_pool || pt_cap < 8u) return -1;
    kmemset(ks, 0, sizeof(*ks));
    ks->plat = *plat;
    ks->phantom_edition_abi = VN_PHANTOM_EDITION_ABI;
    ks->phantom_launcher_edition = VN_PHANTOM_LAUNCHER_EDITION;
    ks->phantom_feature_contract = VN_PHANTOM_FEATURE_MASK;
    ks->boot_start_us = plat->read_us ? plat->read_us() : 0ULL;
    ks->next_vaddr = 0x0000000040000000ULL;
    ks->next_paddr = 0x0000000002000000ULL;

    /* 1. Capability Authority + 4-level MMU */
    kcap_init(&ks->auth, 0x9e3779b97f4a7c15ULL ^ (uint64_t)plat->irq_vector_count,
              0xbf58476d1ce4e5b9ULL ^ ks->boot_start_us);
    if (kmmu_init(&ks->mmu, pt_pool, pt_cap) != 0) return -2;

    /* Parse FDT if provided (ARM64 / RISC-V) */
    if (plat->dtb_ptr) (void)kfdt_parse(plat->dtb_ptr, &ks->fdt);

    /* Map isolated kernel RX code page & RW-NX data page */
    kcap_t kroot = kcap_mint(&ks->auth, 1ULL, 0x0000000001000000ULL, 0x01000000ULL,
                             KCAP_READ | KCAP_WRITE | KCAP_EXEC | KCAP_MMIO | KCAP_DRVCTL, 0);
    if (kmmu_map_page(&ks->mmu, &ks->auth, &kroot, 0x1000000ULL, 0x1000000ULL, 0ULL) == 0 &&
        kmmu_map_page(&ks->mmu, &ks->auth, &kroot, 0x1001000ULL, 0x1001000ULL, KPTE_WRITABLE | KPTE_NX) == 0) {
        ks->self_check_mask |= (1u << 0);
    }
    /* Verify strict W^X blocks RWX mapping */
    if (kmmu_map_page(&ks->mmu, &ks->auth, &kroot, 0x1002000ULL, 0x1002000ULL, KPTE_WRITABLE) == -3) {
        ks->self_check_mask |= (1u << 1);
    }
    /* Verify honey-capability triggers quarantine */
    kcap_t honey = kcap_mint(&ks->auth, 999ULL, 0x1000000ULL, 4096ULL, KCAP_READ, 1);
    if (kcap_verify(&ks->auth, &honey, KCAP_READ, 0x1000000ULL, 4096ULL) == -7 &&
        ks->auth.quarantined_subject == 999ULL) {
        ks->self_check_mask |= (1u << 2);
    }

    /* 2. 10 kHz RT Scheduler + Priority Inheritance self-check */
    ksched_init(&ks->sched);
    kcap_t shell_cap = kcap_mint(&ks->auth, 2ULL, 0x2000000ULL, 0x1000000ULL,
                                 KCAP_READ | KCAP_WRITE | KCAP_EXEC | KCAP_IPC | KCAP_DRVCTL, 0);
    int32_t t_rt    = ksched_spawn(&ks->sched, "rt_pid_10khz",    0, 10, 2, &kroot, 0);
    int32_t t_shell = ksched_spawn(&ks->sched, "phantom_shell",   2, 160, 20, &shell_cap, 0);
    int32_t t_idle  = ksched_spawn(&ks->sched, "idle_scrub",      7, 0, 100, &shell_cap, 0);
    if (t_rt >= 0 && t_shell >= 0 && t_idle >= 0) {
        /* Exercise Priority Inheritance: idle grabs mutex 0, rt_pid blocks -> idle boosted to 0 */
        (void)ksched_mutex_lock(&ks->sched, 0, t_idle);
        (void)ksched_mutex_lock(&ks->sched, 0, t_rt);
        if (ks->sched.tasks[t_idle].eff_prio == 0u && ks->sched.pi_boosts >= 1u) {
            ks->self_check_mask |= (1u << 3);
        }
        (void)ksched_mutex_unlock(&ks->sched, 0, t_idle);
        (void)ksched_mutex_unlock(&ks->sched, 0, t_rt);
        for (int i = 0; i < 8; i++) (void)ksched_tick(&ks->sched, 1u);
    }

    /* 3. Register HERACLES-isolated hardware driver domains */
    register_driver(ks, "uart16550",  0x03F8ULL,     0x1000ULL, 1);
    register_driver(ks, "virtio_blk", 0x0A000000ULL, 0x1000ULL, 2);
    register_driver(ks, "virtio_net", 0x0A000200ULL, 0x1000ULL, 3);
    register_driver(ks, "virtio_gpu", 0x0A000400ULL, 0x1000ULL, 4);
    register_driver(ks, "usb_hid",    0x0A000600ULL, 0x1000ULL, 5);
    if (ks->driver_count == 5u) ks->self_check_mask |= (1u << 4);

    /* 4. POSIX/ABI syscall check: map RW page, block RWX page, restart driver 0 */
    int64_t va = ksyscall_dispatch(ks, KSYS_MMAP, 0, 4096, 3 /* RW */, 0x22, 0, 0);
    int64_t bad_rwx = ksyscall_dispatch(ks, KSYS_MMAP, 0, 4096, 7 /* RWX */, 0x22, 0, 0);
    int64_t rst = ksyscall_dispatch(ks, KSYS_DRV_RESTART, 0, 0, 0, 0, 0, 0);
    if (va > 0 && bad_rwx == -1 && rst == 1) {
        (void)ksyscall_dispatch(ks, KSYS_MUNMAP, (uint64_t)va, 4096, 0, 0, 0, 0);
        ks->self_check_mask |= (1u << 5);
    }

    /* Edition 1 advertises the exact shared Edition 2 ABI; fixed values make
     * this a drift sentinel, not proof that userspace algorithms are in kernel. */
    if (ks->phantom_edition_abi == 0x02010001u &&
        ks->phantom_launcher_edition == 2u &&
        ks->phantom_feature_contract == 0x1fu &&
        VN_PHANTOM_OS_EDITION == 1u) ks->self_check_mask |= (1u << 6);

    ks->boot_ready_us = plat->read_us ? plat->read_us() : 100ULL;
    ks->ready = (ks->self_check_mask == 0x7Fu) ? 1u : 0u;
    return ks->ready ? 0 : -3;
}

/* Keep kstate_t static so bare-metal entry stays stack-light */
static kstate_t g_kstate;

void vinos_kernel_main(const kplatform_t *plat, kpt_page_t *pt_pool, uint32_t pt_cap) {
    (void)vinos_kernel_init(&g_kstate, plat, pt_pool, pt_cap);
    vinos_phantom_render(&g_kstate);
    if (plat && plat->halt_once) {
        for (;;) plat->halt_once();
    }
}
