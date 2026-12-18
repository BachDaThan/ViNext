/* Linker script for x86-64 El Torito flat binary loaded by BIOS at 0x0000:0x7C00 */
ENTRY(_start_eltorito)
SECTIONS {
    . = 0x7C00;
    .text : {
        *(.boot)
        *(.text*)
    }
    .rodata : {
        *(.rodata*)
    }
    .data : {
        *(.data*)
    }
    /* Keep NOLOAD .bss above 2 MiB so it never collides with BIOS EBDA at 0x9FC00 */
    . = 0x00210000;
    .bss (NOLOAD) : {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        . = ALIGN(16);
        __bss_end = .;
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
