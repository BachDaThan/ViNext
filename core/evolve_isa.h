/*
 * ViNext v3.0 — Shared Straight-Line Evolution ISA, Multi-Scale Path Divergence
 * Analyzer, and Portable Discovery Record Verification (single source of truth
 * for core/evolve_engine.c and targets/proofgrid_shards.c).
 */
#ifndef VINEXT_EVOLVE_ISA_H
#define VINEXT_EVOLVE_ISA_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    SO_NOP = 0, SO_ADD, SO_SUB, SO_SHL1, SO_SHL2, SO_SHR1,
    SO_XOR, SO_AND, SO_OR, SO_MOV, SO_COUNT
};

static const char *const EV_SO_NAMES[SO_COUNT] = {
    "nop","add","sub","shl1","shl2","shr1","xor","and","or","mov"
};

#define EV_PROG_LEN   5
#define EV_REC_BYTES  48
#define EV_NTASKS     14

typedef struct { uint8_t op, dst, src; } sinstr_t;
typedef struct { sinstr_t ins[EV_PROG_LEN]; } sprog_t;

/* Meso-scale algebraic & data-structure invariant flags */
enum {
    EV_ALG_COMMUTATIVE   = 1u << 0, /* f(x,y) == f(y,x) */
    EV_ALG_IDEMPOTENT    = 1u << 1, /* f(x,x) == x */
    EV_ALG_ODD           = 1u << 2, /* f(-x,-y) == -f(x,y) */
    EV_ALG_EVEN          = 1u << 3, /* f(-x,-y) == f(x,y) */
    EV_ALG_BIJECTIVE_8   = 1u << 4, /* x -> f(x,0) & 0xff is a permutation of 0..255 */
    EV_ALG_INVOLUTIVE    = 1u << 5, /* f(f(x,y),y) == x */
    EV_ALG_BIT_SHRINK    = 1u << 6, /* (f(x,y) & x) == f(x,y) subset filter */
    EV_ALG_LOW_COLLISION = 1u << 7, /* 2D hash (x,y)->f&63 <= 35% collision on 64 keys */
    EV_ALG_LINEAR_X      = 1u << 8, /* f(a+b,0) == f(a,0)+f(b,0) */
    EV_ALG_NONTRIVIAL    = 1u << 9  /* not constant, not x, not y, not 0 */
};

typedef struct {
    uint64_t s1_trace;      /* Scale 1: micro intermediate step-transition bitmask */
    uint32_t s2_alg;        /* Scale 2: meso algebraic invariant bitfield */
    uint32_t collision_pct; /* 2D hash collision percentage (0..100) */
    uint64_t s3_fp;         /* Scale 3: macro canonical 64-bit semantic fingerprint */
} ev_behavior_t;

typedef struct {
    uint8_t  spec_id;       /* 0 = open-ended novelty discovery, 1..EV_NTASKS = SOAR task */
    uint8_t  ops;           /* count of non-NOP instructions */
    uint16_t flags;         /* reserved (0) */
    uint32_t alg_flags;     /* s2_alg */
    uint32_t novelty_milli; /* k-NN multi-scale divergence * 1000 */
    uint32_t collision_pct; /* 0..100 */
    uint64_t fingerprint;   /* s3_fp */
    uint64_t s1_trace;      /* s1_trace */
    sprog_t  prog;          /* exact bytecode */
} ev_disc_rec_t;

static inline uint64_t ev_mix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static inline uint32_t ev_pop64(uint64_t x) {
    uint32_t c = 0;
    while (x) { x &= x - 1ULL; c++; }
    return c;
}

static inline int64_t ev_asr1(int64_t v) {
    uint64_t u = (uint64_t)v >> 1;
    if (v < 0) u |= (1ULL << 63);
    return (int64_t)u;
}

static inline int64_t exec_sprog(const sprog_t *p, int64_t x, int64_t y) {
    uint64_t r[4] = { (uint64_t)x, (uint64_t)y, 0ULL, 1ULL };
    for (int i = 0; i < EV_PROG_LEN; i++) {
        uint8_t d = p->ins[i].dst & 3u, s = p->ins[i].src & 3u;
        switch (p->ins[i].op) {
        case SO_NOP:  break;
        case SO_ADD:  r[d] += r[s]; break;
        case SO_SUB:  r[d] -= r[s]; break;
        case SO_SHL1: r[d] = r[s] << 1; break;
        case SO_SHL2: r[d] = r[s] << 2; break;
        case SO_SHR1: r[d] = (uint64_t)ev_asr1((int64_t)r[s]); break;
        case SO_XOR:  r[d] ^= r[s]; break;
        case SO_AND:  r[d] &= r[s]; break;
        case SO_OR:   r[d] |= r[s]; break;
        case SO_MOV:  r[d] = r[s]; break;
        default: break;
        }
    }
    return (int64_t)r[0];
}

static inline int prog_cost(const sprog_t *p) {
    int c = 0;
    for (int i = 0; i < EV_PROG_LEN; i++) if (p->ins[i].op != SO_NOP) c++;
    return c;
}

static inline void fmt_sprog(const sprog_t *p, char *buf, size_t cap) {
    size_t pos = 0;
    buf[0] = '\0';
    for (int i = 0; i < EV_PROG_LEN; i++) {
        if (p->ins[i].op == SO_NOP || p->ins[i].op >= SO_COUNT) continue;
        int n = snprintf(buf + pos, cap - pos, "%s%s r%u, r%u",
                         pos ? "; " : "", EV_SO_NAMES[p->ins[i].op],
                         (unsigned)(p->ins[i].dst & 3u), (unsigned)(p->ins[i].src & 3u));
        if (n < 0 || pos + (size_t)n >= cap) break;
        pos += (size_t)n;
    }
    if (pos == 0 && cap > 3) memcpy(buf, "nop", 4);
}

static const int64_t EV_TEST_PTS[14][2] = {
    {0,0},{1,0},{-1,0},{2,3},{-5,7},{13,-4},{100,25},{1024,-1024},
    {65535,17},{-32768,99},{123456,654321},{-99999,11111},
    {(int64_t)0x4000000000000000ULL, 1}, {(int64_t)0x8000000000000001ULL, -1}
};

typedef int64_t (*ev_spec_fn)(int64_t x, int64_t y);
static inline int64_t ev_spec_mul3(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 3ULL); }
static inline int64_t ev_spec_mul5(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 5ULL); }
static inline int64_t ev_spec_mul6(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 6ULL); }
static inline int64_t ev_spec_mul7(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 7ULL); }
static inline int64_t ev_spec_mul9(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 9ULL); }
static inline int64_t ev_spec_mul10(int64_t x, int64_t y)   { (void)y; return (int64_t)((uint64_t)x * 10ULL); }
static inline int64_t ev_spec_mul12(int64_t x, int64_t y)   { (void)y; return (int64_t)((uint64_t)x * 12ULL); }
static inline int64_t ev_spec_mul15(int64_t x, int64_t y)   { (void)y; return (int64_t)((uint64_t)x * 15ULL); }
static inline int64_t ev_spec_add2x_y(int64_t x, int64_t y) { return (int64_t)((uint64_t)x * 2ULL + (uint64_t)y); }
static inline int64_t ev_spec_sub3x_y(int64_t x, int64_t y) { return (int64_t)((uint64_t)x * 3ULL - (uint64_t)y); }
/* Data-structure & bit-level micro-kernels (v3.0) */
static inline int64_t ev_spec_clear_lsb(int64_t x, int64_t y)  { (void)y; return (int64_t)((uint64_t)x & ((uint64_t)x - 1ULL)); }
static inline int64_t ev_spec_iso_lsb(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x & (0ULL - (uint64_t)x)); }
static inline int64_t ev_spec_ring_next(int64_t x, int64_t y)  { return (int64_t)(((uint64_t)x + 1ULL) & (uint64_t)y); }
static inline int64_t ev_spec_avg_noovf(int64_t x, int64_t y)  { return (int64_t)(((uint64_t)x & (uint64_t)y) + (uint64_t)ev_asr1(x ^ y)); }

typedef struct { const char *name; ev_spec_fn fn; int base_cost; } ev_task_t;

static inline const ev_task_t *ev_get_tasks(void) {
    static const ev_task_t tasks[EV_NTASKS] = {
        { "mul3_nomul",     ev_spec_mul3,      5 },
        { "mul5_nomul",     ev_spec_mul5,      5 },
        { "mul6_nomul",     ev_spec_mul6,      5 },
        { "mul7_nomul",     ev_spec_mul7,      5 },
        { "mul9_nomul",     ev_spec_mul9,      5 },
        { "mul10_nomul",    ev_spec_mul10,     5 },
        { "mul12_nomul",    ev_spec_mul12,     5 },
        { "mul15_nomul",    ev_spec_mul15,     5 },
        { "fma2x_y",        ev_spec_add2x_y,   7 },
        { "sub3x_y",        ev_spec_sub3x_y,   7 },
        { "ds_clear_lsb",   ev_spec_clear_lsb, 5 },
        { "ds_isolate_lsb", ev_spec_iso_lsb,   4 },
        { "ds_ring_next",   ev_spec_ring_next, 5 },
        { "ds_avg_noovf",   ev_spec_avg_noovf, 8 }
    };
    return tasks;
}

static inline int ev_verify_spec(const sprog_t *p, ev_spec_fn spec) {
    for (int i = 0; i < 14; i++) {
        if (exec_sprog(p, EV_TEST_PTS[i][0], EV_TEST_PTS[i][1]) != spec(EV_TEST_PTS[i][0], EV_TEST_PTS[i][1]))
            return 0;
    }
    for (int64_t x = -16; x <= 16; x++) {
        for (int64_t y = -8; y <= 8; y++) {
            if (exec_sprog(p, x, y) != spec(x, y)) return 0;
        }
    }
    return 1;
}

/* Compute 3-scale behavior descriptor for Open-Ended Novelty Search */
static inline ev_behavior_t ev_analyze(const sprog_t *p) {
    ev_behavior_t b;
    memset(&b, 0, sizeof(b));
    uint64_t fp = 0x243f6a8885a308d3ULL;
    uint64_t tr = 0ULL;
    int comm = 1, idem = 1, odd = 1, even = 1, invol = 1, shrink = 1, lin = 1;
    int is_x = 1, is_y = 1, is_const = 1;
    int64_t first_out = exec_sprog(p, EV_TEST_PTS[0][0], EV_TEST_PTS[0][1]);

    for (int i = 0; i < 14; i++) {
        int64_t x = EV_TEST_PTS[i][0], y = EV_TEST_PTS[i][1];
        uint64_t r[4] = { (uint64_t)x, (uint64_t)y, 0ULL, 1ULL };
        uint64_t prev = r[0];
        uint64_t step_bits = 0;
        for (int s = 0; s < EV_PROG_LEN; s++) {
            uint8_t d = p->ins[s].dst & 3u, sr = p->ins[s].src & 3u;
            switch (p->ins[s].op) {
            case SO_NOP:  break;
            case SO_ADD:  r[d] += r[sr]; break;
            case SO_SUB:  r[d] -= r[sr]; break;
            case SO_SHL1: r[d] = r[sr] << 1; break;
            case SO_SHL2: r[d] = r[sr] << 2; break;
            case SO_SHR1: r[d] = (uint64_t)ev_asr1((int64_t)r[sr]); break;
            case SO_XOR:  r[d] ^= r[sr]; break;
            case SO_AND:  r[d] &= r[sr]; break;
            case SO_OR:   r[d] |= r[sr]; break;
            case SO_MOV:  r[d] = r[sr]; break;
            default: break;
            }
            if (r[0] != prev) step_bits ^= ev_mix64(r[0] ^ ((uint64_t)s << 56));
            prev = r[0];
        }
        int64_t out = (int64_t)r[0];
        tr ^= (ev_pop64(step_bits) >= 32u ? (1ULL << (i * 4)) : 0ULL) | ((step_bits & 0xfULL) << ((i * 4) & 60));
        fp = ev_mix64(fp ^ (uint64_t)out ^ ((uint64_t)i * 0x517cc1b727220a95ULL));
        if (out != x) is_x = 0;
        if (out != y) is_y = 0;
        if (out != first_out) is_const = 0;
        if (exec_sprog(p, y, x) != out) comm = 0;
        if (exec_sprog(p, x, x) != x) idem = 0;
        int64_t nx = (int64_t)(0ULL - (uint64_t)x), ny = (int64_t)(0ULL - (uint64_t)y);
        int64_t nout = exec_sprog(p, nx, ny);
        if (nout != (int64_t)(0ULL - (uint64_t)out)) odd = 0;
        if (nout != out) even = 0;
        if (exec_sprog(p, out, y) != x) invol = 0;
        if (((uint64_t)out & (uint64_t)x) != (uint64_t)out) shrink = 0;
    }
    /* Linearity on x */
    static const int64_t lp[4][2] = {{3,5},{-7,11},{19,-23},{100,200}};
    for (int i = 0; i < 4; i++) {
        uint64_t fa = (uint64_t)exec_sprog(p, lp[i][0], 0);
        uint64_t fb = (uint64_t)exec_sprog(p, lp[i][1], 0);
        uint64_t fab = (uint64_t)exec_sprog(p, lp[i][0] + lp[i][1], 0);
        if (fa + fb != fab) lin = 0;
    }
    /* 8-bit 1D bijectivity check */
    uint8_t seen[256];
    memset(seen, 0, sizeof(seen));
    int bij = 1;
    for (int x = 0; x < 256; x++) {
        uint8_t v = (uint8_t)(exec_sprog(p, x, 0) & 0xff);
        if (seen[v]) { bij = 0; break; }
        seen[v] = 1;
    }
    /* 2D hash collision check on 64 keys into 64 buckets */
    uint64_t bmask = 0;
    int uniq = 0;
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) {
            uint32_t h = (uint32_t)(exec_sprog(p, x * 13 + 7, y * 29 + 3) & 63);
            if (!(bmask & (1ULL << h))) { bmask |= (1ULL << h); uniq++; }
        }
    }
    b.collision_pct = (uint32_t)((64 - uniq) * 100 / 64);

    uint32_t alg = 0;
    if (comm) alg |= EV_ALG_COMMUTATIVE;
    if (idem) alg |= EV_ALG_IDEMPOTENT;
    if (odd)  alg |= EV_ALG_ODD;
    if (even) alg |= EV_ALG_EVEN;
    if (bij)  alg |= EV_ALG_BIJECTIVE_8;
    if (invol) alg |= EV_ALG_INVOLUTIVE;
    if (shrink) alg |= EV_ALG_BIT_SHRINK;
    if (b.collision_pct <= 35u) alg |= EV_ALG_LOW_COLLISION;
    if (lin)  alg |= EV_ALG_LINEAR_X;
    if (!is_x && !is_y && !is_const) alg |= EV_ALG_NONTRIVIAL;

    b.s1_trace = tr;
    b.s2_alg = alg;
    b.s3_fp = fp;
    return b;
}

static inline double ev_divergence(const ev_behavior_t *a, const ev_behavior_t *b) {
    uint32_t d1 = ev_pop64(a->s1_trace ^ b->s1_trace);
    uint32_t d2 = ev_pop64((uint64_t)(a->s2_alg ^ b->s2_alg));
    uint32_t d3 = ev_pop64(a->s3_fp ^ b->s3_fp);
    return (double)d1 + 4.0 * (double)d2 + 1.5 * (double)d3;
}

static inline const char *ev_alg_label(uint32_t alg) {
    if (alg & EV_ALG_INVOLUTIVE)    return "involutive_codec";
    if ((alg & EV_ALG_BIJECTIVE_8) && (alg & EV_ALG_LOW_COLLISION)) return "bijective_hash_mix";
    if (alg & EV_ALG_BIJECTIVE_8)   return "bijective_perm";
    if (alg & EV_ALG_LOW_COLLISION) return "hash_2d_mix";
    if (alg & EV_ALG_BIT_SHRINK)    return "bitset_filter";
    if ((alg & EV_ALG_COMMUTATIVE) && (alg & EV_ALG_IDEMPOTENT)) return "semilattice_op";
    if (alg & EV_ALG_COMMUTATIVE)   return "commutative_op";
    if (alg & EV_ALG_LINEAR_X)      return "linear_transform";
    if (alg & EV_ALG_ODD)           return "odd_symmetric";
    if (alg & EV_ALG_EVEN)          return "even_symmetric";
    return "general_kernel";
}

static inline void ev_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline uint32_t ev_r32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline void ev_u64_le(uint8_t *p, uint64_t v) {
    ev_u32_le(p, (uint32_t)v); ev_u32_le(p + 4, (uint32_t)(v >> 32));
}
static inline uint64_t ev_r64_le(const uint8_t *p) {
    return (uint64_t)ev_r32_le(p) | ((uint64_t)ev_r32_le(p + 4) << 32);
}

static inline void ev_pack_rec(const ev_disc_rec_t *r, uint8_t out[EV_REC_BYTES]) {
    memset(out, 0, EV_REC_BYTES);
    out[0] = r->spec_id;
    out[1] = r->ops;
    out[2] = (uint8_t)(r->flags & 0xff);
    out[3] = (uint8_t)(r->flags >> 8);
    ev_u32_le(out + 4, r->alg_flags);
    ev_u32_le(out + 8, r->novelty_milli);
    ev_u32_le(out + 12, r->collision_pct);
    ev_u64_le(out + 16, r->fingerprint);
    ev_u64_le(out + 24, r->s1_trace);
    for (int i = 0; i < EV_PROG_LEN; i++) {
        out[32 + i * 3 + 0] = r->prog.ins[i].op;
        out[32 + i * 3 + 1] = r->prog.ins[i].dst & 3u;
        out[32 + i * 3 + 2] = r->prog.ins[i].src & 3u;
    }
}

static inline void ev_unpack_rec(const uint8_t in[EV_REC_BYTES], ev_disc_rec_t *r) {
    memset(r, 0, sizeof(*r));
    r->spec_id = in[0];
    r->ops = in[1];
    r->flags = (uint16_t)in[2] | ((uint16_t)in[3] << 8);
    r->alg_flags = ev_r32_le(in + 4);
    r->novelty_milli = ev_r32_le(in + 8);
    r->collision_pct = ev_r32_le(in + 12);
    r->fingerprint = ev_r64_le(in + 16);
    r->s1_trace = ev_r64_le(in + 24);
    for (int i = 0; i < EV_PROG_LEN; i++) {
        r->prog.ins[i].op  = in[32 + i * 3 + 0];
        r->prog.ins[i].dst = in[32 + i * 3 + 1] & 3u;
        r->prog.ins[i].src = in[32 + i * 3 + 2] & 3u;
    }
}

static inline int ev_verify_rec(const ev_disc_rec_t *r) {
    if (r->ops == 0 || r->ops > EV_PROG_LEN) return 0;
    if (r->spec_id > EV_NTASKS) return 0;
    for (int i = 0; i < EV_PROG_LEN; i++) {
        if (r->prog.ins[i].op >= SO_COUNT) return 0;
    }
    if ((uint8_t)prog_cost(&r->prog) != r->ops) return 0;
    ev_behavior_t b = ev_analyze(&r->prog);
    if (b.s3_fp != r->fingerprint || b.s1_trace != r->s1_trace ||
        b.s2_alg != r->alg_flags || b.collision_pct != r->collision_pct) return 0;
    if (r->spec_id == 0 && !(b.s2_alg & EV_ALG_NONTRIVIAL)) return 0;
    if (r->spec_id > 0) {
        const ev_task_t *tasks = ev_get_tasks();
        if (!ev_verify_spec(&r->prog, tasks[r->spec_id - 1].fn)) return 0;
    }
    return 1;
}

#endif
