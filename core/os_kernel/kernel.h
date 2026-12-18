#ifndef VINEXT_OS_KERNEL_H
#define VINEXT_OS_KERNEL_H

/*
 * ViNext-OS v8.0 — Freestanding Bare-Metal Microkernel Header
 * 100% freestanding C11: uses ONLY compiler-provided <stdint.h>, <stddef.h>, <stdbool.h>.
 * ZERO libc, ZERO external runtime dependencies, ZERO heap malloc inside kernel core.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../../targets/phantom_edition.h"

#define VINOS_VERSION       "8.0.0-vinext-os"
#define VINOS_TICK_HZ       10000u  /* 10 kHz real-time scheduler (100 us quantum) */
#define VINOS_PAGE_SIZE     4096u
#define VINOS_MAX_TASKS     32u
#define VINOS_MAX_PRIO      8u      /* 0 = highest (RT), 7 = idle */
#define VINOS_MAX_PT_PAGES  32u     /* static 4-level page-table pool (128 KB max, 64 entries/pt) */
#define VINOS_MAX_MUTEXES   8u
#define VINOS_MAX_FDS       16u
#define VINOS_MAX_VMA       32u
#define VINOS_MAX_DRIVERS   8u

/* Zero-Trust Capability Rights */
enum {
    KCAP_READ   = 1u << 0,
    KCAP_WRITE  = 1u << 1,
    KCAP_EXEC   = 1u << 2,
    KCAP_MMIO   = 1u << 3,
    KCAP_IRQ    = 1u << 4,
    KCAP_IPC    = 1u << 5,
    KCAP_SPAWN  = 1u << 6,
    KCAP_DRVCTL = 1u << 7
};

/* Architecture-neutral PTE flags (matching x86-64 hardware bits 0,1,2 and NX bit 63) */
#define KPTE_PRESENT  (1ULL << 0)
#define KPTE_WRITABLE (1ULL << 1)
#define KPTE_USER     (1ULL << 2)
#define KPTE_NOCACHE  (1ULL << 4)
#define KPTE_NX       (1ULL << 63)
#define KPTE_ADDR_MSK 0x000FFFFFFFFFF000ULL

typedef struct {
    uint64_t subject_id;
    uint64_t obj_base;     /* authorized physical/virtual region or port/IRQ base */
    uint64_t obj_len;
    uint32_t rights;
    uint32_t epoch;
    uint8_t  is_honey;
    uint8_t  _pad[7];
    uint64_t mac[2];       /* 128-bit SipHash-2-4-style keyed MAC (freestanding, 0 libc) */
} kcap_t;

typedef struct {
    uint64_t k0;
    uint64_t k1;
    uint32_t epoch;
    uint32_t honey_hits;
    uint64_t quarantined_subject;
} kcap_auth_t;

/* Compact static 4-level page-table allocator & address space */
typedef struct {
    uint64_t entries[512];
} kpt_page_t;

typedef struct {
    kpt_page_t *pool;          /* caller/BSS-provided 4KB-aligned pool of pool_cap pages */
    uint32_t    pool_cap;
    uint32_t    pool_used;
    uint32_t    root_idx;      /* PML4 / L0 page index */
    uint32_t    mapped_pages;
    uint32_t    wx_violations;
    uint32_t    cap_denials;
} kmmu_t;

/* 10 kHz Real-Time Task Control Block (hybrid Fixed-Priority + EDF + Priority Inheritance) */
typedef enum {
    KTASK_UNUSED  = 0,
    KTASK_READY   = 1,
    KTASK_RUNNING = 2,
    KTASK_BLOCKED = 3,
    KTASK_EXITED  = 4
} ktask_state_t;

typedef struct {
    uint32_t      pid;
    uint8_t       base_prio;
    uint8_t       eff_prio;     /* raised via Priority Inheritance when holding mutex */
    uint8_t       state;
    uint8_t       is_driver;
    uint64_t      period_ticks; /* 0 = aperiodic */
    uint64_t      budget_ticks;
    uint64_t      used_ticks;
    uint64_t      deadline_tick;
    uint64_t      total_runs;
    uint64_t      deadline_misses;
    int32_t       waiting_mutex;
    int32_t       exit_code;
    kcap_t        cap;
    char          name[24];
} ktask_t;

typedef struct {
    int32_t  owner_idx; /* -1 if unlocked */
    uint32_t lock_count;
} kmutex_t;

typedef struct {
    ktask_t  tasks[VINOS_MAX_TASKS];
    kmutex_t mutexes[VINOS_MAX_MUTEXES];
    uint32_t ready_bitmap; /* bit p set => >=1 task ready at eff_prio p */
    uint32_t task_count;
    int32_t  current_idx;
    uint64_t tick;
    uint64_t switches;
    uint32_t pi_boosts;
    uint32_t max_jitter_us;
} ksched_t;

/* Flattened Device Tree (FDT v17) parsed summary */
typedef struct {
    uint32_t valid;
    uint32_t total_size;
    uint32_t version;
    uint32_t node_count;
    uint64_t mem_base;
    uint64_t mem_size;
    uint32_t has_pl011;
    uint32_t has_ns16550;
    uint32_t has_virtio_mmio;
    char     bootargs[128];
} kfdt_info_t;

/* Isolated inline bare-metal driver descriptor (HERACLES-style) */
typedef struct {
    char     name[20];
    uint64_t mmio_base;
    uint64_t mmio_len;
    kcap_t   cap;
    uint32_t restarts;
    uint32_t healthy;
    uint32_t saved_reg[8];
} kdrv_slot_t;

/* POSIX/ABI Linux-compatible x86-64 syscall numbers + ViNext capability extensions */
enum {
    KSYS_READ          = 0,
    KSYS_WRITE         = 1,
    KSYS_OPEN          = 2,
    KSYS_CLOSE         = 3,
    KSYS_MMAP          = 9,
    KSYS_MUNMAP        = 11,
    KSYS_SCHED_YIELD   = 24,
    KSYS_GETPID        = 39,
    KSYS_EXIT          = 60,
    KSYS_CLOCK_GETTIME = 228,
    KSYS_CAP_MINT      = 500,
    KSYS_CAP_ATTENUATE = 501,
    KSYS_DRV_RESTART   = 502
};

typedef struct {
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t pages;
    uint64_t flags;
    uint32_t owner_pid;
    uint8_t  in_use;
} kvma_t;

/* Hardware abstraction callbacks supplied by arch entry (x86-64 / ARM64 / RV64 / host test) */
typedef struct {
    const char *arch_name;     /* "x86_64", "arm64", "riscv64", "host" */
    const char *boot_proto;    /* "eltorito-mb2", "arm64-fdt", "rv64-sbi-fdt", "host-sim" */
    void       (*putc)(char c);
    uint64_t   (*read_us)(void);
    void       (*vga_puts_at)(int row, int col, uint8_t attr, const char *s);
    void       (*halt_once)(void);
    uint32_t   irq_vector_count;
    uint32_t   irq_controller_ok;
    const void *dtb_ptr;
} kplatform_t;

typedef struct {
    kplatform_t  plat;
    kcap_auth_t  auth;
    kmmu_t       mmu;
    ksched_t     sched;
    kfdt_info_t  fdt;
    kdrv_slot_t  drivers[VINOS_MAX_DRIVERS];
    uint32_t     driver_count;
    kvma_t       vmas[VINOS_MAX_VMA];
    uint64_t     next_vaddr;
    uint64_t     next_paddr;
    uint64_t     boot_start_us;
    uint64_t     boot_ready_us;
    uint32_t     syscalls_ok;
    uint32_t     syscalls_denied;
    uint32_t     self_check_mask;
    uint32_t     phantom_edition_abi;
    uint32_t     phantom_launcher_edition;
    uint32_t     phantom_feature_contract;
    uint32_t     ready;
} kstate_t;

/* Freestanding memory & string helpers (no libc!) */
void  *kmemset(void *dst, int c, size_t n);
void  *kmemcpy(void *dst, const void *src, size_t n);
size_t kstrlen(const char *s);
int    kstrcmp(const char *a, const char *b);
int    kstrncmp(const char *a, const char *b, size_t n);
void   kstrlcpy(char *dst, const char *src, size_t cap);

/* Console output */
void kputs(const kplatform_t *p, const char *s);
void kput_u64(const kplatform_t *p, uint64_t v);
void kput_hex64(const kplatform_t *p, uint64_t v);

/* Capability & MMU (mmu_cap.c) */
void   kcap_init(kcap_auth_t *a, uint64_t k0, uint64_t k1);
kcap_t kcap_mint(const kcap_auth_t *a, uint64_t subj, uint64_t base, uint64_t len,
                 uint32_t rights, uint8_t is_honey);
int    kcap_attenuate(const kcap_auth_t *a, const kcap_t *parent, uint64_t new_base,
                      uint64_t new_len, uint32_t new_rights, kcap_t *child);
int    kcap_verify(kcap_auth_t *a, const kcap_t *tok, uint32_t req_rights,
                   uint64_t addr, uint64_t len);
void   kcap_revoke_all(kcap_auth_t *a);

int      kmmu_init(kmmu_t *m, kpt_page_t *pool, uint32_t pool_cap);
int      kmmu_map_page(kmmu_t *m, kcap_auth_t *auth, const kcap_t *cap,
                       uint64_t vaddr, uint64_t paddr, uint64_t flags);
int      kmmu_unmap_page(kmmu_t *m, uint64_t vaddr);
uint64_t kmmu_translate(const kmmu_t *m, uint64_t vaddr, uint64_t *flags_out);
int      kmmu_check_access(const kmmu_t *m, uint64_t vaddr, int is_write, int is_exec, int is_user);

/* 10 kHz RT Scheduler (sched_rt.c) */
void    ksched_init(ksched_t *s);
int32_t ksched_spawn(ksched_t *s, const char *name, uint8_t prio, uint64_t period_ticks,
                     uint64_t budget_ticks, const kcap_t *cap, uint8_t is_driver);
int32_t ksched_tick(ksched_t *s, uint32_t observed_jitter_us);
int32_t ksched_pick_next(ksched_t *s);
int     ksched_mutex_lock(ksched_t *s, uint32_t mid, int32_t tidx);
int     ksched_mutex_unlock(ksched_t *s, uint32_t mid, int32_t tidx);
void    ksched_exit(ksched_t *s, int32_t tidx, int32_t code);

/* FDT v17 Parser (fdt.c) */
int kfdt_parse(const void *dtb, kfdt_info_t *out);

/* POSIX/ABI Syscall Dispatch (syscall_posix.c) */
int64_t ksyscall_dispatch(kstate_t *ks, uint64_t num, uint64_t a0, uint64_t a1,
                          uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);

/* Phantom Shell contract reporter & main entry (phantom_shell.c, kernel.c) */
void vinos_phantom_render(const kstate_t *ks);
int  vinos_kernel_init(kstate_t *ks, const kplatform_t *plat, kpt_page_t *pt_pool, uint32_t pt_cap);
void vinos_kernel_main(const kplatform_t *plat, kpt_page_t *pt_pool, uint32_t pt_cap);

#endif
