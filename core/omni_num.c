#include "omni_num.h"
#include <stdio.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Verhoeff dihedral-group D5 checksum (Jacobsen, 2018 tables).
 * A single digit 0..9; the wire uses two *chained* digits (KK = 00..99):
 *   c1 = V(digits),  c2 = V(digits || c1)
 * so the pair rejects every single-digit error plus most adjacent
 * transpositions across the header/payload boundary as well.
 * ------------------------------------------------------------------------ */
static const uint8_t VO_D[10][10] = {
    {0,1,2,3,4,5,6,7,8,9},
    {1,2,3,4,0,6,7,8,9,5},
    {2,3,4,0,1,7,8,9,5,6},
    {3,4,0,1,2,8,9,5,6,7},
    {4,0,1,2,3,9,5,6,7,8},
    {5,9,8,7,6,0,4,3,2,1},
    {6,5,9,8,7,1,0,4,3,2},
    {7,6,5,9,8,2,1,0,4,3},
    {8,7,6,5,9,3,2,1,0,4},
    {9,8,7,6,5,4,3,2,1,0}
};
static const uint8_t VO_P[8][10] = {
    {0,1,2,3,4,5,6,7,8,9},
    {1,5,7,6,2,8,3,0,9,4},
    {5,8,0,3,7,9,6,1,4,2},
    {8,9,1,6,0,4,3,5,2,7},
    {9,4,5,3,1,2,6,8,7,0},
    {4,2,8,6,5,7,3,9,0,1},
    {2,7,9,3,8,0,6,4,1,5},
    {7,0,4,6,9,1,3,2,5,8}
};
/* VO_D[c][VO_INV[c]] == 0 for every c (dihedral inverses). */
static const uint8_t VO_INV[10] = {0,4,3,2,1,5,6,7,8,9};

/* Canonical fold (Verhoeff): p-index = position from the RIGHT (0-based),
 * the formulation used by the reference implementations. A string including
 * its trailing check digit validates iff the fold ends at 0. */
static int vo_fold(const char *digits, size_t n) {
    int c = 0;
    for (size_t i = 0; i < n; i++) {
        if (digits[i] < '0' || digits[i] > '9') return -1;
        size_t r = n - 1u - i; /* distance from the right edge */
        c = VO_D[c][VO_P[r % 8u][(size_t)(digits[i] - '0')]];
    }
    return c;
}

uint8_t on_verhoeff_digit(const char *digits, size_t n) {
    if (!digits) return 0xFF;
    /* The appended check digit will sit at r=0 (P[0] = identity), so we fold
     * the message with r = n..1 and take the dihedral inverse. */
    int c = 0;
    for (size_t i = 0; i < n; i++) {
        if (digits[i] < '0' || digits[i] > '9') return 0xFF;
        size_t pidx = (n - i) % 8u;
        c = VO_D[c][VO_P[pidx][(size_t)(digits[i] - '0')]];
    }
    if (c < 0 || c > 9) return 0xFF;
    return VO_INV[c];
}

int on_verhoeff_valid(const char *digits, size_t n) {
    if (!digits || n == 0) return 0;
    return vo_fold(digits, n) == 0;
}

/* Guard against accidental reliance on the inverse table (kept for symmetry
 * with the reference implementation and future single-digit repair). */
uint8_t on_verhoeff_inverse(uint8_t d) { return d < 10 ? VO_INV[d] : 0xFF; }

/* ---------------------------------------------------------------------------
 * Lossless base-256 <-> base-1000 conversion (payload section).
 * ------------------------------------------------------------------------ */
static uint16_t b1000_divmod(uint8_t *buf, size_t len) {
    uint32_t rem = 0;
    for (size_t i = 0; i < len; i++) {
        uint32_t cur = rem * 256u + buf[i];
        buf[i] = (uint8_t)(cur / 1000u);
        rem = cur % 1000u;
    }
    return (uint16_t)rem;
}

static int bytes_to_b1000(const uint8_t *in, size_t len,
                          uint16_t *digits, size_t dig_cap, size_t *dig_out) {
    uint8_t tmp[ON_PAYLOAD_MAX];
    if (len == 0 || len > ON_PAYLOAD_MAX) return -1;
    memcpy(tmp, in, len);
    size_t n = 0;
    for (;;) {
        uint16_t r = b1000_divmod(tmp, len);
        if (n >= dig_cap) return -1;
        digits[n++] = r;
        int all_zero = 1;
        for (size_t i = 0; i < len; i++) {
            if (tmp[i]) { all_zero = 0; break; }
        }
        if (all_zero) break;
    }
    for (size_t i = 0; i < n / 2; i++) {
        uint16_t t = digits[i];
        digits[i] = digits[n - 1u - i];
        digits[n - 1u - i] = t;
    }
    *dig_out = n;
    return 0;
}

static int b1000_to_bytes(const uint16_t *digits, size_t n,
                          uint8_t *out, size_t len) {
    if (n == 0 || len == 0 || len > ON_PAYLOAD_MAX) return -1;
    memset(out, 0, len);
    for (size_t i = 0; i < n; i++) {
        if (digits[i] > 999u) return -1;
        uint32_t carry = digits[i];
        for (size_t j = len; j-- > 0;) {
            uint32_t cur = (uint32_t)out[j] * 1000u + carry;
            out[j] = (uint8_t)(cur & 0xFFu);
            carry = cur >> 8;
        }
        if (carry != 0) return -1; /* value >= 256^len: malformed wire */
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * NUM-3 encode / decode / verify
 * ------------------------------------------------------------------------ */
static int parse_digits(const char *s, size_t n, unsigned *v) {
    unsigned acc = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        acc = acc * 10u + (unsigned)(s[i] - '0');
    }
    *v = acc;
    return 0;
}

int on_encode(const on_code_t *c, char *out, size_t cap) {
    if (!c || !out) return -1;
    /* c->domain is uint8_t: always < ON_DOMAIN_COUNT(256) — no check needed. */
    if (c->concept > 999u || c->structure > 999u || c->param > 999u) return -1;
    if (c->payload_len > ON_PAYLOAD_MAX) return -1;

    uint16_t digs[1024];
    size_t nd = 0;
    if (c->payload_len > 0) {
        if (bytes_to_b1000(c->payload, c->payload_len, digs, 1024, &nd) != 0) return -1;
        if (nd == 0 || nd > 999u) return -1;
    }

    /* Canonical digit string covered by the chained Verhoeff checksum. */
    char chk[2600];
    int w = snprintf(chk, sizeof(chk), "%u%03u%03u%03u",
                     (unsigned)c->domain, (unsigned)c->concept,
                     (unsigned)c->structure, (unsigned)c->param);
    if (w < 0 || (size_t)w >= sizeof(chk)) return -1;
    size_t cl = (size_t)w;
    if (c->payload_len > 0) {
        w = snprintf(chk + cl, sizeof(chk) - cl, "%03u%03u",
                     (unsigned)c->payload_len, (unsigned)nd);
        if (w < 0 || (size_t)w >= sizeof(chk) - cl) return -1;
        cl += (size_t)w;
        for (size_t i = 0; i < nd; i++) {
            w = snprintf(chk + cl, sizeof(chk) - cl, "%03u", (unsigned)digs[i]);
            if (w < 0 || (size_t)w >= sizeof(chk) - cl) return -1;
            cl += (size_t)w;
        }
    }
    uint8_t c1 = on_verhoeff_digit(chk, cl);
    if (c1 > 9u) return -1;
    chk[cl] = (char)('0' + c1);
    uint8_t c2 = on_verhoeff_digit(chk, cl + 1u);
    if (c2 > 9u) return -1;

    char wire[ON_WIRE_MAX];
    w = snprintf(wire, sizeof(wire), "%u.%03u.%03u.%03u.%c%c",
                 (unsigned)c->domain, (unsigned)c->concept,
                 (unsigned)c->structure, (unsigned)c->param,
                 (char)('0' + c1), (char)('0' + c2));
    if (w < 0 || (size_t)w >= sizeof(wire)) return -1;
    size_t pos = (size_t)w;
    if (c->payload_len > 0) {
        w = snprintf(wire + pos, sizeof(wire) - pos, "~%03u.%03u.",
                     (unsigned)c->payload_len, (unsigned)nd);
        if (w < 0 || (size_t)w >= sizeof(wire) - pos) return -1;
        pos += (size_t)w;
        for (size_t i = 0; i < nd; i++) {
            w = snprintf(wire + pos, sizeof(wire) - pos, i ? ".%03u" : "%03u",
                         (unsigned)digs[i]);
            if (w < 0 || (size_t)w >= sizeof(wire) - pos) return -1;
            pos += (size_t)w;
        }
    }
    if (pos + 1u > cap) return -1;
    memcpy(out, wire, pos);
    out[pos] = '\0';
    return 0;
}

int on_decode(const char *wire, on_code_t *out) {
    if (!wire || !out) return -1;
    size_t len = strlen(wire);
    if (len < 16u || len >= ON_WIRE_MAX) return -1;

    const char *tilde = strchr(wire, '~');
    size_t head_len = tilde ? (size_t)(tilde - wire) : len;

    /* Header: D.CCC.SSS.PPP.KK */
    const char *f[5];
    size_t fl[5];
    size_t fi = 0;
    size_t i = 0;
    while (i < head_len && fi < 5u) {
        size_t s = i;
        while (i < head_len && wire[i] != '.') i++;
        if (i - s == 0) return -1;
        f[fi] = wire + s;
        fl[fi] = i - s;
        fi++;
        if (i < head_len) i++; /* skip '.' */
    }
    if (fi != 5u || i != head_len) return -1;
    if ((fl[0] < 1u || fl[0] > 3u) || fl[1] != 3u || fl[2] != 3u || fl[3] != 3u || fl[4] != 2u) return -1;

    unsigned dom, con, stru, par, kk;
    if (parse_digits(f[0], fl[0], &dom) || parse_digits(f[1], fl[1], &con) ||
        parse_digits(f[2], fl[2], &stru) || parse_digits(f[3], fl[3], &par) ||
        parse_digits(f[4], fl[4], &kk))
        return -1;
    unsigned k1 = kk / 10u, k2 = kk % 10u;
    if (dom >= ON_DOMAIN_COUNT || con > 999u || stru > 999u || par > 999u) return -1;

    /* Rebuild the checksum digit string (header digits, then payload digits). */
    char chk[2600];
    int w = snprintf(chk, sizeof(chk), "%u%03u%03u%03u",
                     dom, con, stru, par);
    if (w < 0 || (size_t)w >= sizeof(chk)) return -1;
    size_t cl = (size_t)w;

    size_t payload_len = 0, nd = 0;
    uint16_t digs[1024];
    if (tilde) {
        const char *p = tilde + 1;
        size_t rem = len - (size_t)(p - wire);
        if (rem < 8u) return -1; /* LLL.NNN. minimum */
        unsigned ll = 0, nn = 0;
        if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9' || p[2] < '0' || p[2] > '9' ||
            p[3] != '.' ||
            p[4] < '0' || p[4] > '9' || p[5] < '0' || p[5] > '9' || p[6] < '0' || p[6] > '9' ||
            p[7] != '.') return -1;
        parse_digits(p, 3, &ll);
        parse_digits(p + 4, 3, &nn);
        if (ll == 0 || ll > ON_PAYLOAD_MAX || nn == 0 || nn > 999u) return -1;
        const char *q = p + 8;
        size_t qrem = len - (size_t)(q - wire);
        if (qrem != nn * 4u - 1u) return -1; /* NNN clusters: "xxx(.yyy)*" */
        for (size_t k = 0; k < nn; k++) {
            /* Cluster k starts at offset 4k ("xxx(.yyy)*"); '.' precedes k>0. */
            const char *d3 = q + k * 4u;
            if (k > 0 && *(d3 - 1) != '.') return -1;
            unsigned dv;
            if (parse_digits(d3, 3, &dv) || dv > 999u) return -1;
            digs[k] = (uint16_t)dv;
        }
        payload_len = ll;
        nd = nn;
        w = snprintf(chk + cl, sizeof(chk) - cl, "%03u%03u",
                     (unsigned)payload_len, (unsigned)nd);
        if (w < 0 || (size_t)w >= sizeof(chk) - cl) return -1;
        cl += (size_t)w;
        for (size_t k = 0; k < nd; k++) {
            w = snprintf(chk + cl, sizeof(chk) - cl, "%03u", (unsigned)digs[k]);
            if (w < 0 || (size_t)w >= sizeof(chk) - cl) return -1;
            cl += (size_t)w;
        }
    }

    /* Verify chained checksum KK. */
    uint8_t e1 = on_verhoeff_digit(chk, cl);
    if (e1 > 9u || e1 != (uint8_t)k1) return -1;
    chk[cl] = (char)('0' + e1);
    uint8_t e2 = on_verhoeff_digit(chk, cl + 1u);
    if (e2 > 9u || e2 != (uint8_t)k2) return -1;

    memset(out, 0, sizeof(*out));
    out->domain = (uint8_t)dom;
    out->concept = (uint16_t)con;
    out->structure = (uint16_t)stru;
    out->param = (uint16_t)par;
    if (payload_len > 0) {
        if (b1000_to_bytes(digs, nd, out->payload, payload_len) != 0) return -1;
        out->payload_len = payload_len;
    }
    return 0;
}

int on_verify(const char *wire) {
    on_code_t tmp;
    return on_decode(wire, &tmp) == 0;
}

int on_encode_bytes(uint8_t domain, uint16_t concept, uint16_t structure,
                    uint16_t param, const void *bytes, size_t len,
                    char *out, size_t cap) {
    on_code_t c;
    memset(&c, 0, sizeof(c));
    c.domain = domain;
    c.concept = concept;
    c.structure = structure;
    c.param = param;
    if (len > ON_PAYLOAD_MAX) return -1;
    if (len > 0 && bytes) memcpy(c.payload, bytes, len);
    c.payload_len = len;
    return on_encode(&c, out, cap);
}

int on_decode_text(const char *wire, char *out, size_t cap) {
    on_code_t c;
    if (!out || cap == 0) return -1;
    if (on_decode(wire, &c) != 0) return -1;
    size_t n = c.payload_len;
    if (n + 1u > cap) n = cap - 1u;
    if (n > 0) memcpy(out, c.payload, n);
    out[n] = '\0';
    return (int)c.payload_len;
}

uint64_t on_est_tokens(size_t bytes) {
    return (uint64_t)((bytes + 3u) / 4u);
}

/* ---------------------------------------------------------------------------
 * 4-tier hyper-router (all static RAM, 0 malloc, MFOTL fail-closed audit)
 * ------------------------------------------------------------------------ */
static int ascii_ieq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}

void hyper_router_init(hyper_router_t *r) {
    if (!r) return;
    memset(r, 0, sizeof(*r));
    mfotl_init(&r->audit);
    r->next_handle = 1;
    snprintf(r->context, sizeof(r->context), "ctx0");
}

int hyper_router_add_entry(hyper_router_t *r, const char *key, const char *reply) {
    if (!r || !key || !reply || key[0] == '\0') return -1;
    if (strlen(key) >= sizeof(r->dict[0].key) || strlen(reply) >= sizeof(r->dict[0].reply))
        return -1;
    for (size_t i = 0; i < r->dict_len; i++) {
        if (strcmp(r->dict[i].key, key) == 0) {
            snprintf(r->dict[i].reply, sizeof(r->dict[i].reply), "%s", reply);
            return 0;
        }
    }
    if (r->dict_len >= ON_DICT_MAX) return -1;
    snprintf(r->dict[r->dict_len].key, sizeof(r->dict[0].key), "%s", key);
    snprintf(r->dict[r->dict_len].reply, sizeof(r->dict[0].reply), "%s", reply);
    r->dict_len++;
    return 0;
}

void hyper_router_set_context(hyper_router_t *r, const char *ctx, uint64_t now_ms) {
    if (!r || !ctx || ctx[0] == '\0') return;
    snprintf(r->context, sizeof(r->context), "%.23s", ctx);
    r->now_ms = now_ms;
    mfotl_record(&r->audit, now_ms, "ctx_enter", r->context);
}

static const on_dict_entry_t *dict_find(const hyper_router_t *r, const char *key) {
    for (size_t i = 0; i < r->dict_len; i++) {
        if (ascii_ieq(r->dict[i].key, key)) return &r->dict[i];
    }
    return NULL;
}

static on_handle_slot_t *handle_free_slot(hyper_router_t *r) {
    for (size_t i = 0; i < ON_HANDLE_MAX; i++) {
        if (!r->handles[i].used) return &r->handles[i];
    }
    /* Evict least-recently-touched slot (static buffer, never malloc). */
    on_handle_slot_t *victim = &r->handles[0];
    for (size_t i = 1; i < ON_HANDLE_MAX; i++) {
        if (r->handles[i].last_touch < victim->last_touch) victim = &r->handles[i];
    }
    return victim;
}

static int park_payload(hyper_router_t *r, const void *data, size_t len,
                        uint64_t now_ms, char *handle_out, size_t handle_cap) {
    if (!data || len == 0 || len > ON_HANDLE_BYTES) return -1;
    on_handle_slot_t *s = handle_free_slot(r);
    if (!s) return -1;
    uint16_t id = r->next_handle;
    r->next_handle = (uint16_t)(r->next_handle >= 999u ? 1u : r->next_handle + 1u);
    s->id = id;
    s->len = (uint16_t)len;
    s->used = 1;
    s->last_touch = now_ms;
    memcpy(s->data, data, len);
    snprintf(handle_out, handle_cap, "H:%03u", (unsigned)id);
    return 0;
}

const on_handle_slot_t *hyper_router_handle(const hyper_router_t *r, const char *handle) {
    if (!r || !handle) return NULL;
    unsigned id = 0;
    const char *p = handle;
    if ((p[0] == 'H' || p[0] == 'h') && p[1] == ':') p += 2;
    if (parse_digits(p, strlen(p), &id) != 0 || id > 999u) return NULL;
    for (size_t i = 0; i < ON_HANDLE_MAX; i++) {
        if (r->handles[i].used && r->handles[i].id == (uint16_t)id) return &r->handles[i];
    }
    return NULL;
}

static int payload_is_text(const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint8_t b = p[i];
        if (b == '\t' || b == '\n' || b == '\r') continue;
        if (b < 0x20u || b == 0x7Fu) return 0;
    }
    return 1;
}

on_tier_t hyper_router_route(hyper_router_t *r, const on_request_t *req, on_route_t *out) {
    if (!r || !req || !out) return ON_T3_CREATIVE;
    memset(out, 0, sizeof(*out));
    uint64_t now = req->now_ms ? req->now_ms : r->now_ms;
    r->now_ms = now;
    out->audit_ok = -1; /* only meaningful for T2 */

    /* ---- T0: ZTA bypass — dictionary phrases and verified NUM-3 codes ---- */
    if (req->text && req->text[0]) {
        const on_dict_entry_t *e = dict_find(r, req->text);
        if (e) {
            snprintf(out->local_reply, sizeof(out->local_reply), "%s", e->reply);
            out->tier = ON_T0_BYPASS;
            out->tokens_saved = on_est_tokens(strlen(req->text)) +
                                on_est_tokens(strlen(e->reply));
            r->t0_hits++;
            r->tokens_saved += out->tokens_saved;
            return ON_T0_BYPASS;
        }
        if (on_verify(req->text)) {
            /* Verified coordinate: decode in place, 0 LLM tokens. */
            on_code_t cc;
            char payload_text[ON_PAYLOAD_MAX + 1u];
            int plen = on_decode(req->text, &cc) == 0
                           ? on_decode_text(req->text, payload_text, sizeof(payload_text))
                           : -1;
            if (plen > 0 && payload_is_text((const uint8_t *)payload_text, (size_t)plen)) {
                snprintf(out->local_reply, sizeof(out->local_reply), "%.*s",
                         (int)sizeof(out->local_reply) - 1, payload_text);
            } else if (plen >= 0) {
                snprintf(out->local_reply, sizeof(out->local_reply),
                         "num3:domain=%u concept=%u structure=%u param=%u bytes=%d",
                         (unsigned)cc.domain, (unsigned)cc.concept,
                         (unsigned)cc.structure, (unsigned)cc.param, plen);
            } else {
                snprintf(out->local_reply, sizeof(out->local_reply), "num3:ok");
            }
            out->tier = ON_T0_BYPASS;
            out->tokens_saved = on_est_tokens(strlen(req->text)) +
                                on_est_tokens(strlen(out->local_reply));
            r->t0_hits++;
            r->tokens_saved += out->tokens_saved;
            return ON_T0_BYPASS;
        }
    }

    /* ---- T2: latent-HDC tunnel with MFOTL cross-context audit ---- */
    if (req->hdc) {
        int allowed = 1;
        if (req->origin_ctx && strcmp(req->origin_ctx, r->context) != 0) {
            /* Cross-context poisoning: vector born in another context. */
            allowed = 0;
            mfotl_record(&r->audit, now, "ctx_mismatch", req->origin_ctx);
        }
        if (allowed) {
            /* Existing MFOTL rule: net_send is forbidden shortly after
             * read_secret(target) — secrets must not tunnel sideways. */
            allowed = mfotl_check_agent_policy(&r->audit, now, "net_send", r->context);
        }
        if (allowed) {
            /* Fail-closed: the newest ctx_enter must still be our context. */
            for (int i = r->audit.len - 1; i >= 0; i--) {
                const mfotl_ev_t *ev = &r->audit.events[i];
                if (strcmp(ev->pred, "ctx_enter") == 0) {
                    if (strcmp(ev->arg, r->context) != 0) allowed = 0;
                    break;
                }
            }
        }
        out->tier = ON_T2_HDC_TUNNEL;
        if (allowed) {
            mfotl_record(&r->audit, now, "tunnel_ok", r->context);
            out->audit_ok = 1;
            out->tokens_saved = on_est_tokens(256); /* 2048-bit vector as text */
            r->t2_hits++;
            r->tokens_saved += out->tokens_saved;
        } else {
            mfotl_record(&r->audit, now, "tunnel_denied", r->context);
            out->audit_ok = 0;
            out->tokens_saved = 0;
            r->t2_denied++;
        }
        return ON_T2_HDC_TUNNEL;
    }

    /* ---- T1: out-of-context handle (park raw data in static RAM) ---- */
    size_t tlen = req->text ? strlen(req->text) : 0;
    int too_big_text = tlen >= ON_T1_TEXT_MIN;
    int too_big_blob = req->blob && req->blob_len >= ON_T1_BLOB_MIN;
    if (too_big_text || too_big_blob) {
        const void *data = req->blob ? req->blob : (const void *)req->text;
        size_t dlen = req->blob ? req->blob_len : tlen;
        if (dlen <= ON_HANDLE_BYTES &&
            park_payload(r, data, dlen, now, out->handle, sizeof(out->handle)) == 0) {
            out->tier = ON_T1_HANDLE;
            out->tokens_saved = on_est_tokens(dlen);
            r->t1_hits++;
            r->tokens_saved += out->tokens_saved;
            return ON_T1_HANDLE;
        }
        /* Cannot park (payload exceeds the static slot): fall through to T3. */
    }

    /* ---- T3: creative awakening — no local answer, wake the frontier AI ---- */
    out->tier = ON_T3_CREATIVE;
    out->awaken = 1;
    out->tokens_saved = 0;
    r->t3_hits++;
    return ON_T3_CREATIVE;
}

/* ---------------------------------------------------- EVOLVE-BLOCK ----- */
static on_block_t *block_find(hyper_router_t *r, const char *id) {
    if (!r || !id) return NULL;
    for (uint8_t i = 0; i < r->n_blocks; i++)
        if (strncmp(r->blocks[i].id, id, ON_BLOCK_ID_MAX) == 0)
            return &r->blocks[i];
    return NULL;
}

static const on_block_t *block_find_c(const hyper_router_t *r,
                                      const char *id) {
    if (!r || !id) return NULL;
    for (uint8_t i = 0; i < r->n_blocks; i++)
        if (strncmp(r->blocks[i].id, id, ON_BLOCK_ID_MAX) == 0)
            return &r->blocks[i];
    return NULL;
}

int hyper_router_block_add(hyper_router_t *r, const char *id,
                           uint8_t n_strat, uint8_t epsilon_pct) {
    if (!r || !id || !id[0] || strlen(id) >= ON_BLOCK_ID_MAX) return -1;
    if (n_strat < 2u || n_strat > ON_STRAT_MAX) return -2;
    if (epsilon_pct > 100u) return -3;
    if (block_find(r, id)) return 0;                /* idempotent */
    if (r->n_blocks >= ON_BLOCK_MAX) return -4;
    on_block_t *b = &r->blocks[r->n_blocks++];
    memset(b, 0, sizeof(*b));
    snprintf(b->id, sizeof(b->id), "%s", id);
    b->n_strat = n_strat;
    b->epsilon_pct = epsilon_pct;
    b->active = 0;
    return 0;
}

static uint8_t block_best_strat(const on_block_t *b) {
    /* Laplace-smoothed rate; ties keep the incumbent (fail-closed). */
    uint8_t best = b->active;
    double best_rate = -1.0;
    for (uint8_t s = 0; s < b->n_strat; s++) {
        uint32_t n = (uint32_t)b->ok[s] + b->fail[s] + 1u;
        double rate = ((double)b->ok[s] + 1.0) / (double)n;
        if (rate > best_rate + 1e-9) { best_rate = rate; best = s; }
    }
    return best;
}

int hyper_router_block_best(const hyper_router_t *r, const char *id,
                            uint8_t *strat_out) {
    if (!strat_out) return -1;
    const on_block_t *b = block_find_c(r, id);
    if (!b) return -2;
    *strat_out = block_best_strat(b);
    return 0;
}

int hyper_router_block_active(const hyper_router_t *r, const char *id,
                              uint8_t *strat_out) {
    if (!strat_out) return -1;
    const on_block_t *b = block_find_c(r, id);
    if (!b) return -2;
    *strat_out = b->active;
    return 0;
}

int hyper_router_block_observe(hyper_router_t *r, const char *id,
                               uint8_t strat, int ok, uint64_t rng) {
    on_block_t *b = block_find(r, id);
    if (!b) return -2;
    if (strat >= b->n_strat) return -3;
    if (ok) { if (b->ok[strat] < UINT16_MAX) b->ok[strat]++; }
    else    { if (b->fail[strat] < UINT16_MAX) b->fail[strat]++; }
    /* epsilon-greedy re-selection */
    if (b->epsilon_pct > 0u && (rng % 100u) < b->epsilon_pct) {
        /* explore: round-robin over strategies (deterministic cursor) */
        for (uint8_t k = 0; k < b->n_strat; k++) {
            uint8_t cand = (uint8_t)((b->round_robin + k) % b->n_strat);
            uint32_t n = (uint32_t)b->ok[cand] + b->fail[cand];
            if (n == 0u || cand != b->active) {
                b->active = cand;
                b->round_robin = (uint8_t)((cand + 1u) % b->n_strat);
                return 0;
            }
        }
        return 0;
    }
    b->active = block_best_strat(b);                /* exploit */
    return 0;
}
