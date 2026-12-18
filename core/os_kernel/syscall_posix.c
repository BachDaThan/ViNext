/*
 * ViNext-OS v8.0 — POSIX/ABI Compatibility Layer & Capability Syscall Gate
 * Enforces Zero-Trust Capabilities and W^X on every mapping & privileged call.
 */
#include "kernel.h"

#define KERR_PERM   (-1)
#define KERR_BADF   (-9)
#define KERR_NOMEM  (-12)
#define KERR_ACCES  (-13)
#define KERR_INVAL  (-22)
#define KERR_NOSYS  (-38)

static ktask_t *current_task(kstate_t *ks) {
    if (!ks || ks->sched.current_idx < 0 ||
        (uint32_t)ks->sched.current_idx >= VINOS_MAX_TASKS) return NULL;
    return &ks->sched.tasks[ks->sched.current_idx];
}

int64_t ksyscall_dispatch(kstate_t *ks, uint64_t num, uint64_t a0, uint64_t a1,
                          uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a4; (void)a5;
    if (!ks) return KERR_INVAL;
    ktask_t *cur = current_task(ks);

    switch (num) {
    case KSYS_GETPID:
        ks->syscalls_ok++;
        return cur ? (int64_t)cur->pid : 0;

    case KSYS_SCHED_YIELD:
        (void)ksched_pick_next(&ks->sched);
        ks->syscalls_ok++;
        return 0;

    case KSYS_CLOCK_GETTIME: {
        /* a1 -> uint64_t ts[2] = { sec, nsec } */
        if (a1 == 0ULL) { ks->syscalls_denied++; return KERR_INVAL; }
        uint64_t us = ks->plat.read_us ? ks->plat.read_us() : (ks->sched.tick * 100ULL);
        uint64_t *ts = (uint64_t *)(uintptr_t)a1;
        ts[0] = us / 1000000ULL;
        ts[1] = (us % 1000000ULL) * 1000ULL;
        ks->syscalls_ok++;
        return 0;
    }

    case KSYS_WRITE: {
        /* fd 1 (stdout) or 2 (stderr) only when caller holds KCAP_WRITE */
        if (a0 != 1ULL && a0 != 2ULL) { ks->syscalls_denied++; return KERR_BADF; }
        if (cur && kcap_verify(&ks->auth, &cur->cap, KCAP_WRITE, 0, 0) != 0) {
            ks->syscalls_denied++;
            return KERR_ACCES;
        }
        const char *buf = (const char *)(uintptr_t)a1;
        size_t len = (size_t)a2;
        if (!buf || len > 4096u) { ks->syscalls_denied++; return KERR_INVAL; }
        if (ks->plat.putc) {
            for (size_t i = 0; i < len; i++) ks->plat.putc(buf[i]);
        }
        ks->syscalls_ok++;
        return (int64_t)len;
    }

    case KSYS_MMAP: {
        /* a0=addr_hint, a1=len, a2=prot (1=R, 2=W, 4=X), a3=flags */
        (void)a0; (void)a3;
        if (a1 == 0ULL || a1 > (16u * VINOS_PAGE_SIZE)) { ks->syscalls_denied++; return KERR_INVAL; }
        /* Enforce strict W^X at POSIX ABI boundary */
        if ((a2 & 2ULL) && (a2 & 4ULL)) { ks->syscalls_denied++; return KERR_PERM; }
        uint32_t req = KCAP_READ | ((a2 & 2ULL) ? KCAP_WRITE : 0u) | ((a2 & 4ULL) ? KCAP_EXEC : 0u);
        if (cur && kcap_verify(&ks->auth, &cur->cap, req, 0, 0) != 0) {
            ks->syscalls_denied++;
            return KERR_ACCES;
        }
        uint64_t pages = (a1 + VINOS_PAGE_SIZE - 1ULL) / VINOS_PAGE_SIZE;
        int slot = -1;
        for (uint32_t i = 0; i < VINOS_MAX_VMA; i++) {
            if (!ks->vmas[i].in_use) { slot = (int)i; break; }
        }
        if (slot < 0) { ks->syscalls_denied++; return KERR_NOMEM; }

        uint64_t va = ks->next_vaddr;
        uint64_t pa = ks->next_paddr;
        uint64_t pte_flags = KPTE_USER | ((a2 & 2ULL) ? KPTE_WRITABLE : 0ULL) |
                             ((a2 & 4ULL) ? 0ULL : KPTE_NX);
        kcap_t map_cap = kcap_mint(&ks->auth, cur ? cur->pid : 0ULL, pa, pages * VINOS_PAGE_SIZE, req, 0);
        for (uint64_t p = 0; p < pages; p++) {
            if (kmmu_map_page(&ks->mmu, &ks->auth, &map_cap,
                              va + p * VINOS_PAGE_SIZE, pa + p * VINOS_PAGE_SIZE, pte_flags) != 0) {
                for (uint64_t r = 0; r < p; r++) kmmu_unmap_page(&ks->mmu, va + r * VINOS_PAGE_SIZE);
                ks->syscalls_denied++;
                return KERR_NOMEM;
            }
        }
        ks->next_vaddr += pages * VINOS_PAGE_SIZE;
        ks->next_paddr += pages * VINOS_PAGE_SIZE;
        ks->vmas[slot].vaddr = va;
        ks->vmas[slot].paddr = pa;
        ks->vmas[slot].pages = pages;
        ks->vmas[slot].flags = pte_flags;
        ks->vmas[slot].owner_pid = cur ? cur->pid : 0u;
        ks->vmas[slot].in_use = 1u;
        ks->syscalls_ok++;
        return (int64_t)va;
    }

    case KSYS_MUNMAP: {
        for (uint32_t i = 0; i < VINOS_MAX_VMA; i++) {
            if (ks->vmas[i].in_use && ks->vmas[i].vaddr == a0) {
                if (cur && ks->vmas[i].owner_pid != cur->pid) { ks->syscalls_denied++; return KERR_PERM; }
                for (uint64_t p = 0; p < ks->vmas[i].pages; p++) {
                    kmmu_unmap_page(&ks->mmu, ks->vmas[i].vaddr + p * VINOS_PAGE_SIZE);
                }
                ks->vmas[i].in_use = 0u;
                ks->syscalls_ok++;
                return 0;
            }
        }
        ks->syscalls_denied++;
        return KERR_INVAL;
    }

    case KSYS_DRV_RESTART: {
        /* a0 = driver slot index */
        if (a0 >= ks->driver_count) { ks->syscalls_denied++; return KERR_INVAL; }
        if (cur && kcap_verify(&ks->auth, &cur->cap, KCAP_DRVCTL, 0, 0) != 0) {
            ks->syscalls_denied++;
            return KERR_ACCES;
        }
        kdrv_slot_t *d = &ks->drivers[a0];
        d->restarts++;
        d->healthy = 1u;
        ks->syscalls_ok++;
        return (int64_t)d->restarts;
    }

    case KSYS_EXIT:
        if (cur) ksched_exit(&ks->sched, ks->sched.current_idx, (int32_t)a0);
        ks->syscalls_ok++;
        return 0;

    default:
        ks->syscalls_denied++;
        return KERR_NOSYS;
    }
}
