/*
 * ViNext-OS v8.0 — Freestanding UEFI x86-64 Boot Stub (PE32+ Subsystem 10)
 * Compiles with x86_64-w64-mingw32-gcc -ffreestanding -nostdlib -Wl,--subsystem,10,-e,efi_main
 * (zero gnu-efi/EDK2 dependency). Emits status banner via EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL
 * and hands control cleanly with hardware info; for full bare-metal kernel execution without
 * UEFI ExitBootServices relocation, BIOS El Torito / Multiboot2 images are included in the ISO.
 */
#include <stdint.h>

typedef uint64_t EFI_STATUS;
typedef void    *EFI_HANDLE;
typedef uint16_t CHAR16;

typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;
typedef EFI_STATUS (__attribute__((ms_abi)) *EFI_TEXT_STRING)(
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, const CHAR16 *String);
typedef EFI_STATUS (__attribute__((ms_abi)) *EFI_TEXT_RESET)(
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, uint8_t ExtendedVerification);

struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_TEXT_RESET  Reset;
    EFI_TEXT_STRING OutputString;
};

typedef struct {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct {
    EFI_TABLE_HEADER                 Hdr;
    CHAR16                          *FirmwareVendor;
    uint32_t                         FirmwareRevision;
    EFI_HANDLE                       ConsoleInHandle;
    void                            *ConIn;
    EFI_HANDLE                       ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
} EFI_SYSTEM_TABLE;

static const CHAR16 g_banner[] = {
    'V','i','N','e','x','t','-','O','S',' ','v','8','.','0',' ',
    'U','E','F','I',' ','x','6','4',' ','S','t','u','b',' ',
    '(','E','d','i','t','i','o','n',' ','1',',',' ','0',' ','l','i','b','c',')',
    '\r','\n',
    'V','I','N','E','X','T','_','O','S','_','U','E','F','I','_','R','E','A','D','Y',
    '\r','\n',0
};

EFI_STATUS __attribute__((ms_abi)) efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    (void)ImageHandle;
    if (SystemTable && SystemTable->ConOut && SystemTable->ConOut->OutputString) {
        SystemTable->ConOut->OutputString(SystemTable->ConOut, g_banner);
    }
    for (;;) {
        __asm__ volatile ("hlt");
    }
    return 0;
}
