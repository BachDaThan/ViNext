/*
 * ViNext v13.0 — VAZE file guard implementation. See file_guard.h.
 * Integer-only (0 float): entropy is Q16 fixed point, fingerprints are
 * HDC-2048 bundles; the only crypto is in-tree SHA3-256 / SLH-DSA.
 */
#include "file_guard.h"
#include "q_entropy.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static uint64_t fg_now_ns(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) == 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t fg_mix64(uint64_t x) {
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27; x *= 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static int fg_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static int fg_eq_ci(const char *a, const char *b) {
    while (*a && *b) {
        if (fg_lower((uint8_t)*a) != fg_lower((uint8_t)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

uint8_t fg_kind_from_ext(const char *ext) {
    if (!ext || !*ext) return FG_KIND_UNKNOWN;
    if (ext[0] == '.') ext++;
    if (fg_eq_ci(ext, "pdf")) return FG_KIND_PDF;
    if (fg_eq_ci(ext, "jpg") || fg_eq_ci(ext, "jpeg")) return FG_KIND_JPG;
    if (fg_eq_ci(ext, "png")) return FG_KIND_PNG;
    if (fg_eq_ci(ext, "zip") || fg_eq_ci(ext, "jar") || fg_eq_ci(ext, "apk"))
        return FG_KIND_ZIP;
    if (fg_eq_ci(ext, "exe") || fg_eq_ci(ext, "dll") || fg_eq_ci(ext, "sys"))
        return FG_KIND_PE;
    if (fg_eq_ci(ext, "elf") || fg_eq_ci(ext, "so") || fg_eq_ci(ext, "bin"))
        return FG_KIND_ELF;
    if (fg_eq_ci(ext, "dex")) return FG_KIND_DEX;
    if (fg_eq_ci(ext, "sh") || fg_eq_ci(ext, "py") || fg_eq_ci(ext, "pl") ||
        fg_eq_ci(ext, "rb") || fg_eq_ci(ext, "js") || fg_eq_ci(ext, "php"))
        return FG_KIND_SCRIPT;
    if (fg_eq_ci(ext, "md") || fg_eq_ci(ext, "markdown")) return FG_KIND_MD;
    if (fg_eq_ci(ext, "txt") || fg_eq_ci(ext, "log") || fg_eq_ci(ext, "csv"))
        return FG_KIND_TEXT;
    return FG_KIND_UNKNOWN;
}

static uint8_t fg_sniff(const uint8_t *b, size_t len) {
    if (len >= 5 && memcmp(b, "%PDF-", 5) == 0) return FG_KIND_PDF;
    if (len >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) return FG_KIND_JPG;
    if (len >= 8 && memcmp(b, "\x89PNG\r\n\x1a\n", 8) == 0) return FG_KIND_PNG;
    if (len >= 4 && memcmp(b, "PK\x03\x04", 4) == 0) return FG_KIND_ZIP;
    if (len >= 2 && b[0] == 'M' && b[1] == 'Z') return FG_KIND_PE;
    if (len >= 4 && b[0] == 0x7F && memcmp(b + 1, "ELF", 3) == 0) return FG_KIND_ELF;
    if (len >= 4 && memcmp(b, "dex\n", 4) == 0) return FG_KIND_DEX;
    if (len >= 2 && b[0] == '#' && b[1] == '!') return FG_KIND_SCRIPT;
    if (len >= 4 && memcmp(b, "<!PT", 4) != 0 && memcmp(b, "# Vi", 4) == 0) return FG_KIND_MD;
    /* text heuristic: >= 95% printable + common whitespace */
    if (len > 0) {
        size_t good = 0;
        size_t n = len < 512 ? len : 512;
        for (size_t i = 0; i < n; i++) {
            uint8_t c = b[i];
            if ((c >= 0x20 && c < 0x7F) || c == '\n' || c == '\r' || c == '\t' || c >= 0x80)
                good++;
        }
        if (good * 20 >= n * 19) {
            /* markdown hint: an ATX heading in the first lines */
            for (size_t i = 0; i + 1 < n; i++)
                if (b[i] == '#' && (i == 0 || b[i - 1] == '\n')) return FG_KIND_MD;
            return FG_KIND_TEXT;
        }
    }
    return FG_KIND_UNKNOWN;
}

/* Q16 log2 of a positive integer (counts up to 2^31), integer-only. */
static uint32_t fg_log2_q16(uint32_t x) {
    if (x == 0) return 0;
    uint32_t e = 0;
    uint32_t t = x;
    while (t > 1) { t >>= 1; e++; }
    /* y = x / 2^e in [1,2), Q16 */
    uint64_t y = ((uint64_t)x << 16) >> e;
    uint32_t frac = 0;
    for (int k = 1; k <= 16; k++) {
        y = (y * y) >> 16;                 /* [1,4) in Q16 */
        if (y >= 131072ULL) { frac |= 1u << (16 - k); y >>= 1; }
    }
    return (e << 16) | frac;
}

uint32_t fg_entropy_q16(const uint8_t *buf, size_t len) {
    if (!buf || len == 0) return 0;
    uint32_t cnt[256];
    memset(cnt, 0, sizeof(cnt));
    for (size_t i = 0; i < len; i++) cnt[buf[i]]++;
    uint32_t logn = fg_log2_q16((uint32_t)len);
    uint64_t h = 0;
    for (int i = 0; i < 256; i++) {
        uint32_t c = cnt[i];
        if (c == 0) continue;
        uint32_t logc = fg_log2_q16(c);
        uint32_t term = logn - logc;                    /* -log2(c/n), Q16 */
        h += (uint64_t)c * term / (uint32_t)len;        /* Q16 contribution */
    }
    return h > 524288ULL ? 524288u : (uint32_t)h;
}

/* ---- embedded payload search helpers ---- */

static uint32_t fg_rd32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int fg_is_pe_at(const uint8_t *b, size_t len, size_t off) {
    if (off + 64 > len) return 0;
    if (b[off] != 'M' || b[off + 1] != 'Z') return 0;
    uint32_t lfanew = fg_rd32le(b + off + 0x3C);
    if (lfanew < 64 || lfanew > 4096) return 0;
    size_t po = off + lfanew;
    if (po + 4 > len) return 0;
    return memcmp(b + po, "PE\0\0", 4) == 0;
}

static int fg_is_elf_at(const uint8_t *b, size_t len, size_t off) {
    if (off + 16 > len) return 0;
    if (b[off] != 0x7F || memcmp(b + off + 1, "ELF", 3) != 0) return 0;
    uint8_t cls = b[off + 4], data = b[off + 5];
    return (cls == 1 || cls == 2) && (data == 1 || data == 2);
}

static int fg_is_dex_at(const uint8_t *b, size_t len, size_t off) {
    if (off + 8 > len) return 0;
    if (memcmp(b + off, "dex\n", 4) != 0) return 0;
    for (int i = 0; i < 3; i++)
        if (b[off + 4 + i] < '0' || b[off + 4 + i] > '9') return 0;
    return b[off + 7] == 0;
}

static int fg_is_script_at(const uint8_t *b, size_t len, size_t off) {
    if (off + 2 <= len && b[off] == '#' && b[off + 1] == '!') return 1;
    if (off + 8 <= len && memcmp(b + off, "<?php", 5) == 0) return 1;
    if (off + 8 <= len && memcmp(b + off, "<script", 7) == 0) return 1;
    return 0;
}

/* ---- MalHDC fingerprint ---- */

void fg_fingerprint(const uint8_t *buf, size_t len, hs_hv_t *out) {
    uint16_t cnt[HS_HDC_BITS];
    hs_hv_t first;
    memset(cnt, 0, sizeof(cnt));
    memset(out, 0, sizeof(*out));
    memset(&first, 0, sizeof(first));
    if (!buf || len == 0) return;
    for (uint32_t s = 0; s < FG_MALHDC_SAMPLES; s++) {
        size_t off = (size_t)(((uint64_t)s * (uint64_t)len) / FG_MALHDC_SAMPLES);
        size_t chunk = len - off;
        if (chunk > 16) chunk = 16;
        uint64_t h = 1469598103934665603ULL ^ (uint64_t)(s + 1) * 0x9e3779b97f4a7c15ULL;
        for (size_t i = 0; i < chunk; i++) {
            h ^= (uint64_t)buf[off + i] + 0x100ULL * (uint64_t)(i + 1);
            h *= 1099511628211ULL;
        }
        if (s == 0 && chunk == 0) h ^= (uint64_t)buf[0];
        uint64_t st = fg_mix64(h) | 1ULL;
        uint32_t shift = (s * 97u) & (HS_HDC_BITS - 1u);
        for (uint32_t w = 0; w < HS_HDC_WORDS; w++) {
            st += 0x9e3779b97f4a7c15ULL;
            uint64_t word = fg_mix64(st);
            if (s == 0) first.w[w] = word;
            uint32_t base = w * 64u;
            uint64_t x = word;
            while (x) {
                uint32_t bit = (uint32_t)__builtin_ctzll(x);
                cnt[(base + bit + shift) & (HS_HDC_BITS - 1u)]++;
                x &= x - 1;
            }
        }
    }
    for (uint32_t w = 0; w < HS_HDC_WORDS; w++) {
        uint64_t word = 0;
        for (uint32_t b = 0; b < 64u; b++) {
            uint32_t idx = w * 64u + b;
            uint16_t c = cnt[idx];
            int bit;
            if (c * 2u > FG_MALHDC_SAMPLES) bit = 1;
            else if (c * 2u < FG_MALHDC_SAMPLES) bit = 0;
            else bit = (int)((first.w[w] >> b) & 1ULL);
            if (bit) word |= 1ULL << b;
        }
        out->w[w] = word;
    }
}

/* Canonical known-bad templates (minimal valid headers). */
static const uint8_t FG_TPL_PE[32] = {
    'M','Z',0x90,0x00, 0,0,0,0, 0,0,0,0, 0,0,0,0,
    0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
};
static const uint8_t FG_TPL_ELF[32] = {
    0x7F,'E','L','F',2,1,1,0, 0,0,0,0, 0,0,0,0,
    2,0,0x3E,0, 1,0,0,0, 0,0,0,0, 0,0,0,0
};
static const uint8_t FG_TPL_DEX[32] = {
    'd','e','x','\n','0','3','5',0, 0,0,0,0, 0,0,0,0,
    0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
};
static const uint8_t FG_TPL_SH[32] = {
    '#','!','/','b','i','n','/','s','h','\n','e','c','h','o',' ','x',
    '\n',0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
};

int32_t fg_nearest_known(const hs_hv_t *fp, uint32_t *ham_out) {
    static const uint8_t *const tpl[4] = {FG_TPL_PE, FG_TPL_ELF, FG_TPL_DEX, FG_TPL_SH};
    static hs_hv_t known[4];
    static int built = 0;
    if (!built) {
        for (int i = 0; i < 4; i++) fg_fingerprint(tpl[i], 32, &known[i]);
        built = 1;
    }
    uint32_t best = UINT32_MAX;
    int32_t bi = -1;
    for (int i = 0; i < 4; i++) {
        uint32_t h = hs_hdc_hamming(fp, &known[i]);
        if (h < best) { best = h; bi = i; }
    }
    if (ham_out) *ham_out = best;
    return best <= FG_KNOWN_HAM_MAX ? bi : -1;
}

/* CAPA-style rule prefixes: matched rules add risk weight (percent). */
static const int32_t FG_RULE_RISK[10] = {
    70, /* 1 embedded PE                 */
    70, /* 2 embedded ELF                */
    60, /* 3 embedded DEX                */
    55, /* 4 script inside binary doc    */
    65, /* 5 polyglot                    */
    50, /* 6 extension/magic mismatch    */
    35, /* 7 high-entropy block          */
    40, /* 8 appended ZIP archive        */
    30, /* 9 shebang script              */
    45  /* 10 active script tag/php      */
};

int fg_scan(const uint8_t *buf, size_t len, const char *ext_hint,
            fg_report_t *rep) {
    if (!buf || !rep) return FG_E_ARG;
    uint64_t t0 = fg_now_ns();
    memset(rep, 0, sizeof(*rep));
    rep->first_pe_off = rep->first_elf_off = rep->first_dex_off =
        rep->first_script_off = -1;
    rep->nearest_known = -1;
    rep->kind_sniff = fg_sniff(buf, len);
    rep->kind_ext = fg_kind_from_ext(ext_hint);
    sha3_256(buf, len, rep->digest);

    /* embedded payload sweep (byte-wise; scanner-sized inputs) */
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == 'M' && fg_is_pe_at(buf, len, i)) {
            if (rep->n_pe == 0) rep->first_pe_off = (int64_t)i;
            rep->n_pe++;
        } else if (buf[i] == 0x7F && fg_is_elf_at(buf, len, i)) {
            if (rep->n_elf == 0) rep->first_elf_off = (int64_t)i;
            rep->n_elf++;
        } else if (buf[i] == 'd' && fg_is_dex_at(buf, len, i)) {
            if (rep->n_dex == 0) rep->first_dex_off = (int64_t)i;
            rep->n_dex++;
        }
        if ((buf[i] == '#' || buf[i] == '<') && fg_is_script_at(buf, len, i)) {
            if (rep->n_script == 0) rep->first_script_off = (int64_t)i;
            rep->n_script++;
        }
        if (i + 4 <= len && memcmp(buf + i, "PK\x05\x06", 4) == 0)
            rep->flags |= FG_F_APPENDED_ZIP;
    }

    /* embedded = not at offset 0 (offset 0 is the file's own format) */
    int emb_pe = rep->n_pe > 0 && rep->first_pe_off > 0;
    int emb_elf = rep->n_elf > 0 && rep->first_elf_off > 0;
    int emb_dex = rep->n_dex > 0 && rep->first_dex_off > 0;
    int emb_script = rep->n_script > 0 && rep->first_script_off > 0;
    if (emb_pe) rep->flags |= FG_F_EMBED_PE;
    if (emb_elf) rep->flags |= FG_F_EMBED_ELF;
    if (emb_dex) rep->flags |= FG_F_EMBED_DEX;
    if (emb_script) rep->flags |= FG_F_EMBED_SCRIPT;

    int doc_like = rep->kind_sniff == FG_KIND_PDF || rep->kind_sniff == FG_KIND_JPG ||
                   rep->kind_sniff == FG_KIND_PNG || rep->kind_sniff == FG_KIND_MD ||
                   rep->kind_sniff == FG_KIND_TEXT || rep->kind_sniff == FG_KIND_UNKNOWN;
    if (rep->kind_ext != FG_KIND_UNKNOWN && rep->kind_sniff != FG_KIND_UNKNOWN &&
        rep->kind_ext != rep->kind_sniff)
        rep->flags |= FG_F_EXT_MISMATCH;
    if ((emb_pe || emb_elf || emb_dex) && doc_like) rep->flags |= FG_F_POLYGLOT;
    if (emb_script && rep->kind_sniff != FG_KIND_SCRIPT) rep->flags |= FG_F_POLYGLOT;

    /* sliding entropy */
    uint64_t sum = 0;
    uint32_t mx = 0, blocks = 0, hi = 0;
    if (len > 0) {
        size_t nblk_off = 0;
        for (;;) {
            size_t bl = len - nblk_off;
            if (bl > FG_ENTROPY_BLOCK) bl = FG_ENTROPY_BLOCK;
            uint32_t h = fg_entropy_q16(buf + nblk_off, bl);
            if (h > mx) mx = h;
            if (h >= FG_ENTROPY_HI_Q16) hi++;
            sum += h;
            blocks++;
            if (nblk_off + FG_ENTROPY_STEP >= len || bl < FG_ENTROPY_BLOCK) break;
            nblk_off += FG_ENTROPY_STEP;
        }
    }
    rep->entropy_blocks = blocks;
    rep->entropy_hi_blocks = hi;
    rep->entropy_max_q16 = mx;
    rep->entropy_mean_q16 = blocks ? (uint32_t)(sum / blocks) : 0;
    if (hi > 0) rep->flags |= FG_F_HIGH_ENTROPY;

    /* fingerprint + known-family match */
    fg_fingerprint(buf, len, &rep->malhdc);
    rep->nearest_known = fg_nearest_known(&rep->malhdc, &rep->nearest_ham);
    if (rep->nearest_known >= 0) rep->flags |= FG_F_KNOWN_MATCH;

    /* CAPA-style rules -> risk */
    uint32_t rm = 0;
    if (emb_pe) rm |= 1u << 0;
    if (emb_elf) rm |= 1u << 1;
    if (emb_dex) rm |= 1u << 2;
    if (emb_script && rep->kind_sniff != FG_KIND_SCRIPT) rm |= 1u << 3;
    if (rep->flags & FG_F_POLYGLOT) rm |= 1u << 4;
    if (rep->flags & FG_F_EXT_MISMATCH) rm |= 1u << 5;
    if (rep->flags & FG_F_HIGH_ENTROPY) rm |= 1u << 6;
    if (rep->flags & FG_F_APPENDED_ZIP) rm |= 1u << 7;
    if (rep->kind_sniff == FG_KIND_SCRIPT) rm |= 1u << 8;
    if (emb_script) rm |= 1u << 9;
    rep->rule_mask = rm;
    int32_t risk = 0;
    uint32_t matched = 0;
    for (int i = 0; i < 10; i++) {
        if (rm & (1u << i)) {
            if (FG_RULE_RISK[i] > risk) risk = FG_RULE_RISK[i];
            matched++;
        }
    }
    if (matched > 1) risk += (int32_t)(matched - 1) * 5;
    if (risk > 100) risk = 100;
    /* a lone valid-format executable with matching extension is normal */
    rep->risk_pct = risk;
    rep->risk_q15 = risk * 32767 / 100;
    rep->verdict = risk >= 65 ? FG_MALICIOUS : (risk >= 35 ? FG_SUSPICIOUS : FG_CLEAN);
    uint64_t t1 = fg_now_ns();
    rep->elapsed_ns = (t1 >= t0) ? (t1 - t0) : 0;
    return FG_OK;
}

static const char *fg_kind_name(uint8_t k, int lang) {
    static const char *const en[11] = {"UNKNOWN","PDF","JPG","PNG","ZIP","PE",
                                      "ELF","DEX","SCRIPT","TEXT","MD"};
    static const char *const vi[11] = {"KHONG_RO","PDF","JPG","PNG","ZIP","PE",
                                       "ELF","DEX","SCRIPT","VAN_BAN","MD"};
    return lang ? en[k] : vi[k];
}

int fg_explain(const fg_report_t *rep, int lang, char *out, size_t cap) {
    if (!rep || !out || cap == 0) return 0;
    int off = 0;
    char dig[65];
    static const char hexd[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        dig[2 * i] = hexd[rep->digest[i] >> 4];
        dig[2 * i + 1] = hexd[rep->digest[i] & 15];
    }
    dig[64] = '\0';
    if (lang) {
        off += snprintf(out + off, cap - (size_t)off,
            "VAZE scan report\n"
            "  sniffed=%s extension=%s verdict=%s risk=%d%% (Q15 %d)\n"
            "  embedded: PE=%u ELF=%u DEX=%u script=%u\n"
            "  entropy: max=%u.%02u mean=%u.%02u bits/byte over %u blocks (%u high)\n"
            "  MalHDC nearest-known=%d hamming=%u\n"
            "  rules matched(bitmask)=0x%x sha3=%s\n"
            "  elapsed=%llu ns\n",
            fg_kind_name(rep->kind_sniff, 1), fg_kind_name(rep->kind_ext, 1),
            rep->verdict == 2 ? "MALICIOUS" : rep->verdict == 1 ? "SUSPICIOUS" : "CLEAN",
            (int)rep->risk_pct, (int)rep->risk_q15,
            rep->n_pe, rep->n_elf, rep->n_dex, rep->n_script,
            rep->entropy_max_q16 >> 16, ((rep->entropy_max_q16 & 0xFFFFu) * 100u) >> 16,
            rep->entropy_mean_q16 >> 16, ((rep->entropy_mean_q16 & 0xFFFFu) * 100u) >> 16,
            rep->entropy_blocks, rep->entropy_hi_blocks,
            (int)rep->nearest_known, rep->nearest_ham,
            rep->rule_mask, dig,
            (unsigned long long)rep->elapsed_ns);
    } else {
        off += snprintf(out + off, cap - (size_t)off,
            "Báo cáo quét VAZE\n"
            "  dinh-dang-that=%s theo-duoi=%s ket-luan=%s rui-ro=%d%% (Q15 %d)\n"
            "  nhung-nhip: PE=%u ELF=%u DEX=%u script=%u\n"
            "  entropy: max=%u.%02u mean=%u.%02u bit/byte tren %u khoi (%u khoi cao)\n"
            "  MalHDC gan-nhat=%d khoang-cach=%u\n"
            "  luat-khop(bitmask)=0x%x sha3=%s\n"
            "  thoi-gian=%llu ns\n",
            fg_kind_name(rep->kind_sniff, 0), fg_kind_name(rep->kind_ext, 0),
            rep->verdict == 2 ? "DOC_HAI" : rep->verdict == 1 ? "NGHI_NGO" : "SACH",
            (int)rep->risk_pct, (int)rep->risk_q15,
            rep->n_pe, rep->n_elf, rep->n_dex, rep->n_script,
            rep->entropy_max_q16 >> 16, ((rep->entropy_max_q16 & 0xFFFFu) * 100u) >> 16,
            rep->entropy_mean_q16 >> 16, ((rep->entropy_mean_q16 & 0xFFFFu) * 100u) >> 16,
            rep->entropy_blocks, rep->entropy_hi_blocks,
            (int)rep->nearest_known, rep->nearest_ham,
            rep->rule_mask, dig,
            (unsigned long long)rep->elapsed_ns);
    }
    if (off < 0) return 0;
    if ((size_t)off >= cap) off = (int)cap - 1;
    out[off] = '\0';
    return off;
}

int fg_verify_sidecar(const uint8_t pk32[32], const uint8_t *sig,
                      const uint8_t *buf, size_t len) {
    if (!pk32 || !sig || !buf) return 0;
    slh_pk_t pk;
    memcpy(pk.raw, pk32, 32);
    slh_sig_t s;
    memcpy(s.raw, sig, SLH_SIG_BYTES);
    return slh_verify(&pk, buf, len, &s) == 1 ? 1 : 0;
}

int fg_receipt_sign(const fg_report_t *rep, const uint8_t seed48[48],
                    uint8_t receipt_ser[84], uint8_t pk_out[32],
                    uint8_t *sig_out) {
    if (!rep || !seed48 || !receipt_ser || !pk_out || !sig_out) return FG_E_ARG;
    slh_pk_t pk; slh_sk_t sk;
    qe_receipt_keygen(seed48, &pk, &sk);
    memcpy(pk_out, pk.raw, 32);
    qe_receipt_t r;
    memset(&r, 0, sizeof(r));
    memcpy(r.magic, QE_RECEIPT_MAGIC, 4);
    r.seq = rep->entropy_blocks;
    r.sides = (uint32_t)rep->risk_pct;
    r.result = rep->verdict;
    memcpy(r.chain_tip, rep->digest, 32);
    memcpy(r.entropy_digest, rep->malhdc.w, 32);
    slh_sig_t sig;
    int rc = qe_receipt_sign(&sk, &r, &sig);
    memset(&sk, 0, sizeof(sk));
    if (rc != 0) return FG_E_ARG;
    qe_receipt_serialize(&r, receipt_ser, 84);
    memcpy(sig_out, sig.raw, SLH_SIG_BYTES);
    return FG_OK;
}
