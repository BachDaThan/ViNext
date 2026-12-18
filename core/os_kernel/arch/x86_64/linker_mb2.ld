/* Linker script for x86-64 Multiboot2 + Multiboot1 ELF64 kernel loaded at 1 MiB */
ENTRY(_start_mb2)
SECTIONS {
    . = 0x00100000;
    .text ALIGN(4096) : {
        KEEP(*(.multiboot))
        *(.text.boot)
        *(.text*)
    }
    .rodata ALIGN(4096) : {
        *(.rodata*)
    }
    .data ALIGN(4096) : {
        *(.data*)
    }
    .bss ALIGN(4096) (NOLOAD) : {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        __bss_end = .;
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
