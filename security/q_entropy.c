/*
 * ViNext v12.0 — q_entropy implementation. See q_entropy.h for the design
 * contract, the DGM comparison and the fail-closed health-gate semantics.
 * 0 malloc / 0 free on every path; secret-adjacent buffers are zeroized
 * with the constant-time scrubber from security/ct.h.
 */
#define _POSIX_C_SOURCE 200809L

#include "q_entropy.h"
#include "ct.h"

#include <string.h>
#include <time.h>

/* ------------------------------------------------------------ platform -- */

static uint64_t qe_cycle_counter(int *ok) {
    uint64_t v = 0;
#if defined(__x86_64__) || defined(__i386__)
    uint32_t lo = 0, hi = 0;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    v = ((uint64_t)hi << 32) | (uint64_t)lo;
    *ok = 1;
#elif defined(__aarch64__)
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    *ok = 1;
#else
    *ok = 0;
#endif
    return v;
}

static uint64_t qe_clock_ns(int which, int *ok) {
    struct timespec ts;
    clockid_t id;
#if defined(CLOCK_MONOTONIC_RAW)
    id = (which == 1) ? CLOCK_MONOTONIC_RAW : CLOCK_MONOTONIC;
#else
    id = CLOCK_MONOTONIC;
#endif
    if (clock_gettime(id, &ts) == 0) {
        *ok = 1;
        return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    }
    *ok = 0;
    return 0;
}

static uint64_t qe_wall_ns(int *ok) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != 0) {
        *ok = 1;
        return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    }
    *ok = 0;
    return 0;
}

/* Single cache line, hammered with strided reads; the elapsed cycle delta
 * carries genuine L1/LLC contention jitter even when TSC is virtualised. */
static volatile uint64_t qe_probe_line[8];

static uint64_t qe_cache_jitter(int *ok) {
    int cyc_ok = 0;
    uint64_t acc = qe_probe_line[0];
    uint64_t t0 = qe_cycle_counter(&cyc_ok);
    uint64_t t1;
    for (uint32_t i = 0; i < 64u; i++) {
        acc ^= qe_probe_line[(i * 2654435761u >> 29) & 7u] + (acc << 1);
    }
    t1 = qe_cycle_counter(&cyc_ok);
    *ok = cyc_ok;
    /* Fold the probe content in so the result cannot be a pure counter. */
    return (t1 - t0 + 0x9e3779b97f4a7c15ull) ^ (acc * 0xbf58476d1ce4e5b9ull);
}

int qe_collect(qe_sample_block_t *blk) {
    if (!blk) return QE_E_ARG;
    memset(blk, 0, sizeof(*blk));
    uint32_t live = 0;
    for (uint32_t round = 0; round < QE_SAMPLES_PER_SRC; round++) {
        int ok0 = 0, ok1 = 0, ok2 = 0, ok3 = 0;
        blk->s[0][round] = qe_cycle_counter(&ok0);
        blk->s[1][round] = qe_clock_ns(1, &ok1);
        blk->s[2][round] = qe_wall_ns(&ok2);
        blk->s[3][round] = qe_cache_jitter(&ok3);
        if (round == 0) {
            if (ok0) live |= 1u << 0;
            if (ok1) live |= 1u << 1;
            if (ok2) live |= 1u << 2;
            if (ok3) live |= 1u << 3;
        }
    }
    blk->sources_ok = live;
    /* Fail closed when fewer than two independent physical sources speak. */
    uint32_t cnt = 0;
    for (uint32_t i = 0; i < QE_SRC_COUNT; i++) cnt += (uint32_t)((live >> i) & 1u);
    return (cnt >= 2u) ? QE_OK : QE_E_UNSUPPORTED;
}

uint64_t qe_physical_ns(void) {
    int ok1 = 0, ok2 = 0;
    uint64_t a = qe_clock_ns(1, &ok1);
    uint64_t b = qe_wall_ns(&ok2);
    if (ok1 && ok2) return a > b ? a : b;
    if (ok1) return a;
    if (ok2) return b;
    return 0;
}

/* ---------------------------------------------------------- health tests */
/* Symbol stream: byte k of sample i is (s[i] >> (8*(k%8))) & 0xff, produced
 * on the fly so the tests never materialise a second buffer. */

static uint8_t qe_symbol(const uint64_t *s, size_t idx) {
    return (uint8_t)(s[idx / 8u] >> (8u * (idx % 8u)));
}

int qe_health_rct(const uint64_t *samples, size_t n, uint32_t *max_run) {
    if (!samples || n == 0) { if (max_run) *max_run = 0; return 0; }
    size_t total = n * 8u;
    uint32_t run = 1, best = 1;
    uint8_t prev = qe_symbol(samples, 0);
    for (size_t i = 1; i < total; i++) {
        uint8_t cur = qe_symbol(samples, i);
        if (cur == prev) { run++; if (run > best) best = run; }
        else { run = 1; prev = cur; }
    }
    if (max_run) *max_run = best;
    return best < QE_RCT_CUTOFF;
}

int qe_health_apt(const uint64_t *samples, size_t n) {
    if (!samples || n == 0) return 0;
    size_t total = n * 8u;
    /* C = W*p + 14*sqrt(W*p*(1-p)), p = 1/16, W = 1024:
     *    = 64 + 14*sqrt(60) = 64 + 108.4 -> 172 (integer truncation). */
    const uint32_t cutoff = (QE_APT_WINDOW * QE_APT_P_NUM) / QE_APT_P_DEN + 108u;
    for (size_t base = 0; base + QE_APT_WINDOW <= total; base += QE_APT_WINDOW) {
        uint8_t ref = qe_symbol(samples, base);
        uint32_t count = 0;
        for (size_t i = base; i < base + QE_APT_WINDOW; i++) {
            if (qe_symbol(samples, i) == ref) count++;
        }
        if (count >= cutoff) return 0;
    }
    return 1;
}

int qe_health_stuck(const uint64_t *samples, size_t n) {
    if (!samples || n < 8u) return 0;
    uint32_t run = 0, zeros = 0, total = 0;
    for (size_t i = 3; i < n; i++) {
        uint64_t d3 = samples[i] - 3u * samples[i - 1]
                    + 3u * samples[i - 2] - samples[i - 3];
        total++;
        if (d3 == 0) {
            zeros++; run++;
            if (run >= QE_STUCK_MAX_RUN) return 0;
        } else {
            run = 0;
        }
    }
    /* > 1/8 exact-zero third derivatives is not jitter, it is replay. */
    if (total > 0u && zeros * 8u > total) return 0;
    return 1;
}

uint32_t qe_health_all(const uint64_t *samples, size_t n) {
    uint32_t mask = 0;
    if (!qe_health_rct(samples, n, NULL)) mask |= QE_HF_RCT;
    if (!qe_health_apt(samples, n))       mask |= QE_HF_APT;
    if (!qe_health_stuck(samples, n))     mask |= QE_HF_STUCK;
    return mask;
}

/* ------------------------------------------------------- conditioning --- */

void qe_distill(const qe_sample_block_t *blk, const uint8_t *personal,
                size_t personal_len, uint8_t *out, size_t out_len) {
    if (!blk || !out) return;
    /* Serialise: domain tag || sources_ok || samples (LE words) || personal.
     * Fixed 2 KiB staging on stack: the caller buffer is the only state. */
    uint8_t stage[8 + 4 + QE_SRC_COUNT * QE_SAMPLES_PER_SRC * 8 + 256];
    size_t off = 0;
    memcpy(stage + off, "QE1-POOL", 8); off += 8;
    uint32_t so = blk->sources_ok;
    for (int b = 0; b < 4; b++) stage[off++] = (uint8_t)(so >> (8 * b));
    for (uint32_t src = 0; src < QE_SRC_COUNT; src++) {
        for (uint32_t k = 0; k < QE_SAMPLES_PER_SRC; k++) {
            uint64_t w = blk->s[src][k];
            for (int b = 0; b < 8; b++) stage[off++] = (uint8_t)(w >> (8 * b));
        }
    }
    if (personal && personal_len > 0) {
        size_t take = personal_len < 256u ? personal_len : 256u;
        memcpy(stage + off, personal, take);
        off += take;
    }
    shake256(stage, off, out, out_len);
    ct_memzero(stage, off);
}

/* ------------------------------------------------------------ dice core - */

int qe_lemire32_try(uint32_t r, uint32_t bound, uint32_t *result) {
    if (bound == 0u || bound > 0x7fffffffu) return 0;
    uint64_t m = (uint64_t)r * (uint64_t)bound;
    uint32_t l = (uint32_t)m;
    if (l < bound) {
        /* threshold t = 2^32 mod bound; reject while l < t (exact Lemire). */
        uint32_t t = (uint32_t)(((uint64_t)1u << 32) % (uint64_t)bound);
        if (l < t) return 0;
    }
    if (result) *result = (uint32_t)(m >> 32);
    return 1;
}

int qe_roll_words(const uint32_t *words, size_t nwords, uint32_t sides,
                  uint32_t *out, size_t nout, size_t *consumed) {
    if (!out || sides < QE_DICE_MIN || sides > QE_DICE_MAX) return QE_E_ARG;
    if (nout > 0 && !words) return QE_E_ARG;
    size_t wi = 0;
    for (size_t i = 0; i < nout; i++) {
        uint32_t face = 0;
        int accepted = 0;
        while (wi < nwords) {
            if (qe_lemire32_try(words[wi++], sides, &face)) { accepted = 1; break; }
        }
        if (!accepted) {
            memset(out, 0, nout * sizeof(uint32_t));   /* fail closed */
            if (consumed) *consumed = wi;
            return QE_E_EXHAUSTED;
        }
        out[i] = face + 1u;
    }
    if (consumed) *consumed = wi;
    return QE_OK;
}

/* --------------------------------------------------- anti-reroll chain -- */

static void qe_put_le64(uint8_t *p, uint64_t v) {
    for (int b = 0; b < 8; b++) p[b] = (uint8_t)(v >> (8 * b));
}
static void qe_put_le32(uint8_t *p, uint32_t v) {
    for (int b = 0; b < 4; b++) p[b] = (uint8_t)(v >> (8 * b));
}
static uint64_t qe_get_le64(const uint8_t *p) {
    uint64_t v = 0;
    for (int b = 7; b >= 0; b--) v = (v << 8) | (uint64_t)p[b];
    return v;
}
static uint32_t qe_get_le32(const uint8_t *p) {
    uint32_t v = 0;
    for (int b = 3; b >= 0; b--) v = (v << 8) | (uint32_t)p[b];
    return v;
}

void qe_chain_init(qe_chain_t *ch, const uint8_t seed32[32]) {
    if (!ch) return;
    uint8_t buf[8 + 32];
    memcpy(buf, "QE-CHAIN", 8);
    if (seed32) memcpy(buf + 8, seed32, 32);
    else memset(buf + 8, 0, 32);
    sha3_256(buf, sizeof(buf), ch->tip);
    ch->seq = 0;
    ct_memzero(buf, sizeof(buf));
}

void qe_chain_append(qe_chain_t *ch, const uint8_t *payload, size_t len) {
    if (!ch) return;
    /* tip' = SHA3-256(tip || seq_le64 || payload); stack staging is capped
     * at a 1 KiB frame by hashing payload in two passes via shake-style
     * manual sponge is overkill: receipts are 84 B, faces are tiny. */
    uint8_t head[32 + 8];
    memcpy(head, ch->tip, 32);
    qe_put_le64(head + 32, ch->seq);
    if (len <= 1024u) {
        uint8_t buf[32 + 8 + 1024];
        memcpy(buf, head, 40);
        if (payload && len > 0) memcpy(buf + 40, payload, len);
        sha3_256(buf, 40 + len, ch->tip);
        ct_memzero(buf, 40 + len);
    } else {
        /* Large payload: fold SHA3(payload) first, then chain the digest. */
        uint8_t dig[32];
        sha3_256(payload, len, dig);
        uint8_t buf[32 + 8 + 32];
        memcpy(buf, head, 40);
        memcpy(buf + 40, dig, 32);
        sha3_256(buf, sizeof(buf), ch->tip);
        ct_memzero(dig, sizeof(dig));
        ct_memzero(buf, sizeof(buf));
    }
    ct_memzero(head, sizeof(head));
    ch->seq++;
}

void qe_chain_tip(const qe_chain_t *ch, uint8_t out_tip[32]) {
    if (!ch || !out_tip) return;
    memcpy(out_tip, ch->tip, 32);
}

/* ------------------------------------------------------------ receipts -- */

size_t qe_receipt_serialize(const qe_receipt_t *r, uint8_t *buf, size_t cap) {
    if (!r || !buf || cap < QE_RECEIPT_SER_BYTES) return 0;
    memcpy(buf, QE_RECEIPT_MAGIC, 4);
    qe_put_le64(buf + 4, r->seq);
    qe_put_le32(buf + 12, r->sides);
    qe_put_le32(buf + 16, r->result);
    memcpy(buf + 20, r->chain_tip, 32);
    memcpy(buf + 52, r->entropy_digest, 32);
    return QE_RECEIPT_SER_BYTES;
}

int qe_receipt_deserialize(const uint8_t *buf, size_t len, qe_receipt_t *r) {
    if (!buf || !r || len != QE_RECEIPT_SER_BYTES) return QE_E_ARG;
    if (memcmp(buf, QE_RECEIPT_MAGIC, 4) != 0) return QE_E_ARG;
    memset(r, 0, sizeof(*r));
    memcpy(r->magic, QE_RECEIPT_MAGIC, 4);
    r->seq = qe_get_le64(buf + 4);
    r->sides = qe_get_le32(buf + 12);
    r->result = qe_get_le32(buf + 16);
    memcpy(r->chain_tip, buf + 20, 32);
    memcpy(r->entropy_digest, buf + 52, 32);
    return QE_OK;
}

void qe_receipt_keygen(const uint8_t seed48[48], slh_pk_t *pk, slh_sk_t *sk) {
    if (!seed48 || !pk || !sk) return;
    slh_keygen(seed48, pk, sk);
}

int qe_receipt_sign(const slh_sk_t *sk, const qe_receipt_t *r, slh_sig_t *sig) {
    if (!sk || !r || !sig) return QE_E_ARG;
    uint8_t ser[QE_RECEIPT_SER_BYTES];
    size_t n = qe_receipt_serialize(r, ser, sizeof(ser));
    if (n == 0) return QE_E_ARG;
    int rc = slh_sign(sk, NULL, ser, n, sig);
    ct_memzero(ser, sizeof(ser));
    return (rc == 0) ? QE_OK : QE_E_ARG;
}

int qe_receipt_verify(const slh_pk_t *pk, const qe_receipt_t *r,
                      const slh_sig_t *sig) {
    if (!pk || !r || !sig) return QE_E_ARG;
    uint8_t ser[QE_RECEIPT_SER_BYTES];
    size_t n = qe_receipt_serialize(r, ser, sizeof(ser));
    if (n == 0) return QE_E_ARG;
    int ok = slh_verify(pk, ser, n, sig);
    ct_memzero(ser, sizeof(ser));
    return ok ? QE_OK : QE_E_CHAIN;
}

/* ------------------------------------------------------------- high level */

int qe_roll(uint32_t sides, uint32_t *out, size_t nout, uint8_t dig[32]) {
    if (!out || sides < QE_DICE_MIN || sides > QE_DICE_MAX) return QE_E_ARG;
    qe_sample_block_t blk;
    int rc = qe_collect(&blk);
    if (rc != QE_OK) { memset(out, 0, nout * sizeof(uint32_t)); return rc; }
    /* Flatten round-major across sources for symbol-stream health tests. */
    uint64_t flat[QE_SRC_COUNT * QE_SAMPLES_PER_SRC];
    size_t fi = 0;
    for (uint32_t k = 0; k < QE_SAMPLES_PER_SRC; k++)
        for (uint32_t s = 0; s < QE_SRC_COUNT; s++) flat[fi++] = blk.s[s][k];
    uint32_t hf = qe_health_all(flat, fi);
    if (hf != 0u) {
        memset(out, 0, nout * sizeof(uint32_t));       /* fail closed */
        ct_memzero(flat, sizeof(flat));
        ct_memzero(&blk, sizeof(blk));
        return QE_E_FROZEN;
    }
    ct_memzero(flat, sizeof(flat));
    /* Condition: 4 words per face budget (rejection margin), min 64 bytes. */
    size_t pool_len = nout * 16u + 64u;
    uint8_t pool[4096];
    if (pool_len > sizeof(pool)) pool_len = sizeof(pool);
    qe_distill(&blk, NULL, 0, pool, pool_len);
    ct_memzero(&blk, sizeof(blk));
    if (dig) sha3_256(pool, pool_len, dig);
    size_t nwords = pool_len / 4u;
    uint32_t words[1024];
    if (nwords > 1024u) nwords = 1024u;
    for (size_t i = 0; i < nwords; i++) {
        words[i] = (uint32_t)pool[i * 4u]
                 | ((uint32_t)pool[i * 4u + 1] << 8)
                 | ((uint32_t)pool[i * 4u + 2] << 16)
                 | ((uint32_t)pool[i * 4u + 3] << 24);
    }
    ct_memzero(pool, pool_len);
    rc = qe_roll_words(words, nwords, sides, out, nout, NULL);
    ct_memzero(words, sizeof(words));
    return rc;
}

int qe_seed48(uint8_t seed48[48], uint8_t dig[32]) {
    if (!seed48) return QE_E_ARG;
    qe_sample_block_t blk;
    int rc = qe_collect(&blk);
    if (rc != QE_OK) return rc;
    uint64_t flat[QE_SRC_COUNT * QE_SAMPLES_PER_SRC];
    size_t fi = 0;
    for (uint32_t k = 0; k < QE_SAMPLES_PER_SRC; k++)
        for (uint32_t s = 0; s < QE_SRC_COUNT; s++) flat[fi++] = blk.s[s][k];
    uint32_t hf = qe_health_all(flat, fi);
    ct_memzero(flat, sizeof(flat));
    if (hf != 0u) { ct_memzero(&blk, sizeof(blk)); return QE_E_FROZEN; }
    static const char dom[] = "QE-KEY-SEED";
    uint8_t material[96];
    qe_distill(&blk, (const uint8_t *)dom, sizeof(dom) - 1, material, sizeof(material));
    ct_memzero(&blk, sizeof(blk));
    if (dig) sha3_256(material, sizeof(material), dig);
    memcpy(seed48, material, 48);
    ct_memzero(material, sizeof(material));
    return QE_OK;
}
