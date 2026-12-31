#define _POSIX_C_SOURCE 200809L
/* ViNext v10.5 — Holographic Lossless Memory DAG (HLM-DAG).
 * See hlm_dag.h for the DGM >=3 design notes (chosen: cold-resident
 * warm tier + RAM simhash index + spreading activation; LZ77 + static-
 * model order-0 rANS, zero malloc). */
#include "hlm_dag.h"

#include "../security/security.h"
#include "../security/secret_shield.h"
#include "../ai_train/ai_train.h"
#include "../ai_train/hdc_memory.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* ---------------------------------------------------------- constants -- */
#define HLM_RS           12u                 /* rANS probability bits      */
#define HLM_RL           (1u << 23)          /* normalization lower bound  */
#define HLM_SLOT         HLM_SLOT_BYTES       /* fixed cold-record slot     */
#define HLM_LZ_WINDOW    1536u
#define HLM_LZ_HASH      256u                /* u16 table =512 B           */
#define HLM_LZ_MAXLEN    127u
#define HLM_BI_WINDOW    64u                 /* event-time overlap window  */
#define HLM_STORE_VER    1u
#define HLM_LZ_BUF       (HLM_EVENT_MAX + 64u)

/* Fixed canonical rANS cumulative model (sum =4096, every byte has
 * freq >=1). This table IS the format: any decoder rebuilds the same
 * model from these constants; it lives in .rodata, never in RAM. */
static const uint16_t HLM_CUM[257] = {
    0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 86, 90, 94, 98, 102,
    106, 110, 114, 118, 122, 126, 130, 134, 138, 142, 146, 150, 154, 158, 162, 166,
    170, 222, 249, 276, 303, 330, 357, 384, 411, 438, 465, 492, 519, 546, 573, 600,
    627, 670, 713, 756, 799, 842, 885, 928, 971, 1014, 1057, 1084, 1111, 1138, 1165, 1192,
    1219, 1246, 1286, 1326, 1366, 1406, 1446, 1486, 1526, 1566, 1606, 1646, 1686, 1726, 1766, 1806,
    1846, 1886, 1926, 1966, 2006, 2046, 2086, 2126, 2166, 2206, 2246, 2286, 2313, 2340, 2367, 2394,
    2421, 2448, 2488, 2528, 2568, 2608, 2648, 2688, 2728, 2768, 2808, 2848, 2887, 2926, 2965, 3004,
    3043, 3082, 3121, 3160, 3199, 3238, 3277, 3316, 3355, 3394, 3433, 3472, 3499, 3526, 3553, 3580,
    3584, 3588, 3592, 3596, 3600, 3604, 3608, 3612, 3616, 3620, 3624, 3628, 3632, 3636, 3640, 3644,
    3648, 3652, 3656, 3660, 3664, 3668, 3672, 3676, 3680, 3684, 3688, 3692, 3696, 3700, 3704, 3708,
    3712, 3716, 3720, 3724, 3728, 3732, 3736, 3740, 3744, 3748, 3752, 3756, 3760, 3764, 3768, 3772,
    3776, 3780, 3784, 3788, 3792, 3796, 3800, 3804, 3808, 3812, 3816, 3820, 3824, 3828, 3832, 3836,
    3840, 3844, 3848, 3852, 3856, 3860, 3864, 3868, 3872, 3876, 3880, 3884, 3888, 3892, 3896, 3900,
    3904, 3908, 3912, 3916, 3920, 3924, 3928, 3932, 3936, 3940, 3944, 3948, 3952, 3956, 3960, 3964,
    3968, 3972, 3976, 3980, 3984, 3988, 3992, 3996, 4000, 4004, 4008, 4012, 4016, 4020, 4024, 4028,
    4032, 4036, 4040, 4044, 4048, 4052, 4056, 4060, 4064, 4068, 4072, 4076, 4080, 4084, 4088, 4092,
    4096
};

/* Worst-case hot-path transient: ingest frame (slot368) nested with
 * compress frame (lz384 + hash512) =1264 B. Asserted against the
 * budget together with sizeof(state) so peak <=8192 B is structural. */
#define HLM_TRANSIENT_MAX (HLM_SLOT + HLM_LZ_BUF + HLM_LZ_HASH * 2u)
_Static_assert(sizeof(hlm_state_t) + HLM_TRANSIENT_MAX <= HLM_STATE_BUDGET,
               "HLM-DAG working set must fit8,192 B");

/* v14.0 Secret Shield choke point C1: events whose redacted form fits
 * the shield staging buffer are ingested REDACTED (never store a raw
 * secret in any tier); the staging buffer only exists on the rare
 * redaction path and stays inside the same 8,192 B budget. */
#define HLM_SS_STAGE \
    (HLM_STATE_BUDGET - (uint32_t)(sizeof(hlm_state_t) + HLM_TRANSIENT_MAX) - 8u)
_Static_assert(HLM_SS_STAGE >= 200 && HLM_SS_STAGE <= HLM_EVENT_MAX,
               "shield staging must fit the spare transient budget");
_Static_assert(sizeof(hlm_state_t) + HLM_TRANSIENT_MAX + HLM_SS_STAGE <=
               HLM_STATE_BUDGET, "redaction path keeps the 8,192 B budget");

/* ------------------------------------------------------------- crc ----- */
/* Streaming CRC32-IEEE, compatible with crc32_ieee() (init FFFFFFFF,
 * reflected, final xor). `st` is the internal running value. */
static uint32_t hlm_crc_roll(uint32_t st, const uint8_t *p, size_t n) {
    uint32_t crc = st;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}
#define HLM_CRC_INIT 0xffffffffu
#define HLM_CRC_FIN(st) (~(st))

/* ----------------------------------------------------------- helpers --- */
static uint32_t hlm_fold32(const hdc_vec_t *v) {
    uint32_t s = 0;
    for (int i = 0; i < HDC_WORDS; i++) {
        uint64_t w = v->w[i];
        s ^= (uint32_t)w ^ (uint32_t)(w >> 32);
        s = (s << 7) | (s >> 25);
    }
    return s;
}

static uint32_t hlm_fnv(const char *s, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    return h;
}

static uint32_t hlm_popcnt32(uint32_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return (uint32_t)__builtin_popcount(x);
#else
    x = x - ((x >> 1) & 0x55555555u);
    x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
    return (((x + (x >> 4)) & 0x0f0f0f0fu) * 0x01010101u) >> 24;
#endif
}

/* ------------------------------------------------------- SHA-256 ------ */
static const uint32_t HLM_K256[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,
    0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,
    0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,0xe49b69c1u,0xefbe4786u,
    0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,
    0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,
    0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,0xa2bfe8a1u,0xa81a664bu,
    0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,
    0x5b9cca4fu,0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
    0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static void hlm_sha256_block(uint32_t h[8], const uint8_t blk[64]) {
    uint32_t w[64];
    for (int j = 0; j < 16; j++)
        w[j] = ((uint32_t)blk[j * 4] << 24) | ((uint32_t)blk[j * 4 + 1] << 16) |
               ((uint32_t)blk[j * 4 + 2] << 8) | (uint32_t)blk[j * 4 + 3];
    for (int j = 16; j < 64; j++) {
        uint32_t s0 = ((w[j-15] >> 7) | (w[j-15] << 25)) ^
                      ((w[j-15] >> 18) | (w[j-15] << 14)) ^ (w[j-15] >> 3);
        uint32_t s1 = ((w[j-2] >> 17) | (w[j-2] << 15)) ^
                      ((w[j-2] >> 19) | (w[j-2] << 13)) ^ (w[j-2] >> 10);
        w[j] = w[j-16] + s0 + w[j-7] + s1;
    }
    uint32_t a=h[0],b=h[1],cc=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
    for (int j = 0; j < 64; j++) {
        uint32_t S1 = ((e >> 6)|(e << 26)) ^ ((e >> 11)|(e << 21)) ^
                      ((e >> 25)|(e << 7));
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = hh + S1 + ch + HLM_K256[j] + w[j];
        uint32_t S0 = ((a >> 2)|(a << 30)) ^ ((a >> 13)|(a << 19)) ^
                      ((a >> 22)|(a << 10));
        uint32_t mj = (a & b) ^ (a & cc) ^ (b & cc);
        uint32_t t2 = S0 + mj;
        hh = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }
    h[0]+=a; h[1]+=b; h[2]+=cc; h[3]+=d;
    h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
}

void hlm_sha256(const uint8_t *data, size_t len, uint8_t out[32]) {
    uint32_t h[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                      0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    size_t i = 0;
    while (i + 64u <= len) { hlm_sha256_block(h, data + i); i += 64u; }
    uint8_t tail[128];
    size_t rem = len - i;
    memset(tail, 0, sizeof tail);
    if (rem) memcpy(tail, data + i, rem);
    tail[rem] = 0x80u;
    size_t tail_len = (rem < 56u) ? 64u : 128u;
    uint64_t bits = (uint64_t)len * 8u;
    for (int j = 0; j < 8; j++)
        tail[tail_len - 1u - (size_t)j] = (uint8_t)(bits >> (8 * j));
    for (size_t b = 0; b < tail_len; b += 64u)
        hlm_sha256_block(h, tail + b);
    for (int j = 0; j < 8; j++) {
        out[j * 4] = (uint8_t)(h[j] >> 24);
        out[j * 4 + 1] = (uint8_t)(h[j] >> 16);
        out[j * 4 + 2] = (uint8_t)(h[j] >> 8);
        out[j * 4 + 3] = (uint8_t)h[j];
    }
}

void hlm_descriptor_root(uint32_t n_events, uint32_t n_groups,
                         uint32_t hot_turns, uint8_t out[32]) {
    char desc[128];
    int n = snprintf(desc, sizeof desc,
                     "HLM1|v1|%u|%u|%u|0x10500001|vinext-hlm-dag-v105",
                     (unsigned)n_events, (unsigned)n_groups,
                     (unsigned)hot_turns);
    hlm_sha256((const uint8_t *)desc, (size_t)(n > 0 ? n : 0), out);
}

uint64_t hlm_hmem_route(uint32_t group_idx) {
    uint64_t z = (uint64_t)group_idx + 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

static void hlm_peak(hlm_state_t *h, uint32_t transient) {
    uint32_t p = h->state_bytes + transient;
    if (p > h->peak_bytes) h->peak_bytes = p;
}

/* --------------------------------------------------------- rANS codec -- */
/* Encode backward; renormalization bytes are written from the END of
 * `out` downward and the state is flushed last, so the resulting
 * layout (state first, emissions in reverse) is exactly the decoder's
 * forward order. Returns stream length,0 on failure. */
static size_t hlm_rans_enc(const uint8_t *in, size_t n, uint8_t *out,
                           size_t cap) {
    if (cap < n + 16u) return 0;
    uint8_t *ptr = out + cap;
    uint32_t x = HLM_RL;
    for (size_t k = n; k-- > 0;) {
        uint8_t c = in[k];
        uint32_t f = (uint32_t)(HLM_CUM[c + 1] - HLM_CUM[c]);
        uint32_t s = HLM_CUM[c];
        uint32_t x_max = ((HLM_RL >> HLM_RS) << 8) * f;
        while (x >= x_max) {
            if (ptr == out) return 0;
            *--ptr = (uint8_t)(x & 0xffu);
            x >>= 8;
        }
        x = ((x / f) << HLM_RS) + (x % f) + s;
    }
    if (ptr < out + 4u) return 0;
    ptr -= 4;
    ptr[0] = (uint8_t)(x & 0xffu);
    ptr[1] = (uint8_t)((x >> 8) & 0xffu);
    ptr[2] = (uint8_t)((x >> 16) & 0xffu);
    ptr[3] = (uint8_t)((x >> 24) & 0xffu);
    size_t len = (size_t)(out + cap - ptr);
    memmove(out, ptr, len);
    return len;
}

static size_t hlm_rans_dec(const uint8_t *in, size_t len, uint8_t *out,
                           size_t out_cap) {
    if (len < 4u) return 0;
    const uint8_t *p = in;
    uint32_t x = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    p += 4;
    const uint8_t *end = in + len;
    size_t n = 0;
    while (n < out_cap) {
        uint32_t sx = x & ((1u << HLM_RS) - 1u);
        int lo = 0, hi = 255, c = 0;
        while (lo <= hi) {                     /* largest cum[c] <= sx */
            int mid = (lo + hi) >> 1;
            if (HLM_CUM[mid] <= sx) { c = mid; lo = mid + 1; }
            else hi = mid - 1;
        }
        uint32_t f = (uint32_t)(HLM_CUM[c + 1] - HLM_CUM[c]);
        uint32_t s = HLM_CUM[c];
        if (sx < s || sx >= s + f) return 0;   /* corrupt stream       */
        x = f * (x >> HLM_RS) + sx - s;
        while (x < HLM_RL) {
            if (p >= end) return 0;
            x = (x << 8) | *p++;
        }
        out[n++] = (uint8_t)c;
    }
    return n;
}

/* ----------------------------------------------------------- LZ77 ------ */
/* Token stream: bit7=0 literal run len=(op&0x7F)+1;
 *               bit7=1 match len=(op&0x7F)+3, u16 LE offset.
 * Decode needs NO side table (keeps expand transient minimal). */
static uint16_t hlm_lz_hash(const uint8_t *p) {
    return (uint16_t)(((uint32_t)p[0] << 4) ^ ((uint32_t)p[1] << 2) ^
                      (uint32_t)p[2]) & (HLM_LZ_HASH - 1u);
}

static int hlm_lit_flush(uint8_t *out, size_t cap, size_t *o,
                         uint8_t *lit, size_t *lit_n) {
    while (*lit_n) {
        size_t chunk = *lit_n > 128u ? 128u : *lit_n;
        if (*o + 1u + chunk > cap) return -1;
        out[(*o)++] = (uint8_t)(chunk - 1u);
        memcpy(out + *o, lit, chunk);
        *o += chunk;
        memmove(lit, lit + chunk, *lit_n - chunk);
        *lit_n -= chunk;
    }
    return 0;
}

static size_t hlm_lz_enc(const uint8_t *in, size_t n, uint8_t *out,
                         size_t cap, uint16_t tbl[HLM_LZ_HASH]) {
    memset(tbl, 0, HLM_LZ_HASH * sizeof(uint16_t));
    size_t o = 0, i = 0, lit_n = 0;
    uint8_t lit[HLM_LZ_BUF];
    while (i < n) {
        size_t best_len = 0, best_off = 0;
        if (i + 3u <= n) {
            uint16_t h = hlm_lz_hash(in + i);
            uint16_t head = tbl[h];
            if (head) {
                size_t cand = (size_t)head - 1u;
                if (cand < i && i - cand <= HLM_LZ_WINDOW) {
                    size_t max = n - i;
                    if (max > HLM_LZ_MAXLEN) max = HLM_LZ_MAXLEN;
                    size_t l = 0;
                    while (l < max && in[cand + l] == in[i + l]) l++;
                    if (l >= 3u) { best_len = l; best_off = i - cand; }
                }
            }
        }
        if (best_len >= 3u) {
            if (hlm_lit_flush(out, cap, &o, lit, &lit_n) != 0) return 0;
            if (o + 3u > cap) return 0;
            out[o++] = (uint8_t)(0x80u | (uint8_t)(best_len - 3u));
            out[o++] = (uint8_t)(best_off & 0xffu);
            out[o++] = (uint8_t)((best_off >> 8) & 0xffu);
            for (size_t j = 0; j < best_len; j++) {
                size_t p = i + j;
                if (p + 3u <= n)
                    tbl[hlm_lz_hash(in + p)] = (uint16_t)(p + 1u);
            }
            i += best_len;
        } else {
            if (lit_n == sizeof lit) {
                if (hlm_lit_flush(out, cap, &o, lit, &lit_n) != 0)
                    return 0;
            }
            lit[lit_n++] = in[i];
            if (i + 3u <= n) tbl[hlm_lz_hash(in + i)] = (uint16_t)(i + 1u);
            i++;
        }
    }
    if (hlm_lit_flush(out, cap, &o, lit, &lit_n) != 0) return 0;
    return o;
}

static size_t hlm_lz_dec(const uint8_t *in, size_t n, uint8_t *out,
                         size_t out_cap) {
    size_t i = 0, o = 0;
    while (i < n) {
        uint8_t op = in[i++];
        if ((op & 0x80u) == 0) {
            size_t len = (size_t)(op & 0x7fu) + 1u;
            if (i + len > n || o + len > out_cap) return 0;
            memcpy(out + o, in + i, len);
            i += len; o += len;
        } else {
            size_t len = (size_t)(op & 0x7fu) + 3u;
            if (i + 2u > n) return 0;
            size_t off = (size_t)in[i] | ((size_t)in[i + 1] << 8);
            i += 2;
            if (off == 0 || off > o || o + len > out_cap) return 0;
            for (size_t k = 0; k < len; k++) out[o + k] = out[o - off + k];
            o += len;
        }
    }
    return o;
}

/* mode0 = raw, mode1 = [u16 lz_len][rANS(LZ77)]. Bounded by n+1. */
static size_t hlm_compress(const uint8_t *in, size_t n, uint8_t *out,
                           size_t cap) {
    if (cap < n + 2u) return 0;
    uint8_t lz[HLM_LZ_BUF];
    uint16_t tbl[HLM_LZ_HASH];
    size_t lz_len = hlm_lz_enc(in, n, lz, sizeof lz, tbl);
    if (lz_len > 0 && lz_len < 0x10000u) {
        size_t stream = hlm_rans_enc(lz, lz_len, out + 3, cap - 3u);
        if (stream > 0 && stream + 3u < n + 1u) {
            out[0] = 1;
            out[1] = (uint8_t)(lz_len & 0xffu);
            out[2] = (uint8_t)((lz_len >> 8) & 0xffu);
            return stream + 3u;
        }
    }
    out[0] = 0;
    memcpy(out + 1, in, n);
    return n + 1u;
}

static size_t hlm_decompress(const uint8_t *in, size_t n, uint8_t *out,
                             size_t out_cap) {
    if (n < 1u) return 0;
    if (in[0] == 0) {
        if (n - 1u > out_cap) return 0;
        memcpy(out, in + 1, n - 1u);
        return n - 1u;
    }
    if (in[0] != 1u || n < 4u) return 0;
    size_t lz_len = (size_t)in[1] | ((size_t)in[2] << 8);
    if (lz_len == 0 || lz_len > HLM_LZ_BUF) return 0;
    uint8_t lz[HLM_LZ_BUF];
    size_t got = hlm_rans_dec(in + 3, n - 3u, lz, lz_len);
    if (got != lz_len) return 0;
    return hlm_lz_dec(lz, lz_len, out, out_cap);
}

/* ---------------------------------------------------------- file I/O --- */
static void hlm_paths(const hlm_state_t *h, const char *ext, char *out,
                      size_t cap) {
    snprintf(out, cap, "%s%s", h->base, ext);
}

static size_t hlm_slot_off(uint32_t page) {
    return (size_t)HLM_HDR_BYTES + (size_t)page * HLM_SLOT;
}

/* event record header: ev4 tev8 ting8 key4 chash4 tag1 rsv1 orig2
 * comp2 crc4 rsv2 =40; slot =40 + comp (<=328) =368 */
static void hlm_pack_rec(uint8_t b[40], uint32_t ev, uint64_t tev,
                         uint64_t ting, uint32_t key, uint32_t chash,
                         uint8_t tag, uint16_t orig, uint16_t comp,
                         uint32_t crc) {
    memset(b, 0, 40);
    b[0] = (uint8_t)ev; b[1] = (uint8_t)(ev >> 8);
    b[2] = (uint8_t)(ev >> 16); b[3] = (uint8_t)(ev >> 24);
    for (int i = 0; i < 8; i++) b[4 + i] = (uint8_t)(tev >> (8 * i));
    for (int i = 0; i < 8; i++) b[12 + i] = (uint8_t)(ting >> (8 * i));
    b[20] = (uint8_t)key; b[21] = (uint8_t)(key >> 8);
    b[22] = (uint8_t)(key >> 16); b[23] = (uint8_t)(key >> 24);
    b[24] = (uint8_t)chash; b[25] = (uint8_t)(chash >> 8);
    b[26] = (uint8_t)(chash >> 16); b[27] = (uint8_t)(chash >> 24);
    b[28] = tag;
    b[30] = (uint8_t)orig; b[31] = (uint8_t)(orig >> 8);
    b[32] = (uint8_t)comp; b[33] = (uint8_t)(comp >> 8);
    b[34] = (uint8_t)crc; b[35] = (uint8_t)(crc >> 8);
    b[36] = (uint8_t)(crc >> 16); b[37] = (uint8_t)(crc >> 24);
}

static void hlm_unpack_rec(const uint8_t b[40], uint32_t *ev, uint64_t *tev,
                           uint64_t *ting, uint32_t *key, uint32_t *chash,
                           uint8_t *tag, uint16_t *orig, uint16_t *comp,
                           uint32_t *crc) {
    *ev = (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
          ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    *tev = *ting = 0;
    for (int i = 0; i < 8; i++) *tev |= (uint64_t)b[4 + i] << (8 * i);
    for (int i = 0; i < 8; i++) *ting |= (uint64_t)b[12 + i] << (8 * i);
    *key = (uint32_t)b[20] | ((uint32_t)b[21] << 8) |
           ((uint32_t)b[22] << 16) | ((uint32_t)b[23] << 24);
    *chash = (uint32_t)b[24] | ((uint32_t)b[25] << 8) |
             ((uint32_t)b[26] << 16) | ((uint32_t)b[27] << 24);
    *tag = b[28];
    *orig = (uint16_t)b[30] | ((uint16_t)b[31] << 8);
    *comp = (uint16_t)b[32] | ((uint16_t)b[33] << 8);
    *crc = (uint32_t)b[34] | ((uint32_t)b[35] << 8) |
           ((uint32_t)b[36] << 16) | ((uint32_t)b[37] << 24);
}

/* group index record: count2 tag1 rsv1 sim4 hmem8 summary20 gcrc4 =44 */
static void hlm_pack_grp(uint8_t b[HLM_GROUP_BYTES], uint16_t count,
                         uint8_t tag, uint32_t sim, uint64_t hmem,
                         const char *summary) {
    memset(b, 0, HLM_GROUP_BYTES);
    b[0] = (uint8_t)count; b[1] = (uint8_t)(count >> 8);
    b[2] = tag;
    b[4] = (uint8_t)sim; b[5] = (uint8_t)(sim >> 8);
    b[6] = (uint8_t)(sim >> 16); b[7] = (uint8_t)(sim >> 24);
    for (int i = 0; i < 8; i++) b[8 + i] = (uint8_t)(hmem >> (8 * i));
    {
        size_t sl = 0;
        while (sl < 19 && summary[sl]) sl++;
        memcpy(b + 16, summary, sl);      /* b already zeroed -> NUL */
    }
    uint32_t gc = crc32_ieee(b, 40);
    b[40] = (uint8_t)gc; b[41] = (uint8_t)(gc >> 8);
    b[42] = (uint8_t)(gc >> 16); b[43] = (uint8_t)(gc >> 24);
}

/* ------------------------------------------------------------ hot ------ */
static void hlm_hot_push(hlm_state_t *h, const char *text, size_t len,
                         uint64_t tev) {
    if (len > HLM_EVENT_MAX) len = HLM_EVENT_MAX;
    if (h->hot_count < HLM_HOT_TURNS) {
        uint32_t s = h->hot_count;
        memcpy(h->hot_text[s], text, len);
        h->hot_len[s] = (uint16_t)len;
        h->hot_tev[s] = tev;
        h->hot_count++;
    } else {
        memmove(h->hot_text[0], h->hot_text[1],
                (HLM_HOT_TURNS - 1u) * HLM_EVENT_MAX);
        memmove(h->hot_len, h->hot_len + 1,
                (HLM_HOT_TURNS - 1u) * sizeof(uint16_t));
        memmove(h->hot_tev, h->hot_tev + 1,
                (HLM_HOT_TURNS - 1u) * sizeof(uint64_t));
        uint32_t s = HLM_HOT_TURNS - 1u;
        memcpy(h->hot_text[s], text, len);
        h->hot_len[s] = (uint16_t)len;
        h->hot_tev[s] = tev;
    }
    h->hot_fidelity = h->hot_count;
}

/* ----------------------------------------------------- bi-temporal ----- */
static void hlm_bitemporal(hlm_state_t *h, uint32_t key, uint32_t chash,
                           uint64_t tev, uint64_t ting) {
    if (ting < h->ingest_watermark) h->bi_drifts++;
    else h->ingest_watermark = ting;
    if (h->n_events && tev < h->ev_watermark) h->bi_backfills++;
    else h->ev_watermark = tev;
    for (uint32_t i = 0; i < HLM_BI_RING; i++) {
        if (h->bi[i].key != key || h->bi[i].chash == 0) continue;
        if (h->bi[i].chash == chash) continue;
        uint64_t a = h->bi[i].tev, b = tev;
        if (a > b) { uint64_t t = a; a = b; b = t; }
        if (b - a < HLM_BI_WINDOW) { h->bi_conflicts++; break; }
    }
    h->bi[h->bi_pos].key = key;
    h->bi[h->bi_pos].chash = chash;
    h->bi[h->bi_pos].tev = tev;
    h->bi[h->bi_pos].ting = ting;
    h->bi_pos = (h->bi_pos + 1u) % HLM_BI_RING;
}

/* --------------------------------------------------------- summary ----- */
static void hlm_summary_nums(const uint32_t *nums, int n, uint32_t ev,
                             char out[20]) {
    if (n <= 0) { snprintf(out, 20, "%u", ev); return; }
    if (n == 1) snprintf(out, 20, "%u", nums[0]);
    else if (n == 2) snprintf(out, 20, "%u %u +", nums[0], nums[1]);
    else if (n == 3) snprintf(out, 20, "%u %u + %u *", nums[0], nums[1],
                              nums[2]);
    else snprintf(out, 20, "%u %u + %u * ^", nums[0], nums[1], nums[2]);
}

/* flush the open warm group into the index file */
static int hlm_group_flush(hlm_state_t *h) {
    if (!h || h->g_count == 0) return 0;
    uint32_t g = h->n_groups;
    char ip[128];
    hlm_paths(h, ".idx", ip, sizeof ip);
    FILE *fi = fopen(ip, "ab");
    if (!fi) return -1;
    char summary[20];
    hlm_summary_nums(h->g_nums, (int)h->g_nnums,
                     h->n_events ? h->n_events - 1u : 0, summary);
    uint8_t gr[HLM_GROUP_BYTES];
    uint32_t sim = 0;
    for (int b = 0; b < 32; b++)
        if ((uint32_t)h->g_bitcnt[b] * 2u >= h->g_count) sim |= (1u << b);
    hlm_pack_grp(gr, h->g_count, h->g_tag, sim, hlm_hmem_route(g), summary);
    if (fwrite(gr, 1, sizeof gr, fi) != sizeof gr) { fclose(fi); return -1; }
    fclose(fi);
    h->idx_roll = hlm_crc_roll(h->idx_roll, gr, sizeof gr);
    h->sim[g] = sim;
    h->tags[g] = h->g_tag;
    h->n_groups++;
    h->g_count = 0;
    h->g_nnums = 0;
    return 0;
}

/* ------------------------------------------------------------- API ----- */
uint32_t hlm_state_bytes(void) { return (uint32_t)sizeof(hlm_state_t); }
uint32_t hlm_peak_bytes(const hlm_state_t *h) { return h->peak_bytes; }
uint32_t hlm_group_count(const hlm_state_t *h) { return h->n_groups; }
uint32_t hlm_event_count(const hlm_state_t *h) { return h->n_events; }

int hlm_init(hlm_state_t *h, const char *base_prefix, uint32_t corpus_on) {
    if (!h || !base_prefix) return -1;
    memset(h, 0, sizeof *h);
    h->state_bytes = (uint32_t)sizeof(hlm_state_t);
    h->peak_bytes = h->state_bytes;
    h->hot_fidelity = HLM_HOT_TURNS;
    h->corpus_on = corpus_on;
    snprintf(h->base, sizeof h->base, "%.95s", base_prefix);
    h->idx_roll = HLM_CRC_INIT;
    if (corpus_on) {
        char p[128];
        hlm_paths(h, "_verbose.txt", p, sizeof p);
        h->fv = fopen(p, "w");
        if (!h->fv) return -1;
    }
    char p[128];
    hlm_paths(h, ".bin", p, sizeof p);
    h->fp = fopen(p, "w+b");
    if (!h->fp) { if (h->fv) { fclose(h->fv); h->fv = NULL; } return -1; }
    uint8_t z[HLM_HDR_BYTES];
    memset(z, 0, sizeof z);
    if (fwrite(z, 1, sizeof z, h->fp) != sizeof z) return -1;
    hlm_paths(h, ".idx", p, sizeof p);
    FILE *fi = fopen(p, "w+b");
    if (!fi) return -1;
    fclose(fi);
    return 0;
}

int hlm_set_constitution(hlm_state_t *h, const char *const *laws,
                         size_t n_laws) {
    if (!h || !laws) return -1;
    size_t o = 0;
    for (size_t i = 0; i < n_laws && o + 2 < sizeof h->const_text; i++) {
        size_t l = strlen(laws[i]);
        if (o + l + 2 >= sizeof h->const_text) break;
        if (o) h->const_text[o++] = ';';
        memcpy(h->const_text + o, laws[i], l);
        o += l;
    }
    h->const_len = (uint16_t)o;
    return 0;
}

int hlm_ingest(hlm_state_t *h, const char *text, size_t len,
               uint64_t t_event, uint64_t t_ingest, uint8_t tag) {
    if (!h || !text || !h->fp || len == 0 || len > HLM_EVENT_MAX) return -1;
    if (h->n_events >= HLM_MAX_EVENTS) return -1;
    uint32_t page = h->n_events;

    /* ---- v14.0 choke point C1: secret/PII shield ------------------ */
    /* Count-only pass first (no staging): the clean path (no secrets)
     * costs nothing extra and never touches the shield budget. The
     * staging buffer only fills on the rare redaction path. */
    char clean[HLM_SS_STAGE];
    ss_report_t ss_probe_rep;
    if (ss_scan(text, len, NULL, 0, &ss_probe_rep) != SS_OK) return -1;
    if (ss_probe_rep.redactions > 0) {
        ss_report_t ss_rep;
        int ss_rc = ss_scan(text, len, clean, sizeof clean, &ss_rep);
        hlm_peak(h, HLM_TRANSIENT_MAX + (uint32_t)sizeof clean);
        if (ss_rc != SS_OK || ss_rep.truncated)
            return -2;   /* fail-closed: never store half-redacted text */
        text = clean;
        len = ss_rep.out_bytes;
    }

    /* ---- bi-temporal audit (two axes) ----------------------------- */
    size_t kn = strcspn(text, " ");
    if (kn == 0) kn = len;
    uint32_t key = hlm_fnv(text, kn);
    uint32_t chash = crc32_ieee(text, len);
    hlm_bitemporal(h, key, chash, t_event, t_ingest);

    /* ---- cold record: LZ77 + rANS, CRC32, fixed slot -------------- */
    uint8_t slot[HLM_SLOT];
    size_t clen = hlm_compress((const uint8_t *)text, len, slot + 40,
                               HLM_SLOT - 40u);
    if (clen == 0 || clen + 40u > HLM_SLOT) return -1;
    hlm_pack_rec(slot, page, t_event, t_ingest, key, chash, tag,
                 (uint16_t)len, (uint16_t)clen, crc32_ieee(text, len));
    if ((size_t)ftell(h->fp) != hlm_slot_off(page) &&
        fseek(h->fp, (long)hlm_slot_off(page), SEEK_SET) != 0)
        return -1;
    if (fwrite(slot, 1, HLM_SLOT, h->fp) != HLM_SLOT) return -1;
    hlm_peak(h, HLM_TRANSIENT_MAX);
    h->codec_in += (uint32_t)len;
    h->codec_out += (uint32_t)clen;

    /* ---- warm accumulators ---------------------------------------- */
    if (h->g_count == 0) {
        h->g_tag = tag;
        memset(h->g_bitcnt, 0, sizeof h->g_bitcnt);
        h->g_nnums = 0;
    }
    {
        hdc_vec_t v;
        hdc_encode_text_utf8(text, &v);
        uint32_t sim = hlm_fold32(&v);
        for (int b = 0; b < 32; b++)
            h->g_bitcnt[b] = (uint8_t)(h->g_bitcnt[b] + ((sim >> b) & 1u));
        if (h->g_nnums < 4) {
            for (size_t i = 0; i < len && h->g_nnums < 4; i++) {
                if (text[i] >= '0' && text[i] <= '9') {
                    uint32_t v2 = 0;
                    while (i < len && text[i] >= '0' && text[i] <= '9' &&
                           v2 < 100000u) {
                        v2 = v2 * 10u + (uint32_t)(text[i] - '0');
                        i++;
                    }
                    h->g_nums[h->g_nnums++] = v2;
                    if (i) i--;
                }
            }
        }
    }
    h->g_count++;

    /* ---- hot tier: verbatim ring ---------------------------------- */
    hlm_hot_push(h, text, len, t_event);

    /* ---- verbose stream ------------------------------------------- */
    if (h->fv) {
        static const char *kinds[8] = { "war", "narr", "session", "code",
                                        "eco", "law", "synth", "misc" };
        fprintf(h->fv,
                "{\"ev\":%u,\"te\":%llu,\"ti\":%llu,\"kind\":\"%s\","
                "\"text\":\"%s\"}\n",
                (unsigned)page, (unsigned long long)t_event,
                (unsigned long long)t_ingest,
                kinds[tag < 8u ? tag : 7u], text);
    }

    h->n_events++;
    if (h->g_count == HLM_GROUP_SPAN) return hlm_group_flush(h);
    return 0;
}

int hlm_flush(hlm_state_t *h) { return hlm_group_flush(h); }

static void hlm_sign_seed(uint8_t seed[48]) {
    static const char s[] = "vinext-hlm-dag-v105-omega-multiverse-0x10500001";
    memset(seed, 0, 48);
    memcpy(seed, s, sizeof s - 1u < 48 ? sizeof s - 1u : 48);
}

int hlm_close(hlm_state_t *h, uint8_t root_out[32]) {
       if (!h || !h->fp) return -1;
    if (hlm_flush(h) != 0) return -1;

    uint32_t idx_crc = HLM_CRC_FIN(h->idx_roll);
    uint8_t hdr[HLM_HDR_BYTES];
    memset(hdr, 0, sizeof hdr);
    hdr[0] = 'H'; hdr[1] = 'L'; hdr[2] = 'M'; hdr[3] = 'D';
    hdr[4] = (uint8_t)HLM_STORE_VER; hdr[5] = (uint8_t)(HLM_STORE_VER >> 8);
    hdr[8] = (uint8_t)h->n_events; hdr[9] = (uint8_t)(h->n_events >> 8);
    hdr[10] = (uint8_t)(h->n_events >> 16);
    hdr[11] = (uint8_t)(h->n_events >> 24);
    hdr[12] = (uint8_t)h->n_groups; hdr[13] = (uint8_t)(h->n_groups >> 8);
    hdr[14] = (uint8_t)(h->n_groups >> 16);
    hdr[15] = (uint8_t)(h->n_groups >> 24);
    hdr[16] = (uint8_t)idx_crc; hdr[17] = (uint8_t)(idx_crc >> 8);
    hdr[18] = (uint8_t)(idx_crc >> 16); hdr[19] = (uint8_t)(idx_crc >> 24);
    uint32_t hc = crc32_ieee(hdr, 20);
    hdr[20] = (uint8_t)hc; hdr[21] = (uint8_t)(hc >> 8);
    hdr[22] = (uint8_t)(hc >> 16); hdr[23] = (uint8_t)(hc >> 24);
    if (fseek(h->fp, 0, SEEK_SET) != 0) return -1;
    if (fwrite(hdr, 1, sizeof hdr, h->fp) != sizeof hdr) return -1;
    if (fclose(h->fp) != 0) return -1;
    h->fp = NULL;

    /* SLH-DSA-SHAKE-128f over the signed header prefix (20 B);
     * one-shot staging lives in the shared scratch scope. */
    uint8_t seed[48];
    hlm_sign_seed(seed);
    slh_pk_t pk;
    slh_sk_t sk;
    slh_keygen(seed, &pk, &sk);
    int rc = 0;
    scratch_arena_t *sa = sa_shared();
    if (sa_scope_push(sa) != 0) return -1;
    {
        slh_sig_t *sig = (slh_sig_t *)sa_alloc(sa, sizeof *sig);
        if (!sig) { sa_scope_pop(sa); return -1; }
        if (slh_sign(&sk, NULL, hdr, 20, sig) != 0) { sa_scope_pop(sa); return -1; }
        char sp[128];
        hlm_paths(h, ".slhsig", sp, sizeof sp);
        FILE *fs = fopen(sp, "wb");
        if (!fs) { sa_scope_pop(sa); return -1; }
        if (fwrite(sig->raw, 1, SLH_SIG_BYTES, fs) != SLH_SIG_BYTES)
            rc = -1;
        fclose(fs);
    }
    sa_scope_pop(sa);
    if (rc != 0) return rc;

    if (root_out)
        hlm_descriptor_root(h->n_events, h->n_groups, h->hot_fidelity,
                            root_out);
    if (h->fv) { fclose(h->fv); h->fv = NULL; }
    return 0;
}

int hlm_open(hlm_state_t *h, const char *path) {
    if (!h || !path) return -1;
    char bp[128];
    snprintf(bp, sizeof bp, "%s", path);
    size_t pl = strlen(bp);
    if (pl > 4 && strcmp(bp + pl - 4, ".bin") == 0) bp[pl - 4] = '\0';
    memset(h, 0, sizeof *h);
    h->state_bytes = (uint32_t)sizeof(hlm_state_t);
    h->peak_bytes = h->state_bytes;
    h->hot_fidelity = HLM_HOT_TURNS;
    snprintf(h->base, sizeof h->base, "%.95s", bp);

    char p[128];
    hlm_paths(h, ".bin", p, sizeof p);
    h->fp = fopen(p, "rb");
    if (!h->fp) return -1;
    uint8_t hdr[HLM_HDR_BYTES];
    if (fread(hdr, 1, sizeof hdr, h->fp) != sizeof hdr) return -1;
    if (hdr[0] != 'H' || hdr[1] != 'L' || hdr[2] != 'M' || hdr[3] != 'D')
        return -1;
    uint32_t hc = (uint32_t)hdr[20] | ((uint32_t)hdr[21] << 8) |
                  ((uint32_t)hdr[22] << 16) | ((uint32_t)hdr[23] << 24);
    if (hc != crc32_ieee(hdr, 20)) return -1;      /* header fail-closed */
    h->n_events = (uint32_t)hdr[8] | ((uint32_t)hdr[9] << 8) |
                  ((uint32_t)hdr[10] << 16) | ((uint32_t)hdr[11] << 24);
    h->n_groups = (uint32_t)hdr[12] | ((uint32_t)hdr[13] << 8) |
                  ((uint32_t)hdr[14] << 16) | ((uint32_t)hdr[15] << 24);
    uint32_t idx_crc = (uint32_t)hdr[16] | ((uint32_t)hdr[17] << 8) |
                       ((uint32_t)hdr[18] << 16) | ((uint32_t)hdr[19] << 24);
    if (h->n_events > HLM_MAX_EVENTS || h->n_groups > HLM_MAX_GROUPS)
        return -1;

    char ip[128];
    hlm_paths(h, ".idx", ip, sizeof ip);
    FILE *fi = fopen(ip, "rb");
    if (!fi) return -1;
    uint32_t roll = HLM_CRC_INIT;
    for (uint32_t g = 0; g < h->n_groups; g++) {
        uint8_t gr[HLM_GROUP_BYTES];
        if (fread(gr, 1, sizeof gr, fi) != sizeof gr) { fclose(fi); return -1; }
        uint32_t gc = (uint32_t)gr[40] | ((uint32_t)gr[41] << 8) |
                      ((uint32_t)gr[42] << 16) | ((uint32_t)gr[43] << 24);
        if (gc != crc32_ieee(gr, 40)) { fclose(fi); return -1; }
        uint32_t sim = (uint32_t)gr[4] | ((uint32_t)gr[5] << 8) |
                       ((uint32_t)gr[6] << 16) | ((uint32_t)gr[7] << 24);
        h->sim[g] = sim;
        h->tags[g] = gr[2];
        roll = hlm_crc_roll(roll, gr, sizeof gr);
    }
    fclose(fi);
    if (HLM_CRC_FIN(roll) != idx_crc) return -1;   /* index fail-closed */

    uint8_t seed[48];
    hlm_sign_seed(seed);
    slh_pk_t pk;
    slh_sk_t sk;
    slh_keygen(seed, &pk, &sk);
    char sp[128];
    hlm_paths(h, ".slhsig", sp, sizeof sp);
    FILE *fs = fopen(sp, "rb");
    if (!fs) return -1;
    scratch_arena_t *sa = sa_shared();
    if (sa_scope_push(sa) != 0) { fclose(fs); return -1; }
    slh_sig_t *sig = (slh_sig_t *)sa_alloc(sa, sizeof *sig);
    if (!sig) { fclose(fs); sa_scope_pop(sa); return -1; }
    if (fread(sig->raw, 1, SLH_SIG_BYTES, fs) != SLH_SIG_BYTES) {
        fclose(fs);
        sa_scope_pop(sa);
        return -1;
    }
    fclose(fs);
    int vok = slh_verify(&pk, hdr, 20, sig);
    sa_scope_pop(sa);
    if (vok != 1) return -1;                  /* tamper reject */
    h->idx_roll = roll;
    return 0;
}

int hlm_expand(hlm_state_t *h, uint32_t page_id, char *out, size_t cap,
               size_t *len_out) {
    if (!h || !h->fp || !out || page_id >= h->n_events) return -1;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    uint8_t slot[HLM_SLOT];
    if (fseek(h->fp, (long)hlm_slot_off(page_id), SEEK_SET) != 0) return -1;
    if (fread(slot, 1, HLM_SLOT, h->fp) != HLM_SLOT) return -1;
    uint32_t ev, key, chash, crc;
    uint64_t tev, ting;
    uint8_t tag;
    uint16_t orig, comp;
    hlm_unpack_rec(slot, &ev, &tev, &ting, &key, &chash, &tag, &orig,
                   &comp, &crc);
    if (ev != page_id || comp == 0 || comp > HLM_SLOT - 40u ||
        orig > HLM_EVENT_MAX || orig > cap) {
        h->tamper_rejected++;
        if (len_out) *len_out = 0;
        return 0;                              /* fail-closed, no output */
    }
    hlm_peak(h, HLM_SLOT + HLM_LZ_BUF);
    size_t n = hlm_decompress(slot + 40, comp, (uint8_t *)out, cap);
    if (n == 0 || n != orig || crc32_ieee(out, n) != crc) {
        h->tamper_rejected++;
        if (len_out) *len_out = 0;
        out[0] = '\0';
        return 0;                              /* fail-closed, no output */
    }
    if (len_out) *len_out = n;
    h->expands++;
    clock_gettime(CLOCK_MONOTONIC, &t1);
    uint64_t ns = (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull +
                  (uint64_t)(t1.tv_nsec - t0.tv_nsec);
    h->expand_ns_total += (uint32_t)(ns > 0xffffffffu ? 0xffffffffu : ns);
    if (ns > h->expand_ns_max)
        h->expand_ns_max = (uint32_t)(ns > 0xffffffffu ? 0xffffffffu : ns);
    return 1;
}

int hlm_activate(hlm_state_t *h, const char *query,
                 uint32_t *leaves, uint32_t maxk, uint32_t *n_out) {
    if (!h || !query || !leaves || maxk == 0) return -1;
    if (h->n_groups == 0 || h->fp == NULL) {
        if (n_out) *n_out = 0;
        return 0;
    }
    hdc_vec_t qv;
    hdc_encode_text_utf8(query, &qv);
    uint32_t qsim = hlm_fold32(&qv);
    h->query_sim = qsim;
    hlm_peak(h, (uint32_t)sizeof(hdc_vec_t));

    /* excitation: holographic similarity onto every parent node */
    for (uint32_t g = 0; g < h->n_groups; g++) {
        uint32_t d = hlm_popcnt32(qsim ^ h->sim[g]);
        uint32_t s = 32u - d;
        h->act[g] = (uint8_t)(s >= 31u ? 255u : s * 8u);
    }
    /* spreading:2 in-place (Gauss-Seidel) iterations over the warm
     * graph — temporal + domain adjacency + near-dup simhash edges —
     * then lateral inhibition below half the peak. */
    for (int it = 0; it < 2; it++) {
        for (uint32_t g = 0; g < h->n_groups; g++) {
            uint8_t nb = 0;
            for (uint32_t k = 0; k < h->n_groups; k++) {
                if (k == g) continue;
                uint32_t dt = h->tags[k] > h->tags[g]
                                  ? h->tags[k] - h->tags[g]
                                  : h->tags[g] - h->tags[k];
                int edge = (k + 1u == g) || (g + 1u == k) || dt <= 1u ||
                           (hlm_popcnt32(h->sim[k] ^ h->sim[g]) <= 8u);
                if (edge && h->act[k] > nb) nb = h->act[k];
            }
            uint32_t v = (uint32_t)h->act[g] + (nb >> 1);
            h->act[g] = (uint8_t)(v > 255u ? 255u : v);
        }
        uint8_t m = 0;
        for (uint32_t g = 0; g < h->n_groups; g++)
            if (h->act[g] > m) m = h->act[g];
        for (uint32_t g = 0; g < h->n_groups; g++)
            if (h->act[g] < (m >> 1))
                h->act[g] = (uint8_t)(h->act[g] - (h->act[g] >> 2));
    }
    h->activates++;

    /* wake the top parents */
    uint32_t top[HLM_ACT_TOP];
    uint8_t topv[HLM_ACT_TOP];
    uint32_t nt = 0;
    for (uint32_t g = 0; g < h->n_groups; g++) {
        if (nt < HLM_ACT_TOP) {
            top[nt] = g; topv[nt] = h->act[g]; nt++;
        } else {
            uint32_t wi = 0;
            for (uint32_t k = 1; k < HLM_ACT_TOP; k++)
                if (topv[k] < topv[wi]) wi = k;
            if (h->act[g] > topv[wi]) { top[wi] = g; topv[wi] = h->act[g]; }
        }
    }
    /* holographic rerank of the woken parents' leaves */
    char buf[HLM_EVENT_MAX];
    size_t blen = 0;
    uint32_t best[HLM_LEAF_TOP], best_score[HLM_LEAF_TOP], nb2 = 0;
    for (uint32_t i = 0; i < HLM_LEAF_TOP; i++) {
        best[i] = 0; best_score[i] = 0;
    }
    for (uint32_t ti = 0; ti < nt; ti++) {
        uint32_t g = top[ti];
        uint32_t first = g * HLM_GROUP_SPAN;
        if (first >= h->n_events) continue;
        uint32_t cnt = (first + HLM_GROUP_SPAN <= h->n_events)
                           ? HLM_GROUP_SPAN : h->n_events - first;
        for (uint32_t k = 0; k < cnt; k++) {
            uint32_t page = first + k;
            if (hlm_expand(h, page, buf, sizeof buf, &blen) != 1) continue;
            hdc_vec_t ev;
            hdc_encode_text_utf8(buf, &ev);
            uint32_t s = 32u - hlm_popcnt32(qsim ^ hlm_fold32(&ev));
            if (nb2 < HLM_LEAF_TOP) {
                best[nb2] = page; best_score[nb2] = s; nb2++;
            } else {
                uint32_t wi = 0;
                for (uint32_t i2 = 1; i2 < HLM_LEAF_TOP; i2++)
                    if (best_score[i2] < best_score[wi]) wi = i2;
                if (s > best_score[wi]) {
                    best[wi] = page; best_score[wi] = s;
                }
            }
        }
    }
    uint32_t n = nb2 < maxk ? nb2 : maxk;
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = i + 1; j < n; j++)
            if (best_score[j] > best_score[i]) {
                uint32_t t = best[i]; best[i] = best[j]; best[j] = t;
                t = best_score[i]; best_score[i] = best_score[j];
                best_score[j] = t;
            }
    memcpy(leaves, best, n * sizeof(uint32_t));
    if (n_out) *n_out = n;
    h->n_woken = n;
    memcpy(h->woken, best,
           (n < HLM_ACT_TOP ? n : HLM_ACT_TOP) * sizeof(uint32_t));
    h->leaves_woke += n;
    return 0;
}

uint32_t hlm_bitemporal_audit(const hlm_state_t *h) {
    if (!h) return 0;
    return h->bi_conflicts + h->bi_drifts + h->bi_backfills;
}

int hlm_dump_context(hlm_state_t *h, const char *wire_path) {
    if (!h || !wire_path) return -1;
    FILE *f = fopen(wire_path, "w");
    if (!f) return -1;
    fprintf(f, "HLM1 n=%u g=%u hot=%u\n", (unsigned)h->n_events,
            (unsigned)h->n_groups, (unsigned)h->hot_count);
    for (uint32_t i = 0; i < h->hot_count; i++)
        fprintf(f, "H|%.*s\n", (int)h->hot_len[i],
                (const char *)h->hot_text[i]);
    if (h->const_len)
        fprintf(f, "C|%.*s\n", (int)h->const_len,
                (const char *)h->const_text);
    char ip[128];
    hlm_paths(h, ".idx", ip, sizeof ip);
    FILE *fi = fopen(ip, "rb");
    if (fi) {
        for (uint32_t g = 0; g < h->n_groups; g++) {
            uint8_t gr[HLM_GROUP_BYTES];
            if (fread(gr, 1, sizeof gr, fi) != sizeof gr) break;
            uint16_t cnt = (uint16_t)(gr[0] | (gr[1] << 8));
            uint32_t sim = (uint32_t)gr[4] | ((uint32_t)gr[5] << 8) |
                           ((uint32_t)gr[6] << 16) | ((uint32_t)gr[7] << 24);
            uint32_t first = g * HLM_GROUP_SPAN;
            fprintf(f, "W|g%u|e%u-%u|s:%s|a%u|%08x\n", (unsigned)g,
                    (unsigned)first, (unsigned)(first + cnt - 1u),
                    (char *)gr + 16, (unsigned)gr[2], sim);
        }
        fclose(fi);
    }
    char sp[128];
    hlm_paths(h, ".bin", sp, sizeof sp);
    fprintf(f, "S|%s|%u|%u\n", sp, (unsigned)h->n_events,
            (unsigned)h->n_groups);
    fclose(f);
    return 0;
}

int hlm_detach(hlm_state_t *h) {
    if (!h) return -1;
    if (h->fp) { fclose(h->fp); h->fp = NULL; }
    if (h->fv) { fclose(h->fv); h->fv = NULL; }
    return 0;
}

int hlm_dump_verbose(hlm_state_t *h, const char *path) {
    (void)path;                    /* lines already streamed at ingest */
    if (h && h->fv) fflush(h->fv);
    return h ? 0 : -1;
}
