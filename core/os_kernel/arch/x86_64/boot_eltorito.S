/*
 * ViNext-OS v8.0 — x86-64 El Torito No-Emulation BIOS Bootloader (16 -> 32 -> 64-bit)
 * Loaded by BIOS/SeaBIOS at 0x0000:0x7C00 (zero external GRUB required for ISO boot!).
 * Enables A20, switches 16-bit Real -> 32-bit Protected -> 64-bit Long Mode (PAE + LME + NXE),
 * identity-maps 0..1 GiB via 2 MiB pages at 0x100000, zeroes .bss, and enters kmain_x64.
 */
.section .boot, "ax"
.code16
.global _start_eltorito
_start_eltorito:
    cli
    cld
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $0x7C00, %sp

    /* Fast A20 gate enable */
    inb  $0x92, %al
    orb  $0x02, %al
    andb $0xFE, %al
    outb %al, $0x92

    /* Load 32-bit flat GDT and enter Protected Mode */
    lgdt gdt32_desc
    movl %cr0, %eax
    orl  $0x1, %eax
    movl %eax, %cr0
    ljmp $0x08, $pm32_entry

.code32
pm32_entry:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x00200000, %esp

    /* Clear 12 KiB at 0x00100000 for PML4 (4K) + PDPT (4K) + PD (4K) */
    movl $0x00100000, %edi
    xorl %eax, %eax
    movl $(12288 / 4), %ecx
    rep stosl

    /* PML4[0] -> PDPT, PDPT[0] -> PD */
    movl $0x00101003, 0x00100000
    movl $0x00102003, 0x00101000

    /* PD[0..511]: 2 MiB identity-mapped pages covering 0..1 GiB (P|RW|PS = 0x83) */
    movl $0x00102000, %edi
    movl $0x00000083, %eax
    movl $512, %ecx
1:
    movl %eax, (%edi)
    movl $0, 4(%edi)
    addl $0x00200000, %eax
    addl $8, %edi
    loop 1b

    /* Enable PAE (CR4.PAE = bit 5) and load CR3 = PML4 */
    movl %cr4, %eax
    orl  $(1 << 5), %eax
    movl %eax, %cr4
    movl $0x00100000, %eax
    movl %eax, %cr3

    /* Enable Long Mode (EFER.LME = bit 8) + No-Execute (EFER.NXE = bit 11) */
    movl $0xC0000080, %ecx
    rdmsr
    orl  $((1 << 8) | (1 << 11)), %eax
    wrmsr

    /* Enable Paging (CR0.PG = bit 31) */
    movl %cr0, %eax
    orl  $(1 << 31), %eax
    movl %eax, %cr0

    /* Load 64-bit GDT and far jump into Long Mode */
    lgdt gdt64_desc
    ljmp $0x08, $lm64_entry

.code64
lm64_entry:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movq $0x00200000, %rsp
    andq $-16, %rsp

    /* Zero NOLOAD .bss section */
    movq $__bss_start, %rdi
    movq $__bss_end, %rcx
    subq %rdi, %rcx
    xorl %eax, %eax
    rep stosb

    /* Call C11 freestanding kernel entry (magic = 0x454C544F "ELTO", info = 0) */
    movl $0x454C544F, %edi
    xorq %rsi, %rsi
    call kmain_x64

2:
    cli
    hlt
    jmp 2b

.align 8
gdt32:
    .quad 0x0000000000000000
    .quad 0x00CF9A000000FFFF /* 0x08: 32-bit flat code */
    .quad 0x00CF92000000FFFF /* 0x10: 32-bit flat data */
gdt32_desc:
    .word (gdt32_desc - gdt32 - 1)
    .long gdt32

.align 8
gdt64:
    .quad 0x0000000000000000
    .quad 0x00AF9A000000FFFF /* 0x08: 64-bit kernel code (L=1, D=0) */
    .quad 0x00AF92000000FFFF /* 0x10: 64-bit kernel data */
gdt64_desc:
    .word (gdt64_desc - gdt64 - 1)
    .quad gdt64
