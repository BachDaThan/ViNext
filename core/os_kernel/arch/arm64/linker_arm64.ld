/* Linker script for ARM64 QEMU virt / Linux Image (loaded at 0x40200000 by QEMU -kernel) */
ENTRY(_start_arm64)
SECTIONS {
    . = 0x40200000;
    .text : {
        KEEP(*(.text.boot))
        *(.text*)
    }
    .rodata ALIGN(4096) : { *(.rodata*) }
    .data ALIGN(4096) : { *(.data*) }
    . = ALIGN(16);
    __bss_start = .;
    .bss (NOLOAD) : {
        *(COMMON)
        *(.bss*)
        . = ALIGN(16);
    }
    __bss_end = .;
    __image_end = .;
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
