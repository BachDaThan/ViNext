/*
 * ViNext v12.0 — vacuum_sea implementation. See vacuum_sea.h for the
 * contract. Integer-only (Q15/Q30/Q40 fixed point), 0 malloc, 0 float:
 * the heaviest temporaries are fixed-size stack arrays (<= 512 B).
 */
#include "vacuum_sea.h"

#include <string.h>

/* ----------------------------------------------------------- utilities -- */

static int32_t vs_sat16(int64_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int32_t)v;
}

static unsigned __int128 vs_isqrt128(unsigned __int128 x) {
    if (x == 0) return 0;
    unsigned __int128 r = (unsigned __int128)1 << 64;
    unsigned __int128 y;
    /* Newton from above: converges in <= 64 iterations for 128-bit input. */
    for (;;) {
        y = (r + x / r) >> 1;
        if (y >= r) break;
        r = y;
    }
    while (r + 1 <= x / (r + 1)) r++;
    while (r > x / r) r--;
    return r;
}

static int64_t vs_clampi64(__int128 v) {
    if (v > INT64_MAX) return INT64_MAX;
    if (v < INT64_MIN) return INT64_MIN;
    return (int64_t)v;
}

static uint32_t vs_bitlen128(unsigned __int128 x) {
    uint32_t n = 0;
    while (x) { n++; x >>= 1; }
    return n;
}

static int32_t vs_clamp_q15(int64_t v) {
    if (v > VS_Q15_ONE) return VS_Q15_ONE;
    if (v < -VS_Q15_ONE) return -VS_Q15_ONE;
    return (int32_t)v;
}

/* ------------------------------------------------------------ CORDIC ---- */
/* atan(2^-i) in turns*65536 and the CORDIC gain inverse K*2^30. */
static const int32_t VS_ATAN[16] = {
    8192, 4836, 2555, 1297, 651, 326, 163, 81, 41, 20, 10, 5, 3, 1, 1, 0
};
#define VS_CORDIC_K 652032874LL   /* 0.607252935 * 2^30 */

/* sin/cos of rem in [0, 16384] turns (0..90 deg), CORDIC in Q30. */
static void vs_cordic(uint16_t rem_turns, int64_t *sin_q30, int64_t *cos_q30) {
    int64_t x = VS_CORDIC_K, y = 0;
    int32_t z = (int32_t)rem_turns;
    for (int i = 0; i < 16; i++) {
        int64_t xs = x >> i, ys = y >> i;
        if (z >= 0) { x -= ys; y += xs; z -= VS_ATAN[i]; }
        else        { x += ys; y -= xs; z += VS_ATAN[i]; }
    }
    *cos_q30 = x;
    *sin_q30 = y;
}

int32_t vs_sin_q15(uint16_t turns) {
    uint32_t q = (uint32_t)turns >> 14;          /* quadrant 0..3 */
    uint16_t rem = (uint16_t)(turns & 0x3fffu);  /* 0..90 deg     */
    int64_t s, c;
    vs_cordic(rem, &s, &c);
    int64_t r = (q == 0) ? s : (q == 1) ? c : (q == 2) ? -s : -c;
    return vs_clamp_q15((int32_t)(r >> 15));
}

int32_t vs_cos_q15(uint16_t turns) {
    uint32_t q = (uint32_t)turns >> 14;
    uint16_t rem = (uint16_t)(turns & 0x3fffu);
    int64_t s, c;
    vs_cordic(rem, &s, &c);
    int64_t r = (q == 0) ? c : (q == 1) ? -s : (q == 2) ? -c : s;
    return vs_clamp_q15((int32_t)(r >> 15));
}

/* ================================================================== ZX == */

void vs_zx_init(vs_zx_t *zx, uint32_t n_qubits) {
    if (!zx) return;
    memset(zx, 0, sizeof(*zx));
    for (uint32_t i = 0; i < VS_ZX_MAX_NODES; i++) {
        zx->node[i].color = VS_ZX_DEAD;
        zx->node[i].wire = 255u;
    }
    for (uint32_t q = 0; q < VS_MAX_QUBITS; q++) zx->head[q] = 255u;
    if (n_qubits > VS_ZX_MAX_NODES) n_qubits = VS_ZX_MAX_NODES;
    for (uint32_t q = 0; q < n_qubits; q++) {
        uint32_t id = zx->n_nodes++;
        zx->node[id].color = VS_ZX_Z;
        zx->node[id].wire = (uint8_t)q;
        zx->head[q] = (uint8_t)id;
    }
}

static int vs_zx_new_node(vs_zx_t *zx, uint8_t color, uint16_t phase) {
    uint32_t id = VS_ZX_MAX_NODES;
    for (uint32_t i = 0; i < VS_ZX_MAX_NODES; i++) {
        if (zx->node[i].color == VS_ZX_DEAD) { id = i; break; }
    }
    if (id >= VS_ZX_MAX_NODES) return -1;
    if (id >= zx->n_nodes) zx->n_nodes = id + 1u;
    memset(&zx->node[id], 0, sizeof(zx->node[id]));
    zx->node[id].color = color;
    zx->node[id].wire = 255u;
    zx->node[id].phase = phase;
    return (int)id;
}

static int vs_zx_edge_plain(vs_zx_t *zx, uint32_t a, uint32_t b) {
    if (a >= VS_ZX_MAX_NODES || b >= VS_ZX_MAX_NODES || a == b) return VS_E_ARG;
    zx->node[a].plain_deg |= 1ull << b;
    zx->node[b].plain_deg |= 1ull << a;
    return VS_OK;
}

static int vs_zx_edge_hedge(vs_zx_t *zx, uint32_t a, uint32_t b) {
    if (a >= VS_ZX_MAX_NODES || b >= VS_ZX_MAX_NODES || a == b) return VS_E_ARG;
    zx->node[a].hedge_deg |= 1ull << b;
    zx->node[b].hedge_deg |= 1ull << a;
    return VS_OK;
}

/* Insert a fresh spider of `color` plain-chained after qubit q's head. */
static int vs_zx_insert(vs_zx_t *zx, uint32_t q, uint8_t color,
                        uint16_t phase, uint32_t *out_id) {
    if (q >= VS_MAX_QUBITS || zx->head[q] == 255u) return VS_E_BOUND;
    int id = vs_zx_new_node(zx, color, phase);
    if (id < 0) return VS_E_BOUND;
    int rc = vs_zx_edge_plain(zx, zx->head[q], (uint32_t)id);
    if (rc != VS_OK) return rc;
    zx->head[q] = (uint8_t)id;
    *out_id = (uint32_t)id;
    return VS_OK;
}

int vs_zx_build(vs_zx_t *zx, const vs_zx_op_t *ops, size_t n_ops) {
    if (!zx || (!ops && n_ops > 0)) return VS_E_ARG;
    for (size_t i = 0; i < n_ops; i++) {
        const vs_zx_op_t *op = &ops[i];
        uint32_t a = op->a, b = op->b, nid = 0;
        int rc;
        switch (op->gate) {
        case VS_G_H:
            if (a >= VS_MAX_QUBITS || zx->head[a] == 255u) return VS_E_BOUND;
            rc = vs_zx_new_node(zx, VS_ZX_Z, 0);
            if (rc < 0) return VS_E_BOUND;
            nid = (uint32_t)rc;
            rc = vs_zx_edge_hedge(zx, zx->head[a], nid);
            if (rc != VS_OK) return rc;
            zx->head[a] = (uint8_t)nid;
            break;
        case VS_G_X:
            rc = vs_zx_insert(zx, a, VS_ZX_X, 32768u, &nid);
            if (rc != VS_OK) return rc;
            break;
        case VS_G_Z:
        case VS_G_RZ:
            if (a >= VS_MAX_QUBITS || zx->head[a] == 255u) return VS_E_BOUND;
            if (zx->node[zx->head[a]].color == VS_ZX_Z) {
                uint16_t ph = (op->gate == VS_G_Z) ? 32768u : op->phase;
                zx->node[zx->head[a]].phase =
                    (uint16_t)(zx->node[zx->head[a]].phase + ph);
            } else {
                rc = vs_zx_insert(zx, a, VS_ZX_Z,
                                   (op->gate == VS_G_Z) ? 32768u : op->phase, &nid);
                if (rc != VS_OK) return rc;
            }
            break;
        case VS_G_RX:
            if (a >= VS_MAX_QUBITS || zx->head[a] == 255u) return VS_E_BOUND;
            if (zx->node[zx->head[a]].color == VS_ZX_X) {
                zx->node[zx->head[a]].phase =
                    (uint16_t)(zx->node[zx->head[a]].phase + op->phase);
            } else {
                rc = vs_zx_insert(zx, a, VS_ZX_X, op->phase, &nid);
                if (rc != VS_OK) return rc;
            }
            break;
        case VS_G_CNOT: {
            uint32_t zc = 0, xt = 0;
            rc = vs_zx_insert(zx, a, VS_ZX_Z, 0, &zc);
            if (rc != VS_OK) return rc;
            rc = vs_zx_insert(zx, b, VS_ZX_X, 0, &xt);
            if (rc != VS_OK) return rc;
            rc = vs_zx_edge_plain(zx, zc, xt);
            if (rc != VS_OK) return rc;
            break;
        }
        case VS_G_CZ: {
            uint32_t za = 0, zb = 0;
            rc = vs_zx_insert(zx, a, VS_ZX_Z, 0, &za);
            if (rc != VS_OK) return rc;
            rc = vs_zx_insert(zx, b, VS_ZX_Z, 0, &zb);
            if (rc != VS_OK) return rc;
            rc = vs_zx_edge_hedge(zx, za, zb);
            if (rc != VS_OK) return rc;
            break;
        }
        default:
            return VS_E_GATE;
        }
    }
    zx->nodes_before = vs_zx_live_nodes(zx);
    return VS_OK;
}

static uint64_t vs_mask_bit(uint32_t i) { return 1ull << (i & 63u); }

/* Remove node id from the graph: clear its bits everywhere, mark dead,
 * and repoint any head that referenced it to `redirect` (255 = none). */
static void vs_zx_remove(vs_zx_t *zx, uint32_t id, uint32_t redirect) {
    uint64_t bit = vs_mask_bit(id);
    for (uint32_t i = 0; i < VS_ZX_MAX_NODES; i++) {
        zx->node[i].plain_deg &= ~bit;
        zx->node[i].hedge_deg &= ~bit;
    }
    for (uint32_t q = 0; q < VS_MAX_QUBITS; q++) {
        if (zx->head[q] == (uint8_t)id && redirect != 255u)
            zx->head[q] = (uint8_t)redirect;
    }
    zx->node[id].color = VS_ZX_DEAD;
    zx->node[id].plain_deg = 0;
    zx->node[id].hedge_deg = 0;
    zx->node[id].phase = 0;
    zx->node[id].wire = 255u;
}

/* FUSE: merge b into a (same colour, plain edge a-b). */
static void vs_zx_fuse(vs_zx_t *zx, uint32_t a, uint32_t b) {
    zx->node[a].phase = (uint16_t)(zx->node[a].phase + zx->node[b].phase);
    if (zx->node[a].wire == 255u && zx->node[b].wire != 255u)
        zx->node[a].wire = zx->node[b].wire;
    uint64_t bp = zx->node[b].plain_deg & ~vs_mask_bit(a);
    uint64_t bh = zx->node[b].hedge_deg;
    /* H-PAIR: neighbours joined to BOTH a and b by H-edges become plain. */
    uint64_t both_h = bh & zx->node[a].hedge_deg;
    for (uint32_t c = 0; c < VS_ZX_MAX_NODES; c++) {
        if (both_h & vs_mask_bit(c)) {
            zx->node[a].hedge_deg &= ~vs_mask_bit(c);
            zx->node[c].hedge_deg &= ~vs_mask_bit(a);
            zx->node[a].plain_deg |= vs_mask_bit(c);
            zx->node[c].plain_deg |= vs_mask_bit(a);
            zx->n_hpair++;
        }
    }
    bh &= ~both_h;
    zx->node[a].plain_deg |= bp;
    zx->node[a].hedge_deg |= bh;
    for (uint32_t c = 0; c < VS_ZX_MAX_NODES; c++) {
        if (bp & vs_mask_bit(c)) zx->node[c].plain_deg |= vs_mask_bit(a);
        if (bh & vs_mask_bit(c)) zx->node[c].hedge_deg |= vs_mask_bit(a);
    }
    vs_zx_remove(zx, b, a);
    zx->n_fuse++;
}

static uint32_t vs_pop64(uint64_t x) {
    uint32_t n = 0;
    while (x) { x &= x - 1u; n++; }
    return n;
}

uint32_t vs_zx_live_nodes(const vs_zx_t *zx) {
    if (!zx) return 0;
    uint32_t n = 0;
    for (uint32_t i = 0; i < VS_ZX_MAX_NODES; i++)
        if (zx->node[i].color != VS_ZX_DEAD) n++;
    return n;
}

uint32_t vs_zx_simplify(vs_zx_t *zx) {
    if (!zx) return 0;
    for (uint32_t round = 0; round < 512u; round++) {
        int progress = 0;
        /* H-CANCEL: phase-0, no wire, no head, exactly two H neighbours. */
        for (uint32_t m = 0; m < VS_ZX_MAX_NODES; m++) {
            const vs_zx_node_t *nd = &zx->node[m];
            if (nd->color == VS_ZX_DEAD || nd->wire != 255u) continue;
            if (nd->phase != 0) continue;
            if (nd->plain_deg != 0) continue;
            if (vs_pop64(nd->hedge_deg) != 2u) continue;
            int is_head = 0;
            for (uint32_t q = 0; q < VS_MAX_QUBITS; q++)
                if (zx->head[q] == (uint8_t)m) { is_head = 1; break; }
            if (is_head) continue;
            uint32_t x = VS_ZX_MAX_NODES, y = VS_ZX_MAX_NODES;
            for (uint32_t c = 0; c < VS_ZX_MAX_NODES; c++) {
                if (nd->hedge_deg & vs_mask_bit(c)) {
                    if (x == VS_ZX_MAX_NODES) x = c; else y = c;
                }
            }
            if (x >= VS_ZX_MAX_NODES || y >= VS_ZX_MAX_NODES) continue;
            vs_zx_remove(zx, m, 255u);
            if (x != y) (void)vs_zx_edge_plain(zx, x, y);
            zx->n_hcancel++;
            progress = 1;
            break;   /* adjacency changed: rescan from a clean state */
        }
        if (progress) continue;
        /* FUSE: first same-colour plain edge. */
        int fused = 0;
        for (uint32_t a = 0; a < VS_ZX_MAX_NODES && !fused; a++) {
            if (zx->node[a].color == VS_ZX_DEAD) continue;
            for (uint32_t b = a + 1u; b < VS_ZX_MAX_NODES; b++) {
                if (zx->node[b].color == VS_ZX_DEAD) continue;
                if (zx->node[b].color != zx->node[a].color) continue;
                if ((zx->node[a].plain_deg & vs_mask_bit(b)) == 0) continue;
                vs_zx_fuse(zx, a, b);
                fused = 1;
                break;
            }
        }
        if (!fused) break;
    }
    zx->nodes_after = vs_zx_live_nodes(zx);
    return zx->nodes_after;
}

/* ================================================================== MPS == */

void vs_init(vs_sea_t *sea, uint32_t n_qubits) {
    if (!sea) return;
    memset(sea, 0, sizeof(*sea));
    if (n_qubits > VS_MAX_QUBITS) n_qubits = VS_MAX_QUBITS;
    if (n_qubits == 0) n_qubits = 1;
    sea->n = (uint8_t)n_qubits;
    for (uint32_t i = 0; i <= n_qubits; i++) sea->bond[i] = 1u;
    for (uint32_t i = 0; i < n_qubits; i++)
        sea->t[i][0][0][0] = (int16_t)VS_Q15_ONE;   /* |0...0> */
}

/* Rescale one site tensor so max|entry| lands in [16384, 32767]. */
static void vs_rescale_site(vs_sea_t *sea, uint32_t site) {
    uint32_t dl = sea->bond[site], dr = sea->bond[site + 1u];
    int32_t mx = 0;
    for (uint32_t a = 0; a < dl; a++)
        for (uint32_t s = 0; s < 2u; s++)
            for (uint32_t b = 0; b < dr; b++) {
                int32_t v = sea->t[site][s][a][b];
                int32_t av = v < 0 ? -v : v;
                if (av > mx) mx = av;
            }
    if (mx == 0) return;
    int sh = 0;
    while (mx > 32767) { mx >>= 1; sh++; }
    while (mx < 16384) { mx <<= 1; sh--; }
    if (sh == 0) return;
    for (uint32_t a = 0; a < dl; a++)
        for (uint32_t s = 0; s < 2u; s++)
            for (uint32_t b = 0; b < dr; b++) {
                int32_t v = sea->t[site][s][a][b];
                int32_t r = (sh > 0) ? (v >> sh) : (v << (-sh));
                sea->t[site][s][a][b] = (int16_t)vs_sat16(r);
            }
}

/* Environment contraction. env_real = m * 2^exp; m normalised so that
 * max|m| is in [2^40, 2^41). One step costs <= 4*4*2*4*4 = 512 __int128
 * MACs and can never overflow: |m| < 2^41, |A| <= 2^15, terms <= 32. */
typedef struct {
    int64_t m[VS_MAX_BOND][VS_MAX_BOND];
    int32_t exp;
    uint8_t dim;
} vs_env_t;

static void vs_env_identity(vs_env_t *e, uint8_t dim) {
    memset(e, 0, sizeof(*e));
    e->dim = dim;
    e->exp = -40;
    for (uint32_t i = 0; i < dim; i++) e->m[i][i] = (int64_t)1 << 40;
}

/* Left step: E'(b,b') = sum_{a,a',s} E(a,a') A(a,s,b) (z_s A(a',s,b')). */
static void vs_env_step_left(const vs_sea_t *sea, uint32_t site,
                             const vs_env_t *ein, vs_env_t *eout, int use_z) {
    uint32_t da = sea->bond[site], db = sea->bond[site + 1u];
    unsigned __int128 raw[VS_MAX_BOND][VS_MAX_BOND];
    int neg[VS_MAX_BOND][VS_MAX_BOND];
    memset(raw, 0, sizeof(raw));
    memset(neg, 0, sizeof(neg));
    for (uint32_t b = 0; b < db; b++) {
        for (uint32_t bp = 0; bp < db; bp++) {
            __int128 acc = 0;
            for (uint32_t a = 0; a < da; a++)
                for (uint32_t ap = 0; ap < da; ap++) {
                    int64_t e = ein->m[a][ap];
                    if (e == 0) continue;
                    for (uint32_t s = 0; s < 2u; s++) {
                        int64_t v1 = sea->t[site][s][a][b];
                        int64_t v2 = sea->t[site][s][ap][bp];
                        if (use_z && s == 1u) v2 = -v2;
                        acc += (__int128)e * v1 * v2;
                    }
                }
            if (acc < 0) { neg[b][bp] = 1; raw[b][bp] = (unsigned __int128)(-acc); }
            else raw[b][bp] = (unsigned __int128)acc;
        }
    }
    unsigned __int128 mx = 0;
    for (uint32_t b = 0; b < db; b++)
        for (uint32_t bp = 0; bp < db; bp++)
            if (raw[b][bp] > mx) mx = raw[b][bp];
    memset(eout, 0, sizeof(*eout));
    eout->dim = (uint8_t)db;
    if (mx == 0) { eout->exp = ein->exp - 30; return; }
    uint32_t bits = vs_bitlen128(mx);              /* want max in [2^40,2^41) */
    int32_t sft = (int32_t)bits - 41;
    eout->exp = ein->exp - 30 + sft;
    for (uint32_t b = 0; b < db; b++)
        for (uint32_t bp = 0; bp < db; bp++) {
            unsigned __int128 v = (sft > 0) ? (raw[b][bp] >> sft)
                                : (raw[b][bp] << (-sft));
            int64_t sv = (int64_t)v;
            eout->m[b][bp] = neg[b][bp] ? -sv : sv;
        }
}

/* Right step mirrors the left step over site's right bond. */
static void vs_env_step_right(const vs_sea_t *sea, uint32_t site,
                              const vs_env_t *ein, vs_env_t *eout, int use_z) {
    uint32_t da = sea->bond[site], db = sea->bond[site + 1u];
    unsigned __int128 raw[VS_MAX_BOND][VS_MAX_BOND];
    int neg[VS_MAX_BOND][VS_MAX_BOND];
    memset(raw, 0, sizeof(raw));
    memset(neg, 0, sizeof(neg));
    for (uint32_t a = 0; a < da; a++) {
        for (uint32_t ap = 0; ap < da; ap++) {
            __int128 acc = 0;
            for (uint32_t b = 0; b < db; b++)
                for (uint32_t bp = 0; bp < db; bp++) {
                    int64_t e = ein->m[b][bp];
                    if (e == 0) continue;
                    for (uint32_t s = 0; s < 2u; s++) {
                        int64_t v1 = sea->t[site][s][a][b];
                        int64_t v2 = sea->t[site][s][ap][bp];
                        if (use_z && s == 1u) v2 = -v2;
                        acc += (__int128)v1 * v2 * e;
                    }
                }
            if (acc < 0) { neg[a][ap] = 1; raw[a][ap] = (unsigned __int128)(-acc); }
            else raw[a][ap] = (unsigned __int128)acc;
        }
    }
    unsigned __int128 mx = 0;
    for (uint32_t a = 0; a < da; a++)
        for (uint32_t ap = 0; ap < da; ap++)
            if (raw[a][ap] > mx) mx = raw[a][ap];
    memset(eout, 0, sizeof(*eout));
    eout->dim = (uint8_t)da;
    if (mx == 0) { eout->exp = ein->exp - 30; return; }
    uint32_t bits = vs_bitlen128(mx);
    int32_t sft = (int32_t)bits - 41;
    eout->exp = ein->exp - 30 + sft;
    for (uint32_t a = 0; a < da; a++)
        for (uint32_t ap = 0; ap < da; ap++) {
            unsigned __int128 v = (sft > 0) ? (raw[a][ap] >> sft)
                                : (raw[a][ap] << (-sft));
            int64_t sv = (int64_t)v;
            eout->m[a][ap] = neg[a][ap] ? -sv : sv;
        }
}

/* Full propagation; returns (trace_mantissa, exp) with
 * true_value = mantissa * 2^exp. z sites get a Z inserted (or none). */
static void vs_propagate(const vs_sea_t *sea, int za, int zb,
                         int64_t *trace, int32_t *exp_out) {
    vs_env_t e, en;
    vs_env_identity(&e, sea->bond[0]);
    for (uint32_t i = 0; i < sea->n; i++) {
        int use_z = ((int)i == za || (int)i == zb);
        vs_env_step_left(sea, i, &e, &en, use_z);
        e = en;
    }
    *trace = e.m[0][0];
    *exp_out = e.exp;
}

static int32_t vs_ratio_q15(int64_t tz, int32_t ez, int64_t tp, int32_t ep) {
    if (tp == 0 || tz == 0) return 0;
    __int128 num = tz, den = tp;
    int32_t d = ez - ep;
    if (d >= 0) {
        if (d > 40) return tz > 0 ? VS_Q15_ONE : -VS_Q15_ONE;
        int64_t mag = (int64_t)(num < 0 ? -num : num) << d; /* |num| shift is UB-free */
        num = num < 0 ? -mag : mag;
    } else {
        if (d < -60) return 0;
        int64_t mag = (int64_t)(den < 0 ? -den : den) << (-d);
        den = den < 0 ? -mag : mag;
    }
    __int128 q = (num * VS_Q15_ONE) / den;
    if (q > VS_Q15_ONE) q = VS_Q15_ONE;
    if (q < -VS_Q15_ONE) q = -VS_Q15_ONE;
    return (int32_t)q;
}

int32_t vs_expect_z(const vs_sea_t *sea, uint32_t site) {
    if (!sea || site >= sea->n) return 0;
    int64_t tz, tp;
    int32_t ez, ep;
    vs_propagate(sea, (int)site, -1, &tz, &ez);
    vs_propagate(sea, -1, -1, &tp, &ep);
    return vs_ratio_q15(tz, ez, tp, ep);
}

int32_t vs_expect_zz(const vs_sea_t *sea, uint32_t i, uint32_t j) {
    if (!sea || i >= sea->n || j >= sea->n) return 0;
    if (i == j) return VS_Q15_ONE;
    int64_t tz, tp;
    int32_t ez, ep;
    vs_propagate(sea, (int)i, (int)j, &tz, &ez);
    vs_propagate(sea, -1, -1, &tp, &ep);
    return vs_ratio_q15(tz, ez, tp, ep);
}

int vs_marginal(const vs_sea_t *sea, uint32_t site, uint32_t prob_q15[2]) {
    if (!sea || !prob_q15 || site >= sea->n) return VS_E_ARG;
    vs_env_t el, er, tmp;
    vs_env_identity(&el, sea->bond[0]);
    for (uint32_t i = 0; i < site; i++) {
        vs_env_step_left(sea, i, &el, &tmp, 0);
        el = tmp;
    }
    vs_env_identity(&er, sea->bond[sea->n]);
    for (uint32_t i = sea->n; i-- > site + 1u;) {
        vs_env_step_right(sea, i, &er, &tmp, 0);
        er = tmp;
    }
    uint32_t da = sea->bond[site], db = sea->bond[site + 1u];
    unsigned __int128 num[2] = {0, 0};
    for (uint32_t s = 0; s < 2u; s++) {
        __int128 acc = 0;
        for (uint32_t a = 0; a < da; a++)
            for (uint32_t ap = 0; ap < da; ap++) {
                int64_t le = el.m[a][ap];
                if (le == 0) continue;
                for (uint32_t b = 0; b < db; b++)
                    for (uint32_t bp = 0; bp < db; bp++) {
                        int64_t re = er.m[b][bp];
                        if (re == 0) continue;
                        acc += (__int128)le * sea->t[site][s][a][b]
                             * sea->t[site][s][ap][bp] * re;
                    }
            }
        num[s] = acc > 0 ? (unsigned __int128)acc : 0;
    }
    unsigned __int128 tot = num[0] + num[1];
    if (tot == 0) { prob_q15[0] = 32767u; prob_q15[1] = 0; return VS_OK; }
    prob_q15[0] = (uint32_t)((num[0] * 32767u) / tot);
    prob_q15[1] = (uint32_t)((num[1] * 32767u) / tot);
    return VS_OK;
}

static void vs_sea_touch(vs_sea_t *sea, uint32_t site) {
    uint32_t p[2] = {0, 0};
    if (vs_marginal(sea, site, p) != VS_OK) return;
    uint32_t w = site >> 6, b = site & 63u;
    if (p[1] >= 16384u) sea->sea[w] |= 1ull << b;
    else sea->sea[w] &= ~(1ull << b);
}

void vs_sea_sync(vs_sea_t *sea) {
    if (!sea) return;
    sea->sea[0] = sea->sea[1] = 0;
    for (uint32_t i = 0; i < sea->n; i++) vs_sea_touch(sea, i);
}

uint32_t vs_sea_popcount(const vs_sea_t *sea) {
    if (!sea) return 0;
    return vs_pop64(sea->sea[0]) + vs_pop64(sea->sea[1]);
}

uint64_t vs_sea_word(const vs_sea_t *sea, uint32_t w) {
    if (!sea || w > 1u) return 0;
    return sea->sea[w];
}

/* -------------------------------------------------------------- gates --- */

static int vs_apply_1q(vs_sea_t *sea, uint32_t site, const int32_t g[4]) {
    if (!sea || site >= sea->n) return VS_E_ARG;
    uint32_t dl = sea->bond[site], dr = sea->bond[site + 1u];
    for (uint32_t a = 0; a < dl; a++)
        for (uint32_t b = 0; b < dr; b++) {
            int32_t v0 = sea->t[site][0][a][b], v1 = sea->t[site][1][a][b];
            int32_t n0 = (int32_t)(((int64_t)g[0] * v0 + (int64_t)g[1] * v1) >> 15);
            int32_t n1 = (int32_t)(((int64_t)g[2] * v0 + (int64_t)g[3] * v1) >> 15);
            sea->t[site][0][a][b] = (int16_t)vs_sat16(n0);
            sea->t[site][1][a][b] = (int16_t)vs_sat16(n1);
        }
    vs_rescale_site(sea, site);
    sea->gates_1q++;
    vs_sea_touch(sea, site);
    return VS_OK;
}

int vs_apply_ry(vs_sea_t *sea, uint32_t site, int32_t c_q15, int32_t s_q15) {
    int32_t g[4] = {c_q15, -s_q15, s_q15, c_q15};
    return vs_apply_1q(sea, site, g);
}

int vs_apply_h(vs_sea_t *sea, uint32_t site) {
    static const int32_t g[4] = {23170, 23170, 23170, -23170};
    return vs_apply_1q(sea, site, g);
}

int vs_apply_x(vs_sea_t *sea, uint32_t site) {
    static const int32_t g[4] = {0, VS_Q15_ONE, VS_Q15_ONE, 0};
    return vs_apply_1q(sea, site, g);
}

int vs_apply_z(vs_sea_t *sea, uint32_t site) {
    static const int32_t g[4] = {VS_Q15_ONE, 0, 0, -VS_Q15_ONE};
    return vs_apply_1q(sea, site, g);
}

/* Integer SVD of X (R x C, entries in Q15 units, |X| <= ~524288) by power
 * iteration with deflation-by-orthogonalisation. Unit vectors are Q40.
 * Writes U[8][8] (rows = R), V[8][8], sigma[8]; returns count computed. */
static uint32_t vs_svd_split(const int64_t X[8][8], uint32_t R, uint32_t C,
                             int64_t U[8][8], int64_t V[8][8], uint64_t sigma[8],
                             int64_t *discarded) {
    memset(U, 0, sizeof(int64_t) * 64);
    memset(V, 0, sizeof(int64_t) * 64);
    memset(sigma, 0, sizeof(uint64_t) * 8);
    uint32_t kmax = R < C ? R : C;
    const int64_t Q40 = (int64_t)1 << 40;
    for (uint32_t k = 0; k < kmax; k++) {
        int64_t v[8] = {0};
        uint64_t sig = 0;
        int have = 0;
        /* Deterministic start: probe basis vectors (orthogonalised against
         * the already-found V columns) until one has a non-zero image
         * under X. The old "row k of X" start stalls at zero whenever
         * that row vanishes (e.g. CNOT acting on |10>), so it is gone. */
        for (uint32_t attempt = 0; attempt < C && !have; attempt++) {
            memset(v, 0, sizeof(v));
            v[(k + attempt) % C] = Q40;
            for (uint32_t j = 0; j < k; j++) {
                __int128 dot = 0;
                for (uint32_t c = 0; c < C; c++) dot += (__int128)v[c] * V[c][j];
                __int128 coeff = dot >> 40;
                for (uint32_t c = 0; c < C; c++)
                    v[c] = vs_clampi64((__int128)v[c] - ((coeff * V[c][j]) >> 40));
            }
            unsigned __int128 vn2 = 0;
            for (uint32_t c = 0; c < C; c++) {
                unsigned __int128 av = (unsigned __int128)(v[c] < 0 ? -v[c] : v[c]);
                vn2 += av * av;
            }
            unsigned __int128 nvn = vs_isqrt128(vn2);
            if (nvn == 0) continue;
            for (uint32_t c = 0; c < C; c++)
                v[c] = (int64_t)((( __int128)v[c] * Q40) / (__int128)nvn);
            /* Probe: u = X v must be non-zero. */
            unsigned __int128 un2 = 0;
            for (uint32_t r = 0; r < R; r++) {
                __int128 acc = 0;
                for (uint32_t c = 0; c < C; c++) acc += (__int128)X[r][c] * v[c];
                unsigned __int128 av = (unsigned __int128)(acc < 0 ? -acc : acc);
                un2 += av * av;
            }
            if (un2 > 0) have = 1;
        }
        if (!have) { sigma[k] = 0; return k; }
        for (int it = 0; it < 120; it++) {
            int64_t u[8] = {0};
            for (uint32_t r = 0; r < R; r++) {
                __int128 acc = 0;
                for (uint32_t c = 0; c < C; c++) acc += (__int128)X[r][c] * v[c];
                u[r] = (int64_t)acc;
            }
            /* Deflation: orthogonalise against previous singular vectors.
             * dot is in Q80 units (u_int . U_int); coeff = dot >> 40 is the
             * Q40 projection coefficient; subtract coeff*U >> 40. */
            for (uint32_t j = 0; j < k; j++) {
                __int128 dot = 0;
                for (uint32_t r = 0; r < R; r++) dot += (__int128)u[r] * U[r][j];
                __int128 coeff = dot >> 40;
                for (uint32_t r = 0; r < R; r++)
                    u[r] = vs_clampi64((__int128)u[r] - ((coeff * U[r][j]) >> 40));
            }
            unsigned __int128 un2 = 0;
            for (uint32_t r = 0; r < R; r++) {
                unsigned __int128 av = (unsigned __int128)(u[r] < 0 ? -u[r] : u[r]);
                un2 += av * av;
            }
            unsigned __int128 nu = vs_isqrt128(un2);
            if (nu == 0) break;
            for (uint32_t r = 0; r < R; r++)
                u[r] = (int64_t)((( __int128)u[r] * Q40) / (__int128)nu);
            int64_t vn[8] = {0};
            for (uint32_t c = 0; c < C; c++) {
                __int128 acc = 0;
                for (uint32_t r = 0; r < R; r++) acc += (__int128)X[r][c] * u[r];
                vn[c] = (int64_t)acc;
            }
            for (uint32_t j = 0; j < k; j++) {
                __int128 dot = 0;
                for (uint32_t c = 0; c < C; c++) dot += (__int128)vn[c] * V[c][j];
                __int128 coeff = dot >> 40;
                for (uint32_t c = 0; c < C; c++)
                    vn[c] = vs_clampi64((__int128)vn[c] - ((coeff * V[c][j]) >> 40));
            }
            unsigned __int128 vn2 = 0;
            for (uint32_t c = 0; c < C; c++) {
                unsigned __int128 av = (unsigned __int128)(vn[c] < 0 ? -vn[c] : vn[c]);
                vn2 += av * av;
            }
            unsigned __int128 nvn = vs_isqrt128(vn2);
            if (nvn == 0) break;
            uint64_t sig_new = (uint64_t)(nvn >> 40);   /* back to X units */
            for (uint32_t c = 0; c < C; c++)
                v[c] = (int64_t)((( __int128)vn[c] * Q40) / (__int128)nvn);
            for (uint32_t r = 0; r < R; r++) U[r][k] = u[r];
            for (uint32_t c = 0; c < C; c++) V[c][k] = v[c];
            have = 1;
            if (sig_new != 0 && sig != 0 && sig_new >= sig / 2 && sig_new <= sig + sig / 1000 + 1) {
                sig = sig_new;
                if (it > 40) break;
            }
            sig = sig_new;
        }
        sigma[k] = have ? sig : 0;
        if (sigma[k] == 0) return k;
    }
    if (discarded) {
        uint64_t d = 0;
        for (uint32_t k = VS_MAX_BOND; k < kmax; k++) d += sigma[k] * sigma[k];
        *discarded = (int64_t)d;
    }
    return kmax;
}

int vs_apply_2q(vs_sea_t *sea, uint32_t site, const int32_t g[16]) {
    if (!sea || !g || site + 1u >= sea->n) return VS_E_ARG;
    uint32_t da = sea->bond[site], dm = sea->bond[site + 1u], db = sea->bond[site + 2u];
    /* Contract middle bond, then apply the 4x4 gate (all Q15). */
    int32_t th[VS_MAX_BOND][2][2][VS_MAX_BOND];
    memset(th, 0, sizeof(th));
    for (uint32_t a = 0; a < da; a++)
        for (uint32_t s1 = 0; s1 < 2u; s1++)
            for (uint32_t s2 = 0; s2 < 2u; s2++)
                for (uint32_t b = 0; b < db; b++) {
                    int64_t acc = 0;
                    for (uint32_t m = 0; m < dm; m++)
                        acc += (int64_t)sea->t[site][s1][a][m] * sea->t[site + 1u][s2][m][b];
                    th[a][s1][s2][b] = (int32_t)(acc >> 15);
                }
    int32_t tg[VS_MAX_BOND][2][2][VS_MAX_BOND];
    memset(tg, 0, sizeof(tg));
    /* Apply gate (row = out index t1*2+t2, col = in s1*2+s2). */
    for (uint32_t a = 0; a < da; a++)
        for (uint32_t t1 = 0; t1 < 2u; t1++)
            for (uint32_t t2 = 0; t2 < 2u; t2++)
                for (uint32_t b = 0; b < db; b++) {
                    int64_t acc = 0;
                    for (uint32_t s1 = 0; s1 < 2u; s1++)
                        for (uint32_t s2 = 0; s2 < 2u; s2++)
                            acc += (int64_t)g[(t1 * 2u + t2) * 4u + (s1 * 2u + s2)] * th[a][s1][s2][b];
                    tg[a][t1][t2][b] = (int32_t)(acc >> 15);
                }
    /* Reshape to X[(a,t1)][(t2,b)] and split. */
    uint32_t R = da * 2u, C = db * 2u;
    int64_t X[8][8];
    memset(X, 0, sizeof(X));
    for (uint32_t a = 0; a < da; a++)
        for (uint32_t t1 = 0; t1 < 2u; t1++)
            for (uint32_t t2 = 0; t2 < 2u; t2++)
                for (uint32_t b = 0; b < db; b++)
                    X[a * 2u + t1][t2 * db + b] = tg[a][t1][t2][b];
    int64_t U[8][8], V[8][8];
    uint64_t sigma[8];
    int64_t discarded = 0;
    uint32_t got = vs_svd_split(X, R, C, U, V, sigma, &discarded);
    uint32_t kept = got < VS_MAX_BOND ? got : VS_MAX_BOND;
    if (kept == 0) kept = 1;
    if (discarded > 0) sea->discarded_sigma2 += (uint64_t)discarded;
    if (got > VS_MAX_BOND) sea->trunc_events++;
    sea->bond[site + 1u] = (uint8_t)kept;
    /* Left tensor = U columns (Q40 -> Q15 via >>25). */
    for (uint32_t a = 0; a < VS_MAX_BOND; a++)
        for (uint32_t s = 0; s < 2u; s++)
            for (uint32_t k2 = 0; k2 < VS_MAX_BOND; k2++)
                sea->t[site][s][a][k2] = 0;
    for (uint32_t a = 0; a < da; a++)
        for (uint32_t t1 = 0; t1 < 2u; t1++)
            for (uint32_t k2 = 0; k2 < kept; k2++)
                sea->t[site][t1][a][k2] =
                    (int16_t)vs_sat16(U[a * 2u + t1][k2] >> 25);
    /* Right tensor = sigma_k * V^T (Q40) -> Q15, then rescale below. */
    int32_t rmax = 0;
    int32_t rbuf[VS_MAX_BOND][2][VS_MAX_BOND];
    memset(rbuf, 0, sizeof(rbuf));
    for (uint32_t k2 = 0; k2 < kept; k2++)
        for (uint32_t t2 = 0; t2 < 2u; t2++)
            for (uint32_t b = 0; b < db; b++) {
                __int128 val = (__int128)sigma[k2] * V[t2 * db + b][k2];
                int32_t q = (int32_t)(val >> 40);
                rbuf[k2][t2][b] = q;
                int32_t av = q < 0 ? -q : q;
                if (av > rmax) rmax = av;
            }
    int sh = 0;
    while (rmax > 32767) { rmax >>= 1; sh++; }
    while (rmax > 0 && rmax < 16384) { rmax <<= 1; sh--; }
    for (uint32_t a = 0; a < VS_MAX_BOND; a++)
        for (uint32_t s = 0; s < 2u; s++)
            for (uint32_t b = 0; b < VS_MAX_BOND; b++)
                sea->t[site + 1u][s][a][b] = 0;
    for (uint32_t k2 = 0; k2 < kept; k2++)
        for (uint32_t t2 = 0; t2 < 2u; t2++)
            for (uint32_t b = 0; b < db; b++) {
                int32_t q = rbuf[k2][t2][b];
                int32_t r;
                if (sh > 0) r = q >> sh;
                else { /* q << (-sh) is UB for q < 0: shift magnitude */
                    int64_t mag = (int64_t)(q < 0 ? -q : q) << (-sh);
                    r = q < 0 ? (int32_t)(-mag) : (int32_t)mag;
                }
                sea->t[site + 1u][t2][k2][b] = (int16_t)vs_sat16(r);
            }
    sea->gates_2q++;
    vs_sea_touch(sea, site);
    vs_sea_touch(sea, site + 1u);
    return VS_OK;
}

static const int32_t VS_SWAP4[16] = {
    VS_Q15_ONE, 0, 0, 0,
    0, 0, VS_Q15_ONE, 0,
    0, VS_Q15_ONE, 0, 0,
    0, 0, 0, VS_Q15_ONE
};

static int vs_swap_adj(vs_sea_t *sea, uint32_t i) {
    return vs_apply_2q(sea, i, VS_SWAP4);
}

int vs_apply_cnot(vs_sea_t *sea, uint32_t c, uint32_t t) {
    static const int32_t CNOT[16] = {
        VS_Q15_ONE, 0, 0, 0,
        0, VS_Q15_ONE, 0, 0,
        0, 0, 0, VS_Q15_ONE,
        0, 0, VS_Q15_ONE, 0
    };
    if (!sea || c >= sea->n || t >= sea->n || c == t) return VS_E_ARG;
    if (c + 1u == t) return vs_apply_2q(sea, c, CNOT);
    if (c < t) {
        /* Walk the control right next to the target, fire, walk back. */
        for (uint32_t i = c; i + 1u < t; i++) {
            int rc = vs_swap_adj(sea, i);
            if (rc != VS_OK) return rc;
        }
        int rc = vs_apply_2q(sea, t - 1u, CNOT);
        if (rc != VS_OK) return rc;
        for (uint32_t i = t - 1u; i-- > c;) {
            rc = vs_swap_adj(sea, i);
            if (rc != VS_OK) return rc;
        }
        return VS_OK;
    }
    /* c > t + 1: walk the control left to t+1, swap into place, fire. */
    for (uint32_t i = c; i-- > t + 1u;) {
        int rc = vs_swap_adj(sea, i - 1u);
        if (rc != VS_OK) return rc;
    }
    int rc = vs_swap_adj(sea, t);
    if (rc != VS_OK) return rc;
    rc = vs_apply_2q(sea, t, CNOT);
    if (rc != VS_OK) return rc;
    rc = vs_swap_adj(sea, t);
    if (rc != VS_OK) return rc;
    for (uint32_t i = t + 1u; i < c; i++) {
        rc = vs_swap_adj(sea, i);
        if (rc != VS_OK) return rc;
    }
    return VS_OK;
}

int vs_apply_cz(vs_sea_t *sea, uint32_t a, uint32_t b) {
    static const int32_t CZ[16] = {
        VS_Q15_ONE, 0, 0, 0,
        0, VS_Q15_ONE, 0, 0,
        0, 0, VS_Q15_ONE, 0,
        0, 0, 0, -VS_Q15_ONE
    };
    if (!sea || a >= sea->n || b >= sea->n || a == b) return VS_E_ARG;
    if (a > b) { uint32_t tmp = a; a = b; b = tmp; }
    /* Walk b left next to a (CZ is symmetric), fire, walk back. */
    for (uint32_t i = b; i-- > a + 1u;) {
        int rc = vs_swap_adj(sea, i - 1u);
        if (rc != VS_OK) return rc;
    }
    int rc = vs_apply_2q(sea, a, CZ);
    if (rc != VS_OK) return rc;
    for (uint32_t i = a + 1u; i < b; i++) {
        rc = vs_swap_adj(sea, i);
        if (rc != VS_OK) return rc;
    }
    return VS_OK;
}

int vs_apply_swap(vs_sea_t *sea, uint32_t a, uint32_t b) {
    static const int32_t SWAP[16] = {
        VS_Q15_ONE, 0, 0, 0,
        0, 0, VS_Q15_ONE, 0,
        0, VS_Q15_ONE, 0, 0,
        0, 0, 0, VS_Q15_ONE
    };
    if (!sea || a >= sea->n || b >= sea->n || a == b) return VS_E_ARG;
    if (a > b) { uint32_t tmp = a; a = b; b = tmp; }
    for (uint32_t i = a; i < b; i++) {
        int rc = vs_apply_2q(sea, i, SWAP);
        if (rc != VS_OK) return rc;
    }
    return VS_OK;
}
