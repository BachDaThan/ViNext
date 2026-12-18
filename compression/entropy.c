#include "compression.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* 32-bit byte-aligned rANS (scale_bits = 12, M = 4096) */
#define PROB_BITS 12u
#define PROB_SCALE (1u << PROB_BITS)
#define RANS_L (1u << 23)

static void put_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void normalize_freqs(const uint32_t raw[256], size_t total, uint16_t freq[256]) {
    memset(freq, 0, 256 * sizeof(uint16_t));
    if (total == 0) return;
    uint32_t sum = 0;
    int max_sym = 0;
    uint32_t max_raw = 0;
    for (int i = 0; i < 256; i++) {
        if (raw[i] > 0) {
            uint32_t f = (uint32_t)(((uint64_t)raw[i] * PROB_SCALE) / total);
            if (f == 0) f = 1;
            freq[i] = (uint16_t)f;
            sum += f;
            if (raw[i] > max_raw) { max_raw = raw[i]; max_sym = i; }
        }
    }
    while (sum < PROB_SCALE) { freq[max_sym]++; sum++; }
    while (sum > PROB_SCALE) {
        int best = -1; uint16_t bv = 1;
        for (int i = 0; i < 256; i++) {
            if (freq[i] > bv) { bv = freq[i]; best = i; }
        }
        if (best < 0) break;
        freq[best]--; sum--;
    }
}

size_t rans_compress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap) {
    if (out_cap < 5) return 0;
    if (in_len == 0) { out[0] = 0; put_u32(out + 1, 0); return 5; }
    uint32_t raw[256] = {0};
    for (size_t i = 0; i < in_len; i++) raw[in[i]]++;
    uint16_t freq[256], cum[256];
    normalize_freqs(raw, in_len, freq);
    uint16_t c = 0;
    int nsym = 0;
    for (int i = 0; i < 256; i++) { cum[i] = c; c = (uint16_t)(c + freq[i]); if (freq[i]) nsym++; }

    size_t hdr = 1 + 4 + 2 + (size_t)nsym * 3;
    size_t tmp_cap = in_len * 2 + 64;
    uint8_t *tmp = (uint8_t *)malloc(tmp_cap);
    if (!tmp) return 0;
    size_t ptr = tmp_cap;
    uint32_t state = RANS_L;
    for (size_t i = in_len; i-- > 0; ) {
        uint8_t s = in[i];
        uint32_t f = freq[s], start = cum[s];
        uint32_t x_max = ((RANS_L >> PROB_BITS) << 8) * f;
        while (state >= x_max) {
            if (ptr == 0) { free(tmp); goto raw_fallback; }
            tmp[--ptr] = (uint8_t)(state & 0xffu);
            state >>= 8;
        }
        state = ((state / f) << PROB_BITS) + (state % f) + start;
    }
    size_t body = tmp_cap - ptr + 4;
    if (hdr + body <= 5 + in_len && hdr + body <= out_cap) {
        out[0] = 1; /* rANS mode */
        put_u32(out + 1, (uint32_t)in_len);
        out[5] = (uint8_t)(nsym & 0xff); out[6] = (uint8_t)(nsym >> 8);
        size_t pos = 7;
        for (int i = 0; i < 256; i++) {
            if (freq[i]) {
                out[pos++] = (uint8_t)i;
                out[pos++] = (uint8_t)(freq[i] & 0xff);
                out[pos++] = (uint8_t)(freq[i] >> 8);
            }
        }
        put_u32(out + pos, state); pos += 4;
        memcpy(out + pos, tmp + ptr, tmp_cap - ptr);
        pos += tmp_cap - ptr;
        free(tmp);
        return pos;
    }
    free(tmp);
raw_fallback:
    if (5 + in_len > out_cap) return 0;
    out[0] = 0; /* raw stored mode (incompressible data) */
    put_u32(out + 1, (uint32_t)in_len);
    memcpy(out + 5, in, in_len);
    return 5 + in_len;
}

size_t rans_decompress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap) {
    if (in_len < 5) return 0;
    uint8_t mode = in[0];
    uint32_t orig_len = get_u32(in + 1);
    if (orig_len > out_cap) return 0;
    if (mode == 0) {
        if (5 + orig_len > in_len) return 0;
        memcpy(out, in + 5, orig_len);
        return orig_len;
    }
    if (in_len < 7) return 0;
    int nsym = in[5] | (in[6] << 8);
    size_t pos = 7;
    if (pos + (size_t)nsym * 3 + 4 > in_len) return 0;
    uint16_t freq[256] = {0}, cum[256] = {0};
    for (int i = 0; i < nsym; i++) {
        uint8_t s = in[pos++];
        uint16_t f = (uint16_t)(in[pos] | (in[pos + 1] << 8)); pos += 2;
        freq[s] = f;
    }
    uint8_t lut[PROB_SCALE];
    uint16_t c = 0;
    for (int i = 0; i < 256; i++) {
        cum[i] = c;
        for (uint16_t k = 0; k < freq[i] && c < PROB_SCALE; k++) lut[c++] = (uint8_t)i;
    }
    if (c != PROB_SCALE) return 0;
    uint32_t state = get_u32(in + pos); pos += 4;
    for (uint32_t i = 0; i < orig_len; i++) {
        uint32_t slot = state & (PROB_SCALE - 1);
        uint8_t s = lut[slot];
        out[i] = s;
        state = freq[s] * (state >> PROB_BITS) + slot - cum[s];
        while (state < RANS_L && pos < in_len) {
            state = (state << 8) | in[pos++];
        }
    }
    return orig_len;
}

/* Simple byte-framed LZ77: flag bit 0 = literal byte, flag bit 1 = (dist_lo, dist_hi:4|len-3:4) */
size_t lz77_compress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap) {
    if (out_cap < 4) return 0;
    put_u32(out, (uint32_t)in_len);
    size_t op = 4, ip = 0;
    while (ip < in_len) {
        if (op >= out_cap) return 0;
        size_t flag_pos = op++;
        uint8_t flags = 0;
        for (int bit = 0; bit < 8 && ip < in_len; bit++) {
            size_t win_start = (ip > 4095) ? ip - 4095 : 0;
            size_t best_len = 0, best_dist = 0;
            size_t max_len = (in_len - ip < 18) ? (in_len - ip) : 18;
            for (size_t j = win_start; j < ip; j++) {
                size_t l = 0;
                while (l < max_len && in[j + l] == in[ip + l]) l++;
                if (l > best_len) { best_len = l; best_dist = ip - j; if (l == 18) break; }
            }
            if (best_len >= 3) {
                if (op + 2 > out_cap) return 0;
                flags |= (uint8_t)(1u << bit);
                uint16_t tok = (uint16_t)(((best_dist - 1) & 0xfffu) | (((best_len - 3) & 0xfu) << 12));
                out[op++] = (uint8_t)(tok & 0xffu);
                out[op++] = (uint8_t)(tok >> 8);
                ip += best_len;
            } else {
                if (op + 1 > out_cap) return 0;
                out[op++] = in[ip++];
            }
        }
        out[flag_pos] = flags;
    }
    return op;
}

size_t lz77_decompress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap) {
    if (in_len < 4) return 0;
    uint32_t orig = get_u32(in);
    if (orig > out_cap) return 0;
    size_t ip = 4, op = 0;
    while (op < orig && ip < in_len) {
        uint8_t flags = in[ip++];
        for (int bit = 0; bit < 8 && op < orig; bit++) {
            if (flags & (1u << bit)) {
                if (ip + 2 > in_len) return 0;
                uint16_t tok = (uint16_t)(in[ip] | (in[ip + 1] << 8)); ip += 2;
                size_t dist = (tok & 0xfffu) + 1;
                size_t len = (tok >> 12) + 3;
                if (dist > op || op + len > orig) return 0;
                for (size_t k = 0; k < len; k++) out[op + k] = out[op - dist + k];
                op += len;
            } else {
                if (ip >= in_len) return 0;
                out[op++] = in[ip++];
            }
        }
    }
    return (op == orig) ? op : 0;
}

/* ViNext v6.0: Adaptive lossless codec picking smallest of RAW(0), LZ77(1), rANS(2), LZ77+rANS(3) */
size_t lz77_rans_compress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap, uint8_t *mode_out) {
    if (!out || out_cap < 1 || (!in && in_len > 0)) return 0;
    size_t work_cap = in_len + (in_len / 4u) + 1024u;
    uint8_t *t_lz = (uint8_t *)malloc(work_cap);
    uint8_t *t_ra = (uint8_t *)malloc(work_cap);
    uint8_t *t_lr = (uint8_t *)malloc(work_cap);
    size_t best_len = in_len + 1u;
    uint8_t best_mode = 0u;
    const uint8_t *best_src = in;

    size_t l_lz = t_lz ? lz77_compress(in, in_len, t_lz, work_cap) : 0;
    if (l_lz > 0 && l_lz + 1u < best_len) {
        best_len = l_lz + 1u; best_mode = 1u; best_src = t_lz;
    }
    size_t l_ra = t_ra ? rans_compress(in, in_len, t_ra, work_cap) : 0;
    if (l_ra > 0 && l_ra + 1u < best_len) {
        best_len = l_ra + 1u; best_mode = 2u; best_src = t_ra;
    }
    if (l_lz > 0 && t_lr) {
        size_t l_lr = rans_compress(t_lz, l_lz, t_lr, work_cap);
        if (l_lr > 0 && l_lr + 1u < best_len) {
            best_len = l_lr + 1u; best_mode = 3u; best_src = t_lr;
        }
    }

    size_t ret = 0;
    if (best_len <= out_cap) {
        out[0] = best_mode;
        if (best_len > 1u && best_src) memcpy(out + 1, best_src, best_len - 1u);
        if (mode_out) *mode_out = best_mode;
        ret = best_len;
    }
    free(t_lz); free(t_ra); free(t_lr);
    return ret;
}

size_t lz77_rans_decompress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap) {
    if (!in || in_len < 1 || (!out && out_cap > 0)) return 0;
    uint8_t mode = in[0];
    const uint8_t *body = in + 1;
    size_t blen = in_len - 1u;
    if (mode == 0u) {
        if (blen > out_cap) return 0;
        if (blen > 0) memcpy(out, body, blen);
        return blen;
    }
    if (mode == 1u) return lz77_decompress(body, blen, out, out_cap);
    if (mode == 2u) return rans_decompress(body, blen, out, out_cap);
    if (mode == 3u) {
        size_t tmp_cap = out_cap + (out_cap / 4u) + 1024u;
        uint8_t *tmp = (uint8_t *)malloc(tmp_cap);
        if (!tmp) return 0;
        size_t tlen = rans_decompress(body, blen, tmp, tmp_cap);
        size_t dlen = (tlen > 0) ? lz77_decompress(tmp, tlen, out, out_cap) : 0;
        free(tmp);
        return dlen;
    }
    return 0;
}

double shannon_entropy_bpb(const uint8_t *data, size_t len) {
    if (len == 0) return 0.0;
    size_t cnt[256] = {0};
    for (size_t i = 0; i < len; i++) cnt[data[i]]++;
    double h = 0.0;
    for (int i = 0; i < 256; i++) {
        if (cnt[i] > 0) {
            double p = (double)cnt[i] / (double)len;
            h -= p * log2(p);
        }
    }
    return h;
}
