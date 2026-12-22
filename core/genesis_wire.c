/* ViNext v10.0 — Pillar 2: GENESIS-WIRE (GWP-1.0) implementation.
 * See genesis_wire.h for the protocol spec and the DGM decision log. */
#include "genesis_wire.h"
#include "../core/omni_num.h"
#include "../security/security.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

/* ---------------------------------------------------------------- hex ---- */
static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void hex_encode(const uint8_t *in, size_t n, char *out) {
    static const char H[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i]     = H[in[i] >> 4];
        out[2 * i + 1] = H[in[i] & 0xF];
    }
    out[2 * n] = '\0';
}

static int hex_decode(const char *hex, uint8_t *out, size_t out_cap) {
    size_t n = strlen(hex);
    if ((n & 1u) != 0 || n / 2u > out_cap) return -1;
    for (size_t i = 0; i < n / 2u; i++) {
        int hi = hex_val(hex[2 * i]), lo = hex_val(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return (int)(n / 2u);
}

/* ------------------------------------------------------------- escape ---- */
/* Escape only what breaks the '|'-delimited line: % | CR LF.
 * '%' is escaped first so percent-decoding is always lossless. */
static size_t body_escape(const char *raw, char *out, size_t cap) {
    static const char *hexd = "0123456789ABCDEF";
    size_t o = 0;
    for (size_t i = 0; raw[i] != '\0'; i++) {
        unsigned char c = (unsigned char)raw[i];
        int special = (c == '%' || c == '|' || c == '\r' || c == '\n');
        size_t need = special ? 3u : 1u;
        if (o + need + 1u > cap) return 0;
        if (special) {
            out[o++] = '%';
            out[o++] = hexd[c >> 4];
            out[o++] = hexd[c & 0xF];
        } else {
            out[o++] = (char)c;
        }
    }
    out[o] = '\0';
    return o;
}

/* Returns 0 = ok, -1 = malformed escape. NUL-terminates out. */
static int body_unescape(const char *esc, char *out, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; esc[i] != '\0';) {
        if (esc[i] == '%') {
            int hi = hex_val(esc[i + 1]), lo = hex_val(esc[i + 2]);
            if (hi < 0 || lo < 0 || esc[i + 1] == '\0' || esc[i + 2] == '\0')
                return -1;
            if (o + 1u >= cap) return -1;
            out[o++] = (char)((hi << 4) | lo);
            i += 3u;
        } else {
            if (o + 1u >= cap) return -1;
            out[o++] = esc[i++];
        }
    }
    out[o] = '\0';
    return 0;
}

/* ------------------------------------------------------------- digest ---- */
void gwp_digest_digits(const char *kind, uint64_t seq,
                       const char *body_raw, char digits[GWP_DIGITS]) {
    /* preimage = "GWP1" || kind || dec(seq) || 0x00 || body_raw */
    uint8_t pre[4u + GWP_KIND_LEN + 24u + 1u + GWP_BODY_MAX];
    size_t n = 0;
    memcpy(pre + n, "GWP1", 4); n += 4;
    memcpy(pre + n, kind, GWP_KIND_LEN); n += GWP_KIND_LEN;
    char seqd[24];
    int w = snprintf(seqd, sizeof(seqd), "%llu", (unsigned long long)seq);
    if (w < 0) w = 0;
    memcpy(pre + n, seqd, (size_t)w); n += (size_t)w;
    pre[n++] = 0x00;
    size_t bl = strlen(body_raw);
    memcpy(pre + n, body_raw, bl); n += bl;

    uint8_t d[32];
    sha3_256(pre, n, d);
    for (size_t i = 0; i < 24u; i++) {          /* 24 B -> 72 digits */
        digits[3 * i]     = (char)('0' + d[i] / 100u);
        digits[3 * i + 1] = (char)('0' + (d[i] / 10u) % 10u);
        digits[3 * i + 2] = (char)('0' + d[i] % 10u);
    }
}

int gwp_kind_valid(const char kind[GWP_KIND_LEN + 1u]) {
    if (!kind || strlen(kind) != GWP_KIND_LEN) return 0;
    for (size_t i = 0; i < GWP_KIND_LEN; i++) {
        if (kind[i] < 'A' || kind[i] > 'Z') return 0;
    }
    return 1;
}

/* --------------------------------------------------------------- seal ---- */
/* c1c2 = chained Verhoeff over (dec(seq) || D72). */
static int seal_digits(const char *seqd, const char *dig, char out3[4]) {
    char chk[24u + GWP_DIGITS + 1u];
    size_t sl = strlen(seqd);
    if (sl > 24u) return -1;
    memcpy(chk, seqd, sl);
    memcpy(chk + sl, dig, GWP_DIGITS);
    size_t cl = sl + GWP_DIGITS;
    uint8_t c1 = on_verhoeff_digit(chk, cl);
    if (c1 > 9u) return -1;
    chk[cl] = (char)('0' + c1);
    uint8_t c2 = on_verhoeff_digit(chk, cl + 1u);
    if (c2 > 9u) return -1;
    out3[0] = (char)('0' + c1);
    out3[1] = (char)('0' + c2);
    out3[2] = '\0';
    return 0;
}

/* -------------------------------------------------------------- build ---- */
int gwp_build(const char *kind, uint64_t seq, const char *body,
              char *out, size_t cap) {
    if (!kind || !body || !out) return -1;
    if (!gwp_kind_valid(kind)) return -2;
    if (strlen(body) >= GWP_BODY_MAX) return -3;

    char esc[GWP_BODY_MAX * 3u + 4u];
    if (body_escape(body, esc, sizeof(esc)) == 0 && body[0] != '\0') return -4;

    char seqd[24];
    int w = snprintf(seqd, sizeof(seqd), "%llu", (unsigned long long)seq);
    if (w <= 0 || (size_t)w >= sizeof(seqd)) return -5;

    char dig[GWP_DIGITS + 1u];
    gwp_digest_digits(kind, seq, body, dig);
    dig[GWP_DIGITS] = '\0';

    char seal[4];
    if (seal_digits(seqd, dig, seal) != 0) return -6;

    w = snprintf(out, cap, "GWP1|%s|%s|%s|%s.%s",
                 kind, seqd, esc, dig, seal);
    if (w <= 0 || (size_t)w >= cap) return -7;
    return 0;
}

/* -------------------------------------------------------------- parse ---- */
/* Split line into fields on '|' (escaped bodies contain none). */
static int split_fields(const char *line, const char **f, size_t *fl, int maxf) {
    int n = 0;
    const char *p = line;
    while (*p != '\0' && n < maxf) {
        const char *bar = strchr(p, '|');
        f[n] = p;
        fl[n] = bar ? (size_t)(bar - p) : strlen(p);
        n++;
        if (!bar) break;
        p = bar + 1;
    }
    /* trailing empty field after final '|' would mean malformed */
    return n;
}

static int parse_base(const char *line, gwp_frame_t *out) {
    const char *f[5];
    size_t fl[5];
    int n = split_fields(line, f, fl, 5);
    if (n != 5) return -1;
    if (fl[0] != 4u || memcmp(f[0], "GWP1", 4) != 0) return -1;
    if (fl[1] != GWP_KIND_LEN) return -1;

    char kind[GWP_KIND_LEN + 1u];
    memcpy(kind, f[1], GWP_KIND_LEN);
    kind[GWP_KIND_LEN] = '\0';
    if (!gwp_kind_valid(kind)) return -1;

    if (fl[2] == 0 || fl[2] > 20u) return -1;
    char seqd[24];
    memcpy(seqd, f[2], fl[2]);
    seqd[fl[2]] = '\0';
    uint64_t seq = 0;
    for (size_t i = 0; i < fl[2]; i++) {
        if (seqd[i] < '0' || seqd[i] > '9') return -1;
        seq = seq * 10u + (uint64_t)(seqd[i] - '0');
    }

    /* body field: percent-encoded, must unescape */
    char esc[GWP_BODY_MAX * 3u + 4u];
    if (fl[3] >= sizeof(esc)) return -1;
    memcpy(esc, f[3], fl[3]);
    esc[fl[3]] = '\0';
    char body[GWP_BODY_MAX];
    if (body_unescape(esc, body, sizeof(body)) != 0) return -1;

    /* seal field: D72.c1c2 */
    if (fl[4] != GWP_DIGITS + 1u + 2u) return -1;
    if (f[4][GWP_DIGITS] != '.') return -1;
    char dig[GWP_DIGITS + 1u];
    memcpy(dig, f[4], GWP_DIGITS);
    dig[GWP_DIGITS] = '\0';
    for (size_t i = 0; i < GWP_DIGITS; i++)
        if (dig[i] < '0' || dig[i] > '9') return -1;
    char seal[4];
    if (seal_digits(seqd, dig, seal) != 0) return -1;
    if (memcmp(seal, f[4] + GWP_DIGITS + 1u, 2) != 0) return -1;

    /* full digest compare (integrity) */
    char expect[GWP_DIGITS + 1u];
    gwp_digest_digits(kind, seq, body, expect);
    expect[GWP_DIGITS] = '\0';
    if (memcmp(expect, dig, GWP_DIGITS) != 0) return -1;

    if (out) {
        memcpy(out->kind, kind, sizeof(kind));
        out->seq = seq;
        memcpy(out->body, body, strlen(body) + 1u);
        out->body_len = strlen(body);
    }
    return 0;
}

int gwp_parse(const char *line, gwp_frame_t *out) {
    if (!line || !out) return -1;
    if (strlen(line) >= GWP_LINE_MAX) return -1;
    /* A signed frame is NOT acceptable where a base frame is expected
     * unless the caller strips and verifies the signature first. */
    if (strstr(line, "|S:") != NULL) return -2;
    return parse_base(line, out);
}

int gwp_verify(const char *line) {
    gwp_frame_t tmp;
    return gwp_parse(line, &tmp);
}

/* ------------------------------------------------------------- replay ---- */
void gwp_replay_init(gwp_replay_t *r) {
    if (!r) return;
    memset(r, 0, sizeof(*r));
}

int gwp_replay_check(gwp_replay_t *r, uint64_t seq) {
    if (!r || seq == 0) {
        if (r) r->rejected_malformed++;
        return 0;
    }
    if (r->last_seq == 0) {           /* first frame: accept any seq >= 1 */
        r->last_seq = seq;
        r->accepted++;
        return 1;
    }
    if (seq <= r->last_seq || seq > r->last_seq + GWP_REPLAY_WIN) {
        r->rejected_replay++;
        return 0;
    }
    r->last_seq = seq;
    r->accepted++;
    return 1;
}

/* --------------------------------------------------------- SLH layer ----- */
int gwp_sign(const char *frame, const uint8_t seed48[48],
             char *out, size_t cap) {
    if (!frame || !seed48 || !out) return -1;
    if (strlen(frame) >= GWP_LINE_MAX) return -1;
    if (strstr(frame, "|S:") != NULL) return -2;   /* already signed */

    static slh_pk_t pk;
    static slh_sk_t sk;
    static slh_sig_t sig;
    slh_keygen(seed48, &pk, &sk);
    if (slh_sign(&sk, NULL, (const uint8_t *)frame, strlen(frame), &sig) != 0)
        return -3;

    char pkhex[2u * SLH_PK_BYTES + 1u];
    char sighex[2u * SLH_SIG_BYTES + 1u];
    hex_encode(pk.raw, SLH_PK_BYTES, pkhex);
    hex_encode(sig.raw, SLH_SIG_BYTES, sighex);

    int w = snprintf(out, cap, "%s|S:%s:%s", frame, pkhex, sighex);
    if (w <= 0 || (size_t)w >= cap) return -4;
    return 0;
}

int gwp_verify_signed(const char *line, const char *pk_hex,
                      const char *sig_hex) {
    if (!line || !pk_hex || !sig_hex) return -1;
    const char *mark = strstr(line, "|S:");
    if (!mark) return -2;

    size_t base_len = (size_t)(mark - line);
    if (base_len == 0 || base_len >= GWP_LINE_MAX) return -2;

    /* extract pk/sig carried on the line */
    const char *carried = mark + 3;
    const char *colon = strchr(carried, ':');
    if (!colon) return -3;
    char line_pk[2u * SLH_PK_BYTES + 1u];
    size_t pk_len = (size_t)(colon - carried);
    if (pk_len != 2u * SLH_PK_BYTES) return -3;
    memcpy(line_pk, carried, pk_len);
    line_pk[pk_len] = '\0';
    const char *line_sig = colon + 1;
    if (strlen(line_sig) != 2u * SLH_SIG_BYTES) return -3;

    /* carried pk must equal the caller's trusted pk, and sig must match */
    if (strcasecmp(pk_hex, line_pk) != 0) return -4;
    if (strcasecmp(sig_hex, line_sig) != 0) return -4;

    uint8_t pk[SLH_PK_BYTES], sig[SLH_SIG_BYTES];
    if (hex_decode(pk_hex, pk, sizeof(pk)) != (int)SLH_PK_BYTES) return -5;
    if (hex_decode(sig_hex, sig, sizeof(sig)) != (int)SLH_SIG_BYTES) return -5;

    /* base frame must verify structurally first (fail-closed cheap gate) */
    char base[GWP_LINE_MAX];
    memcpy(base, line, base_len);
    base[base_len] = '\0';
    gwp_frame_t fr;
    if (gwp_parse(base, &fr) != 0) return -6;

    slh_pk_t vp; slh_sig_t vs;
    memcpy(vp.raw, pk, SLH_PK_BYTES);
    memcpy(vs.raw, sig, SLH_SIG_BYTES);
    if (slh_verify(&vp, (const uint8_t *)base, base_len, &vs) != 1)
        return -7;   /* pq_sig convention: 1 = valid, 0 = invalid */
    return 0;
}
