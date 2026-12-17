#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "diff_fuzz.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct { uint64_t s; } frng_t;
static uint64_t fnext(frng_t *r) {
    uint64_t z = (r->s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
static int frange(frng_t *r, int lo, int hi) {
    return lo + (int)(fnext(r) % (uint64_t)(hi - lo + 1));
}

/* Standard-compliant wrapping/arithmetic helpers matching x86-64 two's complement */
static int64_t add64(int64_t a, int64_t b) { return (int64_t)((uint64_t)a + (uint64_t)b); }
static int64_t sub64(int64_t a, int64_t b) { return (int64_t)((uint64_t)a - (uint64_t)b); }
static int64_t mul64(int64_t a, int64_t b) { return (int64_t)((uint64_t)a * (uint64_t)b); }
static int64_t neg64(int64_t a)            { return (int64_t)(0ULL - (uint64_t)a); }
static int64_t shl64(int64_t a, int s)     { return (int64_t)((uint64_t)a << s); }
static int64_t asr64(int64_t a, int s) {
    if (s <= 0) return a;
    uint64_t u = (uint64_t)a >> s;
    if (a < 0) u |= (~0ULL << (64 - s));
    return (int64_t)u;
}

typedef struct {
    const char *kw_fn;
    const char *kw_let;
    const char *kw_if;
    const char *kw_else;
    const char *kw_while;
    const char *kw_ret;
    const char *kw_req;
    const char *kw_print;
} lang_kw_t;

static const lang_kw_t LANGS[4] = {
    { "fn", "let", "if", "else", "while", "return", "require", "print_int" },
    { "h\xc3\xa0m", "bi\xe1\xba\xbfn", "n\xe1\xba\xbfu", "ng\xc6\xb0\xe1\xbb\xa3" "c_l\xe1\xba\xa1i",
      "trong_khi", "tr\xe1\xba\xa3_v\xe1\xbb\x81", "\xc4\x91\xe1\xba\xa3m_b\xe1\xba\xa3o", "in_so" },
    { "\xe9\x96\xa2\xe6\x95\xb0", "\xe5\xa4\x89\xe6\x95\xb0", "\xe3\x82\x82\xe3\x81\x97",
      "\xe3\x81\x9d\xe3\x82\x8c\xe4\xbb\xa5\xe5\xa4\x96", "\xe9\x96\x93",
      "\xe8\xbf\x94\xe3\x81\x99", "require", "print_int" },
    { "\xed\x95\xa8\xec\x88\x98", "\xeb\xb3\x80\xec\x88\x98", "\xeb\xa7\x8c\xec\x95\xbd",
      "\xec\x95\x84\xeb\x8b\x88\xeb\xa9\xb4", "\xeb\x8f\x99\xec\x95\x88",
      "\xeb\xb0\x98\xed\x99\x98", "require", "print_int" }
};

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
    int    oom;
} sbuf_t;

static void sb_init(sbuf_t *b, size_t cap) {
    b->data = (char *)malloc(cap);
    b->len = 0; b->cap = b->data ? cap : 0; b->oom = b->data ? 0 : 1;
    if (b->data) b->data[0] = '\0';
}
static void sb_free(sbuf_t *b) { free(b->data); b->data = NULL; b->len = b->cap = 0; }
static void sb_puts(sbuf_t *b, const char *s) {
    if (b->oom) return;
    size_t n = strlen(s);
    if (b->len + n + 1 > b->cap) { b->oom = 1; return; }
    memcpy(b->data + b->len, s, n);
    b->len += n; b->data[b->len] = '\0';
}
static void sb_i64(sbuf_t *b, int64_t v) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%lld", (long long)v);
    sb_puts(b, tmp);
}

/* Generate a random expression simultaneously emitting ViNext text and computing exact i64 value */
static int64_t gen_expr(frng_t *r, sbuf_t *b, const int64_t vars[3], int nvars, int depth, int const_only) {
    if (depth <= 0 || frange(r, 0, 3) == 0) {
        if (!const_only && nvars > 0 && frange(r, 0, 1) == 0) {
            int vi = frange(r, 0, nvars - 1);
            char vn[4] = { 'v', (char)('0' + vi), '\0', '\0' };
            sb_puts(b, vn);
            return vars[vi];
        }
        int kind = frange(r, 0, 5);
        int64_t v = 0;
        if (kind == 0) v = 0;
        else if (kind == 1) v = 1;
        else if (kind == 2) v = 2;
        else if (kind == 3) v = frange(r, 3, 255);
        else if (kind == 4) {
            /* Hex literal */
            v = frange(r, 0, 0xfff);
            char hx[16]; snprintf(hx, sizeof(hx), "0x%x", (unsigned)v);
            sb_puts(b, hx);
            return v;
        } else {
            v = frange(r, -5000, 5000);
        }
        if (v < 0) { sb_puts(b, "(-"); sb_i64(b, -v); sb_puts(b, ")"); }
        else sb_i64(b, v);
        return v;
    }

    int op = frange(r, 0, 20);
    if (op <= 2) {
        const char *u = (op == 0) ? "-" : (op == 1 ? "!" : "~");
        sb_puts(b, "("); sb_puts(b, u);
        int64_t a = gen_expr(r, b, vars, nvars, depth - 1, const_only);
        sb_puts(b, ")");
        if (op == 0) return neg64(a);
        if (op == 1) return a == 0 ? 1 : 0;
        return ~a;
    }
    if (op == 19) {
        /* Short-circuit && guard (tests non-evaluation of division by zero on RHS) */
        sb_puts(b, "((");
        int64_t a = gen_expr(r, b, vars, nvars, depth - 1, const_only);
        sb_puts(b, " != 0) && (");
        if (a == 0) {
            int64_t num = frange(r, 1, 99);
            sb_i64(b, num); sb_puts(b, " / ");
            sb_puts(b, "0 > 0))");
            return 0;
        }
        int64_t c = gen_expr(r, b, vars, nvars, depth - 1, const_only);
        sb_puts(b, " >= 0))");
        return c >= 0 ? 1 : 0;
    }
    if (op == 20) {
        /* Short-circuit || guard */
        sb_puts(b, "((");
        int64_t a = gen_expr(r, b, vars, nvars, depth - 1, const_only);
        sb_puts(b, " == 0) || (");
        if (a == 0) {
            sb_puts(b, "1 / 0 == 0))");
            return 1;
        }
        int64_t c = gen_expr(r, b, vars, nvars, depth - 1, const_only);
        sb_puts(b, " != 0))");
        return c != 0 ? 1 : 0;
    }

    int force_const = const_only || (frange(r, 0, 5) == 0); /* stress optimize_lir folding */
    sb_puts(b, "(");
    int64_t a = gen_expr(r, b, vars, nvars, depth - 1, force_const);
    switch (op) {
    case 3:  sb_puts(b, " + "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return add64(a, c); }
    case 4:  sb_puts(b, " - "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return sub64(a, c); }
    case 5:  sb_puts(b, " * "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return mul64(a, c); }
    case 6:
    case 7: {
        int64_t c = frange(r, -25, 25);
        if (c == 0 || (a == INT64_MIN && c == -1)) c = 3;
        sb_puts(b, op == 6 ? " / " : " % ");
        if (c < 0) { sb_puts(b, "(-"); sb_i64(b, -c); sb_puts(b, ")"); } else sb_i64(b, c);
        sb_puts(b, ")");
        return op == 6 ? (a / c) : (a % c);
    }
    case 8:  sb_puts(b, " & "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a & c; }
    case 9:  sb_puts(b, " | "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a | c; }
    case 10: sb_puts(b, " ^ "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a ^ c; }
    case 11: { int s = frange(r, 0, 15); sb_puts(b, " << "); sb_i64(b, s); sb_puts(b, ")"); return shl64(a, s); }
    case 12: { int s = frange(r, 0, 15); sb_puts(b, " >> "); sb_i64(b, s); sb_puts(b, ")"); return asr64(a, s); }
    case 13: sb_puts(b, " == "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a == c; }
    case 14: sb_puts(b, " != "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a != c; }
    case 15: sb_puts(b, " < ");  { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a < c; }
    case 16: sb_puts(b, " <= "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a <= c; }
    case 17: sb_puts(b, " > ");  { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a > c; }
    default: sb_puts(b, " >= "); { int64_t c = gen_expr(r, b, vars, nvars, depth - 1, force_const); sb_puts(b, ")"); return a >= c; }
    }
}

/* Generate one self-contained random function t_<idx>(v0: i64, v1: i64) -> i64 */
static int64_t gen_func(frng_t *r, sbuf_t *b, int idx, int lang_id, int64_t *p0_out, int64_t *p1_out) {
    const lang_kw_t *kw = &LANGS[lang_id];
    int64_t p0 = frange(r, -200, 200), p1 = frange(r, -200, 200);
    *p0_out = p0; *p1_out = p1;
    int64_t vars[3] = { p0, p1, 0 };

    char hdr[128];
    snprintf(hdr, sizeof(hdr), "%s f%d(v0: i64, v1: i64) -> i64 {\n", kw->kw_fn, idx);
    sb_puts(b, hdr);
    /* Local v2 = expr */
    sb_puts(b, "  "); sb_puts(b, kw->kw_let); sb_puts(b, " v2: i64 = ");
    vars[2] = gen_expr(r, b, vars, 2, 2, 0);
    sb_puts(b, ";\n");

    /* Optional if/else mutation */
    if (frange(r, 0, 2) != 0) {
        sb_puts(b, "  "); sb_puts(b, kw->kw_if); sb_puts(b, " (");
        int64_t cond = gen_expr(r, b, vars, 3, 1, 0);
        sb_puts(b, ") { v2 += ");
        sbuf_t bt, bf; sb_init(&bt, 512); sb_init(&bf, 512);
        int64_t vt = gen_expr(r, &bt, vars, 3, 1, 0);
        int64_t vf = gen_expr(r, &bf, vars, 3, 1, 0);
        sb_puts(b, bt.data); sb_puts(b, "; } "); sb_puts(b, kw->kw_else);
        sb_puts(b, " { v2 -= "); sb_puts(b, bf.data); sb_puts(b, "; }\n");
        sb_free(&bt); sb_free(&bf);
        vars[2] = cond ? add64(vars[2], vt) : sub64(vars[2], vf);
    }

    /* Optional bounded while loop */
    if (frange(r, 0, 2) == 0) {
        int lim = frange(r, 1, 7);
        int64_t delta = frange(r, -5, 5);
        char lbuf[256];
        snprintf(lbuf, sizeof(lbuf),
                 "  %s k = 0; %s (k < %d) { v2 += (%lld) + k; k += 1; }\n",
                 kw->kw_let, kw->kw_while, lim, (long long)delta);
        sb_puts(b, lbuf);
        for (int k = 0; k < lim; k++) vars[2] = add64(vars[2], add64(delta, k));
    }

    /* Verify contract with require (always-true check on oracle-consistent state) */
    if (frange(r, 0, 4) == 0) {
        sb_puts(b, "  "); sb_puts(b, kw->kw_req); sb_puts(b, "(v2 == v2);\n");
    }

    /* Identity folding check: + 0, * 1 */
    sb_puts(b, "  "); sb_puts(b, kw->kw_ret); sb_puts(b, " (");
    int64_t res = gen_expr(r, b, vars, 3, 2, 0);
    sb_puts(b, ") + 0;\n}\n");
    return res;
}

static int run_proc_capture(const char *path, char *const argv[], char *out, size_t out_cap, size_t *out_len) {
    int pfd[2] = { -1, -1 };
    if (out && pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) {
        if (pfd[0] >= 0) { close(pfd[0]); close(pfd[1]); }
        return -1;
    }
    if (pid == 0) {
        alarm(3);
        if (out) {
            dup2(pfd[1], STDOUT_FILENO);
            close(pfd[0]); close(pfd[1]);
        } else {
            int dn = open("/dev/null", O_WRONLY);
            if (dn >= 0) { dup2(dn, STDOUT_FILENO); close(dn); }
        }
        int dn2 = open("/dev/null", O_WRONLY);
        if (dn2 >= 0) { dup2(dn2, STDERR_FILENO); close(dn2); }
        execv(path, argv);
        _exit(127);
    }
    size_t got = 0;
    if (out) {
        close(pfd[1]);
        while (got + 1 < out_cap) {
            ssize_t n = read(pfd[0], out + got, out_cap - 1 - got);
            if (n < 0) { if (errno == EINTR) continue; break; }
            if (n == 0) break;
            got += (size_t)n;
        }
        close(pfd[0]);
        out[got] = '\0';
        if (out_len) *out_len = got;
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : -2;
}

static int files_equal(const char *a, const char *b) {
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    if (!fa || !fb) { if (fa) fclose(fa); if (fb) fclose(fb); return 0; }
    uint8_t ba[4096], bb[4096];
    int eq = 1;
    for (;;) {
        size_t na = fread(ba, 1, sizeof(ba), fa);
        size_t nb = fread(bb, 1, sizeof(bb), fb);
        if (na != nb || memcmp(ba, bb, na) != 0) { eq = 0; break; }
        if (na == 0) break;
    }
    fclose(fa); fclose(fb);
    return eq;
}

static void save_repro(const char *regress_dir, uint64_t seed, int tag, const char *src, fuzz_stats_t *st) {
    if (!regress_dir || !regress_dir[0]) return;
    mkdir(regress_dir, 0755);
    char p[256];
    snprintf(p, sizeof(p), "%s/fuzz_fail_%llu_%d.vn", regress_dir, (unsigned long long)seed, tag);
    FILE *f = fopen(p, "wb");
    if (f) {
        fprintf(f, "// Auto-captured differential fuzzing reproducer (seed=%llu tag=%d)\n",
                (unsigned long long)seed, tag);
        fputs(src, f);
        fclose(f);
        st->regressions_saved++;
        if (st->first_repro[0] == '\0') {
            size_t n = strlen(p);
            if (n >= sizeof(st->first_repro)) n = sizeof(st->first_repro) - 1;
            memcpy(st->first_repro, p, n);
            st->first_repro[n] = '\0';
        }
    }
}

static int run_batch(const char *compiler, const char *ref_compiler, const char *tmpdir,
                     frng_t *rng, int nfuncs, int tag, const char *regress_dir, fuzz_stats_t *st) {
    sbuf_t src, exp;
    sb_init(&src, 65536);
    sb_init(&exp, 8192);
    int64_t p0[64], p1[64];
    int mlang = frange(rng, 0, 3);
    if (nfuncs > 60) nfuncs = 60;
    for (int i = 0; i < nfuncs; i++) {
        int lid = frange(rng, 0, 3);
        st->lang_counts[lid]++;
        int64_t expected = gen_func(rng, &src, i, lid, &p0[i], &p1[i]);
        sb_i64(&exp, expected); sb_puts(&exp, "\n");
    }
    const lang_kw_t *mk = &LANGS[mlang];
    sb_puts(&src, mk->kw_fn); sb_puts(&src, " main() -> i64 {\n");
    for (int i = 0; i < nfuncs; i++) {
        char call[96];
        snprintf(call, sizeof(call), "  %s(f%d(%lld, %lld));\n",
                 mk->kw_print, i, (long long)p0[i], (long long)p1[i]);
        sb_puts(&src, call);
    }
    sb_puts(&src, "  "); sb_puts(&src, mk->kw_ret); sb_puts(&src, " 0;\n}\n");
    if (src.oom || exp.oom) { sb_free(&src); sb_free(&exp); return -1; }

    char sp[256], b0[256], b2[256];
    snprintf(sp, sizeof(sp), "%s/t.vn", tmpdir);
    snprintf(b0, sizeof(b0), "%s/b0", tmpdir);
    snprintf(b2, sizeof(b2), "%s/b2", tmpdir);
    FILE *f = fopen(sp, "wb");
    if (!f) { sb_free(&src); sb_free(&exp); return -1; }
    fwrite(src.data, 1, src.len, f); fclose(f);

    int ok = 1;
    char *av_c2[] = { (char *)compiler, sp, "-o", b2, "--tiny", NULL };
    int rc2 = run_proc_capture(compiler, av_c2, NULL, 0, NULL);
    if (rc2 != 0) { st->compile_errors++; ok = 0; }

    int have_ref = (ref_compiler && ref_compiler[0]);
    if (have_ref) {
        char *av_c0[] = { (char *)ref_compiler, sp, "-o", b0, "--tiny", NULL };
        int rc0 = run_proc_capture(ref_compiler, av_c0, NULL, 0, NULL);
        if (rc0 != 0) { st->compile_errors++; ok = 0; }
        else if (rc2 == 0 && !files_equal(b0, b2)) { st->elf_mismatches++; ok = 0; }
        if (rc0 == 0) {
            char out0[8192]; size_t l0 = 0;
            char *av_r0[] = { b0, NULL };
            int er0 = run_proc_capture(b0, av_r0, out0, sizeof(out0), &l0);
            if (er0 != 0 || l0 != exp.len || memcmp(out0, exp.data, exp.len) != 0) {
                st->stage0_mismatches++; ok = 0;
            }
        }
    }
    if (rc2 == 0) {
        char out2[8192]; size_t l2 = 0;
        char *av_r2[] = { b2, NULL };
        int er2 = run_proc_capture(b2, av_r2, out2, sizeof(out2), &l2);
        if (er2 != 0 || l2 != exp.len || memcmp(out2, exp.data, exp.len) != 0) {
            st->stage2_mismatches++; ok = 0;
        }
    }
    st->total_cases += nfuncs;
    if (ok) st->passed_cases += nfuncs;
    else {
        st->failed_cases += nfuncs;
        save_repro(regress_dir, st->seed, tag, src.data, st);
    }
    sb_free(&src); sb_free(&exp);
    return ok ? 0 : 1;
}

int diff_fuzz_run(const char *compiler, const char *ref_compiler,
                  int num_cases, int num_standalone, uint64_t seed,
                  const char *regress_dir, fuzz_stats_t *st) {
    memset(st, 0, sizeof(*st));
    st->seed = seed;
    if (!compiler || !compiler[0]) return -1;

    char tmpl[] = "/tmp/genesis-fuzz-XXXXXX";
    char *tmpdir = mkdtemp(tmpl);
    if (!tmpdir) return -1;

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    frng_t rng = { seed ^ 0x517cc1b727220a95ULL };
    int tag = 0;

    int rem = num_cases;
    while (rem > 0) {
        int chunk = rem > 50 ? 50 : rem;
        run_batch(compiler, ref_compiler, tmpdir, &rng, chunk, tag++, regress_dir, st);
        st->batched_programs++;
        rem -= chunk;
    }
    for (int i = 0; i < num_standalone; i++) {
        run_batch(compiler, ref_compiler, tmpdir, &rng, 1, tag++, regress_dir, st);
        st->standalone_programs++;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    st->elapsed_ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;

    char p[256];
    snprintf(p, sizeof(p), "%s/t.vn", tmpdir); unlink(p);
    snprintf(p, sizeof(p), "%s/b0", tmpdir);   unlink(p);
    snprintf(p, sizeof(p), "%s/b2", tmpdir);   unlink(p);
    rmdir(tmpdir);
    return st->failed_cases == 0 ? 0 : 1;
}

int diff_fuzz_write_json(const fuzz_stats_t *s, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f,
        "{\n"
        "  \"seed\": %llu,\n"
        "  \"total_cases\": %d,\n"
        "  \"batched_programs\": %d,\n"
        "  \"standalone_programs\": %d,\n"
        "  \"passed_cases\": %d,\n"
        "  \"failed_cases\": %d,\n"
        "  \"stage0_mismatches\": %d,\n"
        "  \"stage2_mismatches\": %d,\n"
        "  \"elf_mismatches\": %d,\n"
        "  \"compile_errors\": %d,\n"
        "  \"languages\": {\"en\": %d, \"vi\": %d, \"ja\": %d, \"ko\": %d},\n"
        "  \"regressions_saved\": %d,\n"
        "  \"first_repro\": \"%s\",\n"
        "  \"elapsed_ms\": %.2f\n"
        "}\n",
        (unsigned long long)s->seed, s->total_cases, s->batched_programs, s->standalone_programs,
        s->passed_cases, s->failed_cases, s->stage0_mismatches, s->stage2_mismatches,
        s->elf_mismatches, s->compile_errors,
        s->lang_counts[0], s->lang_counts[1], s->lang_counts[2], s->lang_counts[3],
        s->regressions_saved, s->first_repro, s->elapsed_ms);
    fclose(f);
    return 0;
}
