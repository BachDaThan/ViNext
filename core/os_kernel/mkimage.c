/*
 * build/vinos_mkimage — Pure-C11 Zero-Dependency ViNext-OS Disk Image Builder
 *   1. iso   <out.iso> <boot_flat.bin> [NAME:path ...] -> ISO 9660 + El Torito x86-64 bootable ISO
 *   2. arm64 <out.img> [--bin full_kernel.bin]         -> ARM64 Linux Image (ARM\x64 @ 0x38)
 *
 * Requires NO xorriso, NO grub-mkrescue, NO mtools.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ISO_BLK 2048u
#define MAX_ISO_FILES 16

static void wr16le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr16be(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr16both(uint8_t *p, uint16_t v) { wr16le(p, v); wr16be(p + 2, v); }
static void wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void wr32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static void wr32both(uint8_t *p, uint32_t v) { wr32le(p, v); wr32be(p + 4, v); }
static void wr64le(uint8_t *p, uint64_t v) {
    wr32le(p, (uint32_t)(v & 0xFFFFFFFFULL));
    wr32le(p + 4, (uint32_t)(v >> 32));
}

static uint8_t *read_all(const char *path, size_t *sz_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    rewind(f);
    uint8_t *b = (uint8_t *)calloc(1, (size_t)sz + 1u);
    if (!b) { fclose(f); return NULL; }
    if (sz > 0 && fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return NULL; }
    fclose(f);
    if (sz_out) *sz_out = (size_t)sz;
    return b;
}

static size_t write_dir_rec(uint8_t *dst, const uint8_t *id, uint8_t id_len,
                            uint32_t lba, uint32_t size, uint8_t flags) {
    uint8_t rec_len = (uint8_t)(33u + id_len + ((id_len % 2u == 0u) ? 1u : 0u));
    memset(dst, 0, rec_len);
    dst[0] = rec_len;
    wr32both(dst + 2, lba);
    wr32both(dst + 10, size);
    /* Fixed reproducible timestamp: 2026-12-17 00:00:00 UTC */
    dst[18] = 126; dst[19] = 12; dst[20] = 17;
    dst[25] = flags;
    wr16both(dst + 28, 1u);
    dst[32] = id_len;
    memcpy(dst + 33, id, id_len);
    return rec_len;
}

static void pad_str_space(uint8_t *dst, size_t n, const char *s) {
    memset(dst, ' ', n);
    size_t l = strlen(s);
    if (l > n) l = n;
    memcpy(dst, s, l);
}

typedef struct {
    char     iso_name[32];
    uint8_t *data;
    size_t   size;
    uint32_t lba;
    uint32_t blocks;
} iso_file_t;

static int cmd_iso(const char *out_path, const char *boot_path, int n_extra, char **extras) {
    iso_file_t files[MAX_ISO_FILES];
    memset(files, 0, sizeof(files));
    int nf = 0;

    files[nf].data = read_all(boot_path, &files[nf].size);
    if (!files[nf].data || files[nf].size == 0) {
        fprintf(stderr, "[mkimage] cannot read boot binary: %s\n", boot_path);
        return 1;
    }
    if (files[nf].size > 65536u) {
        fprintf(stderr, "[mkimage] boot flat binary too large for safe 0x7C00 load (%zu B > 65536 B)\n",
                files[nf].size);
        free(files[nf].data);
        return 1;
    }
    snprintf(files[nf].iso_name, sizeof(files[nf].iso_name), "BOOT.BIN;1");
    nf++;

    for (int i = 0; i < n_extra && nf < MAX_ISO_FILES; i++) {
        const char *colon = strchr(extras[i], ':');
        if (!colon) continue;
        size_t nlen = (size_t)(colon - extras[i]);
        if (nlen == 0 || nlen > 24) continue;
        const char *path = colon + 1;
        size_t sz = 0;
        uint8_t *d = read_all(path, &sz);
        if (!d) continue; /* optional file absent */
        char nm[28];
        memcpy(nm, extras[i], nlen);
        nm[nlen] = '\0';
        for (size_t k = 0; k < nlen; k++) {
            if (nm[k] >= 'a' && nm[k] <= 'z') nm[k] = (char)(nm[k] - 'a' + 'A');
            else if (!((nm[k] >= 'A' && nm[k] <= 'Z') || (nm[k] >= '0' && nm[k] <= '9') || nm[k] == '.'))
                nm[k] = '_';
        }
        snprintf(files[nf].iso_name, sizeof(files[nf].iso_name), "%s;1", nm);
        files[nf].data = d;
        files[nf].size = sz;
        nf++;
    }

    const uint32_t lba_pvd  = 16u;
    const uint32_t lba_brvd = 17u;
    const uint32_t lba_term = 18u;
    const uint32_t lba_lpt  = 19u;
    const uint32_t lba_mpt  = 20u;
    const uint32_t lba_root = 21u;
    const uint32_t lba_cat  = 22u;
    uint32_t cur_lba = 23u;
    for (int i = 0; i < nf; i++) {
        files[i].lba = cur_lba;
        files[i].blocks = (uint32_t)((files[i].size + ISO_BLK - 1u) / ISO_BLK);
        if (files[i].blocks == 0u) files[i].blocks = 1u;
        cur_lba += files[i].blocks;
    }
    /* Pad image slightly (>= 64 sectors = 128 KB) for CD-ROM reader compatibility */
    uint32_t total_blocks = cur_lba < 64u ? 64u : cur_lba;
    uint8_t *iso = (uint8_t *)calloc(total_blocks, ISO_BLK);
    if (!iso) {
        for (int i = 0; i < nf; i++) free(files[i].data);
        return 1;
    }

    /* 1. Primary Volume Descriptor (LBA 16) */
    uint8_t *pvd = iso + lba_pvd * ISO_BLK;
    pvd[0] = 1; memcpy(pvd + 1, "CD001", 5); pvd[6] = 1;
    pad_str_space(pvd + 8, 32, "VINEXT_OS");
    pad_str_space(pvd + 40, 32, "VINEXT_OS_V8_X64");
    wr32both(pvd + 80, total_blocks);
    wr16both(pvd + 120, 1u);
    wr16both(pvd + 124, 1u);
    wr16both(pvd + 128, ISO_BLK);
    wr32both(pvd + 132, 10u); /* path table size */
    wr32le(pvd + 140, lba_lpt);
    wr32be(pvd + 148, lba_mpt);
    uint8_t dot_id = 0x00;
    (void)write_dir_rec(pvd + 156, &dot_id, 1, lba_root, ISO_BLK, 0x02);
    pad_str_space(pvd + 190, 128, "VINEXT_V8_GENESIS_REALITY");
    pad_str_space(pvd + 318, 128, "VINEXT");
    pad_str_space(pvd + 446, 128, "VINEXT_OS_MKIMAGE");
    pad_str_space(pvd + 574, 128, "VINEXT_OS_EDITION_1");
    pvd[881] = 1;

    /* 2. El Torito Boot Record Volume Descriptor (LBA 17) */
    uint8_t *brvd = iso + lba_brvd * ISO_BLK;
    brvd[0] = 0; memcpy(brvd + 1, "CD001", 5); brvd[6] = 1;
    memcpy(brvd + 7, "EL TORITO SPECIFICATION", 23);
    wr32le(brvd + 71, lba_cat);

    /* 3. Volume Descriptor Set Terminator (LBA 18) */
    uint8_t *term = iso + lba_term * ISO_BLK;
    term[0] = 255; memcpy(term + 1, "CD001", 5); term[6] = 1;

    /* 4. Path tables (LBA 19 LE, LBA 20 BE) */
    uint8_t *lpt = iso + lba_lpt * ISO_BLK;
    lpt[0] = 1; lpt[1] = 0; wr32le(lpt + 2, lba_root); wr16le(lpt + 6, 1); lpt[8] = 0;
    uint8_t *mpt = iso + lba_mpt * ISO_BLK;
    mpt[0] = 1; mpt[1] = 0; wr32be(mpt + 2, lba_root); wr16be(mpt + 6, 1); mpt[8] = 0;

    /* 5. Root Directory (LBA 21) */
    uint8_t *root = iso + lba_root * ISO_BLK;
    size_t rpos = 0;
    uint8_t d0 = 0x00, d1 = 0x01;
    rpos += write_dir_rec(root + rpos, &d0, 1, lba_root, ISO_BLK, 0x02);
    rpos += write_dir_rec(root + rpos, &d1, 1, lba_root, ISO_BLK, 0x02);
    for (int i = 0; i < nf; i++) {
        uint8_t nl = (uint8_t)strlen(files[i].iso_name);
        if (rpos + 34u + nl < ISO_BLK) {
            rpos += write_dir_rec(root + rpos, (const uint8_t *)files[i].iso_name,
                                  nl, files[i].lba, (uint32_t)files[i].size, 0x00);
        }
        memcpy(iso + files[i].lba * ISO_BLK, files[i].data, files[i].size);
    }

    /* 6. El Torito Boot Catalog (LBA 22) */
    uint8_t *cat = iso + lba_cat * ISO_BLK;
    /* Validation Entry (32 bytes) */
    cat[0] = 0x01; /* header id */
    cat[1] = 0x00; /* 80x86 */
    memcpy(cat + 4, "ViNext-OS v8.0", 14);
    cat[30] = 0x55;
    cat[31] = 0xAA;
    uint16_t sum = 0;
    for (int i = 0; i < 32; i += 2) {
        sum = (uint16_t)(sum + (uint16_t)(cat[i] | ((uint16_t)cat[i + 1] << 8)));
    }
    wr16le(cat + 28, (uint16_t)(0u - sum));

    /* Initial/Default Entry (32 bytes): No Emulation, load at 0x07C0:0x0000 */
    uint8_t *ent = cat + 32;
    ent[0] = 0x88; /* bootable */
    ent[1] = 0x00; /* no emulation */
    wr16le(ent + 2, 0x0000u); /* default segment 0x07C0 */
    /* Round virtual 512-byte sector count up to whole 2048-byte CD blocks */
    uint16_t vsecs = (uint16_t)(files[0].blocks * 4u);
    wr16le(ent + 6, vsecs);
    wr32le(ent + 8, files[0].lba);

    FILE *out = fopen(out_path, "wb");
    int rc = 0;
    if (!out || fwrite(iso, ISO_BLK, total_blocks, out) != total_blocks) {
        fprintf(stderr, "[mkimage] failed writing ISO: %s\n", out_path);
        rc = 1;
    }
    if (out && fclose(out) != 0) rc = 1;
    if (rc == 0) {
        printf("[mkimage] ISO9660+ElTorito %s (%u B, %d files, boot=%zu B, vsecs=%u)\n",
               out_path, total_blocks * ISO_BLK, nf, files[0].size, (unsigned)vsecs);
    }
    free(iso);
    for (int i = 0; i < nf; i++) free(files[i].data);
    return rc;
}

static int cmd_arm64(const char *out_path, const char *full_bin_path) {
    if (full_bin_path) {
        size_t sz = 0;
        uint8_t *b = read_all(full_bin_path, &sz);
        if (!b || sz < 64u) {
            fprintf(stderr, "[mkimage] invalid ARM64 kernel bin: %s\n", full_bin_path);
            free(b);
            return 1;
        }
        /* Verify ARM\x64 magic at offset 0x38 */
        if (b[0x38] != 'A' || b[0x39] != 'R' || b[0x3a] != 'M' || b[0x3b] != 0x64) {
            fprintf(stderr, "[mkimage] missing ARM\\x64 header magic in %s\n", full_bin_path);
            free(b);
            return 1;
        }
        FILE *f = fopen(out_path, "wb");
        int rc = (!f || fwrite(b, 1, sz, f) != sz) ? 1 : 0;
        if (f && fclose(f) != 0) rc = 1;
        free(b);
        if (rc == 0) printf("[mkimage] ARM64 full Linux Image %s (%zu B)\n", out_path, sz);
        return rc;
    }

    /* Minimal valid AArch64 Linux Image (PL011 UART @ 0x09000000) when aarch64-gcc is absent */
    uint8_t img[4096];
    memset(img, 0, sizeof(img));
    wr32le(img + 0x00, 0x14000010u);        /* b +0x40 */
    wr64le(img + 0x08, 0x0000000000200000ULL); /* text_offset = 2 MiB */
    wr64le(img + 0x10, sizeof(img));        /* image_size = 4096 */
    wr64le(img + 0x18, 0ULL);               /* flags: LE, 4KB */
    wr32le(img + 0x38, 0x644d5241u);        /* "ARM\x64" */
    /* AArch64 instructions printing message to PL011_DR then wfi loop */
    wr32le(img + 0x40, 0xD2A12001u);        /* movz x1, #0x0900, lsl #16 */
    wr32le(img + 0x44, 0x100000E2u);        /* adr  x2, +0x1C (0x60) */
    wr32le(img + 0x48, 0x38401440u);        /* ldrb w0, [x2], #1 */
    wr32le(img + 0x4C, 0x34000060u);        /* cbz  w0, +0x0C (0x58) */
    wr32le(img + 0x50, 0xB9000020u);        /* str  w0, [x1] */
    wr32le(img + 0x54, 0x17FFFFFDu);        /* b    -0x0C (0x48) */
    wr32le(img + 0x58, 0xD503207Fu);        /* wfi */
    wr32le(img + 0x5C, 0x17FFFFFFu);        /* b    -0x04 (0x58) */
    const char *msg = "VINEXT_OS_BOOT_READY arch=arm64 mode=minimal_stub\r\n";
    memcpy(img + 0x60, msg, strlen(msg) + 1u);

    FILE *f = fopen(out_path, "wb");
    int rc = (!f || fwrite(img, 1, sizeof(img), f) != sizeof(img)) ? 1 : 0;
    if (f && fclose(f) != 0) rc = 1;
    if (rc == 0) printf("[mkimage] ARM64 minimal boot Image %s (%zu B, no aarch64-gcc)\n", out_path, sizeof(img));
    return rc;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage:\n  vinos_mkimage iso <out.iso> <boot.bin> [NAME:path ...]\n"
                        "  vinos_mkimage arm64 <out.img> [--bin kernel.bin]\n");
        return 2;
    }
    if (strcmp(argv[1], "iso") == 0 && argc >= 4) {
        return cmd_iso(argv[2], argv[3], argc - 4, argv + 4);
    }
    if (strcmp(argv[1], "arm64") == 0) {
        const char *bin = (argc >= 5 && strcmp(argv[3], "--bin") == 0) ? argv[4] : NULL;
        return cmd_arm64(argv[2], bin);
    }
    return 2;
}
