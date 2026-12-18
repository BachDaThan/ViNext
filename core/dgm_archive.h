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

#endif
