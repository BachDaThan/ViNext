/*
 * ProofGrid Tier-2: Stateless Micro-Sharding, Cryptographic Receipts & Opt-In P2P
 * Strictly opt-in; never scans external networks or discovers remote hosts.
 */
#define _POSIX_C_SOURCE 200809L
#include "../core/world_sim.h"
#include "proofgrid_proto.h"
#include "targets.h"
#include "../compression/compression.h"
#include "../graphics_physics/gp.h"
#include "../core/evolve_isa.h"
#include <arpa/inet.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)v); put32(p + 4, (uint32_t)(v >> 32)); }
static uint64_t get64(const uint8_t *p)   { return (uint64_t)get32(p) | ((uint64_t)get32(p + 4) << 32); }

static void finalize_shard_hdr(pg_shard_t *s, pg_kind_t kind, uint32_t job_id, uint32_t shard_id, uint32_t plen) {
    s->magic = PG_SHARD_MAGIC;
    s->version = PG_PROTO_VERSION;
    s->kind = (uint32_t)kind;
    s->job_id = job_id;
    s->shard_id = shard_id;
    s->payload_len = plen;
    uint8_t buf[16 + PG_MAX_PAYLOAD];
    put32(buf + 0, s->kind); put32(buf + 4, job_id);
    put32(buf + 8, shard_id); put32(buf + 12, plen);
    if (plen > 0) memcpy(buf + 16, s->payload, plen);
    sha3_256(buf, 16 + plen, s->input_hash);
}

static void compute_receipt_commit(const pg_receipt_t *r, uint8_t out[32]) {
    uint8_t buf[16 + 32 + PG_MAX_OUTPUT];
    put32(buf + 0, r->kind); put32(buf + 4, r->job_id);
    put32(buf + 8, r->shard_id); put32(buf + 12, r->output_len);
    memcpy(buf + 16, r->input_hash, 32);
    size_t ol = r->output_len <= PG_MAX_OUTPUT ? r->output_len : PG_MAX_OUTPUT;
    if (ol > 0) memcpy(buf + 48, r->output, ol);
    sha3_256(buf, 48 + ol, out);
}

static void matmul4_mod(const uint32_t A[16], const uint32_t B[16], uint32_t C[16]) {
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            uint64_t sum = 0;
            for (int k = 0; k < 4; k++) sum += (uint64_t)A[i * 4 + k] * (uint64_t)B[k * 4 + j];
            C[i * 4 + j] = (uint32_t)(sum % PG_MOD);
        }
}

static uint64_t mse_mod_sum(const uint32_t Y[16], const uint32_t T[16]) {
    uint64_t acc = 0;
    for (int i = 0; i < 16; i++) {
        int64_t d = (int64_t)Y[i] - (int64_t)T[i];
        uint64_t dm = (uint64_t)((d % (int64_t)PG_MOD + (int64_t)PG_MOD) % (int64_t)PG_MOD);
        acc = (acc + (dm * dm) % PG_MOD) % PG_MOD;
    }
    return acc;
}

/* Deterministic single-pixel SDF shader reused by worker & Fiat-Shamir spot-checker */
static void eval_sdf_pixel(uint32_t img_w, uint32_t img_h, uint32_t x, uint32_t y, uint8_t rgb[3]) {
    float u = (2.0f * ((float)x + 0.5f) / (float)img_w - 1.0f) * ((float)img_w / (float)img_h);
    float v = 1.0f - 2.0f * ((float)y + 0.5f) / (float)img_h;
    float dx = u, dy = v - 0.18f, dz = -1.8f;
    float inv = 1.0f / sqrtf(dx * dx + dy * dy + dz * dz);
    dx *= inv; dy *= inv; dz *= inv;
    float t = 0.0f; int hit = 0;
    for (int st = 0; st < 48 && t < 16.0f; st++) {
        float d = sdf_scene((vec3_t){ dx * t, 0.8f + dy * t, 3.4f + dz * t });
        if (d < 1e-3f) { hit = 1; break; }
        t += d;
    }
    if (!hit) { rgb[0] = 10; rgb[1] = 28; rgb[2] = 68; return; }
    vec3_t p = { dx * t, 0.8f + dy * t, 3.4f + dz * t };
    const float e = 1e-3f;
    float nx = sdf_scene((vec3_t){ p.x + e, p.y, p.z }) - sdf_scene((vec3_t){ p.x - e, p.y, p.z });
    float ny = sdf_scene((vec3_t){ p.x, p.y + e, p.z }) - sdf_scene((vec3_t){ p.x, p.y - e, p.z });
    float nz = sdf_scene((vec3_t){ p.x, p.y, p.z + e }) - sdf_scene((vec3_t){ p.x, p.y, p.z - e });
    float nl = sqrtf(nx * nx + ny * ny + nz * nz);
    if (nl > 1e-8f) { nx /= nl; ny /= nl; nz /= nl; }
    float diff = nx * 0.52f + ny * 0.74f + nz * 0.42f;
    if (diff < 0.0f) diff = 0.0f;
    diff = diff * 0.85f + 0.15f;
    rgb[0] = (uint8_t)(fminf(fmaxf(diff * (0.4f + 0.4f * (0.5f + 0.5f * nx)), 0.0f), 1.0f) * 255.0f);
    rgb[1] = (uint8_t)(fminf(fmaxf(diff * (0.5f + 0.4f * (0.5f + 0.5f * ny)), 0.0f), 1.0f) * 255.0f);
    rgb[2] = (uint8_t)(fminf(fmaxf(diff * (0.8f + 0.2f * (0.5f + 0.5f * nz)), 0.0f), 1.0f) * 255.0f);
}

void pg_make_matmul_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                          const uint32_t A[16], const uint32_t B[16]) {
    memset(s, 0, sizeof(*s));
    for (int i = 0; i < 16; i++) {
        put32(s->payload + i * 4, A[i] % PG_MOD);
        put32(s->payload + 64 + i * 4, B[i] % PG_MOD);
    }
    finalize_shard_hdr(s, PG_MATMUL_MOD, job_id, shard_id, 128);
}

void pg_make_mezo_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                        const uint32_t X[16], const uint32_t Wp[16], const uint32_t Wm[16],
                        const uint32_t Y_tgt[16]) {
    memset(s, 0, sizeof(*s));
    for (int i = 0; i < 16; i++) {
        put32(s->payload + i * 4,       X[i] % PG_MOD);
        put32(s->payload + 64 + i * 4,  Wp[i] % PG_MOD);
        put32(s->payload + 128 + i * 4, Wm[i] % PG_MOD);
        put32(s->payload + 192 + i * 4, Y_tgt[i] % PG_MOD);
    }
    finalize_shard_hdr(s, PG_AI_MEZO_SLICE, job_id, shard_id, 256);
}

int pg_make_compress_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                           const uint8_t *raw, size_t len) {
    if (len == 0 || len > PG_MAX_PAYLOAD) return -1;
    memset(s, 0, sizeof(*s));
    memcpy(s->payload, raw, len);
    finalize_shard_hdr(s, PG_COMPRESS_CHUNK, job_id, shard_id, (uint32_t)len);
    return 0;
}

int pg_make_sdf_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                      uint32_t img_w, uint32_t img_h,
                      uint32_t x0, uint32_t y0, uint32_t tw, uint32_t th) {
    if (img_w == 0 || img_h == 0 || tw == 0 || th == 0 || tw * th > 256 ||
        x0 + tw > img_w || y0 + th > img_h) return -1;
    memset(s, 0, sizeof(*s));
    put32(s->payload + 0, img_w); put32(s->payload + 4, img_h);
    put32(s->payload + 8, x0);    put32(s->payload + 12, y0);
    put32(s->payload + 16, tw);   put32(s->payload + 20, th);
    finalize_shard_hdr(s, PG_SDF_TILE, job_id, shard_id, 24);
    return 0;
}

int pg_make_evolve_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                         const uint8_t *packed_recs, uint32_t count) {
    if (count == 0 || count > PG_MAX_EV_RECS || !packed_recs) return -1;
    uint32_t nbytes = 4u + count * EV_REC_BYTES;
    if (nbytes > PG_MAX_PAYLOAD) return -1;
    put32(s->payload, count);
    memcpy(s->payload + 4, packed_recs, (size_t)count * EV_REC_BYTES);
    finalize_shard_hdr(s, PG_EVOLVE_DISCOVERY, job_id, shard_id, nbytes);
    return 0;
}

_Static_assert(PG_DYNAMIC_HEADER + PG_DYNAMIC_LIMIT * PG_DYNAMIC_RECORD <= PG_MAX_PAYLOAD,
               "dynamic batch must fit in a ProofGrid shard");

static int verify_dynamic_payload(const uint8_t *p, uint32_t len) {
    if (len < PG_DYNAMIC_HEADER || memcmp(p, "DYN2", 4) != 0) return 0;
    uint32_t count = get32(p + 4);
    if (count == 0 || count > PG_DYNAMIC_LIMIT || len != PG_DYNAMIC_HEADER + count * PG_DYNAMIC_RECORD)
        return 0;
    p += PG_DYNAMIC_HEADER;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *rec = p + i * PG_DYNAMIC_RECORD;
        uint64_t id = get64(rec);
        unsigned family = rec[8], niche = rec[9], solved = rec[10], n = rec[11];
        unsigned packed = (unsigned)rec[12] | ((unsigned)rec[13] << 8);
        if (family >= WS_DYN_FAMILIES || niche >= 16 || solved < 1 || solved > 4 ||
            n != 3u + id % 5u || (packed >> (2u * n)) != 0) return 0;
        for (uint32_t j = 0; j < i; ++j)
            if (get64(p + j * PG_DYNAMIC_RECORD) == id) return 0;
        uint8_t ops[WS_CODEC_MAX];
        for (unsigned j = 0; j < n; ++j) ops[j] = (uint8_t)((packed >> (2u * j)) & 3u);
        if (!ws_dynamic_verify(family, id, ops, n)) return 0;
    }
    return 1;
}

int pg_make_dynamic_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                          const uint8_t *payload, uint32_t len) {
    if (!payload || len > PG_MAX_PAYLOAD || len < PG_DYNAMIC_HEADER) return -1;
    memset(s, 0, sizeof(*s));
    memcpy(s->payload, payload, len);
    finalize_shard_hdr(s, PG_DYNAMIC_DISCOVERY, job_id, shard_id, len);
    return 0;
}

static int verify_evolve_payload(const uint8_t *buf, uint32_t len) {
    if (len < 4u) return 0;
    uint32_t count = get32(buf);
    if (count == 0 || count > PG_MAX_EV_RECS || len != 4u + count * EV_REC_BYTES) return 0;
    for (uint32_t i = 0; i < count; i++) {
        ev_disc_rec_t rec;
        ev_unpack_rec(buf + 4u + (size_t)i * EV_REC_BYTES, &rec);
        if (!ev_verify_rec(&rec)) return 0;
    }
    return 1;
}

int pg_make_skill_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                        const pg_skill_bundle_t *b) {
    if (!s || !b || !b->name[0]) return -1;
    uint32_t nl = (uint32_t)strlen(b->name);
    uint32_t ml = (uint32_t)strlen(b->skill_md);
    if (nl == 0 || nl >= 64 || ml > PG_SKILL_MAX_MD || b->n_weights > PG_SKILL_MAX_WEIGHTS) return -1;
    uint32_t body_len = 16u + nl + ml + b->n_weights * 2u;
    if (body_len + 32u > PG_MAX_PAYLOAD) return -1;
    memset(s, 0, sizeof(*s));
    put32(s->payload + 0, nl);
    put32(s->payload + 4, ml);
    put32(s->payload + 8, b->n_weights);
    put32(s->payload + 12, b->loss_q16);
    uint32_t off = 16u;
    memcpy(s->payload + off, b->name, nl); off += nl;
    if (ml > 0) { memcpy(s->payload + off, b->skill_md, ml); off += ml; }
    for (uint32_t i = 0; i < b->n_weights; i++) {
        uint16_t u = (uint16_t)b->weights_q10[i];
        s->payload[off++] = (uint8_t)u;
        s->payload[off++] = (uint8_t)(u >> 8);
    }
    sha3_256(s->payload, body_len, s->payload + body_len);
    finalize_shard_hdr(s, PG_SKILL_BUNDLE, job_id, shard_id, body_len + 32u);
    return 0;
}

int pg_make_display_tile_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                               uint16_t tx, uint16_t ty, uint16_t raw_len,
                               const uint8_t *comp_delta, uint16_t comp_len) {
    if (!s || !comp_delta || raw_len == 0 || raw_len > 1024u || comp_len == 0 ||
        (uint32_t)comp_len + 40u > PG_MAX_PAYLOAD) return -1;
    memset(s->payload, 0, 40u);
    s->payload[0] = (uint8_t)tx; s->payload[1] = (uint8_t)(tx >> 8);
    s->payload[2] = (uint8_t)ty; s->payload[3] = (uint8_t)(ty >> 8);
    s->payload[4] = (uint8_t)raw_len; s->payload[5] = (uint8_t)(raw_len >> 8);
    s->payload[6] = (uint8_t)comp_len; s->payload[7] = (uint8_t)(comp_len >> 8);
    sha3_256(comp_delta, comp_len, s->payload + 8);
    memcpy(s->payload + 40, comp_delta, comp_len);
    finalize_shard_hdr(s, PG_DISPLAY_TILE, job_id, shard_id, 40u + (uint32_t)comp_len);
    return 0;
}

int pg_make_matter_plan_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                              uint16_t catom_count, uint16_t shape_id,
                              uint32_t mean_err_um, uint32_t thermal_q16,
                              const int16_t *xyz_mm, size_t n_coords) {
    /* Header: 12 B (catom_count u16, shape_id u16, mean_err_um u32, thermal_q16 u32)
     * + coords: n_coords * 2 B (up to 480 int16s = 960 B) + SHA3-256 digest: 32 B <= 1024 B */
    if (!s || !xyz_mm || catom_count == 0 || n_coords > 480u) return -1;
    uint32_t body_len = 12u + (uint32_t)(n_coords * 2u);
    if (body_len + 32u > PG_MAX_PAYLOAD) return -1;
    uint8_t *p = s->payload;
    p[0] = (uint8_t)catom_count; p[1] = (uint8_t)(catom_count >> 8);
    p[2] = (uint8_t)shape_id;    p[3] = (uint8_t)(shape_id >> 8);
    for (int i = 0; i < 4; i++) p[4 + i] = (uint8_t)(mean_err_um >> (i * 8));
    for (int i = 0; i < 4; i++) p[8 + i] = (uint8_t)(thermal_q16 >> (i * 8));
    for (size_t i = 0; i < n_coords; i++) {
        uint16_t u = (uint16_t)xyz_mm[i];
        p[12u + i * 2u] = (uint8_t)u;
        p[12u + i * 2u + 1u] = (uint8_t)(u >> 8);
    }
    sha3_256(p, body_len, p + body_len);
    finalize_shard_hdr(s, PG_MATTER_PLAN, job_id, shard_id, body_len + 32u);
    return 0;
}

int pg_parse_skill_bundle(const uint8_t *buf, uint32_t len, pg_skill_bundle_t *out) {
    if (!buf || len < 48u || len > PG_MAX_PAYLOAD) return 0;
    uint32_t nl = get32(buf + 0), ml = get32(buf + 4);
    uint32_t nw = get32(buf + 8), lq = get32(buf + 12);
    if (nl == 0 || nl >= 64 || ml > PG_SKILL_MAX_MD || nw > PG_SKILL_MAX_WEIGHTS) return 0;
    uint32_t body_len = 16u + nl + ml + nw * 2u;
    if (body_len + 32u != len) return 0;
    uint8_t chk[32];
    sha3_256(buf, body_len, chk);
    if (memcmp(chk, buf + body_len, 32) != 0) return 0;
    if (out) {
        memset(out, 0, sizeof(*out));
        uint32_t off = 16u;
        memcpy(out->name, buf + off, nl); out->name[nl] = '\0'; off += nl;
        if (ml > 0) { memcpy(out->skill_md, buf + off, ml); out->skill_md[ml] = '\0'; off += ml; }
        for (uint32_t i = 0; i < nw; i++) {
            uint16_t u = (uint16_t)buf[off] | ((uint16_t)buf[off + 1] << 8);
            out->weights_q10[i] = (int16_t)u;
            off += 2u;
        }
        out->n_weights = nw;
        out->loss_q16 = lq;
        memcpy(out->body_sha3, chk, 32);
    }
    return 1;
}

int pg_mesh_fedavg_weights(const pg_skill_bundle_t *bundles, size_t count,
                           int16_t *out_q10, uint32_t *out_loss_q16) {
    if (!bundles || count == 0 || !out_q10) return -1;
    uint32_t nw = bundles[0].n_weights;
    if (nw == 0 || nw > PG_SKILL_MAX_WEIGHTS) return -1;
    for (size_t k = 1; k < count; k++) if (bundles[k].n_weights != nw) return -1;
    double wsum = 0.0, lsum = 0.0;
    double alphas[64];
    size_t use = count < 64 ? count : 64;
    for (size_t k = 0; k < use; k++) {
        double loss = (double)bundles[k].loss_q16 / 65536.0;
        alphas[k] = 1.0 / (loss + 0.01);
        wsum += alphas[k];
        lsum += alphas[k] * loss;
    }
    for (uint32_t i = 0; i < nw; i++) {
        double acc = 0.0;
        for (size_t k = 0; k < use; k++) acc += alphas[k] * (double)bundles[k].weights_q10[i];
        long v = lround(acc / wsum);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        out_q10[i] = (int16_t)v;
    }
    if (out_loss_q16) *out_loss_q16 = (uint32_t)lround((lsum / wsum) * 65536.0);
    return 0;
}

pg_status_t pg_solve_shard(const pg_shard_t *s, const slh_sk_t *worker_key, pg_receipt_t *r) {
    if (s->magic != PG_SHARD_MAGIC || s->version != PG_PROTO_VERSION || s->payload_len > PG_MAX_PAYLOAD)
        return PG_ERR_FORMAT;
    memset(r, 0, sizeof(*r));
    r->magic = PG_RECEIPT_MAGIC; r->version = PG_PROTO_VERSION;
    r->kind = s->kind; r->job_id = s->job_id; r->shard_id = s->shard_id;
    memcpy(r->input_hash, s->input_hash, 32);

    if (s->kind == PG_MATMUL_MOD) {
        if (s->payload_len != 128) return PG_ERR_FORMAT;
        uint32_t A[16], B[16], C[16];
        for (int i = 0; i < 16; i++) { A[i] = get32(s->payload + i * 4); B[i] = get32(s->payload + 64 + i * 4); }
        matmul4_mod(A, B, C);
        for (int i = 0; i < 16; i++) put32(r->output + i * 4, C[i]);
        r->output_len = 64;
    } else if (s->kind == PG_AI_MEZO_SLICE) {
        if (s->payload_len != 256) return PG_ERR_FORMAT;
        uint32_t X[16], Wp[16], Wm[16], T[16], Yp[16], Ym[16];
        for (int i = 0; i < 16; i++) {
            X[i] = get32(s->payload + i * 4); Wp[i] = get32(s->payload + 64 + i * 4);
            Wm[i] = get32(s->payload + 128 + i * 4); T[i] = get32(s->payload + 192 + i * 4);
        }
        matmul4_mod(X, Wp, Yp);
        matmul4_mod(X, Wm, Ym);
        uint64_t lp = mse_mod_sum(Yp, T), lm = mse_mod_sum(Ym, T);
        for (int i = 0; i < 16; i++) {
            put32(r->output + i * 4, Yp[i]);
            put32(r->output + 64 + i * 4, Ym[i]);
        }
        put64(r->output + 128, lp);
        put64(r->output + 136, lm);
        r->output_len = 144;
    } else if (s->kind == PG_COMPRESS_CHUNK) {
        uint8_t lz[PG_MAX_OUTPUT];
        size_t lzl = lz77_compress(s->payload, s->payload_len, lz, sizeof(lz));
        if (lzl == 0) return PG_ERR_FORMAT;
        size_t rcl = rans_compress(lz, lzl, r->output, PG_MAX_OUTPUT);
        if (rcl == 0) return PG_ERR_FORMAT;
        r->output_len = (uint32_t)rcl;
    } else if (s->kind == PG_SDF_TILE) {
        if (s->payload_len != 24) return PG_ERR_FORMAT;
        uint32_t iw = get32(s->payload), ih = get32(s->payload + 4);
        uint32_t x0 = get32(s->payload + 8), y0 = get32(s->payload + 12);
        uint32_t tw = get32(s->payload + 16), th = get32(s->payload + 20);
        if (iw == 0 || ih == 0 || tw * th == 0 || tw * th > 256 || x0 + tw > iw || y0 + th > ih)
            return PG_ERR_FORMAT;
        for (uint32_t dy = 0; dy < th; dy++)
            for (uint32_t dx = 0; dx < tw; dx++)
                eval_sdf_pixel(iw, ih, x0 + dx, y0 + dy, r->output + (dy * tw + dx) * 3);
        r->output_len = tw * th * 3;
    } else if (s->kind == PG_DYNAMIC_DISCOVERY) {
        if (!verify_dynamic_payload(s->payload, s->payload_len)) return PG_ERR_BAD_PROOF;
        memcpy(r->output, s->payload, s->payload_len);
        r->output_len = s->payload_len;
    } else if (s->kind == PG_EVOLVE_DISCOVERY) {
        if (!verify_evolve_payload(s->payload, s->payload_len)) return PG_ERR_BAD_PROOF;
        memcpy(r->output, s->payload, s->payload_len);
        r->output_len = s->payload_len;
    } else if (s->kind == PG_SKILL_BUNDLE) {
        if (!pg_parse_skill_bundle(s->payload, s->payload_len, NULL)) return PG_ERR_BAD_PROOF;
        memcpy(r->output, s->payload, s->payload_len);
        r->output_len = s->payload_len;
    } else if (s->kind == PG_DISPLAY_TILE) {
        if (s->payload_len < 40u) return PG_ERR_FORMAT;
        uint16_t raw_len = (uint16_t)(s->payload[4] | (s->payload[5] << 8));
        uint16_t comp_len = (uint16_t)(s->payload[6] | (s->payload[7] << 8));
        if (raw_len == 0 || raw_len > 1024u || (uint32_t)comp_len + 40u != s->payload_len) return PG_ERR_FORMAT;
        uint8_t dec[1024], h[32];
        if (lz77_rans_decompress(s->payload + 40, comp_len, dec, raw_len) != raw_len) return PG_ERR_BAD_PROOF;
        sha3_256(dec, raw_len, h);
        memcpy(r->output, s->payload, 8);
        memcpy(r->output + 8, h, 32);
        memcpy(r->output + 40, s->payload + 40, comp_len);
        r->output_len = 40u + comp_len;
    } else if (s->kind == PG_MATTER_PLAN) {
        if (s->payload_len < 44u || s->payload_len > PG_MAX_PAYLOAD) return PG_ERR_FORMAT;
        uint32_t body_len = s->payload_len - 32u;
        if (((body_len - 12u) & 1u) != 0u) return PG_ERR_FORMAT;
        uint8_t chk[32];
        sha3_256(s->payload, body_len, chk);
        if (memcmp(chk, s->payload + body_len, 32) != 0) return PG_ERR_BAD_PROOF;
        memcpy(r->output, s->payload, s->payload_len);
        r->output_len = s->payload_len;
    } else {
        return PG_ERR_FORMAT;
    }

    compute_receipt_commit(r, r->commit);
    memcpy(r->worker_pk.raw, worker_key->raw + 2 * SLH_N, SLH_PK_BYTES);
    if (slh_sign(worker_key, NULL, r->commit, 32, &r->sig) != 0) return PG_ERR_BAD_SIG;
    return PG_OK;
}

int pg_trust_contains(const pg_trustlist_t *t, const slh_pk_t *pk) {
    if (!t || !pk) return 0;
    for (int i = 0; i < t->count; i++) {
        if (memcmp(t->peers[i].pk.raw, pk->raw, SLH_PK_BYTES) == 0) return 1;
    }
    return 0;
}

static uint64_t fiat_shamir_seed(const uint8_t commit[32], uint32_t shard_id) {
    uint8_t in[36], h[32];
    memcpy(in, commit, 32); put32(in + 32, shard_id);
    sha3_256(in, 36, h);
    return get64(h) ^ get64(h + 8);
}

pg_status_t pg_verify_receipt(const pg_shard_t *s, const pg_receipt_t *r, const pg_trustlist_t *trust) {
    if (s->magic != PG_SHARD_MAGIC || r->magic != PG_RECEIPT_MAGIC ||
        s->version != PG_PROTO_VERSION || r->version != PG_PROTO_VERSION ||
        r->output_len > PG_MAX_OUTPUT) return PG_ERR_FORMAT;
    if (r->kind != s->kind || r->job_id != s->job_id || r->shard_id != s->shard_id ||
        memcmp(r->input_hash, s->input_hash, 32) != 0) return PG_ERR_INPUT_MISMATCH;
    if (trust && !pg_trust_contains(trust, &r->worker_pk)) return PG_ERR_UNTRUSTED;
    uint8_t chk[32];
    compute_receipt_commit(r, chk);
    if (memcmp(chk, r->commit, 32) != 0) return PG_ERR_BAD_COMMIT;
    if (!slh_verify(&r->worker_pk, r->commit, 32, &r->sig)) return PG_ERR_BAD_SIG;

    uint64_t seed = fiat_shamir_seed(r->commit, r->shard_id);
    if (s->kind == PG_MATMUL_MOD) {
        if (r->output_len != 64 || s->payload_len != 128) return PG_ERR_FORMAT;
        uint32_t A[16], B[16], C[16];
        for (int i = 0; i < 16; i++) {
            A[i] = get32(s->payload + i * 4);
            B[i] = get32(s->payload + 64 + i * 4);
            C[i] = get32(r->output + i * 4);
            if (C[i] >= PG_MOD) return PG_ERR_BAD_PROOF;
        }
        return freivalds_verify_mod(A, B, C, 4, PG_MOD, PG_FREIVALDS_R, seed) ? PG_OK : PG_ERR_BAD_PROOF;
    }
    if (s->kind == PG_AI_MEZO_SLICE) {
        if (r->output_len != 144 || s->payload_len != 256) return PG_ERR_FORMAT;
        uint32_t X[16], Wp[16], Wm[16], T[16], Yp[16], Ym[16];
        for (int i = 0; i < 16; i++) {
            X[i] = get32(s->payload + i * 4); Wp[i] = get32(s->payload + 64 + i * 4);
            Wm[i] = get32(s->payload + 128 + i * 4); T[i] = get32(s->payload + 192 + i * 4);
            Yp[i] = get32(r->output + i * 4); Ym[i] = get32(r->output + 64 + i * 4);
            if (Yp[i] >= PG_MOD || Ym[i] >= PG_MOD) return PG_ERR_BAD_PROOF;
        }
        if (!freivalds_verify_mod(X, Wp, Yp, 4, PG_MOD, PG_FREIVALDS_R, seed)) return PG_ERR_BAD_PROOF;
        if (!freivalds_verify_mod(X, Wm, Ym, 4, PG_MOD, PG_FREIVALDS_R, seed ^ 0xa5a5a5a5ULL)) return PG_ERR_BAD_PROOF;
        if (get64(r->output + 128) != mse_mod_sum(Yp, T)) return PG_ERR_BAD_PROOF;
        if (get64(r->output + 136) != mse_mod_sum(Ym, T)) return PG_ERR_BAD_PROOF;
        return PG_OK;
    }
    if (s->kind == PG_COMPRESS_CHUNK) {
        uint8_t lz[PG_MAX_OUTPUT], raw[PG_MAX_PAYLOAD];
        size_t lzl = rans_decompress(r->output, r->output_len, lz, sizeof(lz));
        if (lzl == 0) return PG_ERR_BAD_PROOF;
        size_t rl = lz77_decompress(lz, lzl, raw, sizeof(raw));
        if (rl != s->payload_len || memcmp(raw, s->payload, s->payload_len) != 0) return PG_ERR_BAD_PROOF;
        return PG_OK;
    }
    if (s->kind == PG_SDF_TILE) {
        if (s->payload_len != 24) return PG_ERR_FORMAT;
        uint32_t iw = get32(s->payload), ih = get32(s->payload + 4);
        uint32_t x0 = get32(s->payload + 8), y0 = get32(s->payload + 12);
        uint32_t tw = get32(s->payload + 16), th = get32(s->payload + 20);
        if (tw * th == 0 || r->output_len != tw * th * 3) return PG_ERR_FORMAT;
        uint32_t npix = tw * th;
        uint32_t checks = npix < PG_SDF_SPOT_K ? npix : PG_SDF_SPOT_K;
        uint64_t st = seed;
        for (uint32_t k = 0; k < checks; k++) {
            st = (st + 0x9e3779b97f4a7c15ULL);
            uint64_t z = (st ^ (st >> 30)) * 0xbf58476d1ce4e5b9ULL;
            uint32_t idx = (uint32_t)(z % npix);
            uint8_t exp_rgb[3];
            eval_sdf_pixel(iw, ih, x0 + (idx % tw), y0 + (idx / tw), exp_rgb);
            if (memcmp(exp_rgb, r->output + idx * 3, 3) != 0) return PG_ERR_BAD_PROOF;
        }
        return PG_OK;
    }
    if (s->kind == PG_DYNAMIC_DISCOVERY) {
        if (s->payload_len > PG_MAX_PAYLOAD || r->output_len != s->payload_len ||
            memcmp(r->output, s->payload, s->payload_len) != 0) return PG_ERR_BAD_PROOF;
        pg_shard_t expected;
        if (pg_make_dynamic_shard(&expected, s->job_id, s->shard_id, s->payload, s->payload_len) != 0 ||
            memcmp(expected.input_hash, s->input_hash, 32) != 0) return PG_ERR_INPUT_MISMATCH;
        return verify_dynamic_payload(r->output, r->output_len) ? PG_OK : PG_ERR_BAD_PROOF;
    }
    if (s->kind == PG_EVOLVE_DISCOVERY) {
        if (r->output_len != s->payload_len || memcmp(r->output, s->payload, s->payload_len) != 0)
            return PG_ERR_BAD_PROOF;
        return verify_evolve_payload(r->output, r->output_len) ? PG_OK : PG_ERR_BAD_PROOF;
    }
    if (s->kind == PG_SKILL_BUNDLE) {
        if (r->output_len != s->payload_len || memcmp(r->output, s->payload, s->payload_len) != 0)
            return PG_ERR_BAD_PROOF;
        return pg_parse_skill_bundle(r->output, r->output_len, NULL) ? PG_OK : PG_ERR_BAD_PROOF;
    }
    if (s->kind == PG_DISPLAY_TILE) {
        if (r->output_len != s->payload_len || s->payload_len < 40u) return PG_ERR_BAD_PROOF;
        if (memcmp(r->output, s->payload, 8) != 0) return PG_ERR_BAD_PROOF;
        uint16_t raw_len = (uint16_t)(s->payload[4] | (s->payload[5] << 8));
        uint16_t comp_len = (uint16_t)(s->payload[6] | (s->payload[7] << 8));
        if (raw_len == 0 || raw_len > 1024u || (uint32_t)comp_len + 40u != s->payload_len) return PG_ERR_BAD_PROOF;
        uint8_t dec[1024], h[32];
        if (lz77_rans_decompress(r->output + 40, comp_len, dec, raw_len) != raw_len) return PG_ERR_BAD_PROOF;
        sha3_256(dec, raw_len, h);
        return (memcmp(h, r->output + 8, 32) == 0) ? PG_OK : PG_ERR_BAD_PROOF;
    }
    if (s->kind == PG_MATTER_PLAN) {
        if (r->output_len != s->payload_len || s->payload_len < 44u) return PG_ERR_BAD_PROOF;
        if (memcmp(r->output, s->payload, s->payload_len) != 0) return PG_ERR_BAD_PROOF;
        uint32_t body_len = s->payload_len - 32u;
        uint8_t chk[32];
        sha3_256(r->output, body_len, chk);
        return (memcmp(chk, r->output + body_len, 32) == 0) ? PG_OK : PG_ERR_BAD_PROOF;
    }
    return PG_ERR_FORMAT;
}

const char *pg_status_str(pg_status_t st) {
    switch (st) {
    case PG_OK: return "OK"; case PG_ERR_IO: return "IO_ERROR";
    case PG_ERR_FORMAT: return "BAD_FORMAT"; case PG_ERR_UNTRUSTED: return "UNTRUSTED_PEER";
    case PG_ERR_BAD_SIG: return "BAD_SLH_DSA_SIG"; case PG_ERR_BAD_COMMIT: return "BAD_SHA3_COMMIT";
    case PG_ERR_INPUT_MISMATCH: return "INPUT_MISMATCH"; case PG_ERR_BAD_PROOF: return "BAD_MATH_PROOF";
    default: return "UNKNOWN";
    }
}

const char *pg_kind_str(uint32_t kind) {
    switch (kind) {
    case PG_MATMUL_MOD: return "matmul_mod";
    case PG_AI_MEZO_SLICE: return "ai_mezo_slice";
    case PG_COMPRESS_CHUNK: return "compress_chunk";
    case PG_SDF_TILE: return "sdf_tile";
    case PG_DYNAMIC_DISCOVERY: return "dynamic_discovery";
    case PG_EVOLVE_DISCOVERY: return "evolve_discovery";
    case PG_SKILL_BUNDLE: return "skill_bundle";
    case PG_DISPLAY_TILE: return "display_tile";
    case PG_MATTER_PLAN: return "matter_plan";
    default: return "unknown";
    }
}

void pg_trust_init(pg_trustlist_t *t) { memset(t, 0, sizeof(*t)); }

int pg_trust_add(pg_trustlist_t *t, const slh_pk_t *pk) {
    if (pg_trust_contains(t, pk)) return 0;
    if (t->count >= PG_MAX_TRUSTED) return -1;
    t->peers[t->count++].pk = *pk;
    return 0;
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}
static int parse_hex32(const char *s, uint8_t out[32]) {
    for (int i = 0; i < 32; i++) {
        int a = hex_nibble(s[i * 2]), b = hex_nibble(s[i * 2 + 1]);
        if (a < 0 || b < 0) return -1;
        out[i] = (uint8_t)((a << 4) | b);
    }
    return 0;
}

int pg_trust_save(const pg_trustlist_t *t, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    for (int i = 0; i < t->count; i++) {
        char ph[65];
        keccak_hex(t->peers[i].pk.raw, SLH_PK_BYTES, ph);
        fprintf(f, "%s\n", ph);
    }
    fclose(f);
    return 0;
}

int pg_trust_load(pg_trustlist_t *t, const char *path) {
    pg_trust_init(t);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || *p == '\0') continue;
        if (strlen(p) < 64) continue;
        slh_pk_t pk;
        if (parse_hex32(p, pk.raw) == 0) pg_trust_add(t, &pk);
    }
    fclose(f);
    return 0;
}

int pg_save_shard(const pg_shard_t *s, const char *path) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    int ok = fwrite(s, sizeof(*s), 1, f) == 1; fclose(f); return ok ? 0 : -1;
}
int pg_load_shard(pg_shard_t *s, const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int ok = fread(s, sizeof(*s), 1, f) == 1 && s->magic == PG_SHARD_MAGIC; fclose(f); return ok ? 0 : -1;
}
int pg_save_receipt(const pg_receipt_t *r, const char *path) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    int ok = fwrite(r, sizeof(*r), 1, f) == 1; fclose(f); return ok ? 0 : -1;
}
int pg_load_receipt(pg_receipt_t *r, const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int ok = fread(r, sizeof(*r), 1, f) == 1 && r->magic == PG_RECEIPT_MAGIC; fclose(f); return ok ? 0 : -1;
}

static int rx_all(int fd, void *buf, size_t n) {
    uint8_t *p = (uint8_t *)buf; size_t g = 0;
    while (g < n) { ssize_t r = recv(fd, p + g, n - g, 0); if (r <= 0) return -1; g += (size_t)r; }
    return 0;
}
static int tx_all(int fd, const void *buf, size_t n) {
    const uint8_t *p = (const uint8_t *)buf; size_t s = 0;
    while (s < n) { ssize_t r = send(fd, p + s, n - s, 0); if (r <= 0) return -1; s += (size_t)r; }
    return 0;
}

int pg_tcp_serve_one(const char *bind_ip, int port, const pg_shard_t *s,
                     const pg_trustlist_t *trust, pg_receipt_t *out_r, int *bound_port_out) {
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) return PG_ERR_IO;
    int one = 1; setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, bind_ip, &a.sin_addr) != 1 ||
        bind(srv, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(srv, 4) != 0) {
        close(srv); return PG_ERR_IO;
    }
    if (bound_port_out) {
        socklen_t al = sizeof(a);
        if (getsockname(srv, (struct sockaddr *)&a, &al) == 0) *bound_port_out = ntohs(a.sin_port);
    }
    int cli = accept(srv, NULL, NULL);
    int rc = PG_ERR_IO;
    if (cli >= 0) {
        pg_receipt_t r;
        if (tx_all(cli, s, sizeof(*s)) == 0 && rx_all(cli, &r, sizeof(r)) == 0) {
            rc = pg_verify_receipt(s, &r, trust);
            uint32_t resp = (uint32_t)rc;
            tx_all(cli, &resp, 4);
            if (rc == PG_OK && out_r) *out_r = r;
        }
        close(cli);
    }
    close(srv);
    return rc;
}

int pg_tcp_worker_once(const char *host_ip, int port, const slh_sk_t *worker_key) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return PG_ERR_IO;
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host_ip, &a.sin_addr) != 1 ||
        connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
        close(fd); return PG_ERR_IO;
    }
    pg_shard_t s; pg_receipt_t r;
    int rc = PG_ERR_IO;
    if (rx_all(fd, &s, sizeof(s)) == 0 && pg_solve_shard(&s, worker_key, &r) == PG_OK &&
        tx_all(fd, &r, sizeof(r)) == 0) {
        uint32_t resp = 1;
        if (rx_all(fd, &resp, 4) == 0) rc = (int)resp;
    }
    close(fd);
    return rc;
}

typedef struct {
    int            srv_fd;
    const pg_shard_t *s;
    const pg_trustlist_t *trust;
    int            rc;
} st_srv_t;

static void *st_srv_thread(void *arg) {
    st_srv_t *st = (st_srv_t *)arg;
    int cli = accept(st->srv_fd, NULL, NULL);
    st->rc = PG_ERR_IO;
    if (cli >= 0) {
        pg_receipt_t r;
        if (tx_all(cli, st->s, sizeof(*st->s)) == 0 && rx_all(cli, &r, sizeof(r)) == 0) {
            st->rc = pg_verify_receipt(st->s, &r, st->trust);
            uint32_t resp = (uint32_t)st->rc;
            tx_all(cli, &resp, 4);
        }
        close(cli);
    }
    return NULL;
}

int pg_selftest_all(void) {
    uint8_t seed[48], bad_seed[48];
    for (int i = 0; i < 48; i++) { seed[i] = (uint8_t)(i * 5 + 11); bad_seed[i] = (uint8_t)(i ^ 0x5a); }
    slh_pk_t pk, cheat_pk;
    slh_sk_t wk, cheat_wk;
    slh_keygen(seed, &pk, &wk);
    slh_keygen(bad_seed, &cheat_pk, &cheat_wk);
    const slh_sk_t wk_snap = wk;
    pg_trustlist_t trust; pg_trust_init(&trust);
    pg_trust_add(&trust, &pk);

    /* 1. Build all 5 workload shards (including PG_EVOLVE_DISCOVERY) */
    uint32_t A[16], B[16], X[16], Wp[16], Wm[16], T[16];
    for (int i = 0; i < 16; i++) {
        A[i] = (uint32_t)(i + 1); B[i] = (uint32_t)(16 - i);
        X[i] = (uint32_t)(i * 3 + 2); Wp[i] = (uint32_t)(i + 5); Wm[i] = (uint32_t)(i + 4); T[i] = (uint32_t)(i * 10);
    }
    pg_shard_t s_mm, s_ai, s_cp, s_sdf, s_ev;
    pg_receipt_t r_mm, r_ai, r_cp, r_sdf, r_ev;
    pg_make_matmul_shard(&s_mm, 1, 0, A, B);
    pg_make_mezo_shard(&s_ai, 1, 1, X, Wp, Wm, T);
    uint8_t raw[512];
    const char *pat = "INFINITE-GENESIS ProofGrid stateless micro-shard payload! ";
    for (size_t i = 0; i < sizeof(raw); i++) raw[i] = (uint8_t)pat[i % strlen(pat)];
    pg_make_compress_shard(&s_cp, 1, 2, raw, sizeof(raw));
    pg_make_sdf_shard(&s_sdf, 1, 3, 64, 64, 16, 16, 16, 16);

    /* Valid SOAR mul3_nomul bytecode: shl1 r2, r0; add r0, r2 */
    ev_disc_rec_t evr;
    memset(&evr, 0, sizeof(evr));
    evr.spec_id = 1; evr.ops = 2;
    evr.prog.ins[0] = (sinstr_t){ SO_SHL1, 2, 0 };
    evr.prog.ins[1] = (sinstr_t){ SO_ADD,  0, 2 };
    ev_behavior_t eb = ev_analyze(&evr.prog);
    evr.alg_flags = eb.s2_alg; evr.collision_pct = eb.collision_pct;
    evr.fingerprint = eb.s3_fp; evr.s1_trace = eb.s1_trace; evr.novelty_milli = 42000;
    uint8_t ev_packed[EV_REC_BYTES];
    ev_pack_rec(&evr, ev_packed);
    if (pg_make_evolve_shard(&s_ev, 1, 4, ev_packed, 1) != 0) return 21;

    if (pg_solve_shard(&s_mm, &wk, &r_mm) != PG_OK || pg_verify_receipt(&s_mm, &r_mm, &trust) != PG_OK) return 1;
    if (pg_solve_shard(&s_ai, &wk, &r_ai) != PG_OK || pg_verify_receipt(&s_ai, &r_ai, &trust) != PG_OK) return 2;
    if (pg_solve_shard(&s_cp, &wk, &r_cp) != PG_OK || pg_verify_receipt(&s_cp, &r_cp, &trust) != PG_OK) return 3;
    if (pg_solve_shard(&s_sdf, &wk, &r_sdf) != PG_OK || pg_verify_receipt(&s_sdf, &r_sdf, &trust) != PG_OK) return 4;
    if (pg_solve_shard(&s_ev, &wk, &r_ev) != PG_OK || pg_verify_receipt(&s_ev, &r_ev, &trust) != PG_OK) return 22;

    /* Check receipt size < 100 KB and key immutability (stateless!) */
    if (sizeof(pg_receipt_t) >= 100 * 1024) return 5;
    if (memcmp(&wk, &wk_snap, sizeof(wk)) != 0) return 23;

    /* Adversarial checks (8 attacks rejected) */
    pg_receipt_t r_untrusted;
    if (pg_solve_shard(&s_mm, &cheat_wk, &r_untrusted) != PG_OK) return 6;
    if (pg_verify_receipt(&s_mm, &r_untrusted, &trust) != PG_ERR_UNTRUSTED) return 7;

    pg_trustlist_t trust2 = trust;
    pg_trust_add(&trust2, &cheat_pk);
    pg_receipt_t r_fake_mm = r_mm;
    r_fake_mm.output[0] ^= 1u;
    compute_receipt_commit(&r_fake_mm, r_fake_mm.commit);
    r_fake_mm.worker_pk = cheat_pk;
    slh_sign(&cheat_wk, NULL, r_fake_mm.commit, 32, &r_fake_mm.sig);
    if (pg_verify_receipt(&s_mm, &r_fake_mm, &trust2) != PG_ERR_BAD_PROOF) return 8;

    pg_receipt_t r_fake_ai = r_ai;
    r_fake_ai.output[128] ^= 1u;
    compute_receipt_commit(&r_fake_ai, r_fake_ai.commit);
    r_fake_ai.worker_pk = cheat_pk;
    slh_sign(&cheat_wk, NULL, r_fake_ai.commit, 32, &r_fake_ai.sig);
    if (pg_verify_receipt(&s_ai, &r_fake_ai, &trust2) != PG_ERR_BAD_PROOF) return 9;

    pg_receipt_t r_fake_cp = r_cp;
    r_fake_cp.output[r_fake_cp.output_len - 1] ^= 0xffu;
    compute_receipt_commit(&r_fake_cp, r_fake_cp.commit);
    r_fake_cp.worker_pk = cheat_pk;
    slh_sign(&cheat_wk, NULL, r_fake_cp.commit, 32, &r_fake_cp.sig);
    if (pg_verify_receipt(&s_cp, &r_fake_cp, &trust2) != PG_ERR_BAD_PROOF) return 10;

    pg_receipt_t r_fake_sdf = r_sdf;
    for (uint32_t i = 0; i < r_fake_sdf.output_len; i++) r_fake_sdf.output[i] ^= 0x55u;
    compute_receipt_commit(&r_fake_sdf, r_fake_sdf.commit);
    r_fake_sdf.worker_pk = cheat_pk;
    slh_sign(&cheat_wk, NULL, r_fake_sdf.commit, 32, &r_fake_sdf.sig);
    if (pg_verify_receipt(&s_sdf, &r_fake_sdf, &trust2) != PG_ERR_BAD_PROOF) return 11;

    /* (e2) Re-signed bogus evolution discovery (claims mul5 for mul3 bytecode) */
    pg_shard_t s_fake_ev = s_ev;
    s_fake_ev.payload[4] = 2; /* claim spec_id=2 (mul5) instead of 1 (mul3) */
    sha3_256(s_fake_ev.payload, s_fake_ev.payload_len, s_fake_ev.input_hash);
    pg_receipt_t r_fake_ev = r_ev;
    r_fake_ev.output[4] = 2;
    memcpy(r_fake_ev.input_hash, s_fake_ev.input_hash, 32);
    compute_receipt_commit(&r_fake_ev, r_fake_ev.commit);
    r_fake_ev.worker_pk = cheat_pk;
    slh_sign(&cheat_wk, NULL, r_fake_ev.commit, 32, &r_fake_ev.sig);
    if (pg_verify_receipt(&s_fake_ev, &r_fake_ev, &trust2) != PG_ERR_BAD_PROOF) return 24;

    pg_receipt_t r_tc = r_mm; r_tc.output[0] ^= 1u;
    if (pg_verify_receipt(&s_mm, &r_tc, &trust) != PG_ERR_BAD_COMMIT) return 12;
    pg_receipt_t r_ts = r_mm; r_ts.sig.raw[123] ^= 1u;
    if (pg_verify_receipt(&s_mm, &r_ts, &trust) != PG_ERR_BAD_SIG) return 13;

    /* Offline file save/load round-trip */
    if (pg_save_shard(&s_ev, "/tmp/pg_st.shard") != 0 || pg_save_receipt(&r_ev, "/tmp/pg_st.receipt") != 0) return 14;
    pg_shard_t s_ld; pg_receipt_t r_ld;
    if (pg_load_shard(&s_ld, "/tmp/pg_st.shard") != 0 || pg_load_receipt(&r_ld, "/tmp/pg_st.receipt") != 0) return 15;
    unlink("/tmp/pg_st.shard"); unlink("/tmp/pg_st.receipt");
    if (pg_verify_receipt(&s_ld, &r_ld, &trust) != PG_OK) return 16;

    /* Local-loopback TCP dispatch + worker solve + coordinator verify */
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) return 17;
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_port = 0; inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (bind(srv, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(srv, 2) != 0) { close(srv); return 18; }
    socklen_t al = sizeof(a); getsockname(srv, (struct sockaddr *)&a, &al);
    int port = ntohs(a.sin_port);
    st_srv_t sst = { srv, &s_mm, &trust, -1 };
    pthread_t th;
    if (pthread_create(&th, NULL, st_srv_thread, &sst) != 0) { close(srv); return 19; }
    int wrc = pg_tcp_worker_once("127.0.0.1", port, &wk);
    pthread_join(th, NULL);
    close(srv);
    if (wrc != PG_OK || sst.rc != PG_OK) return 20;

    /* (f) ViNext v5.0 Swarm Cognitive Mesh: PG_SKILL_BUNDLE sign/verify/tamper + FedAvg */
    pg_skill_bundle_t sb_a, sb_b, sb_parsed;
    memset(&sb_a, 0, sizeof(sb_a)); memset(&sb_b, 0, sizeof(sb_b));
    snprintf(sb_a.name, sizeof(sb_a.name), "mezo_xor_v1");
    snprintf(sb_a.skill_md, sizeof(sb_a.skill_md), "mezo_xor(x)->y. Q10 weights, 0-libc.");
    sb_a.n_weights = 4; sb_a.loss_q16 = (uint32_t)(0.10 * 65536.0);
    sb_a.weights_q10[0] = 1000; sb_a.weights_q10[1] = -900; sb_a.weights_q10[2] = 520; sb_a.weights_q10[3] = 200;
    sb_b = sb_a; sb_b.loss_q16 = (uint32_t)(0.50 * 65536.0);
    sb_b.weights_q10[0] = 1200; sb_b.weights_q10[1] = -1400; sb_b.weights_q10[2] = 480; sb_b.weights_q10[3] = 600;
    pg_shard_t s_sk; pg_receipt_t r_sk;
    if (pg_make_skill_shard(&s_sk, 99, 1, &sb_a) != 0) return 25;
    if (pg_solve_shard(&s_sk, &wk, &r_sk) != PG_OK) return 26;
    if (pg_verify_receipt(&s_sk, &r_sk, &trust) != PG_OK) return 27;
    if (!pg_parse_skill_bundle(r_sk.output, r_sk.output_len, &sb_parsed)) return 28;
    if (strcmp(sb_parsed.name, "mezo_xor_v1") != 0 || sb_parsed.weights_q10[0] != 1000) return 29;
    /* Tampered body weight must be rejected even when freshly re-signed by a trusted worker */
    pg_receipt_t r_sk_bad = r_sk;
    r_sk_bad.output[16 + strlen(sb_a.name) + strlen(sb_a.skill_md)] ^= 0x7f;
    compute_receipt_commit(&r_sk_bad, r_sk_bad.commit);
    if (slh_sign(&wk, NULL, r_sk_bad.commit, 32, &r_sk_bad.sig) != 0) return 30;
    if (pg_verify_receipt(&s_sk, &r_sk_bad, &trust) == PG_OK) return 30;
    pg_skill_bundle_t pair[2] = { sb_a, sb_b };
    int16_t merged_w[4] = {0}; uint32_t merged_l = 0;
    if (pg_mesh_fedavg_weights(pair, 2, merged_w, &merged_l) != 0) return 31;
    /* Lower-loss sb_a (0.10) must dominate merged_w[0] (< 1060) */
    if (merged_w[0] >= 1060 || merged_l >= sb_b.loss_q16) return 32;

    printf("[proofgrid] Tier-2 selftest PASS (SLH-DSA-SHAKE-128f stateless CT | 6 workloads: matmul/mezo/compress(%u->%uB)/sdf_tile/evolve_discovery/skill_bundle | receipt=%zuB | 9 tamper attacks rejected | FedAvg+offline+TCP OK)\n",
           s_cp.payload_len, r_cp.output_len, sizeof(pg_receipt_t));
    return 0;
}
