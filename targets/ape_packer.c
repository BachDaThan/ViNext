/*
 * ViNext v3.1 — APE-Style Universal Fat Polyglot Binary Packer (.com)
 * Pure C11, zero external compression libs (PKZIP STORE + CRC32-IEEE).
 */
#define _POSIX_C_SOURCE 200809L
#include "ape_packer.h"
#include "../security/security.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define APE_STUB_SIZE 0x400u /* 1024 B: 0x00..0x3f DOS MZ + dispatch, 0x40..0x3ff POSIX launcher */

static void put_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint16_t get_u16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t crc32_ieee(const uint8_t *data, size_t len) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        c ^= data[i];
        for (int b = 0; b < 8; b++) c = (c >> 1) ^ (0xedb88320u & (uint32_t)(-(int32_t)(c & 1u)));
    }
    return ~c;
}

static uint8_t *read_all_file(const char *path, size_t *out_len) {
    if (!path || !path[0]) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz < 0 || sz > 64 * 1024 * 1024) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1u);
    if (!buf) { fclose(f); return NULL; }
    if (sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return NULL; }
    buf[sz] = 0;
    fclose(f);
    *out_len = (size_t)sz;
    return buf;
}

int ape_verify_pe(const uint8_t *buf, size_t len, uint32_t *out_lfanew, uint16_t *out_machine) {
    if (!buf || len < 0x100) return -1;
    if (buf[0] != 'M' || buf[1] != 'Z') return -2;
    uint32_t lfa = get_u32(buf + 0x3c);
    if ((size_t)lfa + 24 + 24 > len) return -3;
    if (memcmp(buf + lfa, "PE\0\0", 4) != 0) return -4;
    uint16_t mach = get_u16(buf + lfa + 4);
    uint16_t opt_sz = get_u16(buf + lfa + 20);
    if ((size_t)lfa + 24 + opt_sz > len || opt_sz < 24) return -5;
    uint16_t magic = get_u16(buf + lfa + 24);
    if (magic != 0x020bu && magic != 0x010bu) return -6;
    if (out_lfanew) *out_lfanew = lfa;
    if (out_machine) *out_machine = mach;
    return 0;
}

/* Build either a relocated real MinGW PE32+ image (starting at file offset APE_STUB_SIZE)
 * or a minimal structurally valid PE32+ header stub (512 B + 512 B .text). */
static uint8_t *build_pe_region(const uint8_t *win_exe, size_t win_len,
                                size_t *pe_len_out, int *is_native_out) {
    *is_native_out = 0;
    uint32_t orig_lfa = 0; uint16_t mach = 0;
    if (win_exe && ape_verify_pe(win_exe, win_len, &orig_lfa, &mach) == 0 && mach == 0x8664u) {
        uint16_t nsec = get_u16(win_exe + orig_lfa + 6);
        uint16_t opt_sz = get_u16(win_exe + orig_lfa + 20);
        uint32_t orig_hdr_sz = (opt_sz >= 64) ? get_u32(win_exe + orig_lfa + 24 + 60) : 0;
        uint32_t file_align = (opt_sz >= 40) ? get_u32(win_exe + orig_lfa + 24 + 36) : 0x200u;
        uint32_t sec_align = (opt_sz >= 36) ? get_u32(win_exe + orig_lfa + 24 + 32) : 0x1000u;
        size_t pe_hdrs_bytes = 24u + (size_t)opt_sz + (size_t)nsec * 40u;
        if (file_align >= 0x200u && orig_hdr_sz >= orig_lfa + pe_hdrs_bytes && orig_hdr_sz <= win_len) {
            uint32_t new_hdr_sz = (uint32_t)(((APE_STUB_SIZE + pe_hdrs_bytes) + file_align - 1u) / file_align * file_align);
            if (new_hdr_sz < orig_hdr_sz) new_hdr_sz = orig_hdr_sz;
            if (new_hdr_sz <= sec_align) {
                uint32_t shift = new_hdr_sz - orig_hdr_sz;
                size_t total = (size_t)(new_hdr_sz - APE_STUB_SIZE) + (win_len - orig_hdr_sz);
                uint8_t *pe = (uint8_t *)calloc(1, total);
                if (pe) {
                    memcpy(pe, win_exe + orig_lfa, pe_hdrs_bytes);
                    memcpy(pe + (new_hdr_sz - APE_STUB_SIZE), win_exe + orig_hdr_sz, win_len - orig_hdr_sz);
                    put_u32(pe + 24 + 60, new_hdr_sz); /* SizeOfHeaders */
                    uint32_t sym_ptr = get_u32(pe + 8);
                    if (sym_ptr != 0) put_u32(pe + 8, sym_ptr + shift);
                    if (opt_sz >= 144) {
                        /* Clear authenticode security dir offset if present */
                        uint32_t sec_off = get_u32(pe + 24 + 112 + 4 * 8);
                        if (sec_off != 0) put_u32(pe + 24 + 112 + 4 * 8, sec_off + shift);
                    }
                    for (uint16_t i = 0; i < nsec; i++) {
                        uint8_t *sh = pe + 24 + opt_sz + (size_t)i * 40u;
                        uint32_t raw_ptr = get_u32(sh + 20);
                        uint32_t raw_sz = get_u32(sh + 16);
                        if (raw_ptr != 0 && raw_sz != 0) put_u32(sh + 20, raw_ptr + shift);
                    }
                    *pe_len_out = total;
                    *is_native_out = 1;
                    return pe;
                }
            }
        }
    }

    /* Fallback: minimal structurally valid PE32+ x86-64 CUI header stub (1024 B) */
    const size_t stub_pe_len = 0x400u; /* 0x400..0x5ff headers, 0x600..0x7ff .text */
    uint8_t *pe = (uint8_t *)calloc(1, stub_pe_len);
    if (!pe) return NULL;
    memcpy(pe, "PE\0\0", 4);
    put_u16(pe + 4, 0x8664u);   /* Machine: AMD64 */
    put_u16(pe + 6, 1u);        /* NumberOfSections */
    put_u16(pe + 20, 240u);     /* SizeOfOptionalHeader (PE32+) */
    put_u16(pe + 22, 0x0022u);  /* EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE */
    uint8_t *opt = pe + 24;
    put_u16(opt + 0, 0x020bu);  /* PE32+ magic */
    put_u32(opt + 4, 0x200u);   /* SizeOfCode */
    put_u32(opt + 16, 0x1000u); /* AddressOfEntryPoint */
    put_u32(opt + 20, 0x1000u); /* BaseOfCode */
    put_u32(opt + 24, 0x40000000u); /* ImageBase (low 32) */
    put_u32(opt + 28, 0x00000001u); /* ImageBase = 0x140000000 */
    put_u32(opt + 32, 0x1000u); /* SectionAlignment */
    put_u32(opt + 36, 0x0200u); /* FileAlignment */
    put_u16(opt + 48, 6u);      /* MajorSubsystemVersion */
    put_u32(opt + 56, 0x2000u); /* SizeOfImage */
    put_u32(opt + 60, 0x0600u); /* SizeOfHeaders */
    put_u16(opt + 68, 3u);      /* Subsystem: WINDOWS_CUI */
    put_u32(opt + 108, 16u);    /* NumberOfRvaAndSizes */
    uint8_t *sh = pe + 24 + 240;
    memcpy(sh, ".text\0\0\0", 8);
    put_u32(sh + 8, 16u);       /* VirtualSize */
    put_u32(sh + 12, 0x1000u);  /* VirtualAddress */
    put_u32(sh + 16, 0x0200u);  /* SizeOfRawData */
    put_u32(sh + 20, 0x0600u);  /* PointerToRawData */
    put_u32(sh + 36, 0x60000020u); /* CODE | EXECUTE | READ */
    /* Minimal x86-64: mov eax, 0; ret (stub only — real Windows binary needs MinGW) */
    pe[0x200] = 0x31; pe[0x201] = 0xc0; pe[0x202] = 0xc3;
    *pe_len_out = stub_pe_len;
    return pe;
}

typedef struct {
    char     name[96];
    uint8_t *data;
    size_t   len;
    uint32_t crc;
    size_t   lfh_off;
    size_t   data_off;
    int      executable;
} zip_item_t;

int ape_pack_build(const ape_spec_t *spec, const char *out_path, ape_result_t *res) {
    if (!spec || !spec->app_name || !out_path) return -1;
    if (res) memset(res, 0, sizeof(*res));

    size_t win_len = 0;
    uint8_t *win_buf = read_all_file(spec->windows_x64, &win_len);
    size_t pe_len = 0;
    int is_native_pe = 0;
    uint8_t *pe_buf = build_pe_region(win_buf, win_len, &pe_len, &is_native_pe);
    free(win_buf);
    if (!pe_buf) return -2;

    zip_item_t items[24];
    memset(items, 0, sizeof(items));
    int nitems = 0;
    int idx_lx64 = -1, idx_larm7 = -1, idx_larm64 = -1, idx_mx64 = -1, idx_marm64 = -1, idx_wasm = -1;
    int idx_cc = -1;

    struct { const char *src; const char *zdir; int exec; int *slot; } slots[] = {
        { spec->linux_x64,   "bin/linux-x86_64",  1, &idx_lx64 },
        { spec->linux_armv7, "bin/linux-armv7",   1, &idx_larm7 },
        { spec->linux_arm64, "bin/linux-aarch64", 1, &idx_larm64 },
        { spec->macos_x64,   "bin/macos-x86_64",  1, &idx_mx64 },
        { spec->macos_arm64, "bin/macos-arm64",   1, &idx_marm64 },
        { spec->wasm_mod,    "bin/wasm32",        0, &idx_wasm },
    };
    for (size_t i = 0; i < sizeof(slots) / sizeof(slots[0]); i++) {
        if (!slots[i].src || !slots[i].src[0] || nitems >= 23) continue;
        size_t dl = 0;
        uint8_t *d = read_all_file(slots[i].src, &dl);
        if (!d) continue;
        zip_item_t *it = &items[nitems];
        snprintf(it->name, sizeof(it->name), "%s/%s%s", slots[i].zdir,
                 spec->app_name, slots[i].exec ? "" : ".wasm");
        it->data = d; it->len = dl; it->crc = crc32_ieee(d, dl);
        it->executable = slots[i].exec;
        *slots[i].slot = nitems++;
    }
    int ne = spec->nextras < APE_MAX_EXTRAS ? spec->nextras : APE_MAX_EXTRAS;
    for (int i = 0; i < ne && nitems < 23; i++) {
        if (!spec->extras[i].src_path || !spec->extras[i].zip_path) continue;
        size_t dl = 0;
        uint8_t *d = read_all_file(spec->extras[i].src_path, &dl);
        if (!d) continue;
        zip_item_t *it = &items[nitems];
        snprintf(it->name, sizeof(it->name), "%s", spec->extras[i].zip_path);
        it->data = d; it->len = dl; it->crc = crc32_ieee(d, dl);
        it->executable = spec->extras[i].executable ? 1 : 0;
        if (strcmp(it->name, "bin/linux-x86_64/genesis_compiler") == 0) idx_cc = nitems;
        nitems++;
    }

    /* Add manifest.json inside ZIP (with clamped snprintf & NULL check) */
    size_t mcap = 16384;
    char *manifest = (char *)malloc(mcap);
    if (!manifest) {
        for (int i = 0; i < nitems; i++) free(items[i].data);
        free(pe_buf);
        return -5;
    }
    int w0 = snprintf(manifest, mcap,
        "{\"format\":\"vinext-ape-polyglot-v1\",\"app\":\"%s\",\"version\":\"4.0.0\","
        "\"windows_pe\":\"%s\",\"components\":[\"compiler\",\"sdf_studio\",\"vi_tts\",\"ffi\"],\"targets\":[",
        spec->app_name, is_native_pe ? "native_pe32plus_relocated" : "header_stub_only");
    size_t mp = (w0 > 0 && (size_t)w0 < mcap) ? (size_t)w0 : 0;
    int m_err = (mp == 0);
    for (int i = 0; i < nitems && !m_err; i++) {
        uint8_t h[32]; char hx[65];
        sha3_256(items[i].data, items[i].len, h);
        keccak_hex(h, 32, hx);
        int wi = snprintf(manifest + mp, mcap - mp,
            "%s{\"path\":\"%s\",\"bytes\":%zu,\"sha3_256\":\"%s\"}",
            i ? "," : "", items[i].name, items[i].len, hx);
        if (wi < 0 || (size_t)wi >= mcap - mp) { m_err = 1; break; }
        mp += (size_t)wi;
    }
    if (m_err || mp + 4u > mcap) {
        free(manifest);
        for (int i = 0; i < nitems; i++) free(items[i].data);
        free(pe_buf);
        return -5;
    }
    memcpy(manifest + mp, "]}\n", 4);
    mp += 3;
    zip_item_t *mit = &items[nitems++];
    snprintf(mit->name, sizeof(mit->name), "manifest.json");
    mit->len = mp;
    mit->data = (uint8_t *)malloc(mit->len);
    if (!mit->data) {
        free(manifest);
        for (int i = 0; i < nitems - 1; i++) free(items[i].data);
        free(pe_buf);
        return -5;
    }
    memcpy(mit->data, manifest, mit->len);
    mit->crc = crc32_ieee(mit->data, mit->len);
    mit->executable = 0;

    /* Compute exact file offsets for each ZIP entry (STORE) */
    size_t cursor = APE_STUB_SIZE + pe_len;
    for (int i = 0; i < nitems; i++) {
        size_t nl = strlen(items[i].name);
        items[i].lfh_off = cursor;
        items[i].data_off = cursor + 30u + nl;
        cursor = items[i].data_off + items[i].len;
    }
    size_t cd_off = cursor;
    size_t cd_size = 0;
    for (int i = 0; i < nitems; i++) cd_size += 46u + strlen(items[i].name);
    size_t total_sz = cd_off + cd_size + 22u;

    /* Compute short cache tag from manifest SHA3-256 */
    uint8_t mh[32]; char mhx[65];
    sha3_256((const uint8_t *)manifest, mp, mh);
    keccak_hex(mh, 32, mhx);
    free(manifest);

    /* Construct 1024-byte DOS MZ + POSIX polyglot header */
    uint8_t stub[APE_STUB_SIZE];
    memset(stub, '\n', sizeof(stub));
    const char *head = "MZqFpD='\n';eval \"$(tail -c +65 \"$0\"|head -c 960)\";exit\n";
    size_t hl = strlen(head);
    memcpy(stub, head, hl);
    for (size_t i = hl; i < 0x3c; i++) stub[i] = ' ';
    put_u32(stub + 0x3c, APE_STUB_SIZE); /* e_lfanew = 0x400 */

    char script[961];
    size_t sp = 0;
    int s_err = 0;
#define S_APP(...) do { \
        if (!s_err) { \
            size_t _rem = sizeof(script) - sp; \
            if (_rem <= 1) { s_err = 1; } \
            else { \
                int _w = snprintf(script + sp, _rem, __VA_ARGS__); \
                if (_w < 0 || (size_t)_w >= _rem) s_err = 1; \
                else sp += (size_t)_w; \
            } \
        } \
    } while (0)
    S_APP("K=\"$(uname -s)-$(uname -m)\";O=0;L=0;N=%s\n", spec->app_name);
    if (idx_cc >= 0) {
        S_APP("if [ \"$1\" = --compile ] && [ \"$K\" = Linux-x86_64 ];then shift;O=%zu;L=%zu;N=genesis_compiler;else\n",
              items[idx_cc].data_off + 1u, items[idx_cc].len);
    }
    S_APP("case \"$K\" in\n");
    if (idx_lx64 >= 0)   S_APP("Linux-x86_64) O=%zu;L=%zu;;\n", items[idx_lx64].data_off + 1u, items[idx_lx64].len);
    if (idx_larm7 >= 0)  S_APP("Linux-arm*) O=%zu;L=%zu;;\n", items[idx_larm7].data_off + 1u, items[idx_larm7].len);
    if (idx_larm64 >= 0) S_APP("Linux-aarch64) O=%zu;L=%zu;;\n", items[idx_larm64].data_off + 1u, items[idx_larm64].len);
    if (idx_mx64 >= 0)   S_APP("Darwin-x86_64) O=%zu;L=%zu;;\n", items[idx_mx64].data_off + 1u, items[idx_mx64].len);
    if (idx_marm64 >= 0) S_APP("Darwin-arm64) O=%zu;L=%zu;;\n", items[idx_marm64].data_off + 1u, items[idx_marm64].len);
    S_APP("esac\n");
    if (idx_cc >= 0) S_APP("fi\n");
    S_APP("[ \"$O\" = 0 ]&&{ echo \"vinext-ape: no payload for $K\" >&2;exit 126;}\n"
          "D=\"${TMPDIR:-/tmp}/.vnape_%.12s\";T=\"$D/$N\"\n"
          "[ -x \"$T\" ]||{ mkdir -p \"$D\"&&tail -c +\"$O\" \"$0\"|head -c \"$L\">\"$T.t\"&&chmod 700 \"$T.t\"&&mv \"$T.t\" \"$T\";}\n"
          "exec \"$T\" \"$@\"\n", mhx);
#undef S_APP
    if (s_err || sp > 960) {
        for (int i = 0; i < nitems; i++) free(items[i].data);
        free(pe_buf);
        return -3;
    }
    memcpy(stub + 0x40, script, sp);

    /* Write output file with checked fwrite */
    FILE *f = fopen(out_path, "wb");
    if (!f) {
        for (int i = 0; i < nitems; i++) free(items[i].data);
        free(pe_buf);
        return -4;
    }
    int io_err = (fwrite(stub, 1, sizeof(stub), f) != sizeof(stub)) ||
                 (fwrite(pe_buf, 1, pe_len, f) != pe_len);

    for (int i = 0; i < nitems && !io_err; i++) {
        uint8_t lfh[30];
        memset(lfh, 0, sizeof(lfh));
        size_t nl = strlen(items[i].name);
        put_u32(lfh + 0, 0x04034b50u);
        put_u16(lfh + 4, 20u);
        put_u32(lfh + 14, items[i].crc);
        put_u32(lfh + 18, (uint32_t)items[i].len);
        put_u32(lfh + 22, (uint32_t)items[i].len);
        put_u16(lfh + 26, (uint16_t)nl);
        if (fwrite(lfh, 1, sizeof(lfh), f) != sizeof(lfh) ||
            fwrite(items[i].name, 1, nl, f) != nl ||
            (items[i].len > 0 && fwrite(items[i].data, 1, items[i].len, f) != items[i].len)) {
            io_err = 1;
        }
    }
    for (int i = 0; i < nitems && !io_err; i++) {
        uint8_t cd[46];
        memset(cd, 0, sizeof(cd));
        size_t nl = strlen(items[i].name);
        put_u32(cd + 0, 0x02014b50u);
        put_u16(cd + 4, 0x0314u); /* UNIX, 2.0 */
        put_u16(cd + 6, 20u);
        put_u32(cd + 16, items[i].crc);
        put_u32(cd + 20, (uint32_t)items[i].len);
        put_u32(cd + 24, (uint32_t)items[i].len);
        put_u16(cd + 28, (uint16_t)nl);
        put_u32(cd + 38, items[i].executable ? (0100755u << 16) : (0100644u << 16));
        put_u32(cd + 42, (uint32_t)items[i].lfh_off);
        if (fwrite(cd, 1, sizeof(cd), f) != sizeof(cd) ||
            fwrite(items[i].name, 1, nl, f) != nl) {
            io_err = 1;
        }
    }
    uint8_t eocd[22];
    memset(eocd, 0, sizeof(eocd));
    put_u32(eocd + 0, 0x06054b50u);
    put_u16(eocd + 8, (uint16_t)nitems);
    put_u16(eocd + 10, (uint16_t)nitems);
    put_u32(eocd + 12, (uint32_t)cd_size);
    put_u32(eocd + 16, (uint32_t)cd_off);
    if (!io_err && fwrite(eocd, 1, sizeof(eocd), f) != sizeof(eocd)) io_err = 1;
    if (fclose(f) != 0) io_err = 1;
    if (io_err) {
        remove(out_path);
        for (int i = 0; i < nitems; i++) free(items[i].data);
        free(pe_buf);
        return -6;
    }
    chmod(out_path, 0755);

    if (res) {
        res->total_bytes = total_sz;
        res->has_native_pe = is_native_pe;
        res->has_linux_x64 = idx_lx64 >= 0;
        res->has_linux_armv7 = idx_larm7 >= 0;
        res->has_linux_arm64 = idx_larm64 >= 0;
        res->has_macos_x64 = idx_mx64 >= 0;
        res->has_macos_arm64 = idx_marm64 >= 0;
        res->has_wasm = idx_wasm >= 0;
        res->zip_entries = nitems;
    }

    for (int i = 0; i < nitems; i++) free(items[i].data);
    free(pe_buf);
    return 0;
}
