#include "dgm_archive.h"
#include "../security/security.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t dgm_rng_next(dgm_archive_t *ar) {
    uint64_t x = ar->rng;
    if (x == 0) x = 0x9e3779b97f4a7c15ULL;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    ar->rng = x;
    return x * 2685821657736338717ULL;
}

static double dgm_rng_u01(dgm_archive_t *ar) {
    return (double)(dgm_rng_next(ar) >> 11) * (1.0 / 9007199254740992.0);
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

void dgm_default_genome(dgm_genome_t *g) {
    if (!g) return;
    g->stoke_iters       = 25000;
    g->novelty_steps     = 12000;
    g->egraph_rounds     = 12;
    g->mutate_swap_pct   = 20;
    g->anneal_temp_milli = 650;
    g->bitnet_bias_pct   = 40;
    g->map_elites_bins   = 16;
    g->unroll_factor     = 4;
}

void dgm_genome_hash(int32_t parent_id, const dgm_genome_t *g, uint8_t out[32]) {
    uint8_t buf[36];
    put_le32(buf + 0,  (uint32_t)parent_id);
    put_le32(buf + 4,  (uint32_t)g->stoke_iters);
    put_le32(buf + 8,  (uint32_t)g->novelty_steps);
    put_le32(buf + 12, (uint32_t)g->egraph_rounds);
    put_le32(buf + 16, (uint32_t)g->mutate_swap_pct);
    put_le32(buf + 20, (uint32_t)g->anneal_temp_milli);
    put_le32(buf + 24, (uint32_t)g->bitnet_bias_pct);
    put_le32(buf + 28, (uint32_t)g->map_elites_bins);
    put_le32(buf + 32, (uint32_t)g->unroll_factor);
    sha3_256(buf, sizeof(buf), out);
}

static int dgm_persist_node(const dgm_archive_t *ar, const dgm_node_t *n) {
    if (!ar->db_path[0]) return 0;
    hdcmem_db_t db;
    if (hdcmem_open(&db, ar->db_path) != 0) return -1;
    char rec[HDCMEM_MAX_TEXT];
    snprintf(rec, sizeof(rec),
             "DGM|%d|%d|%d|%d|%llu|%d,%d,%d,%d,%d,%d,%d,%d|%.6f|%.6f|%.8f|%d|%d|%.40s|%.80s",
             n->id, n->parent_id, n->depth, n->accepted,
             (unsigned long long)n->created_tick,
             n->genome.stoke_iters, n->genome.novelty_steps, n->genome.egraph_rounds,
             n->genome.mutate_swap_pct, n->genome.anneal_temp_milli, n->genome.bitnet_bias_pct,
             n->genome.map_elites_bins, n->genome.unroll_factor,
             n->eval.fitness, n->eval.novelty, n->eval.crc_ub,
             n->eval.hard_failures, n->eval.verified_tasks,
             n->tag, n->mutation_desc);
    int rc = hdcmem_remember(&db, MEM_DGM_NODE, rec, NULL);
    hdcmem_close(&db);
    if (rc != 0) return rc;

    /* Also mirror an immutable causal audit event into HFCL chain in same file */
    vn_causal_log_t clog;
    if (hdcmem_causal_open(&clog, ar->db_path) == 0) {
        uint8_t aid[16], did[16];
        hdcmem_derive_id16("vinext-dgm-archive", aid);
        hdcmem_derive_id16("local-node", did);
        char hex[65];
        keccak_hex(n->genome_sha3, 32, hex);
        char ev[200];
        int el = snprintf(ev, sizeof(ev), "node=%d parent=%d acc=%d fit=%.4f sha3=%.32s",
                          n->id, n->parent_id, n->accepted, n->eval.fitness, hex);
        if (el > 0) {
            if (el >= (int)sizeof(ev)) el = (int)sizeof(ev) - 1;
            (void)hdcmem_causal_append(&clog, aid, did, ACT_DGM, ev, (uint16_t)el, NULL);
        }
        hdcmem_causal_close(&clog);
    }
    return 0;
}

static int dgm_parse_node(const char *txt, dgm_node_t *n) {
    if (strncmp(txt, "DGM|", 4) != 0) return -1;
    memset(n, 0, sizeof(*n));
    unsigned long long tick = 0;
    int got = sscanf(txt + 4,
                     "%d|%d|%d|%d|%llu|%d,%d,%d,%d,%d,%d,%d,%d|%lf|%lf|%lf|%d|%d|%47[^|]|%95[^\n]",
                     &n->id, &n->parent_id, &n->depth, &n->accepted, &tick,
                     &n->genome.stoke_iters, &n->genome.novelty_steps, &n->genome.egraph_rounds,
                     &n->genome.mutate_swap_pct, &n->genome.anneal_temp_milli, &n->genome.bitnet_bias_pct,
                     &n->genome.map_elites_bins, &n->genome.unroll_factor,
                     &n->eval.fitness, &n->eval.novelty, &n->eval.crc_ub,
                     &n->eval.hard_failures, &n->eval.verified_tasks,
                     n->tag, n->mutation_desc);
    if (got < 18) return -1;
    n->created_tick = (uint64_t)tick;
    dgm_genome_hash(n->parent_id, &n->genome, n->genome_sha3);
    return 0;
}

int dgm_open(dgm_archive_t *ar, const char *hfdb_path, uint64_t seed) {
    if (!ar) return -1;
    memset(ar, 0, sizeof(*ar));
    ar->best_id = -1;
    ar->rng = seed ? seed : 0xd6a51e7ULL;
    ar->crc_limit = 0.01;
    if (hfdb_path && hfdb_path[0]) {
        snprintf(ar->db_path, sizeof(ar->db_path), "%.511s", hfdb_path);
        hdcmem_db_t db;
        if (hdcmem_open(&db, ar->db_path) == 0) {
            for (size_t i = 0; i < db.count && ar->count < DGM_MAX_NODES; i++) {
                if (db.entries[i].deleted || db.entries[i].kind != MEM_DGM_NODE) continue;
                dgm_node_t n;
                if (dgm_parse_node(db.entries[i].text, &n) != 0) continue;
                if (n.id < 0 || n.id >= DGM_MAX_NODES) continue;
                if (n.id != ar->count) continue; /* maintain contiguous lineage order */
                ar->nodes[ar->count++] = n;
                if (n.created_tick >= ar->tick) ar->tick = n.created_tick + 1;
                if (n.accepted) {
                    ar->accepted_count++;
                    if (n.parent_id >= 0 && n.parent_id < ar->count - 1) {
                        ar->nodes[n.parent_id].children++;
                    }
                    if (ar->best_id < 0 || n.eval.fitness > ar->nodes[ar->best_id].eval.fitness) {
                        ar->best_id = n.id;
                    }
                } else {
                    ar->rejected_count++;
                }
            }
            hdcmem_close(&db);
        }
    }
    return 0;
}

int dgm_seed_root(dgm_archive_t *ar, const dgm_genome_t *root, const dgm_eval_t *ev, const char *tag) {
    if (!ar || !root || !ev || ar->count > 0) return -1;
    dgm_node_t *n = &ar->nodes[0];
    memset(n, 0, sizeof(*n));
    n->id = 0;
    n->parent_id = -1;
    n->depth = 0;
    n->accepted = (ev->hard_failures == 0 && ev->crc_ub <= ar->crc_limit) ? 1 : 0;
    n->created_tick = ar->tick++;
    n->genome = *root;
    n->eval = *ev;
    dgm_genome_hash(-1, root, n->genome_sha3);
    snprintf(n->tag, sizeof(n->tag), "%.47s", (tag && tag[0]) ? tag : "root");
    snprintf(n->mutation_desc, sizeof(n->mutation_desc), "initial-root");
    ar->count = 1;
    if (n->accepted) { ar->accepted_count = 1; ar->best_id = 0; }
    else { ar->rejected_count = 1; }
    (void)dgm_persist_node(ar, n);
    return 0;
}

int32_t dgm_select_parent(dgm_archive_t *ar) {
    if (!ar || ar->count == 0) return -1;
    double sum_fit = 0.0;
    int acc = 0;
    for (int i = 0; i < ar->count; i++) {
        if (ar->nodes[i].accepted) { sum_fit += ar->nodes[i].eval.fitness; acc++; }
    }
    if (acc == 0) return 0;
    double mean_fit = sum_fit / (double)acc;
    double var = 0.0;
    for (int i = 0; i < ar->count; i++) {
        if (ar->nodes[i].accepted) {
            double d = ar->nodes[i].eval.fitness - mean_fit;
            var += d * d;
        }
    }
    double std = sqrt(var / (double)acc);
    if (std < 1e-3) std = 1.0;

    /* DGM weighted selection: sigmoid(z) * (1 / (1 + children)) * (1 + 0.35 * novelty) */
    double weights[DGM_MAX_NODES];
    double total = 0.0;
    for (int i = 0; i < ar->count; i++) {
        if (!ar->nodes[i].accepted) { weights[i] = 0.0; continue; }
        double z = (ar->nodes[i].eval.fitness - mean_fit) / std;
        if (z > 8.0) z = 8.0;
        if (z < -8.0) z = -8.0;
        double sig = 1.0 / (1.0 + exp(-2.0 * z));
        double h = 1.0 / (1.0 + (double)ar->nodes[i].children);
        double nov = ar->nodes[i].eval.novelty;
        if (nov < 0.0) nov = 0.0;
        if (nov > 1.0) nov = 1.0;
        weights[i] = (0.15 + sig) * h * (1.0 + 0.35 * nov);
        total += weights[i];
    }
    if (total <= 0.0) return ar->best_id >= 0 ? ar->best_id : 0;
    double r = dgm_rng_u01(ar) * total;
    double acc_w = 0.0;
    int32_t last_acc = 0;
    for (int i = 0; i < ar->count; i++) {
        if (weights[i] <= 0.0) continue;
        last_acc = i;
        acc_w += weights[i];
        if (r <= acc_w) return i;
    }
    return last_acc;
}

void dgm_mutate_genome(dgm_archive_t *ar, const dgm_genome_t *parent,
                       dgm_genome_t *child, char *desc, size_t desc_cap) {
    *child = *parent;
    int slot = (int)(dgm_rng_next(ar) % 8u);
    int dir = (dgm_rng_next(ar) & 1u) ? 1 : -1;
    switch (slot) {
    case 0:
        child->stoke_iters = clamp_i32(parent->stoke_iters + dir * 5000, 4000, 200000);
        snprintf(desc, desc_cap, "stoke_iters:%d->%d", parent->stoke_iters, child->stoke_iters);
        break;
    case 1:
        child->novelty_steps = clamp_i32(parent->novelty_steps + dir * 3000, 2000, 80000);
        snprintf(desc, desc_cap, "novelty_steps:%d->%d", parent->novelty_steps, child->novelty_steps);
        break;
    case 2:
        child->egraph_rounds = clamp_i32(parent->egraph_rounds + dir * 3, 2, 32);
        snprintf(desc, desc_cap, "egraph_rounds:%d->%d", parent->egraph_rounds, child->egraph_rounds);
        break;
    case 3:
        child->mutate_swap_pct = clamp_i32(parent->mutate_swap_pct + dir * 5, 5, 60);
        snprintf(desc, desc_cap, "mutate_swap_pct:%d->%d", parent->mutate_swap_pct, child->mutate_swap_pct);
        break;
    case 4:
        child->anneal_temp_milli = clamp_i32(parent->anneal_temp_milli + dir * 150, 50, 4000);
        snprintf(desc, desc_cap, "anneal_temp:%d->%d", parent->anneal_temp_milli, child->anneal_temp_milli);
        break;
    case 5:
        child->bitnet_bias_pct = clamp_i32(parent->bitnet_bias_pct + dir * 10, 0, 90);
        snprintf(desc, desc_cap, "bitnet_bias:%d->%d", parent->bitnet_bias_pct, child->bitnet_bias_pct);
        break;
    case 6:
        child->map_elites_bins = clamp_i32(parent->map_elites_bins + dir * 4, 4, 32);
        snprintf(desc, desc_cap, "map_elites:%d->%d", parent->map_elites_bins, child->map_elites_bins);
        break;
    default: {
        static const int32_t uf[4] = { 1, 2, 4, 8 };
        int idx = 0;
        for (int k = 0; k < 4; k++) if (uf[k] == parent->unroll_factor) idx = k;
        idx = clamp_i32(idx + dir, 0, 3);
        child->unroll_factor = uf[idx];
        snprintf(desc, desc_cap, "unroll:%d->%d", parent->unroll_factor, child->unroll_factor);
        break;
    }
    }
}

int32_t dgm_step(dgm_archive_t *ar, dgm_eval_fn eval_fn, void *ctx, const char *tag) {
    if (!ar || !eval_fn || ar->count <= 0 || ar->count >= DGM_MAX_NODES) return -1;
    int32_t pid = dgm_select_parent(ar);
    if (pid < 0) return -1;

    dgm_node_t child;
    memset(&child, 0, sizeof(child));
    child.id = ar->count;
    child.parent_id = pid;
    child.depth = ar->nodes[pid].depth + 1;
    child.created_tick = ar->tick++;
    dgm_mutate_genome(ar, &ar->nodes[pid].genome, &child.genome,
                      child.mutation_desc, sizeof(child.mutation_desc));
    snprintf(child.tag, sizeof(child.tag), "%.47s", (tag && tag[0]) ? tag : "branch");
    dgm_genome_hash(pid, &child.genome, child.genome_sha3);

    int rc = eval_fn(&child.genome, child.mutation_desc, &child.eval, ctx);
    /* v9.0 ERR_LAZY_SOLUTION: a near-zero novelty candidate is a lazy
     * re-derivation of an already-known behavior even when its fitness
     * looks fine — refuse admission and count it separately. */
    int lazy = (child.eval.novelty < DGM_NOVELTY_FLOOR);
    if (rc == 0 && !lazy &&
        child.eval.hard_failures == 0 && child.eval.crc_ub <= ar->crc_limit) {
        child.accepted = 1;
        ar->accepted_count++;
        ar->nodes[pid].children++;
        if (ar->best_id < 0 || child.eval.fitness > ar->nodes[ar->best_id].eval.fitness) {
            ar->best_id = child.id;
        }
    } else {
        child.accepted = 0;
        ar->rejected_count++;
        if (lazy) ar->lazy_rejected++;
    }
    ar->nodes[ar->count++] = child;
    (void)dgm_persist_node(ar, &child);
    return child.id;
}

int dgm_analyze_source(const char *path, dgm_source_stats_t *out) {
    if (!path || !out) return -1;
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz < 0 || sz > 4 * 1024 * 1024) { fclose(f); return -1; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1u);
    if (!buf) { fclose(f); return -1; }
    if (sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return -1; }
    fclose(f);
    buf[sz] = '\0';
    out->bytes = (size_t)sz;
    sha3_256(buf, (size_t)sz, out->sha3);

    const char *p = (const char *)buf;
    while (*p) {
        if (*p == '\n') out->lines++;
        if (strncmp(p, "for (", 5) == 0 || strncmp(p, "while (", 7) == 0 || strncmp(p, "for(", 4) == 0) out->loops++;
        if (strncmp(p, "if (", 4) == 0 || strncmp(p, "switch (", 8) == 0 || strncmp(p, "if(", 3) == 0) out->branches++;
        if (strncmp(p, "TODO", 4) == 0 || strncmp(p, "FIXME", 5) == 0) out->todo_markers++;
        if ((p == (const char *)buf || p[-1] == '\n') &&
            (strncmp(p, "static ", 7) == 0 || strncmp(p, "int ", 4) == 0 ||
             strncmp(p, "void ", 5) == 0 || strncmp(p, "double ", 7) == 0 ||
             strncmp(p, "fn ", 3) == 0) && strchr(p, '{') != NULL) {
            const char *nl = strchr(p, '\n');
            const char *ob = strchr(p, '{');
            if (ob && (!nl || ob < nl)) out->functions++;
        }
        p++;
    }
    free(buf);
    return 0;
}

size_t dgm_format_diff(const dgm_node_t *parent, const dgm_node_t *child,
                       const char *target_file, char *out, size_t cap) {
    if (!parent || !child || !out || cap == 0) return 0;
    const dgm_genome_t *a = &parent->genome, *b = &child->genome;
    size_t pos = 0;
    int n = snprintf(out + pos, cap - pos,
                     "--- a/%.64s (node=%d fit=%.4f)\n+++ b/%.64s (node=%d fit=%.4f)\n@@ dgm_genome_t @@\n",
                     target_file ? target_file : "dgm_genome", parent->id, parent->eval.fitness,
                     target_file ? target_file : "dgm_genome", child->id, child->eval.fitness);
    if (n > 0 && (size_t)n < cap - pos) pos += (size_t)n;
#define DGM_DIFF_F(field) do { \
    if (a->field != b->field && pos + 64 < cap) { \
        int _w = snprintf(out + pos, cap - pos, "-  .%s = %d;\n+  .%s = %d;\n", \
                          #field, a->field, #field, b->field); \
        if (_w > 0 && (size_t)_w < cap - pos) pos += (size_t)_w; \
    } \
} while (0)
    DGM_DIFF_F(stoke_iters);
    DGM_DIFF_F(novelty_steps);
    DGM_DIFF_F(egraph_rounds);
    DGM_DIFF_F(mutate_swap_pct);
    DGM_DIFF_F(anneal_temp_milli);
    DGM_DIFF_F(bitnet_bias_pct);
    DGM_DIFF_F(map_elites_bins);
    DGM_DIFF_F(unroll_factor);
#undef DGM_DIFF_F
    out[pos] = '\0';
    return pos;
}

void dgm_tree_stats(const dgm_archive_t *ar, int32_t *max_depth, int32_t *leaves,
                    int32_t *non_greedy_wins) {
    int32_t md = 0, lv = 0, ng = 0;
    double best_so_far = -1e30;
    int32_t greedy_id = -1;
    for (int i = 0; i < ar->count; i++) {
        const dgm_node_t *n = &ar->nodes[i];
        if (!n->accepted) continue;
        if (n->depth > md) md = n->depth;
        if (n->children == 0) lv++;
        if (n->eval.fitness > best_so_far) {
            if (greedy_id >= 0 && n->parent_id != greedy_id) ng++;
            best_so_far = n->eval.fitness;
            greedy_id = n->id;
        }
    }
    if (max_depth) *max_depth = md;
    if (leaves) *leaves = lv;
    if (non_greedy_wins) *non_greedy_wins = ng;
}

size_t dgm_to_json(const dgm_archive_t *ar, char *out, size_t cap) {
    if (!ar || !out || cap == 0) return 0;
    int32_t md = 0, lv = 0, ng = 0;
    dgm_tree_stats(ar, &md, &lv, &ng);
    double bf = (ar->best_id >= 0) ? ar->nodes[ar->best_id].eval.fitness : 0.0;
    const char *bm = (ar->best_id >= 0) ? ar->nodes[ar->best_id].mutation_desc : "";
    int n = snprintf(out, cap,
                     "{\"nodes\":%d,\"accepted\":%d,\"rejected\":%d,\"best_id\":%d,"
                     "\"best_fitness\":%.5f,\"best_mutation\":\"%.64s\","
                     "\"max_depth\":%d,\"leaves\":%d,\"non_greedy_wins\":%d,"
                     "\"lazy_rejected\":%d}",
                     ar->count, ar->accepted_count, ar->rejected_count, ar->best_id,
                     bf, bm, md, lv, ng, ar->lazy_rejected);
    if (n < 0) return 0;
    return (size_t)n >= cap ? cap - 1 : (size_t)n;
}

/* ---------------------------------------------------------------------------
 * v9.0 Pillar 4 — Quality-Diversity core (DEI, QD-Score, ERR_LAZY gate)
 * ------------------------------------------------------------------------ */

void dgm_qd_init(dgm_qd_t *q) {
    if (!q) return;
    memset(q, 0, sizeof(*q));
}

static uint64_t qd_mix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

void dgm_behavior_signature(const double *features, int nfeat, hdc_vec_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!features || nfeat <= 0) return;
    if (nfeat > 32) nfeat = 32;
    /* Independent per-feature hash (no chain): the hamming distance between
     * two signatures is ~32 * (number of features that quantize differently),
     * a graded, order-fair behavioral metric. */
    const uint64_t base = 0x9e3779b97f4a7c15ULL ^ (uint64_t)nfeat;
    for (int i = 0; i < nfeat; i++) {
        double q = floor(features[i] * 64.0);          /* 1/64 fixed point */
        int64_t qi = (int64_t)(q < -1e15 ? -1e15 : (q > 1e15 ? 1e15 : q));
        uint64_t h = qd_mix64(base ^ (uint64_t)qi * 0x9e3779b97f4a7c15ULL ^
                              ((uint64_t)(unsigned)i << 32));
        for (int b = 0; b < 64; b++) {
            if ((h >> b) & 1u) {
                unsigned bit = (unsigned)((i * 64 + b) & 2047);
                out->w[bit >> 6] ^= 1ULL << (bit & 63u);
            }
        }
    }
}

static float beh_dist(const hdc_vec_t *a, const hdc_vec_t *b) {
    return (float)hdc_hamming(a, b);
}

float dgm_novelty_knn(const dgm_qd_t *q, const hdc_vec_t *beh, int k) {
    if (!q || !beh || q->n <= 0) return 0.0f;
    if (k < 1) k = 1;
    if (k > q->n) k = q->n;
    /* partial selection: keep the k smallest distances */
    float best[8];
    int nb = 0;
    for (int i = 0; i < q->n; i++) {
        float d = beh_dist(&q->beh[i], beh);
        if (nb < k) {
            best[nb++] = d;
            for (int j = nb - 1; j > 0 && best[j] < best[j - 1]; j--) {
                float t = best[j]; best[j] = best[j - 1]; best[j - 1] = t;
            }
        } else if (d < best[k - 1]) {
            best[k - 1] = d;
            for (int j = k - 1; j > 0 && best[j] < best[j - 1]; j--) {
                float t = best[j]; best[j] = best[j - 1]; best[j - 1] = t;
            }
        }
    }
    float sum = 0.0f;
    for (int j = 0; j < nb; j++) sum += best[j];
    return sum / (float)nb / 2048.0f; /* normalized to [0,1] */
}

float dgm_qd_score(const dgm_qd_t *q) {
    if (!q || q->n <= 0) return 0.0f;
    if (q->n == 1) return 1.0f; /* lone entry: fully unique behavior */
    float total = 0.0f;
    int k = q->n - 1 < DGM_KNN_K ? q->n - 1 : DGM_KNN_K;
    for (int i = 0; i < q->n; i++) {
        /* quality of entry i = mean distance to its k nearest neighbors:
         * duplicates collapse to 0, spread-out behaviors score high. */
        float best[8];
        int nb = 0;
        for (int j = 0; j < q->n; j++) {
            if (i == j) continue;
            float d = beh_dist(&q->beh[i], &q->beh[j]);
            if (nb < k) {
                best[nb++] = d;
                for (int m = nb - 1; m > 0 && best[m] < best[m - 1]; m--) {
                    float t = best[m]; best[m] = best[m - 1]; best[m - 1] = t;
                }
            } else if (d < best[k - 1]) {
                best[k - 1] = d;
                for (int m = k - 1; m > 0 && best[m] < best[m - 1]; m--) {
                    float t = best[m]; best[m] = best[m - 1]; best[m - 1] = t;
                }
            }
        }
        float sum = 0.0f;
        for (int m = 0; m < nb; m++) sum += best[m];
        total += (nb > 0) ? (sum / (float)nb) / 2048.0f : 1.0f;
    }
    return total;
}

float dgm_dei(const dgm_qd_t *q) {
    if (!q || q->n <= 0) return 0.0f;
    double pair = 0.0;
    int64_t pairs = 0;
    for (int i = 0; i < q->n; i++) {
        for (int j = i + 1; j < q->n; j++) {
            pair += beh_dist(&q->beh[i], &q->beh[j]) / 2048.0;
            pairs++;
        }
    }
    double beh_div = pairs > 0 ? pair / (double)pairs : 0.0;
    double cover = 0.0;
    if (q->accepted_edge_union) {
        cover = (double)__builtin_popcount(q->accepted_edge_union) /
                (double)DGM_EDGE_CLASSES;
    }
    double dei = 0.5 * beh_div + 0.5 * cover;
    if (dei < 0.0) dei = 0.0;
    if (dei > 1.0) dei = 1.0;
    return (float)dei;
}

static int beh_is_zero(const hdc_vec_t *b) {
    for (int i = 0; i < HDC_WORDS; i++) if (b->w[i]) return 0;
    return 1;
}

int dgm_step_dei(dgm_qd_t *q, const hdc_vec_t *beh, uint32_t edge_mask,
                 uint32_t required_edges, const char *label,
                 float *novelty_out, float *qd_out, float *dei_out) {
    (void)label;
    if (!q || !beh) return DGM_REJECT_TRIVIAL;
    float nov = (q->n > 0) ? dgm_novelty_knn(q, beh, DGM_KNN_K) : 1.0f;
    int adds_edge = (edge_mask & ~q->accepted_edge_union) != 0;
    int reason = DGM_OK;

    if (edge_mask == 0 || beh_is_zero(beh)) {
        q->rej_trivial++;
        reason = DGM_REJECT_TRIVIAL;
    } else if ((edge_mask & required_edges) != required_edges) {
        q->rej_edges++;
        reason = DGM_REJECT_EDGES;
    } else if (q->n > 0 && nov < DGM_NOVELTY_FLOOR && !adds_edge) {
        /* Lazy duplicate: behaviorally indistinguishable from the k nearest
         * AND contributes no new edge class — neither novelty nor a
         * stepping-stone coverage gain. */
        q->rej_novelty++;
        reason = DGM_REJECT_NOVELTY;
    } else if (q->n >= DGM_QD_MAX) {
        q->rej_full++;
        reason = DGM_REJECT_FULL;
    }

    if (reason == DGM_OK) {
        q->beh[q->n] = *beh;
        q->edge[q->n] = edge_mask;
        q->novelty[q->n] = nov;
        q->n++;
        q->accepted_edge_union |= edge_mask;
    }

    if (novelty_out) *novelty_out = nov;
    if (qd_out) *qd_out = dgm_qd_score(q);
    if (dei_out) *dei_out = dgm_dei(q);
    return reason;
}
