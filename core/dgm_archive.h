#ifndef VINEXT_DGM_ARCHIVE_H
#define VINEXT_DGM_ARCHIVE_H

#include "../ai_train/hdc_memory.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — Darwin Gödel Machine (DGM) Multi-Branch Self-Rewriting Archive
 *
 * Maintains an open-ended phylogenetic tree of self-modifying architecture/strategy
 * branches backed persistently on HDC FlashDB v2 (MEM_DGM_NODE + HFCL ACT_DGM).
 *
 * Parent selection follows sigmoid(fitness) * exploration_bonus(children) so the
 * search keeps expanding promising stepping-stones instead of collapsing into a
 * deceptive local optimum.
 *
 * Safety invariant: a mutated branch is admitted only after passing an isolated
 * evaluation callback with hard_failures == 0 and crc_ub <= 0.01 (or configurable
 * bound); otherwise it is recorded as rejected and never promoted to the active
 * branch. Includes real self-referential inspection of source markers and reversible
 * unified-diff proposal emission (SHA3-256 checksummed).
 */

#define DGM_MAX_NODES   128
#define DGM_MAX_TAG     48
#define DGM_MAX_DIFF    512

typedef struct {
    int32_t stoke_iters;       /* STOKE inner search budget */
    int32_t novelty_steps;     /* open-ended novelty exploration steps */
    int32_t egraph_rounds;     /* equality saturation rounds (2..32) */
    int32_t mutate_swap_pct;   /* opcode swap vs single-field mutation rate (5..60) */
    int32_t anneal_temp_milli; /* simulated annealing temperature * 1000 (50..4000) */
    int32_t bitnet_bias_pct;   /* neuro-symbolic BitNet mutation guidance weight (0..90) */
    int32_t map_elites_bins;   /* MAP-Elites grid granularity (4..32) */
    int32_t unroll_factor;     /* module emitter loop unroll target (1, 2, 4, 8) */
} dgm_genome_t;

typedef struct {
    double  fitness;           /* higher is better (meta-objective weighted) */
    double  novelty;           /* behavioral divergence in [0, 1] */
    double  crc_ub;            /* Conformal Risk Control upper bound */
    int32_t hard_failures;     /* must be 0 for admission */
    int32_t verified_tasks;    /* count of verified SOAR/module tasks */
    uint32_t edge_mask;        /* v9.0: edge-case classes this eval exercised */
} dgm_eval_t;

typedef struct {
    int32_t      id;               /* 0 = root */
    int32_t      parent_id;        /* -1 for root */
    int32_t      depth;
    int32_t      children;
    int32_t      accepted;         /* 1 if admitted to stepping-stone archive */
    uint64_t     created_tick;
    dgm_genome_t genome;
    dgm_eval_t   eval;
    uint8_t      genome_sha3[32];  /* SHA3-256 of canonical genome + parent_id */
    char         tag[DGM_MAX_TAG];
    char         mutation_desc[96];
} dgm_node_t;

typedef struct {
    dgm_node_t nodes[DGM_MAX_NODES];
    int32_t    count;
    int32_t    best_id;
    int32_t    accepted_count;
    int32_t    rejected_count;
    int32_t    lazy_rejected;   /* v9.0 ERR_LAZY_SOLUTION rejections */
    uint64_t   tick;
    uint64_t   rng;
    double     crc_limit;
    char       db_path[512];
} dgm_archive_t;

typedef int (*dgm_eval_fn)(const dgm_genome_t *genome, const char *mutation_desc,
                           dgm_eval_t *out, void *ctx);

void dgm_default_genome(dgm_genome_t *g);
void dgm_genome_hash(int32_t parent_id, const dgm_genome_t *g, uint8_t out[32]);

int  dgm_open(dgm_archive_t *ar, const char *hfdb_path, uint64_t seed);
int  dgm_seed_root(dgm_archive_t *ar, const dgm_genome_t *root, const dgm_eval_t *ev, const char *tag);

/* Select an accepted parent node balancing sigmoid fitness and 1/(1+children) exploration */
int32_t dgm_select_parent(dgm_archive_t *ar);

/* Deterministically propose a mutated child genome from parent_id with human-readable desc */
void dgm_mutate_genome(dgm_archive_t *ar, const dgm_genome_t *parent,
                       dgm_genome_t *child, char *desc, size_t desc_cap);

/* Run one isolated branch-and-evaluate step; returns new node id (>= 0) or -1 on error */
int32_t dgm_step(dgm_archive_t *ar, dgm_eval_fn eval_fn, void *ctx, const char *tag);

/* Self-referential source analysis: scan a C/VN file for functions, lines, loops, & hash */
typedef struct {
    size_t  bytes;
    int32_t lines;
    int32_t functions;
    int32_t loops;
    int32_t branches;
    int32_t todo_markers;
    uint8_t sha3[32];
} dgm_source_stats_t;

int dgm_analyze_source(const char *path, dgm_source_stats_t *out);

/* Emit a reversible unified-diff-style rewrite spec transitioning parent -> child */
size_t dgm_format_diff(const dgm_node_t *parent, const dgm_node_t *child,
                       const char *target_file, char *out, size_t cap);

/* Count distinct accepted branches & max depth for archive diversity reporting */
void dgm_tree_stats(const dgm_archive_t *ar, int32_t *max_depth, int32_t *leaves,
                    int32_t *non_greedy_wins);

/* Export concise archive summary JSON */
size_t dgm_to_json(const dgm_archive_t *ar, char *out, size_t cap);

/* ---------------------------------------------------------------------------
 * v9.0 OMNI-SYNTHESIS — Pillar 4: Quality-Diversity (DEI / QD-Score) and the
 * ERR_LAZY_SOLUTION admission gate.
 *
 * Three candidate designs were compared before settling on this one:
 *  (a) MAP-Elites grid over behavior descriptors — crisp cells but wastes
 *      capacity on empty niches for our 10-class edge masks and needs a
 *      descriptor binning policy that itself needs tuning;
 *  (b) novelty archive with raw pairwise divergence (evolve's 3-scale
 *      divergence) — cheap but O(n) per query and unnormalized across
 *      feature scales;
 *  (c) k-NN novelty over 2048-bit HDC behavioral signatures + edge-class
 *      coverage (chosen): O(n·64) word-XOR distance, scale-free, doubles as
 *      the similarity substrate the autophagy/DEI machinery already uses,
 *      and pairs naturally with an edge-case coverage mask.
 * Chosen: (c), merged with (b)'s post-hoc re-ranking of novelty scores.
 * ------------------------------------------------------------------------ */

#define DGM_QD_MAX        512   /* behavioral entries (static, 0 malloc) */
#define DGM_KNN_K         3     /* k for k-NN novelty */
#define DGM_NOVELTY_FLOOR 0.02  /* below this a candidate is a lazy duplicate */
#define DGM_EDGE_CLASSES  32    /* edge-case classes tracked by edge_mask */

#define DGM_OK              0
#define DGM_REJECT_NOVELTY (-1) /* k-NN novelty < DGM_NOVELTY_FLOOR */
#define DGM_REJECT_TRIVIAL (-2) /* empty edge mask / zeroed signature */
#define DGM_REJECT_EDGES   (-3) /* required edge classes missing */
#define DGM_REJECT_FULL    (-4) /* behavioral archive at capacity */

typedef struct {
    hdc_vec_t beh[DGM_QD_MAX];        /* 2048-bit behavioral signatures */
    uint32_t  edge[DGM_QD_MAX];       /* edge-class mask per entry */
    float     novelty[DGM_QD_MAX];    /* k-NN novelty recorded at insert */
    int32_t   n;
    int32_t   rej_novelty, rej_trivial, rej_edges, rej_full;
    uint32_t  accepted_edge_union;    /* union of accepted edge classes */
} dgm_qd_t;

void  dgm_qd_init(dgm_qd_t *q);

/* Behavioral signature: splitmix64-quantized features projected into a
 * 2048-bit HDC vector (each feature contributes 64 hashed bits; xor-cancelled
 * on collisions). nfeat in 0..32. */
void  dgm_behavior_signature(const double *features, int nfeat, hdc_vec_t *out);

/* k-NN behavioral distance: mean hamming distance to the k nearest entries
 * of q (k clamps to q->n; returns 0 for an empty archive). */
float dgm_novelty_knn(const dgm_qd_t *q, const hdc_vec_t *beh, int k);

/* QD-Score: sum over entries of the mean distance to their k nearest
 * neighbors (behavioral volume covered — duplicates collapse to 0). */
float dgm_qd_score(const dgm_qd_t *q);

/* DEI in [0,1] = 0.5 * mean pairwise behavioral distance
 *                + 0.5 * edge-class coverage (accepted union / 32). */
float dgm_dei(const dgm_qd_t *q);

/* ERR_LAZY_SOLUTION gate + insert. Checks in order:
 *   1. TRIVIAL — empty edge mask or all-zero behavioral signature;
 *   2. EDGES   — (edge_mask & required_edges) != required_edges;
 *   3. NOVELTY — k-NN distance < DGM_NOVELTY_FLOOR AND the candidate adds
 *                no new edge class (neither novel nor a coverage stepping
 *                stone = lazy re-derivation);
 *   4. FULL    — archive capacity DGM_QD_MAX.
 * On DGM_OK the entry is inserted and its novelty recorded; optional out
 * params receive the measured novelty / QD / DEI of the resulting archive. */
int   dgm_step_dei(dgm_qd_t *q, const hdc_vec_t *beh, uint32_t edge_mask,
                   uint32_t required_edges, const char *label,
                   float *novelty_out, float *qd_out, float *dei_out);

#endif
