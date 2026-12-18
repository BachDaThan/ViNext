/*
 * ViNext-OS v8.0 — RISC-V 64-bit OpenSBI / DeviceTree Entry
 * a0 = hartid, a1 = physical address of Flattened Device Tree (DTB).
 */
.section .text.boot, "ax"
.global _start_rv64
_start_rv64:
    /* Park non-zero harts */
    bnez    a0, rv64_park
    /* Save hartid and DTB pointer */
    mv      s0, a0
    mv      s1, a1

    /* Disable supervisor interrupts */
    csrw    sie, zero
    la      t0, rv64_trap
    csrw    stvec, t0

    /* Set up stack */
    la      sp, __rv64_stack_top

    /* Zero .bss */
    la      t0, __bss_start
    la      t1, __bss_end
1:
    bgeu    t0, t1, 2f
    sd      zero, 0(t0)
    addi    t0, t0, 8
    j       1b
2:
    mv      a0, s0
    mv      a1, s1
    call    kmain_rv64

rv64_park:
    wfi
    j       rv64_park

.balign 4
rv64_trap:
    wfi
    j       rv64_trap

.section .bss
.balign 16
__rv64_stack:
    .skip 16384
__rv64_stack_top:
