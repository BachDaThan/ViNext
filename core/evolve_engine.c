/*
 * INFINITE-GENESIS v3.0 — Zero-API Symbolic, Genetic & Open-Ended Evolution Engine
 * - Tier-1 Automated 3-Way Differential Fuzzing (C Oracle vs Stage 0 vs Stage 2)
 * - Larger Versioned E-Graph Equality Saturation (8 expressions, 20 rounds)
 * - STOKE + MAP-Elites Synthesis (14 SOAR tasks incl. data-structure kernels)
 * - Open-Ended Novelty Search with 3-Scale Path Divergence (k-NN archive)
 * - Recursive Hierarchical Anti-Bloat Distillation with lossless round-trip check
 * - Exports verified EVDB discovery batches for ProofGrid SLH-DSA receipts
 */
#include "egraph.h"
#include "evolve_engine.h"
#include "world_sim.h"
#include "aeon_mspd.h"
#include "dgm_archive.h"
#include "../security/aeon_conformance.h"
#include <inttypes.h>
#include "smt.h"
#include "cache_blake3.h"
#include "diff_fuzz.h"
#include "evolve_isa.h"
#include "../ai_train/hdc_memory.h"
#include "../ai_train/seal_bitnet.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t rng_state = 0x9e3779b97f4a7c15ULL;
static uint64_t rng_next(void) {
    uint64_t x = rng_state;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    rng_state = x;
    return x * 2685821657736338717ULL;
}
static double rng_u01(void) { return (double)(rng_next() >> 11) * (1.0 / 9007199254740992.0); }

static uint32_t prog_opcode_div(const sprog_t *p) {
    uint32_t mask = 0;
    for (int i = 0; i < EV_PROG_LEN; i++) if (p->ins[i].op != SO_NOP) mask |= 1u << p->ins[i].op;
    return ev_pop64(mask);
}

static double prog_error(const sprog_t *p, ev_spec_fn fn) {
    double err = 0.0;
    for (int i = 0; i < 14; i++) {
        uint64_t got = (uint64_t)exec_sprog(p, EV_TEST_PTS[i][0], EV_TEST_PTS[i][1]);
        uint64_t exp = (uint64_t)fn(EV_TEST_PTS[i][0], EV_TEST_PTS[i][1]);
        if (got != exp) err += (double)ev_pop64(got ^ exp);
    }
    return err;
}

static int verify_exhaustive_sample(const sprog_t *p, ev_spec_fn fn) {
    if (!ev_verify_spec(p, fn)) return 0;
    for (int64_t x = -64; x <= 64; x += 3) {
        for (int64_t y = -32; y <= 32; y += 5) {
            if (exec_sprog(p, x, y) != fn(x, y)) return 0;
        }
    }
    int64_t edges[] = {
        0, 1, -1, 2, -2, 0x7fffffff, -0x7fffffff, 1000000007,
        (int64_t)0x4000000000000000ULL, (int64_t)0x8000000000000000ULL,
        (int64_t)0x7fffffffffffffffULL, (int64_t)0xc000000000000001ULL
    };
    size_t ne = sizeof(edges) / sizeof(edges[0]);
    for (size_t i = 0; i < ne; i++) {
        if (exec_sprog(p, edges[i], edges[(i + 3) % ne]) != fn(edges[i], edges[(i + 3) % ne])) return 0;
    }
    return 1;
}

static uint8_t sample_op_biased(const float *probs, int bias_pct) {
    if (probs && bias_pct > 0 && (int)(rng_next() % 100u) < bias_pct) {
        double r = rng_u01(), acc = 0.0;
        for (int i = 0; i < SO_COUNT; i++) {
            acc += (double)probs[i];
            if (r <= acc) return (uint8_t)i;
        }
    }
    return (uint8_t)(rng_next() % SO_COUNT);
}

/* Predict the opcode after the immediate predecessor. The extra row is
 * the beginning-of-program token. Operand selection remains exploratory. */
#define EV_TRANS_CONTEXTS (1 + SO_COUNT * 16)
_Static_assert(SO_COUNT == SEAL_OUT && SO_COUNT == 10 && SEAL_IN == 16,
               "transition feature layout must match the opcode model");

typedef struct { float rows[EV_TRANS_CONTEXTS][SEAL_OUT]; } transition_policy_t;

static unsigned transition_context(const sprog_t *p, int index) {
    if (index == 0) return 0;
    sinstr_t prev = p->ins[index - 1];
    return 1u + 16u * prev.op + 4u * prev.dst + prev.src;
}

static void transition_features(unsigned context, float x[SEAL_IN]) {
    memset(x, 0, SEAL_IN * sizeof(*x));
    if (context == 0) { x[15] = 1.0f; return; }
    unsigned packed = context - 1u;
    x[packed / 16u] = 1.0f;
    for (unsigned bit = 0; bit < 4; ++bit)
        x[10u + bit] = (packed & (1u << bit)) ? 1.0f : -1.0f;
    x[14] = 1.0f;
}

static void transition_policy_init(transition_policy_t *policy, const seal_net_t *net) {
    for (unsigned i = 0; i < EV_TRANS_CONTEXTS; ++i) {
        float x[SEAL_IN];
        transition_features(i, x);
        (void)seal_forward(net, x, NULL, policy->rows[i]);
    }
}

static sprog_t mutate_sprog_guided(const sprog_t *base, const transition_policy_t *policy, int bias_pct) {
    sprog_t cand = *base;
    int idx = (int)(rng_next() % EV_PROG_LEN);
    const float *op_probs = policy ? policy->rows[transition_context(base, idx)] : NULL;
    int kind = (int)(rng_next() % 5);
    if (kind == 0) cand.ins[idx].op = sample_op_biased(op_probs, bias_pct);
    else if (kind == 1) cand.ins[idx].dst = (uint8_t)(rng_next() & 3);
    else if (kind == 2) cand.ins[idx].src = (uint8_t)(rng_next() & 3);
    else if (kind == 3) {
        cand.ins[idx].op = sample_op_biased(op_probs, bias_pct);
        cand.ins[idx].dst = (uint8_t)(rng_next() & 3);
        cand.ins[idx].src = (uint8_t)(rng_next() & 3);
    } else {
        int j = (int)(rng_next() % EV_PROG_LEN);
        sinstr_t t = cand.ins[idx]; cand.ins[idx] = cand.ins[j]; cand.ins[j] = t;
    }
    return cand;
}

static int stoke_synthesize(ev_spec_fn fn, int iters, const transition_policy_t *policy, int bias_pct,
                            sprog_t *best_out, int *archive_filled) {
    sprog_t cur;
    memset(&cur, 0, sizeof(cur));
    int found = 0, best_cost = 999;
    uint8_t map_elites[EV_PROG_LEN + 1][EV_PROG_LEN + 1];
    memset(map_elites, 0, sizeof(map_elites));
    double cur_e = prog_error(&cur, fn);
    double cur_score = cur_e * 2.0 + prog_cost(&cur);
    const double beta = 1.5;

    for (int it = 0; it < iters; it++) {
        sprog_t cand = mutate_sprog_guided(&cur, policy, bias_pct);
        double e = prog_error(&cand, fn);
        int c = prog_cost(&cand);
        if (c > 0 && c <= EV_PROG_LEN) {
            uint32_t d = prog_opcode_div(&cand);
            if (d <= EV_PROG_LEN && e < 40.0) map_elites[c][d] = 1;
        }
        double score = e * 2.0 + c;
        if (e == 0.0 && c < best_cost && verify_exhaustive_sample(&cand, fn)) {
            best_cost = c; *best_out = cand; found = 1;
        }
        if (score <= cur_score || rng_u01() < exp(-beta * (score - cur_score))) {
            cur = cand; cur_score = score; cur_e = e;
        }
    }
    int filled = 0;
    for (int i = 0; i <= EV_PROG_LEN; i++)
        for (int j = 0; j <= EV_PROG_LEN; j++) filled += map_elites[i][j];
    if (archive_filled) *archive_filled = filled;
    return found;
}

/* =========================================================================
 * Open-Ended Novelty Search with 3-Scale Path Divergence (v3.0)
 * ========================================================================= */
#define MAX_NOVEL_ARCHIVE 64
#define NOVEL_KNN         7

typedef struct {
    sprog_t       prog;
    ev_behavior_t beh;
    int           ops;
    double        novelty;
} novel_entry_t;

static double knn_novelty(const ev_behavior_t *b, const novel_entry_t *arch, int n, int skip_idx) {
    if (n <= (skip_idx >= 0 ? 1 : 0)) return 100.0;
    double best[NOVEL_KNN];
    int nb = 0;
    for (int i = 0; i < n; i++) {
        if (i == skip_idx) continue;
        double d = ev_divergence(b, &arch[i].beh);
        if (nb < NOVEL_KNN) {
            best[nb++] = d;
        } else {
            int max_i = 0;
            for (int j = 1; j < nb; j++) if (best[j] > best[max_i]) max_i = j;
            if (d < best[max_i]) best[max_i] = d;
        }
    }
    double sum = 0.0;
    for (int i = 0; i < nb; i++) sum += best[i];
    return nb > 0 ? sum / (double)nb : 0.0;
}

/* Strip dead/redundant instructions that do not change semantic fingerprint */
static sprog_t strip_dead_ins(sprog_t p, uint64_t fp) {
    for (int i = EV_PROG_LEN - 1; i >= 0; i--) {
        if (p.ins[i].op == SO_NOP) continue;
        sprog_t t = p;
        t.ins[i].op = SO_NOP; t.ins[i].dst = 0; t.ins[i].src = 0;
        if (ev_analyze(&t).s3_fp == fp) p = t;
    }
    return p;
}

static int run_novelty_search(int steps, const uint64_t *known_fps, int nknown,
                              novel_entry_t *arch, int *total_unique_out,
                              const transition_policy_t *policy) {
    int n = 0, unique_seen = 0;
    for (int st = 0; st < steps; st++) {
        sprog_t cand;
        if (n == 0 || (rng_next() % 5) == 0) {
            for (int i = 0; i < EV_PROG_LEN; i++) {
                cand.ins[i].op  = (uint8_t)(rng_next() % SO_COUNT);
                cand.ins[i].dst = (uint8_t)(rng_next() & 3);
                cand.ins[i].src = (uint8_t)(rng_next() & 3);
            }
        } else {
            int pi = (int)(rng_next() % (uint64_t)n);
            cand = mutate_sprog_guided(&arch[pi].prog, policy, 25);
        }
        int ops = prog_cost(&cand);
        if (ops < 2 || ops > EV_PROG_LEN) continue;

        /* Fast semantic pre-check before full algebraic analysis */
        int64_t o0 = exec_sprog(&cand, EV_TEST_PTS[3][0], EV_TEST_PTS[3][1]);
        int64_t o1 = exec_sprog(&cand, EV_TEST_PTS[4][0], EV_TEST_PTS[4][1]);
        if (o0 == o1) continue;

        ev_behavior_t beh = ev_analyze(&cand);
        if (!(beh.s2_alg & EV_ALG_NONTRIVIAL)) continue;

        int is_known = 0;
        for (int k = 0; k < nknown; k++) {
            if (known_fps[k] && beh.s3_fp == known_fps[k]) { is_known = 1; break; }
        }
        if (is_known) continue;

        /* Check archive for exact semantic match (parsimony pressure: keep fewer ops) */
        int dup = -1;
        for (int i = 0; i < n; i++) {
            if (arch[i].beh.s3_fp == beh.s3_fp) { dup = i; break; }
        }
        if (dup >= 0) {
            if (ops < arch[dup].ops) {
                sprog_t mp = strip_dead_ins(cand, beh.s3_fp);
                int mo = prog_cost(&mp);
                if (mo >= 2) { cand = mp; ops = mo; beh = ev_analyze(&cand); }
                arch[dup].prog = cand; arch[dup].beh = beh; arch[dup].ops = ops;
            }
            continue;
        }
        unique_seen++;

        double nov = knn_novelty(&beh, arch, n, -1);
        /* Mild bonus for discovering structured algebraic/data-structure classes */
        uint32_t rich = beh.s2_alg & (EV_ALG_BIJECTIVE_8 | EV_ALG_INVOLUTIVE | EV_ALG_LOW_COLLISION |
                                      EV_ALG_BIT_SHRINK | EV_ALG_COMMUTATIVE);
        if (rich) nov += 3.5 * (double)ev_pop64(rich);

        int is_new = (n < MAX_NOVEL_ARCHIVE);
        int min_i = 0;
        if (!is_new) {
            for (int i = 1; i < n; i++) {
                if (arch[i].novelty < arch[min_i].novelty) min_i = i;
            }
            if (nov <= arch[min_i].novelty + 1.0) continue;
        }
        sprog_t mp = strip_dead_ins(cand, beh.s3_fp);
        int mo = prog_cost(&mp);
        if (mo < 2) continue;
        if (mo < ops) { cand = mp; ops = mo; beh = ev_analyze(&cand); }
        int slot = is_new ? n++ : min_i;
        arch[slot].prog = cand; arch[slot].beh = beh; arch[slot].ops = ops; arch[slot].novelty = nov;
    }
    /* Refresh final k-NN novelty scores & sort descending */
    for (int i = 0; i < n; i++) {
        arch[i].novelty = knn_novelty(&arch[i].beh, arch, n, i);
    }
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            if (arch[j].novelty > arch[i].novelty) {
                novel_entry_t tmp = arch[i]; arch[i] = arch[j]; arch[j] = tmp;
            }
        }
    }
    if (total_unique_out) *total_unique_out = unique_seen;
    return n;
}

/* =========================================================================
 * Pillar 11 (v3.0): Recursive Hierarchical Anti-Bloat Distillation (Re-Pair)
 * ========================================================================= */
#define MAX_DIST_TOKS  1024
#define MAX_DIST_RULES 32
#define DIST_BASE_SYM  256

typedef struct { int a, b, depth; } dist_rule_t;

typedef struct {
    int         orig_len;
    int         seq_len;
    int         total_len; /* seq_len + 2 * nrules */
    int         nrules;
    int         max_depth;
    int         roundtrip_ok;
    dist_rule_t rules[MAX_DIST_RULES];
} distill_res_t;

static int expand_sym(int sym, const dist_rule_t *rules, int nrules,
                      int *out, int *pos, int cap, int guard) {
    if (guard > 64 || *pos >= cap) return 0;
    if (sym < DIST_BASE_SYM) {
        out[(*pos)++] = sym;
        return 1;
    }
    int ri = sym - DIST_BASE_SYM;
    if (ri < 0 || ri >= nrules) return 0;
    return expand_sym(rules[ri].a, rules, nrules, out, pos, cap, guard + 1) &&
           expand_sym(rules[ri].b, rules, nrules, out, pos, cap, guard + 1);
}

static distill_res_t anti_bloat_distill(const int *tokens, int n) {
    distill_res_t res;
    memset(&res, 0, sizeof(res));
    if (n > MAX_DIST_TOKS) n = MAX_DIST_TOKS;
    res.orig_len = n;
    int buf[MAX_DIST_TOKS], tmp[MAX_DIST_TOKS], exp_buf[MAX_DIST_TOKS];
    memcpy(buf, tokens, (size_t)n * sizeof(int));
    int len = n;
    for (int r = 0; r < MAX_DIST_RULES; r++) {
        int best_a = -1, best_b = -1, best_cnt = 1;
        for (int i = 0; i + 1 < len; i++) {
            int a = buf[i], b = buf[i + 1], cnt = 0;
            if (a == 255 || b == 255) continue; /* never merge across program separator */
            for (int j = i; j + 1 < len; j++) {
                if (buf[j] == a && buf[j + 1] == b) { cnt++; j++; }
            }
            if (cnt > best_cnt) { best_cnt = cnt; best_a = a; best_b = b; }
        }
        if (best_cnt < 3) break;
        int w = 0, sym = DIST_BASE_SYM + res.nrules;
        for (int i = 0; i < len; i++) {
            if (i + 1 < len && buf[i] == best_a && buf[i + 1] == best_b) { tmp[w++] = sym; i++; }
            else tmp[w++] = buf[i];
        }
        memcpy(buf, tmp, (size_t)w * sizeof(int));
        len = w;
        int da = (best_a >= DIST_BASE_SYM) ? res.rules[best_a - DIST_BASE_SYM].depth : 0;
        int db = (best_b >= DIST_BASE_SYM) ? res.rules[best_b - DIST_BASE_SYM].depth : 0;
        int d = 1 + (da > db ? da : db);
        res.rules[res.nrules++] = (dist_rule_t){ best_a, best_b, d };
        if (d > res.max_depth) res.max_depth = d;
    }
    res.seq_len = len;
    res.total_len = len + res.nrules * 2;
    /* Verify lossless recursive expansion back to exact original token stream */
    int ep = 0, ok = 1;
    for (int i = 0; i < len && ok; i++) {
        if (!expand_sym(buf[i], res.rules, res.nrules, exp_buf, &ep, MAX_DIST_TOKS, 0)) ok = 0;
    }
    res.roundtrip_ok = (ok && ep == n && memcmp(exp_buf, tokens, (size_t)n * sizeof(int)) == 0);
    return res;
}

static void fmt_sym_label(int sym, char *out, size_t cap) {
    if (sym >= DIST_BASE_SYM) {
        snprintf(out, cap, "G%d", sym - DIST_BASE_SYM);
    } else {
        int op = sym / 16, dst = (sym / 4) & 3, src = sym & 3;
        if (op >= 0 && op < SO_COUNT) snprintf(out, cap, "%s r%d,r%d", EV_SO_NAMES[op], dst, src);
        else snprintf(out, cap, "s%d", sym);
    }
}

/* Load a previously saved gem from soar_gems.json for monotonic ratchet merge */
static int load_prev_gem(const char *json_text, const char *name, int *ops_out, int *cells_out,
                         char *prog_out, size_t prog_cap) {
    if (!json_text) return 0;
    char needle[96];
    snprintf(needle, sizeof(needle), "\"name\": \"%s\"", name);
    const char *p = strstr(json_text, needle);
    if (!p) return 0;
    const char *eol = strchr(p, '\n');
    size_t llen = eol ? (size_t)(eol - p) : strlen(p);
    char line[512];
    if (llen >= sizeof(line)) llen = sizeof(line) - 1;
    memcpy(line, p, llen); line[llen] = '\0';
    if (!strstr(line, "\"verified\": true")) return 0;
    const char *po = strstr(line, "\"ops\": ");
    const char *pc = strstr(line, "\"map_elites_cells\": ");
    const char *pp = strstr(line, "\"program\": \"");
    if (!po || !pc || !pp) return 0;
    *ops_out = atoi(po + 7);
    *cells_out = atoi(pc + 20);
    pp += 12;
    const char *pe = strchr(pp, '"');
    if (!pe) return 0;
    size_t plen = (size_t)(pe - pp);
    if (plen >= prog_cap) plen = prog_cap - 1;
    memcpy(prog_out, pp, plen); prog_out[plen] = '\0';
    return 1;
}

static char *read_entire_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 262144) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t nr = fread(buf, 1, (size_t)sz, f);
    buf[nr] = '\0';
    fclose(f);
    return buf;
}

static int parse_asm_sprog(const char *asm_s, sprog_t *out) {
    memset(out, 0, sizeof(*out));
    int idx = 0;
    const char *p = asm_s;
    while (*p && idx < EV_PROG_LEN) {
        while (*p == ' ' || *p == ';') p++;
        if (!*p) break;
        char op[16]; unsigned d = 0, s = 0;
        if (sscanf(p, "%15s r%u, r%u", op, &d, &s) == 3) {
            for (int k = 0; k < SO_COUNT; k++) {
                if (strcmp(op, EV_SO_NAMES[k]) == 0) {
                    out->ins[idx++] = (sinstr_t){ (uint8_t)k, (uint8_t)(d & 3), (uint8_t)(s & 3) };
                    break;
                }
            }
        }
        const char *sc = strchr(p, ';');
        if (!sc) break;
        p = sc + 1;
    }
    return idx > 0;
}

static int dynamic_matches(unsigned family, uint64_t id, const uint8_t *candidate, unsigned n,
                           const uint8_t *ref) {
    /* Cheap rejection precedes the exhaustive acceptance oracle. */
    for (unsigned i = 0; i < 12; ++i) {
        uint64_t sample = ev_mix64(id + i);
        uint8_t x = (uint8_t)sample, key = (uint8_t)(sample >> 8);
        if (family == WS_DYN_HASH) key &= 15u;
        if (ws_dynamic_eval(family, candidate, n, x, key) != ws_dynamic_eval(family, ref, n, x, key))
            return 0;
    }
    return ws_dynamic_verify(family, id, candidate, n);
}

#define DYN_TOKENS 36u
static const char dyn_symbols[] = "0123456789abcdefghijklmnopqrstuvwxyz";
typedef struct {
    uint8_t ops[WS_CODEC_MAX];
    uint8_t len, left, right;
} dyn_token_t;

static int dyn_join(dyn_token_t tokens[DYN_TOKENS], unsigned *count,
                    unsigned left, unsigned right) {
    if (*count >= DYN_TOKENS || left >= *count || right >= *count) return 0;
    unsigned a = tokens[left].len, b = tokens[right].len;
    if (a + b > WS_CODEC_MAX) return 0;
    dyn_token_t next = {.len = (uint8_t)(a + b), .left = (uint8_t)left, .right = (uint8_t)right};
    memcpy(next.ops, tokens[left].ops, a);
    memcpy(next.ops + a, tokens[right].ops, b);
    for (unsigned i = 0; i < *count; ++i)
        if (tokens[i].len == next.len && memcmp(tokens[i].ops, next.ops, next.len) == 0) return 0;
    tokens[(*count)++] = next;
    return 1;
}

static void dyn_sleep(dyn_token_t tokens[DYN_TOKENS], unsigned *count,
                      uint8_t corpus[16][WS_CODEC_MAX], const unsigned lengths[16], unsigned rows) {
    while (*count < DYN_TOKENS) {
        unsigned support[DYN_TOKENS][DYN_TOKENS] = {{0}};
        for (unsigned row = 0; row < rows; ++row) {
            uint64_t seen[DYN_TOKENS] = {0};
            unsigned prev = DYN_TOKENS;
            for (unsigned k = 0; k < lengths[row];) {
                unsigned best = corpus[row][k];
                for (unsigned i = WS_CODEC_OPS; i < *count; ++i) {
                    unsigned len = tokens[i].len;
                    if (len > tokens[best].len && k + len <= lengths[row] &&
                        memcmp(tokens[i].ops, corpus[row] + k, len) == 0) best = i;
                }
                if (prev != DYN_TOKENS && !(seen[prev] & (UINT64_C(1) << best))) {
                    ++support[prev][best];
                    seen[prev] |= UINT64_C(1) << best;
                }
                k += tokens[best].len;
                prev = best;
            }
        }
        int added = 0;
        for (unsigned score = rows; score >= 2 && !added; --score)
            for (unsigned a = 0; a < *count && !added; ++a)
                for (unsigned b = 0; b < *count && !added; ++b)
                    if (support[a][b] == score) added = dyn_join(tokens, count, a, b);
        if (!added) break;
    }
}

/* Distinct output labels for the four codec primitives. */
static const unsigned dyn_labels[WS_CODEC_OPS] = {SO_XOR, SO_ADD, SO_SUB, SO_SHL1};

static unsigned dyn_context(const uint8_t *ops, unsigned n) {
    return n == 0 ? 0 : 1u + 16u * dyn_labels[ops[n - 1]] + 1u;
}

static unsigned dyn_propose(const transition_policy_t *policy, const uint8_t *ops, unsigned n) {
    if (rng_next() % 4u != 0) return (unsigned)(rng_next() % WS_CODEC_OPS);
    const float *row = policy->rows[dyn_context(ops, n)];
    double mass = 0;
    for (unsigned i = 0; i < WS_CODEC_OPS; ++i) mass += row[dyn_labels[i]];
    if (!(mass > 0.0)) return (unsigned)(rng_next() % WS_CODEC_OPS);
    double pick = rng_u01() * mass;
    for (unsigned i = 0; i + 1 < WS_CODEC_OPS; ++i) {
        pick -= row[dyn_labels[i]];
        if (pick < 0) return i;
    }
    return WS_CODEC_OPS - 1;
}

#define DYN_NICHES 16u

typedef struct {
    uint64_t id;
    uint8_t ops[WS_CODEC_MAX];
    unsigned len, solves, divergence;
    aeon_path_t path;
} dyn_elite_t;

static unsigned dynamic_niche(unsigned family, const aeon_path_t *path, const hdc_vec_t anchors[DYN_NICHES]) {
    hdc_vec_t behavior;
    aeon_descriptor(family, path, &behavior);
    return (unsigned)hdc_query_nearest(&behavior, anchors, DYN_NICHES, NULL);
}

static unsigned legacy_dynamic_niche(unsigned family, const uint8_t *ref, unsigned len,
                              const hdc_vec_t anchors[DYN_NICHES]) {
    hdc_vec_t samples[9], behavior;
    for (unsigned i = 0; i < 9; ++i) {
        uint64_t point = ev_mix64(i);
        uint8_t key = (uint8_t)(point >> 8);
        if (family == WS_DYN_HASH) key &= 15u;
        uint16_t out = ws_dynamic_eval(family, ref, len, (uint8_t)point, key);
        hdc_random(&samples[i], ((uint64_t)family << 32) | ((uint64_t)i << 16) | out);
    }
    hdc_bundle(samples, 9, &behavior);
    return (unsigned)hdc_query_nearest(&behavior, anchors, DYN_NICHES, NULL);
}

static int dyn_page_expand(hdcmem_macro_cache_t *cache, const char *path, uint32_t id,
                           uint8_t out[WS_CODEC_MAX], unsigned cap) {
    uint32_t stack[WS_CODEC_MAX];
    unsigned pending = 1, n = 0;
    stack[0] = id + HDCMEM_MACRO_PRIMITIVES;
    while (pending) {
        uint32_t ref = stack[--pending];
        if (ref < HDCMEM_MACRO_PRIMITIVES) out[n++] = (uint8_t)ref;
        else {
            hdcmem_macro_t node;
            /* Each pending edge needs at least one output instruction. */
            if (n + pending + 2 > cap || hdcmem_macro_page(cache, path,
                ref - HDCMEM_MACRO_PRIMITIVES, &node) != 0) return 0;
            stack[pending++] = node.right;
            stack[pending++] = node.left;
        }
    }
    return (int)n;
}

static int dyn_persist(const char *path, const dyn_token_t tokens[DYN_TOKENS],
                       uint32_t refs[DYN_TOKENS], unsigned first, unsigned count,
                       uint32_t *pages) {
    for (unsigned i = first; i < count; ++i) {
        hdcmem_macro_t node = {refs[tokens[i].left], refs[tokens[i].right]};
        uint32_t id;
        if (hdcmem_macro_intern(path, node, &id) != 0) return -1;
        refs[i] = id + HDCMEM_MACRO_PRIMITIVES;
        if (id > *pages) *pages = id;
    }
    return 0;
}

/* One writer per cycle. An HDC FlashDB record is committed before the
 * in-memory transfer is visible; failures abort the epoch without a report. */
static int civitas_trade(ev_civitas_t *ledger, hdcmem_db_t *board, uint64_t seed, uint64_t task,
                         const char *kind, unsigned from, unsigned to, uint32_t credits) {
    ev_civitas_t next = *ledger;
    if (!ev_civitas_move(&next, from, to, credits)) return 0;
    if (board) {
        char record[HDCMEM_MAX_TEXT];
        int len = snprintf(record, sizeof(record), "CIVITAS1 epoch %016" PRIx64 " task %016" PRIx64
                           " transfer %u %s from %u to %u credits %u",
                           seed, task, next.transfers, kind, from, to, credits);
        if (len < 0 || (size_t)len >= sizeof(record) || hdcmem_remember(board, MEM_GUILD_LEDGER, record, NULL) != 0)
            return 0;
    }
    *ledger = next;
    return 1;
}

enum { AEON_GROWTH = 8, AEON_RECORD_BYTES = 24 };
static int aeon_load_chain(const char *text, aeon_stage_t *spec, aeon_stage_t *candidate,
                           uint64_t *ids, unsigned *depth) {
    size_t bytes = strlen(text);
    if (bytes % AEON_RECORD_BYTES || bytes > AEON_MAX_STAGES * AEON_RECORD_BYTES) return 0;
    *depth = (unsigned)(bytes / AEON_RECORD_BYTES);
    for (unsigned i = 0; i < *depth; ++i, text += AEON_RECORD_BYTES) {
        uint64_t id = 0;
        for (unsigned j = 0; j < 16; ++j) {
            char ch = text[j];
            if (ch >= '0' && ch <= '9') id = (id << 4) | (unsigned)(ch - '0');
            else if (ch >= 'a' && ch <= 'f') id = (id << 4) | (unsigned)(10 + ch - 'a');
            else return 0;
        }
        for (unsigned j = 0; j < i; ++j) if (ids[j] == id) return 0;
        ids[i] = id;
        spec[i].len = ws_codec_generate(id, spec[i].ops);
        if (text[16] != (char)('0' + spec[i].len)) return 0;
        candidate[i].len = spec[i].len;
        for (unsigned j = 0; j < WS_CODEC_MAX; ++j) {
            char ch = text[17 + j];
            if (j >= spec[i].len) { if (ch != '.') return 0; }
            else {
                if (ch < '0' || ch >= '0' + (int)WS_CODEC_OPS) return 0;
                candidate[i].ops[j] = (uint8_t)(ch - '0');
            }
        }
    }
    return !*depth || aeon_grade(spec, candidate, *depth);
}

static int dynamic_curriculum_run(uint64_t seed, const char *library, const char *macro_db, hdcmem_db_t *board, int aeon, const char *chain) {
    ev_civitas_t ledger;
    ev_civitas_init(&ledger);
    if (!civitas_trade(&ledger, board, seed, 0, "miner-budget", EV_GOVERNORS, EV_MINERS, 128) ||
        !civitas_trade(&ledger, board, seed, 0, "proposer-budget", EV_GOVERNORS, EV_PROPOSERS, 512)) return 2;
    hdcmem_macro_cache_t cache = {0};
    uint32_t refs[DYN_TOKENS] = {0}, pages = 0;
    unsigned paged_proposals = 0;
    uint32_t highest_macro_page = 0;
    if (macro_db && hdcmem_macro_count(macro_db, &pages) != 0) return 2;
    dyn_token_t tokens[DYN_TOKENS] = {0};
    unsigned count = WS_CODEC_OPS, retained = 0, rows = 0;
    unsigned lengths[16] = {0};
    aeon_stage_t chained_spec[AEON_MAX_STAGES], chained_candidate[AEON_MAX_STAGES];
    unsigned depth = 0, max_divergence = 0;
    uint64_t chain_ids[AEON_MAX_STAGES];
    if (!aeon_load_chain(chain, chained_spec, chained_candidate, chain_ids, &depth)) return 2;
    const unsigned inherited_depth = depth;
    unsigned verified_depth = depth;
    dyn_elite_t elites[WS_DYN_FAMILIES][DYN_NICHES] = {{{0}}};
    hdc_vec_t anchors[DYN_NICHES];
    for (unsigned i = 0; i < DYN_NICHES; ++i) hdc_random(&anchors[i], ev_mix64(i + 8192u));
    seal_net_t net;
    transition_policy_t policy;
    seal_init(&net, seed ^ UINT64_C(0x44594e43));
    transition_policy_init(&policy, &net);
    uint8_t corpus[16][WS_CODEC_MAX];
    for (unsigned i = 0; i < WS_CODEC_OPS; ++i) {
        refs[i] = i;
        tokens[i].ops[0] = (uint8_t)i;
        tokens[i].len = 1;
    }
    size_t encoded = strlen(library);
    if (encoded % 2 || encoded > 2 * (DYN_TOKENS - WS_CODEC_OPS)) return 2;
    for (size_t i = 0; i < encoded; i += 2) {
        const char *a = strchr(dyn_symbols, library[i]);
        const char *b = strchr(dyn_symbols, library[i + 1]);
        if (!a || !b || !dyn_join(tokens, &count, (unsigned)(a - dyn_symbols),
                                 (unsigned)(b - dyn_symbols))) return 2;
    }
    if (macro_db && dyn_persist(macro_db, tokens, refs, WS_CODEC_OPS, count, &pages) != 0) return 2;
    printf("{\"format\":\"ViNext-Dynamic-Curriculum\",\"version\":%u,\"trials\":%u,"
           "\"budget\":%u,\"discoveries\":[", EV_DYNAMIC_VERSION, EV_DYNAMIC_TRIALS,
           EV_DYNAMIC_BUDGET);
    for (unsigned t = 0; t < 64; ++t) {
        unsigned family = t % WS_DYN_FAMILIES;
        uint64_t id = ev_mix64(seed + t);
        const dyn_elite_t *host = &elites[family][id % DYN_NICHES];
        if (host->len) id = ev_mix64(id ^ host->id);
        uint8_t ref[WS_CODEC_MAX], solution[WS_CODEC_MAX];
        unsigned len = ws_codec_generate(id, ref), solved = 0;
        aeon_path_t task_path;
        aeon_path(family, ref, len, &task_path);
        unsigned niche = aeon ? dynamic_niche(family, &task_path, anchors) : legacy_dynamic_niche(family, ref, len, anchors);
        dyn_elite_t *elite = &elites[family][niche];
        unsigned reuse = 0;
        const uint32_t search_cost = (EV_DYNAMIC_TRIALS * EV_DYNAMIC_BUDGET + 63u) / 64u;
        if (!civitas_trade(&ledger, board, seed, id, "mine", EV_MINERS, EV_GOVERNORS, 1) ||
            !civitas_trade(&ledger, board, seed, id, "task-definition", EV_PROPOSERS, EV_MINERS, 2) ||
            !civitas_trade(&ledger, board, seed, id, "post-bounty", EV_PROPOSERS, EV_ESCROW, 4) ||
            !civitas_trade(&ledger, board, seed, id, "solver-budget", EV_GOVERNORS, EV_SOLVERS, search_cost + 5) ||
            !civitas_trade(&ledger, board, seed, id, "proposal-compute", EV_SOLVERS, EV_GOVERNORS, search_cost)) return 2;
        ++ledger.bounties;
        for (unsigned trial = 0; trial < EV_DYNAMIC_TRIALS; ++trial) {
            int found = 0;
            rng_state = ev_mix64(id ^ ((uint64_t)(trial + 1u) << 32)) | 1u;
            for (unsigned step = 0; step < EV_DYNAMIC_BUDGET; ++step) {
                uint8_t candidate[WS_CODEC_MAX];
                for (unsigned j = 0; j < len;) {
                    if (pages && len - j >= 2 && rng_next() % 4u == 0) {
                        uint8_t expansion[WS_CODEC_MAX];
                        uint32_t selected = 1u + (uint32_t)(rng_next() % pages);
                        int expanded = dyn_page_expand(&cache, macro_db, selected, expansion, len - j);
                        if (expanded) {
                            memcpy(candidate + j, expansion, (size_t)expanded);
                            j += (unsigned)expanded;
                            ++paged_proposals;
                            ++reuse;
                            if (selected > highest_macro_page) highest_macro_page = selected;
                            continue;
                        }
                    }
                    unsigned token = dyn_propose(&policy, candidate, j);
                    if (count > WS_CODEC_OPS && rng_next() % 4u == 0) {
                        unsigned macro = WS_CODEC_OPS + (unsigned)(rng_next() % (count - WS_CODEC_OPS));
                        if (tokens[macro].len <= len - j) { token = macro; ++reuse; }
                    }
                    memcpy(candidate + j, tokens[token].ops, tokens[token].len);
                    j += tokens[token].len;
                }
                if (elite->len == len && rng_next() % 8u == 0) {
                    memcpy(candidate, elite->ops, len);
                    unsigned pos = (unsigned)(rng_next() % len);
                    candidate[pos] = (uint8_t)dyn_propose(&policy, candidate, pos);
                }
                if (dynamic_matches(family, id, candidate, len, ref)) {
                    if (!found) memcpy(solution, candidate, len);
                    found = 1;
                }
            }
            solved += (unsigned)found;
        }
        if (reuse) {
            uint32_t royalty = reuse >= 1024u ? 4u : 1u + reuse / 256u;
            if (!civitas_trade(&ledger, board, seed, id, "macro-royalty", EV_SOLVERS, EV_TOOLSMITHS, royalty)) return 2;
            ledger.royalties += royalty;
        }
        int accepted = ev_dynamic_zpd(solved);
        if (accepted) {
            if (!civitas_trade(&ledger, board, seed, id, "judge-budget", EV_GOVERNORS, EV_JUDGES, 1)) return 2;
            if (!ws_dynamic_verify(family, id, solution, len) || (aeon && !aeon_audit(family, id, solution, len))) {
                /* A failing audit is misconduct, not merely a search miss. */
                if (!civitas_trade(&ledger, board, seed, id, "oracle-penalty", EV_SOLVERS, EV_GOVERNORS, 1)) return 2;
                ++ledger.penalties;
                accepted = 0;
            }
        }
        if (!civitas_trade(&ledger, board, seed, id, accepted ? "award-bounty" : "refund-bounty",
                           EV_ESCROW, accepted ? EV_SOLVERS : EV_PROPOSERS, 4)) return 2;
        if (accepted) {
            ++ledger.accepted;
            printf("%s{\"id\":\"%016" PRIx64 "\",\"family\":%u,\"niche\":%u,\"solved\":%u,\"ops\":\"",
                   retained++ ? "," : "", id, family, niche, solved);
            for (unsigned k = 0; k < len; ++k) printf("%u", (unsigned)solution[k]);
            fputs("\"}", stdout);
            aeon_path_t candidate_path;
            aeon_path(family, solution, len, &candidate_path);
            unsigned divergence = 0, peers = 0;
            for (unsigned cell = 0; cell < DYN_NICHES; ++cell) {
                if (cell == niche || !elites[family][cell].len) continue;
                divergence += aeon_divergence(&elites[family][cell].path, &candidate_path);
                ++peers;
            }
            if (peers) divergence /= peers;
            if (divergence > max_divergence) max_divergence = divergence;
            if (!elite->len || len < elite->len || (len == elite->len &&
                (solved < elite->solves || (aeon && solved == elite->solves && divergence > elite->divergence)))) {
                elite->id = id;
                elite->len = len;
                elite->solves = solved;
                elite->path = candidate_path;
                elite->divergence = divergence;
                memcpy(elite->ops, solution, len);
            }
            int distinct = 1;
            for (unsigned i = 0; i < depth; ++i) if (chain_ids[i] == id) distinct = 0;
            if (aeon && distinct && family == WS_DYN_CODEC && depth < AEON_MAX_STAGES &&
                depth - inherited_depth < AEON_GROWTH) {
                chain_ids[depth] = id;
                chained_spec[depth].len = chained_candidate[depth].len = len;
                memcpy(chained_spec[depth].ops, ref, len);
                memcpy(chained_candidate[depth].ops, solution, len);
                ++depth;
            }
            memcpy(corpus[rows], solution, len);
            lengths[rows++] = len;
        }
        if ((t + 1u) % 16u == 0) {
            if (depth > verified_depth) {
                if (!aeon_grade(chained_spec, chained_candidate, depth)) return 2;
                verified_depth = depth;
            }
            unsigned first = count;
            unsigned funded = rows >= 8 ? EV_TOOLSMITHS : EV_PROPOSERS;
            if (!civitas_trade(&ledger, board, seed, 0, "reallocate", EV_GOVERNORS, funded, 8)) return 2;
            ++ledger.reallocations;
            dyn_sleep(tokens, &count, corpus, lengths, rows);
            if (macro_db && dyn_persist(macro_db, tokens, refs, first, count, &pages) != 0) return 2;
            if (count > first && !civitas_trade(&ledger, board, seed, 0, "macro-consolidation", EV_GOVERNORS,
                                                EV_TOOLSMITHS, count - first)) return 2;
            seal_sample_t lessons[16 * WS_CODEC_MAX];
            size_t lesson_count = 0;
            for (unsigned row = 0; row < rows; ++row) for (unsigned k = 0; k < lengths[row]; ++k) {
                seal_sample_t *lesson = &lessons[lesson_count++];
                transition_features(dyn_context(corpus[row], k), lesson->x);
                lesson->target = (int)dyn_labels[corpus[row][k]];
                lesson->weight = 1.0f;
            }
            if (lesson_count) {
                seal_edit_report_t report;
                if (seal_apply_self_edit(&net, lessons, lesson_count, 18, 4, 0.08f, 0.06f, &report) == 0)
                    transition_policy_init(&policy, &net);
            }
            rows = 0;
        }
    }
    printf("],\"macro_count\":%u,\"macro_encoding\":\"", count - WS_CODEC_OPS);
    for (unsigned i = WS_CODEC_OPS; i < count; ++i)
        printf("%c%c", dyn_symbols[tokens[i].left], dyn_symbols[tokens[i].right]);
    printf("\",\"macro_pages\":%u,\"paged_proposals\":%u,\"highest_macro_page\":%u,"
           "\"civitas\":{\"version\":%u,\"credits\":%u,\"transfers\":%u,\"bounties\":%u,"
           "\"accepted\":%u,\"royalties\":%u,\"penalties\":%u,\"reallocations\":%u,\"balances\":[",
           pages, paged_proposals, highest_macro_page, EV_CIVITAS_VERSION, EV_CIVITAS_CREDITS,
           ledger.transfers, ledger.bounties, ledger.accepted, ledger.royalties, ledger.penalties, ledger.reallocations);
    for (unsigned i = 0; i < EV_GUILD_ACCOUNTS; ++i) printf("%s%u", i ? "," : "", ledger.balance[i]);
    printf("]},\"archive\":{\"mspd_max\":%u,\"composed_depth\":%u,\"inherited_depth\":%u,\"chain\":\"",
           max_divergence, verified_depth, inherited_depth);
    for (unsigned i = 0; i < verified_depth; ++i) {
        const aeon_stage_t *stage = &chained_candidate[i];
        printf("%016" PRIx64 "%u", chain_ids[i], stage->len);
        for (unsigned j = 0; j < WS_CODEC_MAX; ++j)
            putchar(j < stage->len ? '0' + stage->ops[j] : '.');
    }
    puts("\"}}");
    return ferror(stdout) ? 1 : 0;
}

static int dynamic_curriculum(uint64_t seed, const char *library, const char *macro_db, const char *blackboard, int aeon, const char *chain) {
    if (!blackboard) return dynamic_curriculum_run(seed, library, macro_db, NULL, aeon, chain);
    /* Fail rather than append a second epoch to a stale or partial board. */
    FILE *fresh = fopen(blackboard, "wbx");
    if (!fresh || fclose(fresh) != 0) return 2;
    hdcmem_db_t board;
    if (hdcmem_open(&board, blackboard) != 0) return 2;
    int rc = dynamic_curriculum_run(seed, library, macro_db, &board, aeon, chain);
    hdcmem_close(&board);
    return rc;
}

/* Bounded graph synthesis grammar: bit-parallel synchronous frontier
 * rounds with a cyclic row order. The scalar oracle enumerates walks. */
static unsigned omni_walk_oracle(unsigned edges, unsigned n, unsigned root, unsigned hops) {
    unsigned seen = 1u << root;
    for (unsigned depth = 1, paths = n; depth <= hops; ++depth, paths *= n) {
        for (unsigned code = 0; code < paths; ++code) {
            unsigned walk = code, vertex = root;
            int valid = 1;
            for (unsigned k = 0; k < depth; ++k) {
                unsigned next = walk % n;
                walk /= n;
                if (!(edges & (1u << (vertex * n + next)))) { valid = 0; break; }
                vertex = next;
            }
            if (valid) seen |= 1u << vertex;
        }
    }
    return seen;
}

static unsigned omni_frontier(unsigned edges, unsigned n, unsigned root,
                              unsigned rounds, unsigned rotation) {
    unsigned mask = (1u << n) - 1u, seen = 1u << root, wave = seen;
    for (unsigned i = 0; i < rounds && wave; ++i) {
        unsigned next = 0;
        for (unsigned k = 0; k < n; ++k) {
            unsigned v = (k + rotation) % n;
            if (wave & (1u << v)) next |= (edges >> (v * n)) & mask;
        }
        wave = next & ~seen;
        seen |= wave;
    }
    return seen;
}

static unsigned omni_flip_edges(unsigned edges, unsigned n) {
    unsigned flipped = 0;
    for (unsigned i = 0; i < n * n; ++i)
        flipped |= ((edges >> i) & 1u) << (n * n - 1u - i);
    return flipped;
}

static int omni_graph_verify(unsigned n, unsigned root, unsigned hops,
                             unsigned rounds, unsigned rotation) {
    unsigned total = 1u << (n * n);
    for (unsigned edges = 0; edges < total; ++edges) {
        unsigned got = omni_frontier(edges, n, root, rounds, rotation);
        if (got != omni_walk_oracle(edges, n, root, hops)) return 0;
        unsigned renamed = omni_frontier(omni_flip_edges(edges, n), n, n - 1u - root, rounds, rotation);
        for (unsigned j = 0; j < n; ++j)
            if (((got >> j) & 1u) != ((renamed >> (n - 1u - j)) & 1u)) return 0;
    }
    return 1;
}

static int omni_graph_forge(uint64_t seed) {
    unsigned n = 2u + (unsigned)(ev_mix64(seed) % (EV_OMNI_GRAPH_VERTICES - 1u));
    unsigned root = (unsigned)(ev_mix64(seed + 1u) % n);
    unsigned hops = 1u + (unsigned)(ev_mix64(seed + 2u) % (n - 1u));
    unsigned total = 1u << (n * n), rounds = 0, rotation = 0;
    int found = 0;
    /* Synthesize the smallest round bound that survives the oracle. The
     * seed independently chooses the task and the proposal tie-break. */
    for (unsigned r = 0; r <= n && !found; ++r) {
        for (unsigned k = 0; k < n && !found; ++k) {
            unsigned order = (k + (unsigned)(ev_mix64(seed + 3u) % n)) % n;
            int passed = 1;
            for (unsigned j = 0; j < 32; ++j) {
                unsigned edges = (unsigned)ev_mix64(seed + j) & (total - 1u);
                if (omni_frontier(edges, n, root, r, order) != omni_walk_oracle(edges, n, root, hops)) {
                    passed = 0;
                    break;
                }
            }
            if (passed && omni_graph_verify(n, root, hops, r, order)) {
                rounds = r;
                rotation = order;
                found = 1;
            }
        }
    }
    if (!found) return 1;
    printf("{\"format\":\"ViNext-Omni-Graph\",\"version\":%u,\"vertices\":%u,"
           "\"root\":%u,\"hops\":%u,\"rounds\":%u,\"rotation\":%u,\"graphs_checked\":%u}\n",
           EV_OMNI_GRAPH_VERSION, n, root, hops, rounds, rotation, total);
    return ferror(stdout) ? 1 : 0;
}

/* Decoder synthesis grammar: independently selectable scalar guards.
 * Each candidate consumes precisely one prefix, allowing caller-side framing. */
static int omni_utf8_decode(const uint8_t *p, unsigned len, unsigned guards, uint32_t *scalar) {
    if (!len) return 0;
    unsigned b = p[0], n;
    uint32_t value;
    if (b < 0x80u) { n = 1; value = b; }
    else if (b >= 0xc0u && b <= 0xdfu) { n = 2; value = b & 31u; }
    else if (b >= 0xe0u && b <= 0xefu) { n = 3; value = b & 15u; }
    else if (b >= 0xf0u && b <= 0xf7u) { n = 4; value = b & 7u; }
    else return 0;
    if (n > len) return 0;
    for (unsigned i = 1; i < n; ++i) {
        if ((p[i] & 0xc0u) != 0x80u) return 0;
        value = (value << 6) | (p[i] & 63u);
    }
    static const uint32_t minimum[] = {0, 0, 0x80, 0x800, 0x10000};
    if (((guards & 1u) && value < minimum[n]) ||
        ((guards & 2u) && value >= 0xd800u && value <= 0xdfffu) ||
        ((guards & 4u) && value > 0x10ffffu)) return 0;
    *scalar = value;
    return (int)n;
}

static unsigned omni_utf8_encode(uint32_t value, uint8_t p[4]) {
    if (value > 0x10ffffu || (value >= 0xd800u && value <= 0xdfffu)) return 0;
    unsigned n = value < 0x80u ? 1u : value < 0x800u ? 2u : value < 0x10000u ? 3u : 4u;
    if (n == 1) { p[0] = (uint8_t)value; return 1; }
    for (unsigned i = n; i-- > 1;) { p[i] = (uint8_t)(0x80u | (value & 63u)); value >>= 6; }
    static const uint8_t prefix[] = {0, 0, 0xc0, 0xe0, 0xf0};
    p[0] = (uint8_t)(prefix[n] | value);
    return n;
}

/* Independent RFC 3629 byte-range oracle for structurally shaped prefixes. */
static int omni_utf8_allowed(unsigned b, unsigned second) {
    if (b < 0x80u) return 1;
    if (b < 0xc2u || b > 0xf4u) return 0;
    if (b == 0xe0u && second < 0xa0u) return 0;
    if (b == 0xedu && second > 0x9fu) return 0;
    if (b == 0xf0u && second < 0x90u) return 0;
    if (b == 0xf4u && second > 0x8fu) return 0;
    return 1;
}

static int omni_utf8_verify(unsigned guards, unsigned *prefixes) {
    *prefixes = 0;
    for (unsigned b = 0; b < 256; ++b) {
        unsigned n = b < 0x80u ? 1u : b >= 0xc0u && b < 0xe0u ? 2u :
            b >= 0xe0u && b < 0xf0u ? 3u : b >= 0xf0u && b < 0xf8u ? 4u : 0u;
        unsigned variants = n == 0 ? 1u : 1u << (6u * (n - 1u));
        for (unsigned bits = 0; bits < variants; ++bits) {
            uint8_t p[5] = {(uint8_t)b, 0, 0, 0, 0x41};
            for (unsigned i = 1; i < n; ++i) p[i] = (uint8_t)(0x80u | ((bits >> (6u * (n - 1u - i))) & 63u));
            uint32_t scalar = 0;
            int got = omni_utf8_decode(p, n ? n : 1u, guards, &scalar);
            int allowed = n != 0 && omni_utf8_allowed(b, p[1]);
            ++*prefixes;
            if (got != (allowed ? (int)n : 0)) return 0;
            if (allowed) {
                uint8_t encoded[4];
                if (omni_utf8_encode(scalar, encoded) != n || memcmp(p, encoded, n) != 0) return 0;
                p[n] = 0x41u;
                uint32_t appended;
                if (omni_utf8_decode(p, n + 1u, guards, &appended) != got || appended != scalar ||
                    omni_utf8_decode(p + n, 1, guards, &appended) != 1 || appended != 0x41u) return 0;
                if (omni_utf8_decode(p, n - 1u, guards, &appended) != 0) return 0;
                for (unsigned j = 1; j < n; ++j) {
                    uint8_t saved = p[j];
                    p[j] = 0x41u;
                    if (omni_utf8_decode(p, n, guards, &appended) != 0) return 0;
                    p[j] = saved;
                }
            }
        }
    }
    return 1;
}

static int omni_utf8_forge(uint64_t seed) {
    unsigned checked;
    unsigned start = (unsigned)ev_mix64(seed) & 7u;
    for (unsigned k = 0; k < 8; ++k) {
        unsigned guards = (start + k) & 7u;
        if (!omni_utf8_verify(guards, &checked)) continue;
        printf("{\"format\":\"ViNext-Omni-UTF8\",\"version\":1,\"guards\":%u,"
               "\"prefixes_checked\":%u}\n", guards, checked);
        return ferror(stdout) ? 1 : 0;
    }
    return 1;
}

/* A bounded two-field telemetry record: a byte-range ID in a 16-bit wire
 * slot and a byte-valued measurement. Seeded ABI specifies endian and order. */
static int omni_protocol_emit(unsigned variant, unsigned tag, unsigned id, unsigned value,
                              uint8_t wire[4], char json[48]) {
    unsigned little = variant & 1u;
    wire[0] = (uint8_t)tag;
    wire[1] = little ? (uint8_t)id : 0;
    wire[2] = little ? 0 : (uint8_t)id;
    wire[3] = (uint8_t)value;
    return (variant & 2u) ? snprintf(json, 48, "{\"value\":%u,\"id\":%u}", value, id) :
                           snprintf(json, 48, "{\"id\":%u,\"value\":%u}", id, value);
}

static int omni_protocol_verify(unsigned variant, unsigned spec, unsigned tag) {
    for (unsigned id = 0; id < 256; ++id) for (unsigned value = 0; value < 256; ++value) {
        uint8_t wire[4], canonical[4];
        char json[48], canonical_json[48];
        int len = omni_protocol_emit(variant, tag, id, value, wire, json);
        unsigned decoded = spec & 1u ? (unsigned)wire[1] + 256u * wire[2] :
                                        (unsigned)wire[2] + 256u * wire[1];
        if (len <= 0 || len >= 48 || wire[0] != tag || decoded != id || wire[3] != value) return 0;
        unsigned a, b;
        int consumed = 0;
        const char *pattern = spec & 2u ? "{\"value\":%u,\"id\":%u}%n" : "{\"id\":%u,\"value\":%u}%n";
        if (sscanf(json, pattern, &a, &b, &consumed) != 2 || consumed != len) return 0;
        unsigned parsed_id = spec & 2u ? b : a, parsed_value = spec & 2u ? a : b;
        if (parsed_id != decoded || parsed_value != wire[3]) return 0;
        if (omni_protocol_emit(variant, wire[0], parsed_id, parsed_value, canonical, canonical_json) != len ||
            memcmp(wire, canonical, sizeof(wire)) != 0 || strcmp(json, canonical_json) != 0) return 0;
    }
    return 1;
}

static int omni_protocol_forge(uint64_t seed) {
    uint64_t spec_id = ev_mix64(seed);
    unsigned spec = (unsigned)spec_id & 3u, tag = (unsigned)(spec_id >> 8) & 255u;
    for (unsigned variant = 0; variant < 4; ++variant) {
        if (!omni_protocol_verify(variant, spec, tag)) continue;
        printf("{\"format\":\"ViNext-Omni-Protocol\",\"version\":1,\"variant\":%u,"
               "\"tag\":%u,\"records_checked\":65536}\n", variant, tag);
        return ferror(stdout) ? 1 : 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    const char *out_path = NULL;
    const char *out_disc = NULL;
    const char *compiler = "build/genesis_compiler";
    const char *ref_compiler = "build/genesis_stage0";
    const char *regress_dir = "tests/regressions";
    const char *fuzz_report = NULL;
    const char *hdc_db_path = NULL;
    int dynamic = 0, omni_graph = 0, omni_utf8 = 0, omni_protocol = 0;
    int aeon = 0;
    const char *aeon_chain = "";
    const char *dynamic_library = "", *macro_db = NULL, *blackboard = NULL;
    int json_mode = 0, fuzz_cases = 0, fuzz_standalone = 0, fuzz_only = 0;
    int iters = 60000, novelty_steps = 20000;
    int egraph_rounds = 20, distill_archive_limit = 32;
    uint64_t seed = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dynamic-curriculum") == 0) dynamic = 1;
        else if (strcmp(argv[i], "--omni-utf8") == 0) omni_utf8 = 1;
        else if (strcmp(argv[i], "--omni-protocol") == 0) omni_protocol = 1;
        else if (strcmp(argv[i], "--omni-graph") == 0) omni_graph = 1;
        else if (strcmp(argv[i], "--aeon") == 0) aeon = 1;
        else if (strcmp(argv[i], "--aeon-chain") == 0 && i + 1 < argc) aeon_chain = argv[++i];
        else if (strcmp(argv[i], "--civitas-board") == 0 && i + 1 < argc) blackboard = argv[++i];
        else if (strcmp(argv[i], "--macro-db") == 0 && i + 1 < argc) macro_db = argv[++i];
        else if (strcmp(argv[i], "--dynamic-library") == 0 && i + 1 < argc) dynamic_library = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (strcmp(argv[i], "--out-discovery") == 0 && i + 1 < argc) out_disc = argv[++i];
        else if (strcmp(argv[i], "--hdc-db") == 0 && i + 1 < argc) hdc_db_path = argv[++i];
        else if (strcmp(argv[i], "--json") == 0) json_mode = 1;
        else if (strcmp(argv[i], "--fast") == 0) { iters = 25000; novelty_steps = 6000; }
        else if (strcmp(argv[i], "--worker-role") == 0) {
            if (++i >= argc) return 2;
            if (strcmp(argv[i], "fast") == 0) { egraph_rounds = 4; distill_archive_limit = 0; }
            else if (strcmp(argv[i], "deep") == 0) { egraph_rounds = 40; distill_archive_limit = 64; }
            else if (strcmp(argv[i], "balanced") == 0) { egraph_rounds = 20; distill_archive_limit = 32; }
            else return 2;
        }
        else if (strcmp(argv[i], "--iters") == 0 && i + 1 < argc) iters = atoi(argv[++i]);
        else if (strcmp(argv[i], "--novelty") == 0 && i + 1 < argc) novelty_steps = atoi(argv[++i]);
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = strtoull(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--fuzz") == 0 && i + 1 < argc) fuzz_cases = atoi(argv[++i]);
        else if (strcmp(argv[i], "--standalone") == 0 && i + 1 < argc) fuzz_standalone = atoi(argv[++i]);
        else if (strcmp(argv[i], "--fuzz-only") == 0) fuzz_only = 1;
        else if (strcmp(argv[i], "--compiler") == 0 && i + 1 < argc) compiler = argv[++i];
        else if (strcmp(argv[i], "--ref-compiler") == 0 && i + 1 < argc) ref_compiler = argv[++i];
        else if (strcmp(argv[i], "--regress-dir") == 0 && i + 1 < argc) regress_dir = argv[++i];
        else if (strcmp(argv[i], "--fuzz-report") == 0 && i + 1 < argc) fuzz_report = argv[++i];
    }

    if (omni_graph + omni_utf8 + omni_protocol + dynamic > 1) return 2;
    if (omni_utf8) return omni_utf8_forge(seed);
    if (omni_protocol) return omni_protocol_forge(seed);
    if (omni_graph) return omni_graph_forge(seed);
    if (*aeon_chain && (!dynamic || !aeon)) return 2;
    if (dynamic) return dynamic_curriculum(seed, dynamic_library, macro_db, blackboard, aeon, aeon_chain);

    int fuzz_rc = 0;
    if (fuzz_cases > 0 || fuzz_standalone > 0) {
        if (fuzz_standalone == 0 && fuzz_cases > 0) fuzz_standalone = 50;
        fuzz_stats_t fst;
        uint64_t fseed = seed ? seed : 20261217ULL;
        fuzz_rc = diff_fuzz_run(compiler, ref_compiler, fuzz_cases, fuzz_standalone,
                                fseed, regress_dir, &fst);
        if (fuzz_report) diff_fuzz_write_json(&fst, fuzz_report);
        if (!json_mode) {
            printf("[fuzz] 3-way differential fuzzing %s: %d/%d cases (%d batched + %d standalone ELF64) in %.1f ms "
                   "[EN=%d VI=%d JA=%d KO=%d | elf_diff=%d s0_diff=%d s2_diff=%d cc_err=%d]\n",
                   fuzz_rc == 0 ? "PASS" : "FAIL",
                   fst.passed_cases, fst.total_cases, fst.batched_programs, fst.standalone_programs,
                   fst.elapsed_ms, fst.lang_counts[0], fst.lang_counts[1], fst.lang_counts[2], fst.lang_counts[3],
                   fst.elf_mismatches, fst.stage0_mismatches, fst.stage2_mismatches, fst.compile_errors);
            if (fst.first_repro[0]) printf("[fuzz] saved reproducer: %s\n", fst.first_repro);
        }
        if (fuzz_only) return fuzz_rc;
    }

    rng_state = 0x9e3779b97f4a7c15ULL ^ (seed * 0xbf58476d1ce4e5b9ULL);

    /* 1. Larger Versioned E-Graph equality saturation (8 expressions, 20 rounds) */
    egraph_t *eg = (egraph_t *)malloc(sizeof(egraph_t));
    if (!eg) return 1;
    eg_init(eg);
    int vx = eg_add_var(eg, 0), vy = eg_add_var(eg, 1);
    int ex[8];
    const char *ex_src[8] = {
        "(v0 * 2) / 2", "v0 * 8", "(v0 + v1) - v1", "(v0 + 0) ^ v0",
        "v0 * 16", "(v0 * 1) + (v1 * 0)", "v0 ^ v0", "(v0 + 0) * 4"
    };
    ex[0] = eg_add(eg, EN_DIV, 0, eg_add(eg, EN_MUL, 0, vx, eg_add_const(eg, 2)), eg_add_const(eg, 2));
    ex[1] = eg_add(eg, EN_MUL, 0, vx, eg_add_const(eg, 8));
    ex[2] = eg_add(eg, EN_SUB, 0, eg_add(eg, EN_ADD, 0, vx, vy), vy);
    ex[3] = eg_add(eg, EN_XOR, 0, eg_add(eg, EN_ADD, 0, vx, eg_add_const(eg, 0)), vx);
    ex[4] = eg_add(eg, EN_MUL, 0, vx, eg_add_const(eg, 16));
    ex[5] = eg_add(eg, EN_ADD, 0, eg_add(eg, EN_MUL, 0, vx, eg_add_const(eg, 1)),
                                  eg_add(eg, EN_MUL, 0, vy, eg_add_const(eg, 0)));
    ex[6] = eg_add(eg, EN_XOR, 0, vx, vx);
    ex[7] = eg_add(eg, EN_MUL, 0, eg_add(eg, EN_ADD, 0, vx, eg_add_const(eg, 0)), eg_add_const(eg, 4));
    int cb[8], ca[8]; char eb[8][64];
    for (int i = 0; i < 8; i++) cb[i] = eg_extract_cost(eg, ex[i], NULL);
    int merges = eg_saturate(eg, egraph_rounds);
    int eg_nodes = eg->cur.num_nodes, eg_classes = eg->cur.num_classes;
    for (int i = 0; i < 8; i++) {
        ca[i] = eg_extract_cost(eg, ex[i], NULL);
        eg_format_best(eg, ex[i], eb[i], sizeof(eb[i]));
    }
    free(eg);

    /* 1b. CASCADE Tier-1/2: Optimistic E-Graph & Proof-Driven Bounds Elision */
    int b_checked = 0, b_elided = 0, b_hoisted_inv = 0;
    {
        egraph_t *beg = (egraph_t *)malloc(sizeof(egraph_t));
        if (beg) {
            eg_init(beg);
            int vi = eg_add_var(beg, 0); /* i */
            int vn = eg_add_var(beg, 1); /* n */
            int vk = eg_add_var(beg, 2); /* loop-invariant k */
            int inv_expr = eg_add(beg, EN_ADD, 0, eg_add(beg, EN_MUL, 0, vk, eg_add_const(beg, 4)), eg_add_const(beg, 8));
            eg_loop_ctx_t lctx = { 0, 0, 1, 1, 0, 1 }; /* for (i = 0; i < n; i += 1) */
            if (eg_is_loop_invariant(beg, inv_expr, &lctx)) b_hoisted_inv++;
            eg_add(beg, EN_BOUNDS_CHK, 0, vi, vn); /* safe: i in [0, n) */
            eg_add(beg, EN_BOUNDS_CHK, 0, eg_add(beg, EN_SUB, 0, eg_add(beg, EN_ADD, 0, vi, eg_add_const(beg, 3)), eg_add_const(beg, 3)), vn); /* safe after e-graph: (i+3)-3 */
            eg_add(beg, EN_BOUNDS_CHK, 0, eg_add(beg, EN_ADD, 0, vi, eg_add_const(beg, 1)), vn); /* UNSAFE: i+1 can hit n -> kept! */
            eg_add(beg, EN_BOUNDS_CHK, 0, vi, eg_add(beg, EN_ADD, 0, vn, eg_add_const(beg, 2))); /* safe: i < n+2 */
            b_elided = eg_elide_bounds_checks(beg, &lctx, &b_checked);
            free(beg);
        }
    }

    /* 2. STOKE + MAP-Elites synthesis with monotonic ratchet against existing soar_gems.json */
    char *prev_json = out_path ? read_entire_file(out_path) : NULL;
    const ev_task_t *tasks = ev_get_tasks();
    char gem_asm[EV_NTASKS][128];
    sprog_t gem_prog[EV_NTASKS];
    int gem_cost[EV_NTASKS], gem_ok[EV_NTASKS], gem_cells[EV_NTASKS], gem_improved[EV_NTASKS];
    uint64_t known_fps[EV_NTASKS];
    memset(gem_prog, 0, sizeof(gem_prog));
    memset(gem_improved, 0, sizeof(gem_improved));
    memset(known_fps, 0, sizeof(known_fps));
    int improved = 0, verified_cnt = 0;

    /* ViNext v6.0 Omega: Neuro-Symbolic Reflex Loop (SEAL-BitNet <-> STOKE/E-Graph) */
    seal_net_t seal;
    seal_init(&seal, seed ^ 0x5ea160ULL);
    int ns_distilled = 0, ns_accepted = 0;
    float ns_loss_last = seal.last_loss;
    seal_sample_t ns_buf[EV_NTASKS * EV_PROG_LEN];
    transition_policy_t transitions;
    transition_policy_init(&transitions, &seal);
    size_t ns_n = 0;

    for (int t = 0; t < EV_NTASKS; t++) {
        int p_ops = 999, p_cells = 0;
        char p_asm[128] = {0};
        int has_prev = load_prev_gem(prev_json, tasks[t].name, &p_ops, &p_cells, p_asm, sizeof(p_asm));

        sprog_t best;
        int cells = 0;
        int ok = stoke_synthesize(tasks[t].fn, iters, &transitions, 25, &best, &cells);
        int ops = ok ? prog_cost(&best) : 999;

        if (ok && (!has_prev || ops < p_ops)) {
            fmt_sprog(&best, gem_asm[t], sizeof(gem_asm[t]));
            gem_prog[t] = best;
            gem_cost[t] = ops; gem_ok[t] = 1; gem_cells[t] = cells;
            gem_improved[t] = 1;
            improved++;
        } else if (has_prev) {
            snprintf(gem_asm[t], sizeof(gem_asm[t]), "%s", p_asm);
            parse_asm_sprog(p_asm, &gem_prog[t]);
            gem_cost[t] = p_ops; gem_ok[t] = 1; gem_cells[t] = p_cells;
        } else {
            snprintf(gem_asm[t], sizeof(gem_asm[t]), "unfound");
            gem_cost[t] = -1; gem_ok[t] = 0; gem_cells[t] = cells;
        }
        if (gem_ok[t]) {
            verified_cnt++;
            known_fps[t] = ev_analyze(&gem_prog[t]).s3_fp;
            for (int k = 0; k < EV_PROG_LEN; ++k) {
                unsigned opcode = gem_prog[t].ins[k].op;
                if (opcode == SO_NOP) continue;
                seal_sample_t *sample = &ns_buf[ns_n++];
                transition_features(transition_context(&gem_prog[t], k), sample->x);
                sample->target = (int)opcode;
                sample->weight = 1.0f;
            }
            ns_distilled++;
        }
    }
    if (ns_n > 0) {
        seal_edit_report_t srep;
        if (seal_apply_self_edit(&seal, ns_buf, ns_n, 18, 4, 0.08f, 0.06f, &srep) == 0) {
            ns_accepted = srep.accepted;
            ns_loss_last = srep.loss_after;
        }
    }
    transition_policy_init(&transitions, &seal);
    free(prev_json);

    /* 3. Open-Ended Novelty Search (Multi-Scale Path Divergence) */
    novel_entry_t archive[MAX_NOVEL_ARCHIVE];
    int unique_behaviors = 0;
    int arch_n = run_novelty_search(novelty_steps, known_fps, EV_NTASKS, archive, &unique_behaviors, &transitions);

    /* v9.0 OMNI-SYNTHESIS Pillar 4: DEI / QD-Score over the novelty archive
     * with the ERR_LAZY_SOLUTION gate — k-NN HDC behavioral distance
     * (2048-bit signatures of novelty/ops/collision/alg features) plus
     * edge-class coverage from the EV_ALG_* invariant mask. A candidate is
     * rejected when it is behaviorally indistinguishable from its k nearest
     * neighbors AND adds no new edge class (lazy re-derivation), or when it
     * fails the required non-trivial algebra edge class. */
    static dgm_qd_t qd;
    dgm_qd_init(&qd);
    int dei_rejected = 0;
    float dei_final = 0.0f, qd_final = 0.0f;
    if (arch_n > 0) {
        /* Required edge classes: every distilled candidate must demonstrate
         * the non-trivial algebraic invariant (rejects constant/identity
         * lazy programs at the coverage gate as well). */
        uint32_t required_edges = (uint32_t)EV_ALG_NONTRIVIAL;
        for (int a = 0; a < arch_n; a++) {
            double feat[4] = {
                archive[a].novelty,
                (double)archive[a].ops / 8.0,
                (double)archive[a].beh.collision_pct / 100.0,
                (double)(archive[a].beh.s2_alg & 0x3FFu)
            };
            hdc_vec_t sig;
            dgm_behavior_signature(feat, 4, &sig);
            float nov = 0.0f, qds = 0.0f, dei = 0.0f;
            if (dgm_step_dei(&qd, &sig, archive[a].beh.s2_alg, required_edges,
                             NULL, &nov, &qds, &dei) != DGM_OK) {
                dei_rejected++;
            }
        }
        dei_final = dgm_dei(&qd);
        qd_final = dgm_qd_score(&qd);
    }

    /* 4. Legacy 120-token Anti-Bloat benchmark + Recursive Library Distillation */
    int corpus[120];
    int pattern[] = { 3, 5, 15, 6, 3, 7, 17, 6 };
    for (int i = 0; i < 120; i++) corpus[i] = pattern[i % 8];
    distill_res_t bench = anti_bloat_distill(corpus, 120);

    int lib_toks[MAX_DIST_TOKS];
    int lib_n = 0;
    for (int t = 0; t < EV_NTASKS; t++) {
        if (!gem_ok[t]) continue;
        for (int i = 0; i < EV_PROG_LEN && lib_n < MAX_DIST_TOKS - 1; i++) {
            sinstr_t ins = gem_prog[t].ins[i];
            if (ins.op != SO_NOP) lib_toks[lib_n++] = (int)(ins.op * 16 + (ins.dst & 3) * 4 + (ins.src & 3));
        }
        if (lib_n < MAX_DIST_TOKS) lib_toks[lib_n++] = 255;
    }
    int dist_arch = arch_n < distill_archive_limit ? arch_n : distill_archive_limit;
    for (int a = 0; a < dist_arch; a++) {
        for (int i = 0; i < EV_PROG_LEN && lib_n < MAX_DIST_TOKS - 1; i++) {
            sinstr_t ins = archive[a].prog.ins[i];
            if (ins.op != SO_NOP) lib_toks[lib_n++] = (int)(ins.op * 16 + (ins.dst & 3) * 4 + (ins.src & 3));
        }
        if (lib_n < MAX_DIST_TOKS) lib_toks[lib_n++] = 255;
    }
    distill_res_t lib_dist = anti_bloat_distill(lib_toks, lib_n);

    /* 5. Optional binary discovery batch (EVDB) for ProofGrid SLH-DSA receipt packing */
    if (out_disc) {
        ev_disc_rec_t batch[16];
        uint32_t bn = 0;
        for (int t = 0; t < EV_NTASKS && bn < 16; t++) {
            if (gem_improved[t] && gem_ok[t]) {
                ev_behavior_t b = ev_analyze(&gem_prog[t]);
                ev_disc_rec_t r = {0};
                r.spec_id = (uint8_t)(t + 1);
                r.ops = (uint8_t)prog_cost(&gem_prog[t]);
                r.alg_flags = b.s2_alg; r.collision_pct = b.collision_pct;
                r.fingerprint = b.s3_fp; r.s1_trace = b.s1_trace;
                r.novelty_milli = 0; r.prog = gem_prog[t];
                if (ev_verify_rec(&r)) batch[bn++] = r;
            }
        }
        for (int a = 0; a < arch_n && bn < 16; a++) {
            ev_disc_rec_t r = {0};
            r.spec_id = 0;
            r.ops = (uint8_t)archive[a].ops;
            r.alg_flags = archive[a].beh.s2_alg;
            r.collision_pct = archive[a].beh.collision_pct;
            r.fingerprint = archive[a].beh.s3_fp;
            r.s1_trace = archive[a].beh.s1_trace;
            r.novelty_milli = (uint32_t)(archive[a].novelty * 1000.0);
            r.prog = archive[a].prog;
            if (ev_verify_rec(&r)) batch[bn++] = r;
        }
        FILE *df = fopen(out_disc, "wb");
        if (df) {
            uint8_t hdr[8] = { 'E','V','D','B', 0, 0, 0, 0 };
            ev_u32_le(hdr + 4, bn);
            int we = (fwrite(hdr, 1, 8, df) != 8);
            for (uint32_t i = 0; i < bn && !we; i++) {
                uint8_t packed[EV_REC_BYTES];
                ev_pack_rec(&batch[i], packed);
                if (fwrite(packed, 1, EV_REC_BYTES, df) != EV_REC_BYTES) we = 1;
            }
            if (fclose(df) != 0 || we) fprintf(stderr, "[evolve] warn: write failed on %s\n", out_disc);
        }
    }

    /* 5b. ExpEvolve: persist verified Idea Sketches + Proof Patterns into HDC FlashDB v2 */
    int hdc_stored = 0;
    if (hdc_db_path && hdc_db_path[0]) {
        hdcmem_db_t hdb;
        if (hdcmem_open(&hdb, hdc_db_path) == 0) {
            for (int t = 0; t < EV_NTASKS; t++) {
                if (!gem_ok[t]) continue;
                char sketch[320];
                snprintf(sketch, sizeof(sketch),
                         "expevolve_sketch task=%.32s ops=%d base=%d pattern=\"%.127s\" proof=diff_exhaustive_64",
                         tasks[t].name, gem_cost[t], tasks[t].base_cost, gem_asm[t]);
                if (hdcmem_remember(&hdb, MEM_FACT, sketch, NULL) == 0) hdc_stored++;
            }
            char bp[192];
            snprintf(bp, sizeof(bp),
                     "proof_pattern cascade_bounds checked=%d elided=%d hoisted_inv=%d",
                     b_checked, b_elided, b_hoisted_inv);
            if (hdcmem_remember(&hdb, MEM_FACT, bp, NULL) == 0) hdc_stored++;
            hdcmem_close(&hdb);
        }
    }

    /* 6. Emit canonical JSON artifact (heap buffer, backwards-compatible keys) */
    size_t jcap = 65536;
    char *json = (char *)malloc(jcap);
    if (!json) return 1;
    int pos = snprintf(json, jcap,
        "{\n"
        "  \"engine\": \"INFINITE-GENESIS evolve_engine v6.0 Omega (Neuro-Symbolic+ExpEvolve+CASCADE, Zero-API)\",\n"
        "  \"cascade_bounds\": {\"checked\": %d, \"elided\": %d, \"hoisted_invariants\": %d},\n"
        "  \"expevolve\": {\"sketches_verified\": %d, \"hdc_persisted\": %d},\n"
        "  \"neuro_symbolic\": {\"theorems_distilled\": %d, \"seal_edit_accepted\": %s, \"seal_loss\": %.4f, \"seal_packed_bytes\": %d},\n"
        "  \"egraph\": {\n"
        "    \"merges\": %d,\n"
        "    \"nodes\": %d,\n"
        "    \"classes\": %d,\n"
        "    \"cases\": [\n",
        b_checked, b_elided, b_hoisted_inv, verified_cnt, hdc_stored,
        ns_distilled, ns_accepted ? "true" : "false", ns_loss_last, SEAL_P1_B + SEAL_P2_B,
        merges, eg_nodes, eg_classes);
    for (int i = 0; i < 8; i++) {
        pos += snprintf(json + pos, jcap - (size_t)pos,
            "      {\"expr\": \"%s\", \"best\": \"%s\", \"cost_before\": %d, \"cost_after\": %d}%s\n",
            ex_src[i], eb[i], cb[i], ca[i], (i + 1 < 8) ? "," : "");
    }
    int bench_saved = bench.orig_len - bench.total_len;
    int lib_saved = lib_dist.orig_len - lib_dist.total_len;
    pos += snprintf(json + pos, jcap - (size_t)pos,
        "    ]\n"
        "  },\n"
        "  \"anti_bloat\": {\"tokens_before\": %d, \"tokens_after\": %d, \"rules_extracted\": %d, \"saved\": %d, \"roundtrip_verified\": %s},\n"
        "  \"anti_bloat_distillation\": {\n"
        "    \"tokens_before\": %d,\n"
        "    \"tokens_after\": %d,\n"
        "    \"rules_extracted\": %d,\n"
        "    \"max_depth\": %d,\n"
        "    \"saved\": %d,\n"
        "    \"roundtrip_verified\": %s,\n"
        "    \"macros\": [",
        bench.orig_len, bench.total_len, bench.nrules, bench_saved, bench.roundtrip_ok ? "true" : "false",
        lib_dist.orig_len, lib_dist.total_len, lib_dist.nrules, lib_dist.max_depth, lib_saved,
        lib_dist.roundtrip_ok ? "true" : "false");
    int show_r = lib_dist.nrules < 8 ? lib_dist.nrules : 8;
    for (int r = 0; r < show_r; r++) {
        char la[32], lb[32];
        fmt_sym_label(lib_dist.rules[r].a, la, sizeof(la));
        fmt_sym_label(lib_dist.rules[r].b, lb, sizeof(lb));
        pos += snprintf(json + pos, jcap - (size_t)pos,
            "%s\"G%d=(%s; %s)\"", r ? ", " : "", r, la, lb);
    }
    pos += snprintf(json + pos, jcap - (size_t)pos,
        "]\n  },\n"
        "  \"novelty_stats\": {\"steps\": %d, \"unique_behaviors\": %d, \"archive_size\": %d},\n"
        "  \"dei_qd\": {\"dei\": %.4f, \"qd_score\": %.3f, \"accepted\": %d, "
        "\"gated_rejected\": %d, \"knn_k\": %d, \"novelty_floor\": %.2f, "
        "\"behavior_bits\": 2048, \"edge_classes\": %d},\n"
        "  \"novelty_archive\": [\n",
        novelty_steps, unique_behaviors, arch_n,
        dei_final, qd_final, qd.n, dei_rejected,
        DGM_KNN_K, DGM_NOVELTY_FLOOR, DGM_EDGE_CLASSES);
    int show_n = arch_n < 12 ? arch_n : 12;
    for (int a = 0; a < show_n; a++) {
        char asm_b[128];
        fmt_sprog(&archive[a].prog, asm_b, sizeof(asm_b));
        pos += snprintf(json + pos, jcap - (size_t)pos,
            "    {\"fingerprint\": \"%016llx\", \"alg_class\": \"%s\", \"alg_flags\": %u, \"ops\": %d, \"novelty_score\": %.2f, \"collision_pct\": %u, \"program\": \"%s\"}%s\n",
            (unsigned long long)archive[a].beh.s3_fp, ev_alg_label(archive[a].beh.s2_alg),
            archive[a].beh.s2_alg, archive[a].ops, archive[a].novelty,
            archive[a].beh.collision_pct, asm_b, (a + 1 < show_n) ? "," : "");
    }
    pos += snprintf(json + pos, jcap - (size_t)pos, "  ],\n  \"soar_gems\": [\n");
    for (int t = 0; t < EV_NTASKS; t++) {
        pos += snprintf(json + pos, jcap - (size_t)pos,
            "    {\"name\": \"%s\", \"verified\": %s, \"ops\": %d, \"baseline_cost\": %d, \"map_elites_cells\": %d, \"program\": \"%s\"}%s\n",
            tasks[t].name, gem_ok[t] ? "true" : "false", gem_cost[t], tasks[t].base_cost,
            gem_cells[t], gem_asm[t], (t + 1 < EV_NTASKS) ? "," : "");
    }
    if (pos < 0) pos = 0;
    if ((size_t)pos >= jcap) pos = (int)jcap - 1;
    uint8_t digest[BLAKE3_OUT_LEN];
    char hex[65];
    b3_hash(json, (size_t)pos, digest);
    b3_to_hex(digest, hex);
    pos += snprintf(json + pos, jcap - (size_t)pos,
        "  ],\n  \"blake3\": \"%s\"\n}\n", hex);

    if (out_path) {
        FILE *f = fopen(out_path, "wb");
        if (!f) { perror("open out"); free(json); return 1; }
        int we = (fwrite(json, 1, (size_t)pos, f) != (size_t)pos);
        if (fclose(f) != 0 || we) { perror("write out"); free(json); return 1; }
    }
    if (json_mode) {
        fputs(json, stdout);
    } else {
        printf("[evolve] E-Graph merges=%d (nodes=%d classes=%d) | (v0*2)/2 -> %s (%d->%d) | v0*16 -> %s (%d->%d)\n",
               merges, eg_nodes, eg_classes, eb[0], cb[0], ca[0], eb[4], cb[4], ca[4]);
        printf("[evolve] Anti-Bloat bench: %d -> %d tokens (%d rules, saved %d, rt=%d) | lib-distill: %d -> %d (%d rules, depth=%d, saved %d, rt=%d)\n",
               bench.orig_len, bench.total_len, bench.nrules, bench_saved, bench.roundtrip_ok,
               lib_dist.orig_len, lib_dist.total_len, lib_dist.nrules, lib_dist.max_depth, lib_saved, lib_dist.roundtrip_ok);
        printf("[evolve] Novelty Search (3-scale path divergence): steps=%d unique=%d archive=%d top_score=%.2f (%s)\n",
               novelty_steps, unique_behaviors, arch_n,
               arch_n > 0 ? archive[0].novelty : 0.0,
               arch_n > 0 ? ev_alg_label(archive[0].beh.s2_alg) : "none");
        printf("[evolve] DEI/QD gate v9.0: DEI=%.4f QD=%.2f accepted=%d rejected=%d (k-NN HDC k=%d floor=%.2f)\n",
               dei_final, qd_final, qd.n, dei_rejected, DGM_KNN_K, DGM_NOVELTY_FLOOR);
        for (int t = 0; t < EV_NTASKS; t++) {
            printf("[evolve] SOAR gem %-14s verified=%d ops=%d (%s) [MAP-Elites=%d cells]\n",
                   tasks[t].name, gem_ok[t], gem_cost[t], gem_asm[t], gem_cells[t]);
        }
        printf("[evolve] CASCADE bounds-elision: %d/%d checks proved safe & elided (%d loop invariants hoisted) | ExpEvolve HDC=%d\n",
               b_elided, b_checked, b_hoisted_inv, hdc_stored);
        printf("[evolve] verified=%d/%d improved=%d seed=%llu artifact blake3=%s\n",
               verified_cnt, EV_NTASKS, improved, (unsigned long long)seed, hex);
    }
    free(json);
    int ev_ok = (verified_cnt >= 6 && bench_saved > 0 && bench.roundtrip_ok &&
                 lib_dist.roundtrip_ok && arch_n >= 4 && ca[0] < cb[0] && ca[1] < cb[1] &&
                 b_elided >= 2 && b_hoisted_inv >= 1);
    return (ev_ok && fuzz_rc == 0) ? 0 : 1;
}
