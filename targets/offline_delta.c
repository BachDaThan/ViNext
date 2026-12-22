/*
 * targets/offline_delta.c — ViNext v9.1 Item 3: offline delta box
 * `offline_delta_box.vndelta` (<16 KiB) + sync-offline batch emitter.
 *
 * Box format (little-endian):
 *   0..3    magic "VNDL"
 *   4       u8 version = 1
 *   5       u8 kind    = 0 (mint batch)
 *   6..37   u8 base_sha256[32]      — SHA-256 of the base lexicon file bytes
 *   38..39  u16 n_mints
 *   40..    mints: u8 domain, u16 concept, u8 layer,
 *                 u8 tlen, term[tlen], u16 glen, gloss[glen], u8 flen, formula[flen]
 *   tail-33 u8 verhoeff_digits[32]  — decimal digits of sha256(payload)[0..7],
 *                                     zero-padded to 32 chars
 *   tail-1  u8  verhoeff_check      — chained Verhoeff digit over those digits
 *   tail-33? no — last 32 bytes BEFORE check: sha256(payload)[32] where
 *   payload = bytes[0 .. n_mints_end)
 *
 * Layout revision (explicit):
 *   [0 .. payload_end) payload, then sha256(payload)[32], then
 *   32 ASCII digits (sha256[0..7] as %08X? no — decimal %010u twice), then
 *   1 Verhoeff check digit over the 32 digits.
 *
 * Commands:
 *   offline_delta pack       --base <lex> --mints <file> --out <box>
 *   offline_delta verify     --box <box> --base <lex>
 *   offline_delta emit-batch --box <box> --base <lex> --seed <str> [--out <json>]
 *
 * verify is fully offline and fail-closed: magic/version, payload SHA-256,
 * Verhoeff check digit, base SHA-256 match. emit-batch produces the exact
 * repository_dispatch batch schema consumed by ingest-omni-lexicon.yml
 * (T1 quarantine: structure + secrets + SPDX + Verhoeff + SLH-DSA).
 */
#include "ai_train/omni_lexicon.h"
#include "core/omni_num.h"
#include "security/security.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ================= SHA-256 (FIPS 180-4) ================= */
typedef struct {
    uint32_t h[8];
    uint64_t len;
    uint8_t  buf[64];
    size_t   buflen;
} sha256_ctx;

static const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
#define ROR(x,n) (((x)>>(n))|((x)<<(32-(n))))
static void sha256_block(sha256_ctx *c, const uint8_t *p) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[i*4]<<24 | (uint32_t)p[i*4+1]<<16 |
               (uint32_t)p[i*4+2]<<8 | (uint32_t)p[i*4+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15],7) ^ ROR(w[i-15],18) ^ (w[i-15]>>3);
        uint32_t s1 = ROR(w[i-2],17) ^ ROR(w[i-2],19) ^ (w[i-2]>>10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint32_t a=c->h[0],b=c->h[1],cc=c->h[2],d=c->h[3],e=c->h[4],f=c->h[5],g=c->h[6],h=c->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ROR(e,6) ^ ROR(e,11) ^ ROR(e,25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + K256[i] + w[i];
        uint32_t S0 = ROR(a,2) ^ ROR(a,13) ^ ROR(a,22);
        uint32_t mj = (a & b) ^ (a & cc) ^ (b & cc);
        uint32_t t2 = S0 + mj;
        h=g; g=f; f=e; e=d+t1; d=cc; cc=b; b=a; a=t1+t2;
    }
    c->h[0]+=a; c->h[1]+=b; c->h[2]+=cc; c->h[3]+=d;
    c->h[4]+=e; c->h[5]+=f; c->h[6]+=g; c->h[7]+=h;
}
static void sha256_init(sha256_ctx *c) {
    c->h[0]=0x6a09e667; c->h[1]=0xbb67ae85; c->h[2]=0x3c6ef372; c->h[3]=0xa54ff53a;
    c->h[4]=0x510e527f; c->h[5]=0x9b05688c; c->h[6]=0x1f83d9ab; c->h[7]=0x5be0cd19;
    c->len = 0; c->buflen = 0;
}
static void sha256_update(sha256_ctx *c, const uint8_t *p, size_t n) {
    c->len += n;
    while (n) {
        size_t take = 64 - c->buflen;
        if (take > n) take = n;
        memcpy(c->buf + c->buflen, p, take);
        c->buflen += take; p += take; n -= take;
        if (c->buflen == 64) { sha256_block(c, c->buf); c->buflen = 0; }
    }
}
static void sha256_final(sha256_ctx *c, uint8_t out[32]) {
    uint64_t bits = c->len * 8;
    uint8_t pad = 0x80;
    sha256_update(c, &pad, 1);
    uint8_t z = 0;
    while (c->buflen != 56) sha256_update(c, &z, 1);
    uint8_t lenb[8];
    for (int i = 0; i < 8; i++) lenb[i] = (uint8_t)(bits >> (56 - 8*i));
    sha256_update(c, lenb, 8);
    for (int i = 0; i < 8; i++) {
        out[i*4]   = (uint8_t)(c->h[i] >> 24);
        out[i*4+1] = (uint8_t)(c->h[i] >> 16);
        out[i*4+2] = (uint8_t)(c->h[i] >> 8);
        out[i*4+3] = (uint8_t)(c->h[i]);
    }
}
/* ================= box codec ================= */
#define BOX_HDR 40u /* magic4 + ver1 + kind1 + sha32 + n2 */
#define BOX_MAX (16u * 1024u)

typedef struct {
    uint8_t domain;
    uint16_t concept;
    uint8_t layer;
    char term[96];
    char gloss[512];
    char formula[256];
} mint_t;

static uint8_t *read_all(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n + 1);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    b[n] = 0;
    *len = (size_t)n;
    return b;
}

static int load_mints(const char *path, mint_t *m, int cap, int *out_n) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char line[1024];
    int n = 0;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        size_t l = strlen(line);
        while (l && (line[l-1] == '\n' || line[l-1] == '\r')) line[--l] = 0;
        if (n >= cap) { fclose(f); return -1; }
        mint_t *x = &m[n];
        memset(x, 0, sizeof(*x));
        char *fields[6];
        int nf = 0;
        char *p = line;
        fields[nf++] = p;
        while (*p && nf < 6) { if (*p == '|') { *p = 0; fields[nf++] = p + 1; } p++; }
        if (nf < 5) { fclose(f); return -1; }
        x->domain = (uint8_t)atoi(fields[0]);
        x->concept = (uint16_t)atoi(fields[1]);
        x->layer = (uint8_t)atoi(fields[2]);
        snprintf(x->term, sizeof(x->term), "%s", fields[3]);
        snprintf(x->gloss, sizeof(x->gloss), "%s", fields[4]);
        if (nf >= 6) snprintf(x->formula, sizeof(x->formula), "%s", fields[5]);
        /* domain is uint8_t (0..255 by type) — no upper guard needed */
        if (x->concept > 999 || x->layer < 1 || x->layer > 5 ||
            !x->term[0] || strlen(x->term) > 95 || strlen(x->gloss) > 511) {
            fclose(f);
            return -2;
        }
        n++;
    }
    fclose(f);
    *out_n = n;
    return 0;
}

static size_t box_build(const uint8_t base_sha[32], const mint_t *m, int n,
                        uint8_t *out, size_t cap) {
    size_t pos = 0;
    memcpy(out + pos, "VNDL", 4); pos += 4;
    out[pos++] = 1;              /* version */
    out[pos++] = 0;              /* kind: mints */
    memcpy(out + pos, base_sha, 32); pos += 32;
    out[pos++] = (uint8_t)(n & 0xff);
    out[pos++] = (uint8_t)((n >> 8) & 0xff);
    for (int i = 0; i < n; i++) {
        size_t tl = strlen(m[i].term), gl = strlen(m[i].gloss), fl = strlen(m[i].formula);
        if (tl > 95 || gl > 511 || fl > 255) return 0;
        if (pos + 7 + tl + gl + fl + 64 > cap) return 0;
        out[pos++] = m[i].domain;
        out[pos++] = (uint8_t)(m[i].concept & 0xff);
        out[pos++] = (uint8_t)((m[i].concept >> 8) & 0xff);
        out[pos++] = m[i].layer;
        out[pos++] = (uint8_t)tl;
        memcpy(out + pos, m[i].term, tl); pos += tl;
        out[pos++] = (uint8_t)(gl & 0xff);
        out[pos++] = (uint8_t)((gl >> 8) & 0xff);
        memcpy(out + pos, m[i].gloss, gl); pos += gl;
        out[pos++] = (uint8_t)fl;
        memcpy(out + pos, m[i].formula, fl); pos += fl;
    }
    size_t payload_end = pos;
    uint8_t h[32];
    sha256_ctx c;
    sha256_init(&c); sha256_update(&c, out, payload_end); sha256_final(&c, h);
    memcpy(out + pos, h, 32); pos += 32;
    /* 32 decimal digits from sha256[0..7] (two %010u of the two LE u32s) */
    char digits[33];
    uint32_t lo = (uint32_t)h[0] | (uint32_t)h[1]<<8 | (uint32_t)h[2]<<16 | (uint32_t)h[3]<<24;
    uint32_t hi = (uint32_t)h[4] | (uint32_t)h[5]<<8 | (uint32_t)h[6]<<16 | (uint32_t)h[7]<<24;
    snprintf(digits, sizeof(digits), "%010u%010u%010u%02u",
             lo, hi, (unsigned)(lo ^ hi), (unsigned)(h[8] % 100u));
    memcpy(out + pos, digits, 32); pos += 32;
    uint8_t chk = on_verhoeff_digit(digits, 32);
    if (chk > 9) return 0;
    out[pos++] = chk;
    return pos;
}

static int box_parse(const uint8_t *b, size_t len, uint8_t base_sha_out[32],
                     mint_t *m, int cap, int *out_n) {
    if (len < BOX_HDR + 32 + 32 + 1) return -1;
    if (memcmp(b, "VNDL", 4) != 0) return -2;
    if (b[4] != 1 || b[5] != 0) return -3;
    memcpy(base_sha_out, b + 6, 32);
    int n = b[38] | (b[39] << 8);
    if (n < 0 || n > cap) return -4;
    size_t pos = BOX_HDR;
    for (int i = 0; i < n; i++) {
        if (pos + 5 > len) return -5;
        mint_t *x = &m[i];
        memset(x, 0, sizeof(*x));
        x->domain = b[pos++];
        x->concept = (uint16_t)(b[pos] | (b[pos+1] << 8)); pos += 2;
        x->layer = b[pos++];
        uint8_t tl = b[pos++];
        if (pos + tl + 2 > len || tl > 95) return -5;
        memcpy(x->term, b + pos, tl); pos += tl;
        uint16_t gl = (uint16_t)(b[pos] | (b[pos + 1] << 8)); pos += 2;
        if (pos + gl + 1 > len || gl > 511) return -5;
        memcpy(x->gloss, b + pos, gl); pos += gl;
        uint8_t fl = b[pos++];
        if (pos + fl > len) return -5;
        memcpy(x->formula, b + pos, fl); pos += fl;
    }
    size_t payload_end = pos;
    if (payload_end + 32 + 32 + 1 != len) return -6;
    uint8_t h[32];
    sha256_ctx c;
    sha256_init(&c); sha256_update(&c, b, payload_end); sha256_final(&c, h);
    if (memcmp(h, b + payload_end, 32) != 0) return -7;          /* SHA-256 */
    char digits[33];
    memcpy(digits, b + payload_end + 32, 32);
    digits[32] = 0;
    if (on_verhoeff_digit(digits, 32) != b[len - 1]) return -8;  /* Verhoeff */
    *out_n = n;
    return 0;
}

/* ================= commands ================= */
static int cmd_pack(const char *base, const char *mints_path, const char *out_path) {
    size_t base_len = 0;
    uint8_t *base_bytes = read_all(base, &base_len);
    if (!base_bytes) { fprintf(stderr, "offline_delta: cannot read base %s\n", base); return 1; }
    uint8_t base_sha[32];
    {
        sha256_ctx c; uint8_t h[32];
        sha256_init(&c); sha256_update(&c, base_bytes, base_len); sha256_final(&c, h);
        memcpy(base_sha, h, 32);
    }
    free(base_bytes);
    static mint_t mints[256];
    int n = 0;
    int rc = load_mints(mints_path, mints, 256, &n);
    if (rc != 0) { fprintf(stderr, "offline_delta: bad mints file (rc=%d)\n", rc); return 1; }
    static uint8_t box[BOX_MAX];
    size_t blen = box_build(base_sha, mints, n, box, sizeof(box));
    if (blen == 0 || blen > BOX_MAX) { fprintf(stderr, "offline_delta: box build failed\n"); return 1; }
    FILE *o = fopen(out_path, "wb");
    if (!o) { fprintf(stderr, "offline_delta: cannot write %s\n", out_path); return 1; }
    fwrite(box, 1, blen, o);
    fclose(o);
    printf("{\"ok\":1,\"box\":\"%s\",\"bytes\":%zu,\"mints\":%d}\n", out_path, blen, n);
    return 0;
}

static int cmd_verify(const char *box_path, const char *base) {
    size_t box_len = 0, base_len = 0;
    uint8_t *box = read_all(box_path, &box_len);
    if (!box) { fprintf(stderr, "offline_delta: cannot read box\n"); return 1; }
    uint8_t *base_bytes = read_all(base, &base_len);
    if (!base_bytes) { fprintf(stderr, "offline_delta: cannot read base\n"); free(box); return 1; }
    static mint_t mints[256];
    int n = 0;
    uint8_t base_sha[32];
    int rc = box_parse(box, box_len, base_sha, mints, 256, &n);
    free(box);
    if (rc != 0) {
        printf("{\"ok\":0,\"stage\":\"box_parse\",\"rc\":%d}\n", rc);
        free(base_bytes);
        return 1;
    }
    uint8_t h[32];
    sha256_ctx c;
    sha256_init(&c); sha256_update(&c, base_bytes, base_len); sha256_final(&c, h);
    free(base_bytes);
    if (memcmp(h, base_sha, 32) != 0) {
        printf("{\"ok\":0,\"stage\":\"base_sha256\"}\n");
        return 1;
    }
    printf("{\"ok\":1,\"mints\":%d,\"box_bytes\":%zu,\"verhoeff\":\"pass\","
           "\"sha256\":\"pass\",\"base\":\"match\"}\n", n, box_len);
    return 0;
}

static void derive_seed48(const char *str, uint8_t out[48]) {
    uint8_t h1[32], h2[32];
    sha3_256((const uint8_t *)str, strlen(str), h1);
    sha3_256(h1, 32, h2);
    memcpy(out, h1, 32);
    memcpy(out + 32, h2, 16);
}

static int json_escape(const char *s, char *out, size_t cap) {
    size_t o = 0;
    for (; *s && o + 7 < cap; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') { out[o++] = '\\'; out[o++] = (char)ch; }
        else if (ch < 0x20) { o += (size_t)snprintf(out + o, cap - o, "\\u%04x", ch); }
        else out[o++] = (char)ch;
    }
    out[o] = 0;
    return (int)o;
}

static int cmd_emit_batch(const char *box_path, const char *base, const char *seed,
                          const char *out_path) {
    size_t box_len = 0, base_len = 0;
    uint8_t *box = read_all(box_path, &box_len);
    if (!box) { fprintf(stderr, "offline_delta: cannot read box\n"); return 1; }
    uint8_t *base_bytes = read_all(base, &base_len);
    if (!base_bytes) { fprintf(stderr, "offline_delta: cannot read base\n"); free(box); return 1; }
    static mint_t mints[256];
    int n = 0;
    uint8_t base_sha[32];
    int rc = box_parse(box, box_len, base_sha, mints, 256, &n);
    free(box);
    if (rc != 0) { fprintf(stderr, "offline_delta: box invalid (rc=%d)\n", rc); return 1; }
    {
        uint8_t h[32];
        sha256_ctx c;
        sha256_init(&c); sha256_update(&c, base_bytes, base_len); sha256_final(&c, h);
        if (memcmp(h, base_sha, 32) != 0) {
            fprintf(stderr, "offline_delta: base sha256 mismatch (fail-closed)\n");
            return 1;
        }
    }
    /* Sign the index of the base lexicon exactly as T1 quarantine verifies it. */
    static omni_lexicon_t lx;
    memset(&lx, 0, sizeof(lx));
    ol_init(&lx, "");
    if (ol_load_mem(&lx, (const char *)base_bytes, base_len) != 0) {
        fprintf(stderr, "offline_delta: base lexicon parse failed\n");
        return 1;
    }
    uint8_t seed48[48], pk[SLH_PK_BYTES];
    static slh_sig_t sig;
    derive_seed48(seed, seed48);
    if (ol_sign_index(&lx, seed48, pk, sig.raw) != 0) {
        fprintf(stderr, "offline_delta: sign failed\n");
        return 1;
    }
    char pk_hex[65];
    for (int i = 0; i < 32; i++) sprintf(pk_hex + 2*i, "%02x", pk[i]);
    pk_hex[64] = 0;
    static const char b64[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static char sig_b64[24000];
    size_t bo = 0;
    for (size_t i = 0; i < SLH_SIG_BYTES; i += 3) {
        uint32_t v = (uint32_t)sig.raw[i] << 16;
        if (i + 1 < SLH_SIG_BYTES) v |= (uint32_t)sig.raw[i + 1] << 8;
        if (i + 2 < SLH_SIG_BYTES) v |= sig.raw[i + 2];
        sig_b64[bo++] = b64[(v >> 18) & 63];
        sig_b64[bo++] = b64[(v >> 12) & 63];
        sig_b64[bo++] = (i + 1 < SLH_SIG_BYTES) ? b64[(v >> 6) & 63] : '=';
        sig_b64[bo++] = (i + 2 < SLH_SIG_BYTES) ? b64[v & 63] : '=';
    }
    sig_b64[bo] = 0;

    static char base_json[262144];
    char esc[1024];
    size_t o = 0;
    o += (size_t)snprintf(base_json + o, sizeof(base_json) - o,
        "{\"version\":\"9.0.0-omni\",\"spdx\":\"MIT\",\"source\":\"vinext-sync-offline\",\"base\":\"");
    for (size_t i = 0; i < base_len && o + 8 < sizeof(base_json); i++) {
        unsigned char ch = base_bytes[i];
        if (ch == '"' || ch == '\\') { base_json[o++] = '\\'; base_json[o++] = (char)ch; }
        else if (ch == '\n') { base_json[o++] = '\\'; base_json[o++] = 'n'; }
        else if (ch == '\r') { base_json[o++] = '\\'; base_json[o++] = 'r'; }
        else if (ch < 0x20) { o += (size_t)snprintf(base_json + o, sizeof(base_json) - o, "\\u%04x", ch); }
        else base_json[o++] = (char)ch;
    }
    o += (size_t)snprintf(base_json + o, sizeof(base_json) - o, "\",\"mints\":[");
    char gesc[1100], fesc[600];
    for (int i = 0; i < n; i++) {
        if (i) base_json[o++] = ',';
        json_escape(mints[i].term, esc, sizeof(esc));
        json_escape(mints[i].gloss, gesc, sizeof(gesc));
        o += (size_t)snprintf(base_json + o, sizeof(base_json) - o,
            "{\"domain\":%u,\"concept\":%u,\"layer\":%u,\"term\":\"%s\",\"gloss\":\"%s\"",
            (unsigned)mints[i].domain, (unsigned)mints[i].concept,
            (unsigned)mints[i].layer, esc, gesc);
        if (mints[i].formula[0]) {
            json_escape(mints[i].formula, fesc, sizeof(fesc));
            o += (size_t)snprintf(base_json + o, sizeof(base_json) - o, ",\"formula\":\"%s\"", fesc);
        }
        base_json[o++] = '}';
    }
    o += (size_t)snprintf(base_json + o, sizeof(base_json) - o,
        "],\"pk\":\"%s\",\"sig\":\"%s\"}", pk_hex, sig_b64);
    base_json[o] = 0;

    FILE *outf = out_path ? fopen(out_path, "wb") : stdout;
    if (!out_path || !outf) { fprintf(stderr, "offline_delta: cannot write output\n"); return 1; }
    fwrite(base_json, 1, o, outf);
    if (out_path) fclose(outf);
    fprintf(stderr, "offline_delta: batch %zu B, %d mints, pk=%s\n", o, n, pk_hex);
    return 0;
}

/* Release artifact signing (v9.1 Item 4): SLH-DSA over arbitrary file bytes. */
static int cmd_sign_file(const char *file, const char *seed, const char *out_path) {
    size_t n = 0;
    uint8_t *buf = read_all(file, &n);
    if (!buf) { fprintf(stderr, "offline_delta: cannot read %s\n", file); return 1; }
    uint8_t seed48[48];
    static slh_sig_t sig;
    derive_seed48(seed, seed48);
    slh_pk_t pk_t; slh_sk_t sk;
    slh_keygen(seed48, &pk_t, &sk);
    if (slh_sign(&sk, NULL, buf, n, &sig) != 0) { fprintf(stderr, "sign failed\n"); return 1; }
    free(buf);
    char sig_path[1024];
    if (out_path) snprintf(sig_path, sizeof(sig_path), "%s", out_path);
    else snprintf(sig_path, sizeof(sig_path), "%s.slhsig", file);
    FILE *o = fopen(sig_path, "wb");
    if (!o) { fprintf(stderr, "cannot write %s\n", sig_path); return 1; }
    fwrite(sig.raw, 1, SLH_SIG_BYTES, o);
    fclose(o);
    char pk_hex[65];
    for (int i = 0; i < 32; i++) sprintf(pk_hex + 2*i, "%02x", pk_t.raw[i]);
    pk_hex[64] = 0;
    printf("{\"ok\":1,\"file\":\"%s\",\"sig\":\"%s\",\"pk\":\"%s\",\"bytes\":%zu}\n",
           file, sig_path, pk_hex, n);
    return 0;
}

static int cmd_verify_file(const char *file, const char *pk_hex, const char *sig_path) {
    size_t n = 0, sl = 0;
    uint8_t *buf = read_all(file, &n);
    uint8_t *sigb = read_all(sig_path, &sl);
    if (!buf || !sigb || sl != SLH_SIG_BYTES || strlen(pk_hex) != 64) {
        fprintf(stderr, "offline_delta: verify-file inputs invalid\n");
        return 1;
    }
    slh_pk_t pk;
    for (int i = 0; i < 32; i++) {
        unsigned v;
        if (sscanf(pk_hex + 2*i, "%2x", &v) != 1) return 1;
        pk.raw[i] = (uint8_t)v;
    }
    slh_sig_t sig;
    memcpy(sig.raw, sigb, SLH_SIG_BYTES);
    int okv = slh_verify(&pk, buf, n, &sig);
    free(buf); free(sigb);
    printf("{\"ok\":%d,\"scheme\":\"SLH-DSA-SHAKE-128f\"}\n", okv == 1 ? 1 : 0);
    return okv == 1 ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: offline_delta <pack|verify|emit-batch|sign-file|verify-file> --base F --box F [--mints F] [--seed S] [--out F]\n");
        return 2;
    }
    const char *base = NULL, *box = NULL, *mints = NULL, *out = NULL, *seed = NULL;
    const char *cmd = argv[1];
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--base") && i + 1 < argc) base = argv[++i];
        else if (!strcmp(argv[i], "--box") && i + 1 < argc) box = argv[++i];
        else if (!strcmp(argv[i], "--mints") && i + 1 < argc) mints = argv[++i];
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) out = argv[++i];
    }
    if (!strcmp(cmd, "pack")) {
        if (!base || !mints || !out) { fprintf(stderr, "pack needs --base --mints --out\n"); return 2; }
        return cmd_pack(base, mints, out);
    }
    if (!strcmp(cmd, "verify")) {
        if (!base || !box) { fprintf(stderr, "verify needs --box --base\n"); return 2; }
        return cmd_verify(box, base);
    }
    if (!strcmp(cmd, "emit-batch")) {
        if (!base || !box || !seed) { fprintf(stderr, "emit-batch needs --box --base --seed\n"); return 2; }
        return cmd_emit_batch(box, base, seed, out);
    }
    if (!strcmp(cmd, "sign-file")) {
        const char *file = NULL;
        for (int i = 2; i < argc; i++)
            if (!strcmp(argv[i], "--file") && i + 1 < argc) file = argv[++i];
        if (!file || !seed) { fprintf(stderr, "sign-file needs --file --seed\n"); return 2; }
        return cmd_sign_file(file, seed, out);
    }
    if (!strcmp(cmd, "verify-file")) {
        const char *file = NULL, *pk_hex = NULL;
        for (int i = 2; i < argc; i++) {
            if (!strcmp(argv[i], "--file") && i + 1 < argc) file = argv[++i];
            else if (!strcmp(argv[i], "--pk") && i + 1 < argc) pk_hex = argv[++i];
        }
        if (!file || !pk_hex || !box) { fprintf(stderr, "verify-file needs --file --pk --box <sig>\n"); return 2; }
        return cmd_verify_file(file, pk_hex, box);
    }
    fprintf(stderr, "unknown command: %s\n", cmd);
    return 2;
}
