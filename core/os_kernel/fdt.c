/*
 * ViNext-OS v8.0 — Flattened Device Tree (FDT v17) Binary Parser
 * Freestanding, zero-malloc, strict bounds checking against totalsize.
 * Used by ARM64 (x0 = DTB) and RISC-V 64 (a1 = DTB) entry points.
 */
#include "kernel.h"

#define FDT_MAGIC      0xd00dfeedU
#define FDT_BEGIN_NODE 1U
#define FDT_END_NODE   2U
#define FDT_PROP       3U
#define FDT_NOP        4U
#define FDT_END        9U

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static uint64_t be64(const uint8_t *p) {
    return ((uint64_t)be32(p) << 32) | (uint64_t)be32(p + 4);
}

static int str_contains(const char *hay, size_t hlen, const char *needle) {
    size_t nlen = kstrlen(needle);
    if (nlen == 0 || nlen > hlen) return 0;
    for (size_t i = 0; i + nlen <= hlen; i++) {
        size_t j = 0;
        while (j < nlen && hay[i + j] == needle[j]) j++;
        if (j == nlen) return 1;
    }
    return 0;
}

int kfdt_parse(const void *dtb, kfdt_info_t *out) {
    if (!out) return -1;
    kmemset(out, 0, sizeof(*out));
    if (!dtb) return -1;
    const uint8_t *b = (const uint8_t *)dtb;
    if (be32(b + 0) != FDT_MAGIC) return -2;

    uint32_t total = be32(b + 4);
    uint32_t off_struct = be32(b + 8);
    uint32_t off_strings = be32(b + 12);
    uint32_t version = be32(b + 20);
    uint32_t sz_strings = be32(b + 32);
    uint32_t sz_struct = be32(b + 36);

    if (total < 40u || total > (16u * 1024u * 1024u)) return -3;
    if (off_struct > total || sz_struct > total - off_struct) return -4;
    if (off_strings > total || sz_strings > total - off_strings) return -5;

    out->valid = 1u;
    out->total_size = total;
    out->version = version;

    uint32_t pos = off_struct;
    uint32_t end = off_struct + sz_struct;
    int in_memory = 0;
    int in_chosen = 0;
    int depth = 0;

    while (pos + 4u <= end) {
        uint32_t tok = be32(b + pos);
        pos += 4u;
        if (tok == FDT_NOP) continue;
        if (tok == FDT_END) break;
        if (tok == FDT_BEGIN_NODE) {
            uint32_t start = pos;
            while (pos < end && b[pos] != 0) pos++;
            if (pos >= end) return -6;
            const char *name = (const char *)(b + start);
            pos = (pos + 4u) & ~3u;
            depth++;
            out->node_count++;
            if (depth == 2) {
                in_memory = (kstrncmp(name, "memory", 6) == 0);
                in_chosen = (kstrcmp(name, "chosen") == 0);
            }
        } else if (tok == FDT_END_NODE) {
            if (depth == 2) { in_memory = 0; in_chosen = 0; }
            if (depth > 0) depth--;
        } else if (tok == FDT_PROP) {
            if (pos + 8u > end) return -6;
            uint32_t plen = be32(b + pos);
            uint32_t noff = be32(b + pos + 4u);
            pos += 8u;
            if (plen > end - pos || noff >= sz_strings) return -6;
            const char *pname = (const char *)(b + off_strings + noff);
            const uint8_t *pval = b + pos;
            uint32_t adv = (plen + 3u) & ~3u;
            if (adv > end - pos) return -6;
            pos += adv;

            if (in_memory && kstrcmp(pname, "reg") == 0 && out->mem_size == 0) {
                if (plen >= 16u) {
                    out->mem_base = be64(pval);
                    out->mem_size = be64(pval + 8u);
                } else if (plen >= 8u) {
                    out->mem_base = (uint64_t)be32(pval);
                    out->mem_size = (uint64_t)be32(pval + 4u);
                }
            } else if (in_chosen && kstrcmp(pname, "bootargs") == 0 && plen > 0) {
                size_t c = plen < sizeof(out->bootargs) - 1u ? plen : sizeof(out->bootargs) - 1u;
                kmemcpy(out->bootargs, pval, c);
                out->bootargs[c] = '\0';
            } else if (kstrcmp(pname, "compatible") == 0 && plen > 0) {
                if (str_contains((const char *)pval, plen, "arm,pl011")) out->has_pl011 = 1u;
                if (str_contains((const char *)pval, plen, "ns16550"))   out->has_ns16550 = 1u;
                if (str_contains((const char *)pval, plen, "virtio,mmio")) out->has_virtio_mmio = 1u;
            }
        } else {
            return -7;
        }
    }
    return 0;
}
