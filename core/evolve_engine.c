/*
 * INFINITE-GENESIS — Zero-API Symbolic & Genetic Evolution Engine (evolve_engine)
 * Pillars 11 (Anti-Bloat), 22 (E-Graph + GI + STOKE), 23 (MAP-Elites / SOAR Gems)
 * + Tier-1 Automated 3-Way Differential Fuzzing (C Oracle vs Stage 0 vs Stage 2)
 */
#include "egraph.h"
#include "cache_blake3.h"
#include "diff_fuzz.h"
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

/* Tiny 4-register straight-line ISA for STOKE / Genetic Improvement */
enum {
    SO_NOP = 0, SO_ADD, SO_SUB, SO_SHL1, SO_SHL2, SO_SHR1,
    SO_XOR, SO_AND, SO_OR, SO_MOV, SO_COUNT
};

static const char *so_names[SO_COUNT] = {
    "nop","add","sub","shl1","shl2","shr1","xor","and","or","mov"
};

#define PROG_LEN 5
typedef struct { uint8_t op, dst, src; } sinstr_t;
typedef struct { sinstr_t ins[PROG_LEN]; } sprog_t;

static int64_t exec_sprog(const sprog_t *p, int64_t x, int64_t y) {
    uint64_t r[4] = { (uint64_t)x, (uint64_t)y, 0, 1 };
    for (int i = 0; i < PROG_LEN; i++) {
        uint8_t d = p->ins[i].dst & 3, s = p->ins[i].src & 3;
        switch (p->ins[i].op) {
        case SO_NOP:  break;
        case SO_ADD:  r[d] += r[s]; break;
        case SO_SUB:  r[d] -= r[s]; break;
        case SO_SHL1: r[d] = r[s] << 1; break;
        case SO_SHL2: r[d] = r[s] << 2; break;
        case SO_SHR1: r[d] = (uint64_t)((int64_t)r[s] >> 1); break;
        case SO_XOR:  r[d] ^= r[s]; break;
        case SO_AND:  r[d] &= r[s]; break;
        case SO_OR:   r[d] |= r[s]; break;
        case SO_MOV:  r[d] = r[s]; break;
        default: break;
        }
    }
    return (int64_t)r[0];
}

static int prog_cost(const sprog_t *p) {
    int c = 0;
    for (int i = 0; i < PROG_LEN; i++) if (p->ins[i].op != SO_NOP) c++;
    return c;
}

static uint32_t prog_opcode_div(const sprog_t *p) {
    uint32_t mask = 0;
    for (int i = 0; i < PROG_LEN; i++) if (p->ins[i].op != SO_NOP) mask |= 1u << p->ins[i].op;
    int c = 0;
    while (mask) { c += (int)(mask & 1u); mask >>= 1; }
    return (uint32_t)c;
}

typedef int64_t (*spec_fn)(int64_t x, int64_t y);
static int64_t spec_mul3(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 3ULL); }
static int64_t spec_mul5(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 5ULL); }
static int64_t spec_mul6(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 6ULL); }
static int64_t spec_mul7(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 7ULL); }
static int64_t spec_mul9(int64_t x, int64_t y)    { (void)y; return (int64_t)((uint64_t)x * 9ULL); }
static int64_t spec_mul10(int64_t x, int64_t y)   { (void)y; return (int64_t)((uint64_t)x * 10ULL); }
static int64_t spec_mul12(int64_t x, int64_t y)   { (void)y; return (int64_t)((uint64_t)x * 12ULL); }
static int64_t spec_mul15(int64_t x, int64_t y)   { (void)y; return (int64_t)((uint64_t)x * 15ULL); }
static int64_t spec_add2x_y(int64_t x, int64_t y) { return (int64_t)((uint64_t)x * 2ULL + (uint64_t)y); }
static int64_t spec_sub3x_y(int64_t x, int64_t y) { return (int64_t)((uint64_t)x * 3ULL - (uint64_t)y); }

static const int64_t TEST_PTS[][2] = {
    {0,0},{1,0},{-1,0},{2,3},{-5,7},{13,-4},{100,25},{1024,-1024},
    {65535,17},{-32768,99},{123456,654321},{-99999,11111},
    {(int64_t)0x4000000000000000ULL, 1}, {(int64_t)0x8000000000000001ULL, -1}
};

static double prog_error(const sprog_t *p, spec_fn fn) {
    double err = 0.0;
    size_t n = sizeof(TEST_PTS) / sizeof(TEST_PTS[0]);
    for (size_t i = 0; i < n; i++) {
        uint64_t got = (uint64_t)exec_sprog(p, TEST_PTS[i][0], TEST_PTS[i][1]);
        uint64_t exp = (uint64_t)fn(TEST_PTS[i][0], TEST_PTS[i][1]);
        if (got != exp) err += (double)__builtin_popcountll(got ^ exp);
    }
    return err;
}

static int verify_exhaustive_sample(const sprog_t *p, spec_fn fn) {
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

static int stoke_synthesize(spec_fn fn, int iters, sprog_t *best_out, int *archive_filled) {
    sprog_t cur;
    memset(&cur, 0, sizeof(cur));
    int found = 0, best_cost = 999;
    uint8_t map_elites[PROG_LEN + 1][PROG_LEN + 1];
    memset(map_elites, 0, sizeof(map_elites));
    double cur_e = prog_error(&cur, fn);
    double cur_score = cur_e * 2.0 + prog_cost(&cur);
    const double beta = 1.5;

    for (int it = 0; it < iters; it++) {
        sprog_t cand = cur;
        int idx = (int)(rng_next() % PROG_LEN);
        int kind = (int)(rng_next() % 4);
        if (kind == 0) cand.ins[idx].op = (uint8_t)(rng_next() % SO_COUNT);
        else if (kind == 1) cand.ins[idx].dst = (uint8_t)(rng_next() & 3);
        else if (kind == 2) cand.ins[idx].src = (uint8_t)(rng_next() & 3);
        else {
            cand.ins[idx].op = (uint8_t)(rng_next() % SO_COUNT);
            cand.ins[idx].dst = (uint8_t)(rng_next() & 3);
            cand.ins[idx].src = (uint8_t)(rng_next() & 3);
        }
        double e = prog_error(&cand, fn);
        int c = prog_cost(&cand);
        if (c > 0 && c <= PROG_LEN) {
            uint32_t d = prog_opcode_div(&cand);
            if (d <= PROG_LEN && e < 40.0) map_elites[c][d] = 1;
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
    for (int i = 0; i <= PROG_LEN; i++)
        for (int j = 0; j <= PROG_LEN; j++) filled += map_elites[i][j];
    if (archive_filled) *archive_filled = filled;
    return found;
}

static void fmt_sprog(const sprog_t *p, char *buf, size_t cap) {
    buf[0] = '\0';
    int first = 1;
    for (int i = 0; i < PROG_LEN; i++) {
        if (p->ins[i].op == SO_NOP) continue;
        char tmp[32];
        snprintf(tmp, sizeof(tmp), "%s%s r%u, r%u", first ? "" : "; ",
                 so_names[p->ins[i].op], p->ins[i].dst, p->ins[i].src);
        strncat(buf, tmp, cap - strlen(buf) - 1);
        first = 0;
    }
}

/* Pillar 11: Anti-Bloat iterative digram extraction */
static int anti_bloat_compress(const int *tokens, int n, int *rules_out, int *final_len_out) {
    int buf[512], tmp[512];
    if (n > 512) n = 512;
    memcpy(buf, tokens, (size_t)n * sizeof(int));
    int len = n, next_sym = 1000, rules = 0, rule_cost = 0;
    for (int r = 0; r < 16; r++) {
        int best_a = -1, best_b = -1, best_cnt = 1;
        for (int i = 0; i + 1 < len; i++) {
            int a = buf[i], b = buf[i + 1], cnt = 0;
            for (int j = i; j + 1 < len; j++) {
                if (buf[j] == a && buf[j + 1] == b) { cnt++; j++; }
            }
            if (cnt > best_cnt) { best_cnt = cnt; best_a = a; best_b = b; }
        }
        if (best_cnt < 3) break;
        int w = 0;
        for (int i = 0; i < len; i++) {
            if (i + 1 < len && buf[i] == best_a && buf[i + 1] == best_b) { tmp[w++] = next_sym; i++; }
            else tmp[w++] = buf[i];
        }
        memcpy(buf, tmp, (size_t)w * sizeof(int));
        len = w; next_sym++; rules++; rule_cost += 2;
    }
    *rules_out = rules;
    *final_len_out = len + rule_cost;
    return n - (len + rule_cost);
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
    if (sz <= 0 || sz > 65536) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t nr = fread(buf, 1, (size_t)sz, f);
    buf[nr] = '\0';
    fclose(f);
    return buf;
}

int main(int argc, char **argv) {
    const char *out_path = NULL;
    const char *compiler = "build/genesis_compiler";
    const char *ref_compiler = "build/genesis_stage0";
    const char *regress_dir = "tests/regressions";
    const char *fuzz_report = NULL;
    int json_mode = 0, fuzz_cases = 0, fuzz_standalone = 0, fuzz_only = 0;
    int iters = 60000;
    uint64_t seed = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (strcmp(argv[i], "--json") == 0) json_mode = 1;
        else if (strcmp(argv[i], "--fast") == 0) iters = 25000;
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = strtoull(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--fuzz") == 0 && i + 1 < argc) fuzz_cases = atoi(argv[++i]);
        else if (strcmp(argv[i], "--standalone") == 0 && i + 1 < argc) fuzz_standalone = atoi(argv[++i]);
        else if (strcmp(argv[i], "--fuzz-only") == 0) fuzz_only = 1;
        else if (strcmp(argv[i], "--compiler") == 0 && i + 1 < argc) compiler = argv[++i];
        else if (strcmp(argv[i], "--ref-compiler") == 0 && i + 1 < argc) ref_compiler = argv[++i];
        else if (strcmp(argv[i], "--regress-dir") == 0 && i + 1 < argc) regress_dir = argv[++i];
        else if (strcmp(argv[i], "--fuzz-report") == 0 && i + 1 < argc) fuzz_report = argv[++i];
    }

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

    /* 1. E-Graph equality saturation */
    egraph_t eg; eg_init(&eg);
    int vx = eg_add_var(&eg, 0), vy = eg_add_var(&eg, 1);
    int e1 = eg_add(&eg, EN_DIV, 0, eg_add(&eg, EN_MUL, 0, vx, eg_add_const(&eg, 2)), eg_add_const(&eg, 2));
    int e2 = eg_add(&eg, EN_MUL, 0, vx, eg_add_const(&eg, 8));
    int e3 = eg_add(&eg, EN_SUB, 0, eg_add(&eg, EN_ADD, 0, vx, vy), vy);
    int e4 = eg_add(&eg, EN_XOR, 0, eg_add(&eg, EN_ADD, 0, vx, eg_add_const(&eg, 0)), vx);
    int c1b = eg_extract_cost(&eg, e1, NULL), c2b = eg_extract_cost(&eg, e2, NULL);
    int c3b = eg_extract_cost(&eg, e3, NULL), c4b = eg_extract_cost(&eg, e4, NULL);
    int merges = eg_saturate(&eg, 12);
    int c1a = eg_extract_cost(&eg, e1, NULL), c2a = eg_extract_cost(&eg, e2, NULL);
    int c3a = eg_extract_cost(&eg, e3, NULL), c4a = eg_extract_cost(&eg, e4, NULL);
    char b1[64], b2[64], b3[64], b4[64];
    eg_format_best(&eg, e1, b1, sizeof(b1)); eg_format_best(&eg, e2, b2, sizeof(b2));
    eg_format_best(&eg, e3, b3, sizeof(b3)); eg_format_best(&eg, e4, b4, sizeof(b4));

    /* 2. STOKE + MAP-Elites synthesis with monotonic ratchet against existing soar_gems.json */
    char *prev_json = out_path ? read_entire_file(out_path) : NULL;
    struct { const char *name; spec_fn fn; int base_cost; } tasks[] = {
        { "mul3_nomul",   spec_mul3,    5 },
        { "mul5_nomul",   spec_mul5,    5 },
        { "mul6_nomul",   spec_mul6,    5 },
        { "mul7_nomul",   spec_mul7,    5 },
        { "mul9_nomul",   spec_mul9,    5 },
        { "mul10_nomul",  spec_mul10,   5 },
        { "mul12_nomul",  spec_mul12,   5 },
        { "mul15_nomul",  spec_mul15,   5 },
        { "fma2x_y",      spec_add2x_y, 7 },
        { "sub3x_y",      spec_sub3x_y, 7 }
    };
    int ntasks = (int)(sizeof(tasks) / sizeof(tasks[0]));
    char gem_asm[16][128];
    int gem_cost[16], gem_ok[16], gem_cells[16];
    int improved = 0, verified_cnt = 0;

    for (int t = 0; t < ntasks; t++) {
        int p_ops = 999, p_cells = 0;
        char p_asm[128] = {0};
        int has_prev = load_prev_gem(prev_json, tasks[t].name, &p_ops, &p_cells, p_asm, sizeof(p_asm));

        sprog_t best;
        int cells = 0;
        int ok = stoke_synthesize(tasks[t].fn, iters, &best, &cells);
        int ops = ok ? prog_cost(&best) : 999;

        if (ok && (!has_prev || ops < p_ops)) {
            fmt_sprog(&best, gem_asm[t], sizeof(gem_asm[t]));
            gem_cost[t] = ops; gem_ok[t] = 1; gem_cells[t] = cells;
            improved++;
        } else if (has_prev) {
            snprintf(gem_asm[t], sizeof(gem_asm[t]), "%s", p_asm);
            gem_cost[t] = p_ops; gem_ok[t] = 1; gem_cells[t] = p_cells;
        } else {
            snprintf(gem_asm[t], sizeof(gem_asm[t]), "unfound");
            gem_cost[t] = -1; gem_ok[t] = 0; gem_cells[t] = cells;
        }
        if (gem_ok[t]) verified_cnt++;
    }
    free(prev_json);

    /* 3. Anti-Bloat */
    int corpus[120];
    int pattern[] = { 3, 5, 15, 6, 3, 7, 17, 6 };
    for (int i = 0; i < 120; i++) corpus[i] = pattern[i % 8];
    int rules = 0, flen = 0;
    int saved = anti_bloat_compress(corpus, 120, &rules, &flen);

    char json[8192];
    int pos = snprintf(json, sizeof(json),
        "{\n"
        "  \"engine\": \"INFINITE-GENESIS evolve_engine (Zero-API)\",\n"
        "  \"egraph\": {\n"
        "    \"merges\": %d,\n"
        "    \"cases\": [\n"
        "      {\"expr\": \"(v0 * 2) / 2\", \"best\": \"%s\", \"cost_before\": %d, \"cost_after\": %d},\n"
        "      {\"expr\": \"v0 * 8\", \"best\": \"%s\", \"cost_before\": %d, \"cost_after\": %d},\n"
        "      {\"expr\": \"(v0 + v1) - v1\", \"best\": \"%s\", \"cost_before\": %d, \"cost_after\": %d},\n"
        "      {\"expr\": \"(v0 + 0) ^ v0\", \"best\": \"%s\", \"cost_before\": %d, \"cost_after\": %d}\n"
        "    ]\n"
        "  },\n"
        "  \"anti_bloat\": {\"tokens_before\": 120, \"tokens_after\": %d, \"rules_extracted\": %d, \"saved\": %d},\n"
        "  \"soar_gems\": [\n",
        merges, b1, c1b, c1a, b2, c2b, c2a, b3, c3b, c3a, b4, c4b, c4a, flen, rules, saved);
    for (int t = 0; t < ntasks; t++) {
        pos += snprintf(json + pos, sizeof(json) - (size_t)pos,
            "    {\"name\": \"%s\", \"verified\": %s, \"ops\": %d, \"baseline_cost\": %d, \"map_elites_cells\": %d, \"program\": \"%s\"}%s\n",
            tasks[t].name, gem_ok[t] ? "true" : "false", gem_cost[t], tasks[t].base_cost,
            gem_cells[t], gem_asm[t], (t + 1 < ntasks) ? "," : "");
    }
    uint8_t digest[BLAKE3_OUT_LEN];
    char hex[65];
    b3_hash(json, (size_t)pos, digest);
    b3_to_hex(digest, hex);
    pos += snprintf(json + pos, sizeof(json) - (size_t)pos,
        "  ],\n  \"blake3\": \"%s\"\n}\n", hex);

    if (out_path) {
        FILE *f = fopen(out_path, "wb");
        if (!f) { perror("open out"); return 1; }
        fwrite(json, 1, (size_t)pos, f);
        fclose(f);
    }
    if (json_mode) {
        fputs(json, stdout);
    } else {
        printf("[evolve] E-Graph merges=%d | (v0*2)/2 -> %s (%d->%d) | v0*8 -> %s (%d->%d)\n",
               merges, b1, c1b, c1a, b2, c2b, c2a);
        printf("[evolve] Anti-Bloat: 120 -> %d tokens (%d rules, saved %d)\n", flen, rules, saved);
        for (int t = 0; t < ntasks; t++) {
            printf("[evolve] SOAR gem %-12s verified=%d ops=%d (%s) [MAP-Elites=%d cells]\n",
                   tasks[t].name, gem_ok[t], gem_cost[t], gem_asm[t], gem_cells[t]);
        }
        printf("[evolve] verified=%d/%d improved=%d seed=%llu artifact blake3=%s\n",
               verified_cnt, ntasks, improved, (unsigned long long)seed, hex);
    }
    int ev_ok = (verified_cnt >= 5 && saved > 0 && c1a < c1b && c2a < c2b);
    return (ev_ok && fuzz_rc == 0) ? 0 : 1;
}
