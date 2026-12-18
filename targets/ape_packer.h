/*
 * ViNext v3.1 — APE-Style Universal Fat Polyglot Binary Packer (.com)
 * Emits a single file that is simultaneously:
 *   1. Valid Windows DOS MZ + PE32+ executable (e_lfanew = 0x400; relocates a
 *      real MinGW PE32+ .exe when supplied, or emits a minimal PE32+ header stub).
 *   2. Valid POSIX executable shell polyglot (works under sh, bash, and direct
 *      ./app.com on Linux/macOS/BSD/WSL with zero runtime dependencies — extracts
 *      the exact architecture payload using tail/head offsets and execs it).
 *   3. Valid PKZIP (STORE, CRC32-IEEE) archive inspectable with unzip / zipfile.
 */
#ifndef VINEXT_APE_PACKER_H
#define VINEXT_APE_PACKER_H

#include <stddef.h>
#include <stdint.h>

#define APE_MAX_EXTRAS 16

typedef struct {
    const char *src_path;
    const char *zip_path;
    int         executable;
} ape_extra_t;

typedef struct {
    const char *app_name;
    const char *linux_x64;
    const char *linux_armv7;
    const char *linux_arm64;
    const char *macos_x64;
    const char *macos_arm64;
    const char *windows_x64; /* Optional real PE32+ .exe; relocated into offset 0x400 */
    const char *wasm_mod;    /* Optional portable WebAssembly 1.0 module */
    ape_extra_t extras[APE_MAX_EXTRAS];
    int         nextras;
} ape_spec_t;

typedef struct {
    size_t total_bytes;
    int    has_native_pe;    /* 1 if real MinGW/MSVC PE32+ was embedded & relocated */
    int    has_linux_x64;
    int    has_linux_armv7;
    int    has_linux_arm64;
    int    has_macos_x64;
    int    has_macos_arm64;
    int    has_wasm;
    int    zip_entries;
} ape_result_t;

/* Build APE polyglot .com binary (chmod 0755 on POSIX). Returns 0 on success. */
int ape_pack_build(const ape_spec_t *spec, const char *out_path, ape_result_t *res);

/* Verify MZ + PE32+ header structure of a built .com or .exe. Returns 0 if valid. */
int ape_verify_pe(const uint8_t *buf, size_t len, uint32_t *out_lfanew, uint16_t *out_machine);

#endif
