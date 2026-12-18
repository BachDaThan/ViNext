ENTRY(_start_rv64)
SECTIONS {
    . = 0x80200000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata ALIGN(4096) : { *(.rodata*) }
    .data ALIGN(4096) : { *(.data*) }
    . = ALIGN(16);
    __bss_start = .;
    .bss (NOLOAD) : { *(COMMON) *(.bss*) . = ALIGN(16); }
    __bss_end = .;
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
