/* Linker script for ARM64 QEMU virt / Linux Image (loaded at 0x40200000 by QEMU -kernel) */
ENTRY(_start_arm64)
SECTIONS {
    . = 0x40200000;
    .text : {
        KEEP(*(.text.boot))
        *(.text*)
    }
    .rodata ALIGN(4096) : { *(.rodata*) }
    .data.rel.ro ALIGN(4096) : { *(.data.rel.ro*) }
    .got ALIGN(8) : { *(.got*) }
    .data ALIGN(4096) : { *(.data*) }
    . = ALIGN(4096);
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
