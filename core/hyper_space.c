/*
 * ViNext v12.0 — hyper_space implementation. See hyper_space.h for the
 * contract. Pure integer arithmetic throughout; 0 allocation.
 */
#include "hyper_space.h"

#include <string.h>

static int32_t hs_sat32(int64_t v) {
    if (v > INT32_MAX) return INT32_MAX;
    if (v < INT32_MIN) return INT32_MIN;
    return (int32_t)v;
}

static unsigned __int128 hs_isqrt128(unsigned __int128 x) {
    if (x == 0) return 0;
    unsigned __int128 r = (unsigned __int128)1 << 64;
    unsigned __int128 y;
    for (;;) {
        y = (r + x / r) >> 1;
        if (y >= r) break;
        r = y;
    }
    while (r + 1 <= x / (r + 1)) r++;
    while (r > x / r) r--;
    return r;
}

static uint64_t hs_splitmix64(uint64_t *state) {
    uint64_t z = (*state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

/* -------------------------------------------------------------- octonion */
/* Fano triples: (1,2,4) (2,3,5) (3,4,6) (4,5,7) (5,6,1) (6,7,2) (7,1,3). */
static const uint8_t HS_TRIPLES[7][3] = {
    {1, 2, 4}, {2, 3, 5}, {3, 4, 6}, {4, 5, 7},
    {5, 6, 1}, {6, 7, 2}, {7, 1, 3}
};

void hs_oct_basis_mul(uint32_t i, uint32_t j, int *sign, uint32_t *idx) {
    if (sign) *sign = 1;
    if (idx) *idx = 0;
    if (i > 7u || j > 7u) return;
    if (i == 0u) { if (idx) *idx = j; return; }
    if (j == 0u) { if (idx) *idx = i; return; }
    if (i == j) { if (sign) *sign = -1; if (idx) *idx = 0; return; }
    for (uint32_t t = 0; t < 7u; t++) {
        uint32_t a = HS_TRIPLES[t][0], b = HS_TRIPLES[t][1], c = HS_TRIPLES[t][2];
        if (i == a && j == b) { if (idx) *idx = c; return; }
        if (i == b && j == c) { if (idx) *idx = a; return; }
        if (i == c && j == a) { if (idx) *idx = b; return; }
        if (i == b && j == a) { if (sign) *sign = -1; if (idx) *idx = c; return; }
        if (i == c && j == b) { if (sign) *sign = -1; if (idx) *idx = a; return; }
        if (i == a && j == c) { if (sign) *sign = -1; if (idx) *idx = b; return; }
    }
    /* Any two distinct imaginary units lie on exactly one Fano line, so
     * this is unreachable; keep a defined, harmless fallback. */
    if (sign) *sign = 1;
    if (idx) *idx = i ^ j;
}

void hs_oct_zero(hs_oct_t *o) {
    if (o) memset(o, 0, sizeof(*o));
}

void hs_oct_set(hs_oct_t *o, const int32_t v[8]) {
    if (!o || !v) return;
    memcpy(o->v, v, sizeof(o->v));
}

void hs_oct_add(const hs_oct_t *a, const hs_oct_t *b, hs_oct_t *out) {
    if (!a || !b || !out) return;
    for (int i = 0; i < 8; i++) out->v[i] = hs_sat32((int64_t)a->v[i] + b->v[i]);
}

void hs_oct_sub(const hs_oct_t *a, const hs_oct_t *b, hs_oct_t *out) {
    if (!a || !b || !out) return;
    for (int i = 0; i < 8; i++) out->v[i] = hs_sat32((int64_t)a->v[i] - b->v[i]);
}

void hs_oct_neg(const hs_oct_t *a, hs_oct_t *out) {
    if (!a || !out) return;
    for (int i = 0; i < 8; i++) out->v[i] = hs_sat32(-(int64_t)a->v[i]);
}

void hs_oct_conj(const hs_oct_t *a, hs_oct_t *out) {
    if (!a || !out) return;
    out->v[0] = a->v[0];
    for (int i = 1; i < 8; i++) out->v[i] = hs_sat32(-(int64_t)a->v[i]);
}

void hs_oct_scale(const hs_oct_t *a, int32_t k_q16, hs_oct_t *out) {
    if (!a || !out) return;
    for (int i = 0; i < 8; i++)
        out->v[i] = hs_sat32(((int64_t)a->v[i] * k_q16) >> 16);
}

void hs_oct_mul(const hs_oct_t *a, const hs_oct_t *b, hs_oct_t *out) {
    if (!a || !b || !out) return;
    int64_t acc[8] = {0};
    for (uint32_t i = 0; i < 8u; i++) {
        if (a->v[i] == 0) continue;
        for (uint32_t j = 0; j < 8u; j++) {
            if (b->v[j] == 0) continue;
            int sign = 1;
            uint32_t idx = 0;
            hs_oct_basis_mul(i, j, &sign, &idx);
            __int128 prod = (__int128)a->v[i] * b->v[j];
            if (sign > 0) acc[idx] += (int64_t)(prod >> 16);
            else acc[idx] -= (int64_t)(prod >> 16);
        }
    }
    for (int i = 0; i < 8; i++) out->v[i] = hs_sat32(acc[i]);
}

int64_t hs_oct_norm_sq(const hs_oct_t *o) {
    if (!o) return 0;
    __int128 s = 0;
    for (int i = 0; i < 8; i++) s += (__int128)o->v[i] * o->v[i];
    return (int64_t)s;
}

int32_t hs_oct_norm(const hs_oct_t *o) {
    int64_t n2 = hs_oct_norm_sq(o);
    if (n2 <= 0) return 0;
    unsigned __int128 r = hs_isqrt128((unsigned __int128)n2);
    return hs_sat32((int64_t)r);
}

void hs_oct_normalize(const hs_oct_t *o, hs_oct_t *out) {
    if (!o || !out) return;
    int64_t n2 = hs_oct_norm_sq(o);
    if (n2 <= 0) { memset(out, 0, sizeof(*out)); return; }
    unsigned __int128 n = hs_isqrt128((unsigned __int128)n2);
    for (int i = 0; i < 8; i++)
        out->v[i] = hs_sat32((int64_t)((( __int128)o->v[i] * HS_Q16_ONE) / (__int128)n));
}

int hs_oct_inv(const hs_oct_t *o, hs_oct_t *out) {
    if (!o || !out) return HS_E_ARG;
    int64_t n2 = hs_oct_norm_sq(o);
    if (n2 == 0) return HS_E_ARG;
    hs_oct_t cj;
    hs_oct_conj(o, &cj);
    for (int i = 0; i < 8; i++) {
        __int128 num = (__int128)cj.v[i] * HS_Q16_ONE * HS_Q16_ONE;
        out->v[i] = hs_sat32((int64_t)(num / n2));
    }
    return HS_OK;
}

/* -------------------------------------------------------------- quat ---- */

void hs_quat_normalize(const hs_quat_t *q, hs_quat_t *out) {
    if (!q || !out) return;
    hs_oct_t o;
    memset(&o, 0, sizeof(o));
    o.v[0] = q->w; o.v[1] = q->x; o.v[2] = q->y; o.v[4] = q->z;
    hs_oct_t u;
    hs_oct_normalize(&o, &u);
    out->w = u.v[0]; out->x = u.v[1]; out->y = u.v[2]; out->z = u.v[4];
}

void hs_quat_rotate_point(const hs_quat_t *q, const int32_t vec[3],
                          int32_t out[3]) {
    if (!q || !vec || !out) return;
    hs_quat_t uq;
    hs_quat_normalize(q, &uq);
    hs_oct_t qo, vo, tmp, ro, qc;
    memset(&qo, 0, sizeof(qo));
    memset(&vo, 0, sizeof(vo));
    qo.v[0] = uq.w; qo.v[1] = uq.x; qo.v[2] = uq.y; qo.v[4] = uq.z;
    vo.v[1] = vec[0]; vo.v[2] = vec[1]; vo.v[4] = vec[2];
    hs_oct_mul(&qo, &vo, &tmp);
    hs_oct_conj(&qo, &qc);
    hs_oct_mul(&tmp, &qc, &ro);
    out[0] = ro.v[1];
    out[1] = ro.v[2];
    out[2] = ro.v[4];
}

/* ------------------------------------------------------------------ CGA - */
/* Basis order: 0:e1 1:e2 2:e3 3:e- (square -1) 4:e+ (square +1). */
static const int HS_SQ[HS_CGA_BASIS] = {1, 1, 1, -1, 1};

static uint32_t hs_pop32(uint32_t x) {
    uint32_t n = 0;
    while (x) { x &= x - 1u; n++; }
    return n;
}

/* Sign of e_A * e_B = sign * e_{A xor B}. */
static int hs_blade_sign(uint32_t A, uint32_t B) {
    int sign = 1;
    uint32_t common = A & B;
    for (uint32_t i = 0; i < HS_CGA_BASIS; i++)
        if (common & (1u << i)) sign *= HS_SQ[i];
    uint32_t parity = 0;
    for (uint32_t j = 0; j < HS_CGA_BASIS; j++) {
        if (!(B & (1u << j))) continue;
        for (uint32_t i = j + 1u; i < HS_CGA_BASIS; i++)
            if (A & (1u << i)) parity ^= 1u;
    }
    if (parity) sign = -sign;
    return sign;
}

void hs_cga_zero(hs_cga_t *m) {
    if (m) memset(m, 0, sizeof(*m));
}

void hs_cga_basis(uint32_t i, hs_cga_t *m) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    if (i < HS_CGA_BASIS) m->c[1u << i] = HS_Q16_ONE;
}

void hs_cga_add(const hs_cga_t *a, const hs_cga_t *b, hs_cga_t *out) {
    if (!a || !b || !out) return;
    for (uint32_t i = 0; i < HS_CGA_BLADES; i++)
        out->c[i] = hs_sat32((int64_t)a->c[i] + b->c[i]);
}

void hs_cga_sub(const hs_cga_t *a, const hs_cga_t *b, hs_cga_t *out) {
    if (!a || !b || !out) return;
    for (uint32_t i = 0; i < HS_CGA_BLADES; i++)
        out->c[i] = hs_sat32((int64_t)a->c[i] - b->c[i]);
}

void hs_cga_scale(const hs_cga_t *a, int32_t k_q16, hs_cga_t *out) {
    if (!a || !out) return;
    for (uint32_t i = 0; i < HS_CGA_BLADES; i++)
        out->c[i] = hs_sat32(((int64_t)a->c[i] * k_q16) >> 16);
}

void hs_cga_gp(const hs_cga_t *a, const hs_cga_t *b, hs_cga_t *out) {
    if (!a || !b || !out) return;
    int64_t acc[HS_CGA_BLADES];
    memset(acc, 0, sizeof(acc));
    for (uint32_t A = 0; A < HS_CGA_BLADES; A++) {
        if (a->c[A] == 0) continue;
        for (uint32_t B = 0; B < HS_CGA_BLADES; B++) {
            if (b->c[B] == 0) continue;
            int s = hs_blade_sign(A, B);
            __int128 prod = (__int128)a->c[A] * b->c[B];
            int64_t term = (int64_t)(prod >> 16);
            if (s > 0) acc[A ^ B] += term;
            else acc[A ^ B] -= term;
        }
    }
    for (uint32_t i = 0; i < HS_CGA_BLADES; i++) out->c[i] = hs_sat32(acc[i]);
}

void hs_cga_wedge(const hs_cga_t *a, const hs_cga_t *b, hs_cga_t *out) {
    if (!a || !b || !out) return;
    int64_t acc[HS_CGA_BLADES];
    memset(acc, 0, sizeof(acc));
    for (uint32_t A = 0; A < HS_CGA_BLADES; A++) {
        if (a->c[A] == 0) continue;
        for (uint32_t B = 0; B < HS_CGA_BLADES; B++) {
            if (b->c[B] == 0) continue;
            if (A & B) continue;              /* not disjoint: no wedge term */
            int s = hs_blade_sign(A, B);
            __int128 prod = (__int128)a->c[A] * b->c[B];
            int64_t term = (int64_t)(prod >> 16);
            if (s > 0) acc[A | B] += term;
            else acc[A | B] -= term;
        }
    }
    for (uint32_t i = 0; i < HS_CGA_BLADES; i++) out->c[i] = hs_sat32(acc[i]);
}

void hs_cga_dual(const hs_cga_t *a, hs_cga_t *out) {
    if (!a || !out) return;
    memset(out, 0, sizeof(*out));
    for (uint32_t mask = 0; mask < HS_CGA_BLADES; mask++) {
        if (a->c[mask] == 0) continue;
        uint32_t comp = (~mask) & (HS_CGA_BLADES - 1u);
        /* Parity of [mask bits ascending ++ complement bits ascending]. */
        uint32_t seq[HS_CGA_BASIS];
        uint32_t n = 0;
        for (uint32_t i = 0; i < HS_CGA_BASIS; i++)
            if (mask & (1u << i)) seq[n++] = i;
        for (uint32_t i = 0; i < HS_CGA_BASIS; i++)
            if (comp & (1u << i)) seq[n++] = i;
        uint32_t parity = 0;
        for (uint32_t i = 0; i < n; i++)
            for (uint32_t j = i + 1u; j < n; j++)
                if (seq[i] > seq[j]) parity ^= 1u;
        int32_t v = a->c[mask];
        out->c[comp] = hs_sat32(parity ? -(int64_t)v : (int64_t)v);
    }
}

void hs_cga_reverse(const hs_cga_t *a, hs_cga_t *out) {
    if (!a || !out) return;
    for (uint32_t mask = 0; mask < HS_CGA_BLADES; mask++) {
        uint32_t g = hs_pop32(mask);
        uint32_t e = (g * (g - 1u)) / 2u;
        int64_t v = a->c[mask];
        out->c[mask] = hs_sat32((e & 1u) ? -v : v);
    }
}

void hs_cga_grade(const hs_cga_t *a, uint32_t g, hs_cga_t *out) {
    if (!a || !out) return;
    for (uint32_t mask = 0; mask < HS_CGA_BLADES; mask++)
        out->c[mask] = (hs_pop32(mask) == g) ? a->c[mask] : 0;
}

int32_t hs_cga_inner(const hs_cga_t *a, const hs_cga_t *b) {
    if (!a || !b) return 0;
    hs_cga_t rb, prod;
    hs_cga_reverse(b, &rb);
    hs_cga_gp(a, &rb, &prod);
    return prod.c[0];
}

void hs_cga_point(int32_t x, int32_t y, int32_t z, hs_cga_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    /* n0 = (e+ - e-)/2 : bit4 +0.5, bit3 -0.5 (Q16 units). */
    int64_t r2 = (__int128)x * x + (__int128)y * y + (__int128)z * z;
    /* ninf coefficient (1/2)|x|^2 in Q16: r2 (Q32 units) >> 17. */
    int64_t half_r2 = (int64_t)(r2 >> 17);
    /* ninf = -(e+ + e-): both conformal bits get -half_r2. */
    out->c[1u << 4] = hs_sat32(32768 - half_r2);
    out->c[1u << 3] = hs_sat32(-32768 - half_r2);
    out->c[1u << 0] = x;
    out->c[1u << 1] = y;
    out->c[1u << 2] = z;
}

void hs_cga_sphere_points(const hs_cga_t *p1, const hs_cga_t *p2,
                          const hs_cga_t *p3, const hs_cga_t *p4,
                          hs_cga_t *out) {
    if (!p1 || !p2 || !p3 || !p4 || !out) return;
    hs_cga_t t1, t2;
    hs_cga_wedge(p1, p2, &t1);
    hs_cga_wedge(&t1, p3, &t2);
    hs_cga_wedge(&t2, p4, out);
}

void hs_cga_sphere_center(const int32_t c[3], int32_t r_q16, hs_cga_t *out) {
    if (!c || !out) return;
    memset(out, 0, sizeof(*out));
    /* s = -2c - 2 n0 + (r^2 - |c|^2) ninf; see header derivation. */
    int64_t c2 = (__int128)c[0] * c[0] + (__int128)c[1] * c[1]
               + (__int128)c[2] * c[2];
    int64_t rr = (__int128)r_q16 * r_q16;
    int64_t coeff = (int64_t)((rr - c2) >> 16);   /* Q16 units */
    out->c[1u << 0] = hs_sat32(-2 * (int64_t)c[0]);
    out->c[1u << 1] = hs_sat32(-2 * (int64_t)c[1]);
    out->c[1u << 2] = hs_sat32(-2 * (int64_t)c[2]);
    out->c[1u << 3] = hs_sat32(HS_Q16_ONE - coeff);
    out->c[1u << 4] = hs_sat32(-HS_Q16_ONE - coeff);
}

void hs_cga_meet(const hs_cga_t *a, const hs_cga_t *b, hs_cga_t *out) {
    if (!a || !b || !out) return;
    hs_cga_t da, db, w;
    hs_cga_dual(a, &da);
    hs_cga_dual(b, &db);
    hs_cga_wedge(&da, &db, &w);
    hs_cga_dual(&w, out);
}

void hs_cga_rotate_point(const hs_cga_t *p, uint32_t i, uint32_t j,
                         uint16_t turns, hs_cga_t *out) {
    if (!p || !out || i > 2u || j > 2u || i == j) return;
    /* cos/sin of half angle (Q15 -> Q16) via vacuum_sea integer CORDIC
     * would create a circular dependency; use a local 16-step CORDIC. */
    static const int32_t ATAN[16] = {
        8192, 4836, 2555, 1297, 651, 326, 163, 81, 41, 20, 10, 5, 3, 1, 1, 0
    };
    uint16_t half = (uint16_t)(turns >> 1);
    /* Reduce to first quadrant, remember quadrant, CORDIC, then remap. */
    uint32_t q = (uint32_t)half >> 14;
    int32_t z = (int32_t)(half & 0x3fffu);
    int64_t x = 652032874LL, y = 0;    /* K * 2^30 */
    for (int it = 0; it < 16; it++) {
        int64_t xs = x >> it, ys = y >> it;
        if (z >= 0) { x -= ys; y += xs; z -= ATAN[it]; }
        else        { x += ys; y -= xs; z += ATAN[it]; }
    }
    int64_t c30 = x, s30 = y;
    int64_t cq15, sq15;
    switch (q) {
    case 0:  cq15 = c30;  sq15 = s30;  break;
    case 1:  cq15 = -s30; sq15 = c30;  break;
    case 2:  cq15 = -c30; sq15 = -s30; break;
    default: cq15 = s30;  sq15 = -c30; break;
    }
    hs_cga_t R, Rrev, t1, t2;
    memset(&R, 0, sizeof(R));
    R.c[0] = hs_sat32(cq15 >> 14);                       /* Q30 -> Q16 */
    R.c[(1u << i) | (1u << j)] = hs_sat32(-(sq15 >> 14));
    hs_cga_reverse(&R, &Rrev);
    hs_cga_gp(&R, p, &t1);
    hs_cga_gp(&t1, &Rrev, &t2);
    *out = t2;
}

void hs_cga_point_coords(const hs_cga_t *p, int32_t out_xyz[3]) {
    if (!p || !out_xyz) return;
    out_xyz[0] = p->c[1u << 0];
    out_xyz[1] = p->c[1u << 1];
    out_xyz[2] = p->c[1u << 2];
}

/* ------------------------------------------------------------- HDC-2048 - */

static void hs_hdc_base(hs_hv_t *out) {
    uint64_t st = 0x48534443ULL ^ 0x9e3779b97f4a7c15ull;   /* "HDC" seed */
    for (uint32_t i = 0; i < HS_HDC_WORDS; i++) out->w[i] = hs_splitmix64(&st);
}

void hs_hdc_encode_num8(uint8_t level, hs_hv_t *out) {
    if (!out) return;
    hs_hdc_base(out);
    uint32_t flips = (uint32_t)level * (HS_HDC_BITS / 256u);   /* level*8 */
    for (uint32_t i = 0; i < flips; i++)
        out->w[i >> 6] ^= 1ull << (i & 63u);
}

void hs_hdc_bind(const hs_hv_t *a, const hs_hv_t *b, hs_hv_t *out) {
    if (!a || !b || !out) return;
    for (uint32_t i = 0; i < HS_HDC_WORDS; i++) out->w[i] = a->w[i] ^ b->w[i];
}

void hs_hdc_bundle2(const hs_hv_t *a, const hs_hv_t *b, hs_hv_t *out) {
    if (!a || !b || !out) return;
    hs_hv_t tie;
    uint64_t st = 0x42554e44ULL;    /* "BUND" */
    for (uint32_t i = 0; i < HS_HDC_WORDS; i++) tie.w[i] = hs_splitmix64(&st);
    for (uint32_t i = 0; i < HS_HDC_WORDS; i++)
        out->w[i] = (a->w[i] & b->w[i]) | (a->w[i] & tie.w[i]) | (b->w[i] & tie.w[i]);
}

void hs_hdc_permute(const hs_hv_t *a, uint32_t shift_bits, hs_hv_t *out) {
    if (!a || !out) return;
    shift_bits %= HS_HDC_BITS;
    uint32_t word_shift = shift_bits >> 6;
    uint32_t bit_shift = shift_bits & 63u;
    hs_hv_t tmp;
    for (uint32_t i = 0; i < HS_HDC_WORDS; i++) {
        uint32_t src = (i + HS_HDC_WORDS - word_shift) % HS_HDC_WORDS;
        uint64_t v = a->w[src] << bit_shift;
        if (bit_shift)
            v |= a->w[(src + HS_HDC_WORDS - 1u) % HS_HDC_WORDS] >> (64u - bit_shift);
        tmp.w[i] = v;
    }
    *out = tmp;
}

uint32_t hs_hdc_hamming(const hs_hv_t *a, const hs_hv_t *b) {
    if (!a || !b) return HS_HDC_BITS;
    uint32_t n = 0;
    for (uint32_t i = 0; i < HS_HDC_WORDS; i++) {
        uint64_t x = a->w[i] ^ b->w[i];
        while (x) { x &= x - 1u; n++; }
    }
    return n;
}

int32_t hs_hdc_similarity_q15(const hs_hv_t *a, const hs_hv_t *b) {
    uint32_t h = hs_hdc_hamming(a, b);
    return (int32_t)(((int64_t)(HS_HDC_BITS - h) * 32767) / (int64_t)HS_HDC_BITS);
}

uint8_t hs_hdc_decode_num8(const hs_hv_t *v) {
    if (!v) return 0;
    uint32_t best = UINT32_MAX;
    uint32_t best_l = 0;
    hs_hv_t cand;
    for (uint32_t level = 0; level < 256u; level++) {
        hs_hdc_encode_num8((uint8_t)level, &cand);
        uint32_t d = hs_hdc_hamming(v, &cand);
        if (d < best) { best = d; best_l = level; }
    }
    return (uint8_t)best_l;
}
