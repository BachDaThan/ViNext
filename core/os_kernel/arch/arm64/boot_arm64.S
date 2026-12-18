/*
 * ViNext-OS v8.0 — ARM64 Linux Image Boot Header + DeviceTree Entry + EL1 Vector Table
 * Boots directly on `qemu-system-aarch64 -M virt -cpu cortex-a57 -kernel ViNext-OS-arm64.img`
 * and U-Boot `booti`. x0 holds the physical address of the Flattened Device Tree (DTB).
 */
.section .text.boot, "ax"
.global _start_arm64
_start_arm64:
    /* Standard 64-byte ARM64 Linux Image header */
    b       arm64_entry                       /* code0: branch past header */
    .word   0                                 /* code1 */
    .quad   0x0000000000200000                /* text_offset (2 MiB -> 0x40200000 on virt) */
    .quad   (__image_end - _start_arm64)      /* image_size */
    .quad   0x0000000000000000                /* flags: LE, 4KB pages, exact text_offset */
    .quad   0                                 /* res2 */
    .quad   0                                 /* res3 */
    .quad   0                                 /* res4 */
    .word   0x644d5241                        /* magic: "ARM\x64" */
    .word   0                                 /* res5 */

arm64_entry:
    /* Mask DAIF interrupts */
    msr     daifset, #0xf
    /* Preserve DTB pointer in callee-saved x19 */
    mov     x19, x0

    /* Park secondary CPUs (MPIDR_EL1 affinity bits [7:0] != 0) */
    mrs     x1, mpidr_el1
    and     x1, x1, #0xff
    cbnz    x1, arm64_park

    /* Set up stack pointer (PC-relative so image is position-independent at load time) */
    adrp    x2, __arm64_stack_top
    add     x2, x2, :lo12:__arm64_stack_top
    mov     sp, x2

    /* Zero .bss */
    adrp    x3, __bss_start
    add     x3, x3, :lo12:__bss_start
    adrp    x4, __bss_end
    add     x4, x4, :lo12:__bss_end
1:
    cmp     x3, x4
    b.hs    2f
    str     xzr, [x3], #8
    b       1b
2:
    /* Install EL1 exception vector table (when running at EL1) */
    mrs     x5, CurrentEL
    lsr     x5, x5, #2
    cmp     x5, #1
    b.ne    3f
    adrp    x6, arm64_vectors
    add     x6, x6, :lo12:arm64_vectors
    msr     vbar_el1, x6
    isb
3:
    mov     x0, x19
    bl      kmain_arm64

arm64_park:
    wfe
    b       arm64_park

/* Minimal 2 KiB-aligned EL1 vector table (16 entries x 128 bytes) */
.balign 2048
arm64_vectors:
    .rept 16
    b       arm64_vec_trap
    .balign 128
    .endr

arm64_vec_trap:
    wfe
    b       arm64_vec_trap

.section .bss
.balign 16
__arm64_stack:
    .skip 16384
__arm64_stack_top:
