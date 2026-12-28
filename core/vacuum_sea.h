/*
 * ViNext v12.0 — vacuum_sea: ZX-calculus bitset rewriting fused with a
 * compact real-amplitude Matrix Product State (MPS) over a 128-qubit sea.
 *
 * Two cooperating layers, both 0-malloc and integer-only (Q15 fixed point):
 *
 *  1. ZX layer (vs_zx_t): a spider graph on <= 64 nodes. Z/X spiders carry
 *     a phase in turns (uint16, 1 turn = 65536). Edges are 64-bit adjacency
 *     bitsets: plain edges and Hadamard (H) edges. Circuits compile to ZX
 *     graphs (H = H-edge, CNOT = Z-X plain edge, CZ = Z-Z H-edge, Rz/Xr =
 *     phased spider). Sound rewrite rules run to a fixpoint:
 *        FUSE     same-colour spiders joined by a plain edge merge,
 *                 phases add (mod 1 turn);
 *        H-CANCEL a phase-0 spider with exactly two H-edge neighbours and
 *                 no external wire is spliced out, neighbours gain a plain
 *                 edge (H . I . H = I);
 *        H-PAIR   two parallel H-edges between a pair collapse to one
 *                 plain edge.
 *     Parallel plain edges beyond multiplicity 1, and a third parallel
 *     H-edge, are rejected by the builder (they need the bialgebra rule;
 *     documented bound, never silently miscompiled).
 *
 *  2. MPS layer (vs_sea_t): open-boundary MPS, <= 128 sites, bond dim <= 4,
 *     tensors stored as int16 Q15 in a flat static pool of exactly 8192 B.
 *     One- and two-site real gates (H, X, Z, Ry(theta), CNOT, CZ, SWAP;
 *     non-adjacent pairs go through a SWAP chain). Two-site splits use an
 *     integer power-iteration SVD with deflation-by-orthogonalisation;
 *     singular values beyond bond 4 are truncated and accounted in
 *     `discarded_sigma2`. Expectations (<Z_i>, <Z_i Z_j>, marginals) are
 *     exact contractions with per-step power-of-two env renormalisation;
 *     global scale cancels in every reported ratio.
 *
 *  The "sea" is a 128-bit register packed into two uint64 words; after each
 *  gate the touched sites' majority outcomes ripple into it
 *  (XOR/AND/POPCNT primitives are exposed for the difference-wavefront
 *  bookkeeping). vs_sea_popcount() is the ripple weight.
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Full statevector 2^128: REJECTED - physically impossible memory.
 *   2. Stabilizer tableau only: REJECTED as the whole story - Clifford-only,
 *      no Ry rotations / ZX phases, cannot show truncation accounting.
 *   3. ZX graph rewriting (exact Clifford+T structure) + bond-truncated
 *      fixed-point MPS evaluator: CHOSEN - compiles circuits down, then
 *      evaluates observables with an explicit error budget in 8 KiB.
 *
 * Honest scope: real-amplitude MPS (no complex phases in the evaluator);
 * ZX phases are tracked exactly in the graph layer. The whole vs_sea_t
 * state fits in caller static storage; no heap, no float, no libm.
 */
#ifndef VINEXT_VACUUM_SEA_H
#define VINEXT_VACUUM_SEA_H

#include <stddef.h>
#include <stdint.h>

#define VS_MAX_QUBITS   128u
#define VS_MAX_BOND     4u
#define VS_Q15_ONE      32767
#define VS_MPS_BYTES    (VS_MAX_QUBITS * 2u * VS_MAX_BOND * VS_MAX_BOND * 2u)
#define VS_ZX_MAX_NODES 64u

enum {
    VS_OK       =  0,
    VS_E_ARG    = -1,
    VS_E_BOUND  = -2,   /* qubit/node count or edge multiplicity bound hit */
    VS_E_GATE   = -3
};

/* Gate codes for the ZX builder. */
enum {
    VS_G_H = 0, VS_G_X, VS_G_Z, VS_G_CNOT, VS_G_CZ, VS_G_RZ, VS_G_RX
};

/* One ZX-builder operation (a/b = qubit indices, phase = turns for RZ/RX). */
typedef struct {
    uint8_t  gate;
    uint8_t  a, b;
    uint16_t phase;    /* turns * 65536, only for RZ / RX */
} vs_zx_op_t;

/* ------------------------------------------------------------------ ZX -- */
enum { VS_ZX_Z = 0, VS_ZX_X = 1, VS_ZX_DEAD = 255 };

typedef struct {
    uint8_t  color;               /* VS_ZX_Z / VS_ZX_X / VS_ZX_DEAD        */
    uint8_t  wire;                /* external qubit if terminal, else 255  */
    uint16_t phase;               /* turns                                  */
    uint64_t plain_deg;           /* bitmask of plain-edge neighbours      */
    uint64_t hedge_deg;           /* bitmask of H-edge neighbours          */
} vs_zx_node_t;

typedef struct {
    vs_zx_node_t node[VS_ZX_MAX_NODES];
    uint8_t      head[VS_MAX_QUBITS];  /* current spider per qubit (or 255) */
    uint32_t     n_nodes;              /* ever allocated                     */
    uint32_t     n_fuse, n_hcancel, n_hpair;
    uint32_t     nodes_before, nodes_after;
} vs_zx_t;

void vs_zx_init(vs_zx_t *zx, uint32_t n_qubits);
/* Compile a gate list to a ZX graph. VS_E_BOUND on multiplicity overflow. */
int  vs_zx_build(vs_zx_t *zx, const vs_zx_op_t *ops, size_t n_ops);
/* Run FUSE / H-CANCEL / H-PAIR to fixpoint; returns live node count. */
uint32_t vs_zx_simplify(vs_zx_t *zx);
uint32_t vs_zx_live_nodes(const vs_zx_t *zx);

/* ----------------------------------------------------------------- MPS -- */
typedef struct {
    /* Flat MPS tensor pool: t[site][s][a][b], int16 Q15. Exactly 8192 B. */
    int16_t  t[VS_MAX_QUBITS][2][VS_MAX_BOND][VS_MAX_BOND];
    uint8_t  bond[VS_MAX_QUBITS + 1u];  /* bond[i] joins site i-1 and i    */
    uint8_t  n;                          /* active qubits (<=128)           */
    uint64_t sea[2];                     /* 128-bit majority ripple register */
    uint32_t gates_1q, gates_2q, trunc_events;
    uint64_t discarded_sigma2;           /* sum of dropped sigma^2 (Q15xQ15) */
} vs_sea_t;

void vs_init(vs_sea_t *sea, uint32_t n_qubits);   /* |0...0> */

/* Single-qubit real gates (Q15). Ry uses caller-supplied cos/sin. */
int vs_apply_ry(vs_sea_t *sea, uint32_t site, int32_t c_q15, int32_t s_q15);
int vs_apply_h(vs_sea_t *sea, uint32_t site);
int vs_apply_x(vs_sea_t *sea, uint32_t site);
int vs_apply_z(vs_sea_t *sea, uint32_t site);
/* Adjacent two-site gate from a 4x4 Q15 matrix (row-major out,in). */
int vs_apply_2q(vs_sea_t *sea, uint32_t site, const int32_t g[16]);
int vs_apply_cnot(vs_sea_t *sea, uint32_t c, uint32_t t);
int vs_apply_cz(vs_sea_t *sea, uint32_t a, uint32_t b);
int vs_apply_swap(vs_sea_t *sea, uint32_t a, uint32_t b);

/* Observables, Q15 fixed point in [-32767, 32767]. */
int32_t vs_expect_z(const vs_sea_t *sea, uint32_t site);
int32_t vs_expect_zz(const vs_sea_t *sea, uint32_t i, uint32_t j);
/* Marginals: prob[0], prob[1] as Q15 probabilities summing to ~32767. */
int vs_marginal(const vs_sea_t *sea, uint32_t site, uint32_t prob_q15[2]);

/* Sea register helpers. */
void     vs_sea_sync(vs_sea_t *sea);              /* recompute all bits     */
uint32_t vs_sea_popcount(const vs_sea_t *sea);
uint64_t vs_sea_word(const vs_sea_t *sea, uint32_t w); /* w in {0,1}        */

/* Integer sin/cos (Q15) for angle in turns*65536, via CORDIC-free table-free
 * polynomial-free approach: 32-entry quadrant table + linear interp is NOT
 * used; instead a 16-step CORDIC rotation in Q30. Deterministic, 0 float. */
int32_t vs_sin_q15(uint16_t turns);
int32_t vs_cos_q15(uint16_t turns);

#endif /* VINEXT_VACUUM_SEA_H */
