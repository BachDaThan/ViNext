/*
 * ViNext-OS v8.0 — x86-64 Multiboot2 + Multiboot1 Dual-Header ELF Entry
 * Bootable by GRUB2 (`multiboot2 /boot/kernel.elf`) and compliant bootloaders.
 */
.section .multiboot, "a"
.align 8
mb2_hdr_start:
    .long 0xE85250D6                          /* Multiboot2 magic */
    .long 0                                   /* architecture: i386 protected mode */
    .long (mb2_hdr_end - mb2_hdr_start)       /* header length */
    .long -(0xE85250D6 + 0 + (mb2_hdr_end - mb2_hdr_start))
    /* End tag */
    .word 0
    .word 0
    .long 8
mb2_hdr_end:

.align 4
    .long 0x1BADB002                          /* Multiboot1 magic */
    .long 0x00000000                          /* flags */
    .long -(0x1BADB002 + 0x00000000)

.section .text.boot, "ax"
.code32
.global _start_mb2
_start_mb2:
    cli
    movl %eax, mb_saved_magic                 /* Multiboot2: 0x36d76289, MB1: 0x2badb002 */
    movl $mb_stack_top, %esp

    /* Clear 12 KiB page tables */
    movl $mb_pml4, %edi
    xorl %eax, %eax
    movl $(12288 / 4), %ecx
    rep stosl

    movl $mb_pdpt, %eax
    orl  $0x3, %eax
    movl %eax, mb_pml4

    movl $mb_pd, %eax
    orl  $0x3, %eax
    movl %eax, mb_pdpt

    movl $mb_pd, %edi
    movl $0x00000083, %eax
    movl $512, %ecx
1:
    movl %eax, (%edi)
    movl $0, 4(%edi)
    addl $0x00200000, %eax
    addl $8, %edi
    loop 1b

    movl %cr4, %eax
    orl  $(1 << 5), %eax
    movl %eax, %cr4
    movl $mb_pml4, %eax
    movl %eax, %cr3

    movl $0xC0000080, %ecx
    rdmsr
    orl  $((1 << 8) | (1 << 11)), %eax
    wrmsr

    movl %cr0, %eax
    orl  $(1 << 31), %eax
    movl %eax, %cr0

    lgdt mb_gdt64_desc
    ljmp $0x08, $mb_lm64

.code64
mb_lm64:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movq $mb_stack_top, %rsp
    andq $-16, %rsp

    movl mb_saved_magic(%rip), %edi
    xorq %rsi, %rsi
    call kmain_x64
2:
    cli
    hlt
    jmp 2b

.section .rodata
.align 8
mb_gdt64:
    .quad 0x0000000000000000
    .quad 0x00AF9A000000FFFF
    .quad 0x00AF92000000FFFF
mb_gdt64_desc:
    .word (mb_gdt64_desc - mb_gdt64 - 1)
    .quad mb_gdt64

.section .data
mb_saved_magic:
    .long 0

.section .bss
.align 4096
mb_pml4: .skip 4096
mb_pdpt: .skip 4096
mb_pd:   .skip 4096
.align 16
mb_stack: .skip 16384
mb_stack_top:
