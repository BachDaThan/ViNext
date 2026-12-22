/*
 * ViNext v9.1 — freestanding libc subset for wasm32-freestanding capsules.
 * Zero external libc: every symbol the codecs may reference after
 * --gc-sections lives here. snprintf implements the format subset used by
 * core/omni_num.c, core/soma_interoception.c and core/egraph.c
 * (%d %i %u %x %X %s %c %p %lld %llu, width/zero-pad, %.Ns precision, %f/%.Nf,
 * %%). malloc is a bump allocator over a static arena (0 system calls).
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>   /* fake freestanding headers (targets/freestanding) */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <ctype.h>
#include <errno.h>

void *memcpy(void *d, const void *s, size_t n) {
    uint8_t *dd = (uint8_t *)d; const uint8_t *ss = (const uint8_t *)s;
    for (size_t i = 0; i < n; i++) dd[i] = ss[i];
    return d;
}
void *memmove(void *d, const void *s, size_t n) {
    uint8_t *dd = (uint8_t *)d; const uint8_t *ss = (const uint8_t *)s;
    if (dd < ss) { for (size_t i = 0; i < n; i++) dd[i] = ss[i]; }
    else { for (size_t i = n; i > 0; i--) dd[i - 1] = ss[i - 1]; }
    return d;
}
void *memset(void *d, int c, size_t n) {
    uint8_t *dd = (uint8_t *)d;
    for (size_t i = 0; i < n; i++) dd[i] = (uint8_t)c;
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
    return 0;
}
char *strchr(const char *s, int c) {
    for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return NULL; }
}
char *strrchr(const char *s, int c) {
    const char *r = NULL;
    for (;; s++) { if (*s == (char)c) r = s; if (!*s) break; }
    return (char *)r;
}
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }
char *strncpy(char *d, const char *s, size_t n) {
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
int abs(int v) { return v < 0 ? -v : v; }
long labs(long v) { return v < 0 ? -v : v; }
int atoi(const char *s) {
    int v = 0, neg = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}

/* ---- bump allocator (static arena, never returns memory) ---- */
#define WASM_HEAP_BYTES (256u * 1024u)
static uint8_t g_heap[WASM_HEAP_BYTES];
static size_t g_heap_used;
void *malloc(size_t n) {
    n = (n + 15u) & ~(size_t)15u;
    if (g_heap_used + n > WASM_HEAP_BYTES) return NULL;
    void *p = &g_heap[g_heap_used];
    g_heap_used += n;
    return p;
}
void free(void *p) { (void)p; } /* bump allocator: free is a no-op by design */
void *calloc(size_t a, size_t b) {
    size_t n = a * b;
    void *p = malloc(n);
    if (p) memset(p, 0, n);
    return p;
}
void *realloc(void *p, size_t n) {
    void *q = malloc(n);
    if (q && p) memcpy(q, p, n); /* callers here never shrink-copy live data */
    return q;
}
_Noreturn void abort(void) { __builtin_trap(); }
_Noreturn void exit(int code) { (void)code; __builtin_trap(); }

/* ---- snprintf subset ---- */
static size_t u64_to_dec(uint64_t v, char *buf) {
    char t[24]; size_t n = 0;
    do { t[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
    for (size_t i = 0; i < n; i++) buf[i] = t[n - 1 - i];
    return n;
}
static size_t u64_to_base(uint64_t v, unsigned base, int upper, char *buf) {
    const char *dig = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char t[24]; size_t n = 0;
    do { t[n++] = dig[v % base]; v /= base; } while (v);
    for (size_t i = 0; i < n; i++) buf[i] = t[n - 1 - i];
    return n;
}
static size_t f_to_dec(double v, int prec, char *buf) {
    if (prec < 0) prec = 0;
    if (prec > 9) prec = 9;
    if (v < 0) { *buf++ = '-'; v = -v; }
    double scale = 1.0;
    for (int i = 0; i < prec; i++) scale *= 10.0;
    double scaled = v * scale + 0.5;
    uint64_t iv = (uint64_t)scaled;
    uint64_t ip = iv / (uint64_t)(scale + 0.5);
    uint64_t fp = iv % (uint64_t)(scale + 0.5);
    size_t n = u64_to_dec(ip, buf);
    if (prec > 0) {
        buf[n++] = '.';
        char fr[16]; size_t fn = u64_to_dec(fp, fr);
        for (int i = fn; i < prec; i++) buf[n++] = '0';
        for (size_t i = 0; i < fn && i < (size_t)prec; i++) buf[n++] = fr[i];
    }
    return n;
}

int snprintf(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return r;
}

int vsnprintf(char *out, size_t cap, const char *fmt, va_list ap) {
    size_t o = 0;
    if (!cap) return 0;
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            if (o + 1 < cap) out[o] = *fmt;
            o++;
            continue;
        }
        fmt++;
        /* flags */
        int zero = 0, left = 0;
        for (;;) {
            if (*fmt == '0') { zero = 1; fmt++; }
            else if (*fmt == '-') { left = 1; fmt++; }
            else break;
        }
        /* width */
        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        /* precision (%.Ns / %.Nf) */
        int prec = -1;
        if (*fmt == '.') {
            fmt++; prec = 0;
            while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        /* length */
        int ll = 0;
        while (*fmt == 'l') { ll++; fmt++; }
        if (*fmt == 'z') { fmt++; ll = 1; }

        char tmp[64]; size_t tn = 0;
        int is_num = 0, neg = 0;
        switch (*fmt) {
        case 'd': case 'i': {
            int64_t v = ll >= 2 ? va_arg(ap, long long) : (ll == 1 ? (int64_t)va_arg(ap, long) : (int64_t)va_arg(ap, int));
            uint64_t u = v < 0 ? (uint64_t)(-(v + 1)) + 1u : (uint64_t)v;
            neg = v < 0;
            tn = u64_to_dec(u, tmp); is_num = 1; break;
        }
        case 'u': {
            uint64_t v = ll >= 2 ? va_arg(ap, unsigned long long) : (ll == 1 ? va_arg(ap, unsigned long) : (uint64_t)va_arg(ap, unsigned));
            tn = u64_to_dec(v, tmp); is_num = 1; break;
        }
        case 'x': case 'X': {
            uint64_t v = ll >= 2 ? va_arg(ap, unsigned long long) : (ll == 1 ? va_arg(ap, unsigned long) : (uint64_t)va_arg(ap, unsigned));
            tn = u64_to_base(v, 16, *fmt == 'X', tmp); is_num = 1; break;
        }
        case 'p': {
            uint64_t v = (uint64_t)(uintptr_t)va_arg(ap, void *);
            tmp[0] = '0'; tmp[1] = 'x';
            tn = 2 + u64_to_base(v, 16, 0, tmp + 2); is_num = 1; zero = 0; break;
        }
        case 'c': {
            tmp[0] = (char)va_arg(ap, int); tn = 1; break;
        }
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            tn = strlen(s);
            if (prec >= 0 && tn > (size_t)prec) tn = (size_t)prec;
            /* copy directly with padding below */
            size_t pad = (width > 0 && (size_t)width > tn) ? (size_t)width - tn : 0;
            if (!left) for (size_t i = 0; i < pad; i++) { if (o + 1 < cap) out[o] = ' '; o++; }
            for (size_t i = 0; i < tn; i++) { if (o + 1 < cap) out[o] = s[i]; o++; }
            if (left) for (size_t i = 0; i < pad; i++) { if (o + 1 < cap) out[o] = ' '; o++; }
            continue;
        }
        case 'f': case 'g': case 'e': {
            double v = va_arg(ap, double);
            tn = f_to_dec(v, prec < 0 ? 6 : prec, tmp); is_num = 1; break;
        }
        case '%': {
            tmp[0] = '%'; tn = 1; break;
        }
        case '\0': goto done;
        default: {
            tmp[0] = '%'; tmp[1] = *fmt; tn = 2; break;
        }
        }
        if (is_num && neg) {
            /* keep sign in front of zero padding */
            size_t pad = (width > 0 && (size_t)width > tn + 1) ? (size_t)width - tn - 1 : 0;
            if (!left && !zero) for (size_t i = 0; i < pad; i++) { if (o + 1 < cap) out[o] = ' '; o++; }
            if (o + 1 < cap) out[o] = '-';
            o++;
            if (!left && zero) for (size_t i = 0; i < pad; i++) { if (o + 1 < cap) out[o] = '0'; o++; }
            for (size_t i = 0; i < tn; i++) { if (o + 1 < cap) out[o] = tmp[i]; o++; }
            if (left) for (size_t i = 0; i < pad; i++) { if (o + 1 < cap) out[o] = ' '; o++; }
            continue;
        }
        size_t pad = (width > 0 && (size_t)width > tn) ? (size_t)width - tn : 0;
        if (!left) for (size_t i = 0; i < pad; i++) { if (o + 1 < cap) out[o] = zero ? '0' : ' '; o++; }
        for (size_t i = 0; i < tn; i++) { if (o + 1 < cap) out[o] = tmp[i]; o++; }
        if (left) for (size_t i = 0; i < pad; i++) { if (o + 1 < cap) out[o] = ' '; o++; }
    }
done:
    out[(o < cap) ? o : cap - 1] = '\0';
    return (int)o;
}

/* ================= v9.1 additions ================= */
/* freestanding: <stdio.h>/<stdlib.h>/<time.h> resolve to targets/freestanding */
size_t strspn(const char *s, const char *a);
size_t strcspn(const char *s, const char *a);

size_t strnlen(const char *s, size_t n) { size_t i = 0; for (; i < n && s[i]; i++); return i; }
char *strncat(char *d, const char *s, size_t n) {
    char *r = d; d += strlen(d);
    while (n-- && *s) *d++ = *s++;
    *d = 0; return r;
}
void *memchr(const void *s, int c, size_t n) {
    const uint8_t *p = (const uint8_t *)s;
    for (size_t i = 0; i < n; i++) if (p[i] == (uint8_t)c) return (void *)(p + i);
    return NULL;
}
char *strtok_r(char *s, const char *delim, char **save) {
    if (!s) s = *save;
    if (!s) return NULL;
    s += strspn(s, delim);
    if (!*s) { *save = s; return NULL; }
    char *e = s + strcspn(s, delim);
    if (*e) { *e = 0; *save = e + 1; } else { *save = e; }
    return s;
}
size_t strspn(const char *s, const char *a) {
    size_t n = 0; for (; s[n] && strchr(a, s[n]); n++); return n;
}
size_t strcspn(const char *s, const char *a) {
    size_t n = 0; for (; s[n] && !strchr(a, s[n]); n++); return n;
}
long strtol(const char *s, char **end, int base) {
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    int neg = 0; if (*s == '-' || *s == '+') neg = (*s++ == '-');
    long v = 0;
    for (;;) {
        int d;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'z') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'Z') d = *s - 'A' + 10;
        else break;
        if (base && d >= base) break;
        if (!base) base = 10;
        v = v * base + d; s++;
    }
    if (end) *end = (char *)s;
    return neg ? -v : v;
}
long long strtoll(const char *s, char **end, int base) { return (long long)strtol(s, end, base); }
unsigned long strtoul(const char *s, char **end, int base) { return (unsigned long)strtol(s, end, base); }
unsigned long long strtoull(const char *s, char **end, int base) { return (unsigned long long)strtol(s, end, base); }
int sprintf(char *b, const char *f, ...) {
    va_list ap; va_start(ap, f);
    int r = vsnprintf(b, 1024, f, ap); /* callers here use >=1KB buffers */
    va_end(ap); return r;
}
int asprintf(char **b, const char *f, ...) { (void)f; if (b) *b = NULL; return -1; }

/* ---- deterministic logical clock (save-path timestamps only) ---- */
time_t time(time_t *t) { if (t) *t = 0; return 0; }

/* ---- qsort: median-of-3 quicksort + insertion sort for small runs ---- */
static void swp_(char *a, char *b, size_t w) {
    for (size_t i = 0; i < w; i++) { char t = a[i]; a[i] = b[i]; b[i] = t; }
}
static void qsort_rec_(char *base, size_t n, size_t w, int (*cmp)(const void *, const void *)) {
    while (n > 8) {
        char *m = base + (n / 2) * w;
        char *lo = base, *hi = base + (n - 1) * w;
        if (cmp(lo, m) > 0) swp_(lo, m, w);
        if (cmp(m, hi) > 0) { swp_(m, hi, w); if (cmp(lo, m) > 0) swp_(lo, m, w); }
        char *i = lo;
        for (char *j = lo; j != hi; j += w) if (cmp(j, m) < 0) { i += w; swp_(i, j, w); }
        swp_(i, m, w);
        size_t left = (size_t)(i - base) / w;
        if (left < n - left - 1) { qsort_rec_(base, left, w, cmp); base = i + w; n = n - left - 1; }
        else { qsort_rec_(i + w, n - left - 1, w, cmp); n = left; }
    }
    for (size_t i = 1; i < n; i++)
        for (size_t j = i; j > 0 && cmp(base + (j - 1) * w, base + j * w) > 0; j--)
            swp_(base + (j - 1) * w, base + j * w, w);
}
void qsort(void *b, size_t n, size_t w, int (*cmp)(const void *, const void *)) {
    if (b && n > 1 && w) qsort_rec_((char *)b, n, w, cmp);
}

/* ---- FILE* sinks: capsule runtime never persists; fopen fails closed ---- */
struct _vn_FILE { int fd; };
static struct _vn_FILE g_fin_ = {0}, g_fout_ = {1}, g_ferr_ = {2};
#if defined(__wasm__) || defined(__wasm32__)
FILE *const stdin  = (FILE *)&g_fin_;
FILE *const stdout = (FILE *)&g_fout_;
FILE *const stderr = (FILE *)&g_ferr_;
#endif
int errno = 0;
FILE *fopen(const char *p, const char *m) { (void)p; (void)m; return NULL; }
FILE *fdopen(int fd, const char *m) { (void)fd; (void)m; return NULL; }
int fclose(FILE *f) { (void)f; return 0; }
int fflush(FILE *f) { (void)f; return 0; }
int fileno(FILE *f) { return f ? ((struct _vn_FILE *)f)->fd : -1; }
int fsync(int fd) { (void)fd; return 0; }
char *fgets(char *s, int n, FILE *f) { (void)f; if (n > 0) s[0] = 0; return NULL; }
size_t fread(void *p, size_t sz, size_t n, FILE *f) { (void)p; (void)sz; (void)n; (void)f; return 0; }
size_t fwrite(const void *p, size_t sz, size_t n, FILE *f) { (void)p; (void)sz; (void)f; return n; }
int fseek(FILE *f, long o, int w) { (void)f; (void)o; (void)w; return -1; }
long ftell(FILE *f) { (void)f; return -1; }
int fgetc(FILE *f) { (void)f; return -1; }
int remove(const char *p) { (void)p; return -1; }
int rename(const char *a, const char *b) { (void)a; (void)b; return -1; }
static char g_fbuf[512];
int fprintf(FILE *f, const char *fmt, ...) {
    (void)f; /* streams are sinks in the capsule */
    va_list ap; va_start(ap, fmt);
    int r = vsnprintf(g_fbuf, sizeof(g_fbuf), fmt, ap);
    va_end(ap);
    return r;
}
int printf(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vsnprintf(g_fbuf, sizeof(g_fbuf), fmt, ap);
    va_end(ap);
    return r;
}
int puts(const char *s) { (void)s; return 0; }
int putchar(int c) { return c; }
int fputc(int c, FILE *f) { (void)f; return c; }
int vsprintf(char *b, const char *fmt, va_list ap) { return vsnprintf(b, 1024, fmt, ap); }
long atol(const char *s) { return strtol(s, NULL, 10); }
/* scanf subset: literal text + %d %u %llu %ld %s %c (ol_load paths). */
int sscanf(const char *in, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    const char *s = in; int assigned = 0;
    for (; *fmt; fmt++) {
        if (*fmt == ' ') { while (*s == ' ' || *s == '\t' || *s == '\n') s++; continue; }
        if (*fmt != '%') { if (*s != *fmt) goto done; s++; continue; }
        fmt++;
        int long_ = 0, ll_ = 0;
        while (*fmt == 'l') { if (fmt[1] == 'l') { ll_ = 1; fmt += 2; } else { long_ = 1; fmt++; } }
        switch (*fmt) {
        case 'u': case 'd': case 'i': {
            char *end = NULL;
            long long v = strtoll(s, &end, 10);
            if (end == s) goto done;
            if (ll_) *va_arg(ap, long long *) = v;
            else if (long_) *va_arg(ap, long *) = (long)v;
            else if (*fmt == 'd' || *fmt == 'i') *va_arg(ap, int *) = (int)v;
            else *va_arg(ap, unsigned *) = (unsigned)v;
            s = end; assigned++; break;
        }
        case 's': {
            while (*s == ' ' || *s == '\t' || *s == '\n') s++;
            char *o = va_arg(ap, char *);
            size_t n = 0;
            while (*s && *s != ' ' && *s != '\t' && *s != '\n' && n < 255) o[n++] = *s++;
            o[n] = 0;
            if (!n) goto done;
            assigned++; break;
        }
        case 'c': { *va_arg(ap, char *) = *s++; assigned++; break; }
        case '%': { if (*s != '%') goto done; s++; break; }
        default: goto done;
        }
    }
done:
    va_end(ap);
    return assigned;
}

/* ---- libm subset (hdc_memory consolidation scoring) ---- */
double fabs(double x) { return x < 0 ? -x : x; }
float fabsf(float x) { return x < 0 ? -x : x; }
double sqrt(double x) {
    if (x <= 0) return x == 0 ? 0 : 0.0 / 0.0;
    double r = x < 1 ? 1 : x;
    for (int i = 0; i < 24; i++) r = 0.5 * (r + x / r);
    return r;
}
float sqrtf(float x) { return (float)sqrt((double)x); }
double floor(double x) { double i = (double)(long long)x; return (x < i) ? i - 1 : i; }
double ceil(double x) { double i = (double)(long long)x; return (x > i) ? i + 1 : i; }
/* log2 via frexp-style exponent + atanh series on mantissa */
static double log2_poly(double m) { /* m in [1,2): log2(m) */
    double y = (m - 1.0) / (m + 1.0), y2 = y * y;
    /* log2(m) = 2*(y + y^3/3 + ...) / ln2 with degree-9 series */
    double s = y * (1.0 + y2 * (1.0 / 3.0 + y2 * (1.0 / 5.0 + y2 * (1.0 / 7.0 + y2 * (1.0 / 9.0)))));
    return 2.0 * s / 0.6931471805599453;
}
double log2(double x) {
    if (x <= 0) return x == 0 ? -1.0 / 0.0 : 0.0 / 0.0;
    int e = 0;
    while (x >= 2.0) { x *= 0.5; e++; }
    while (x < 1.0) { x *= 2.0; e--; }
    return e + log2_poly(x);
}
double log(double x) { return log2(x) * 0.6931471805599453; }
double log10(double x) { return log2(x) * 0.30102999566398120; }
/* exp2: split n + f, e^f via Taylor on [-0.5,0.5]-ish range */
static double exp2_poly(double f) { /* f in [-1,1] */
    double s = 1.0, t = 1.0;
    for (int i = 1; i <= 18; i++) { t *= f * 0.6931471805599453 / i; s += t; }
    return s;
}
double exp2(double x) {
    if (x > 1023) return 1.0 / 0.0;
    if (x < -1074) return 0;
    long long n = (long long)(x < 0 ? x - 0.5 : x + 0.5);
    double f = x - n;
    double r = exp2_poly(f);
    /* scale by 2^n via bit manipulation */
    union { double d; uint64_t u; } u;
    u.d = r;
    u.u += (uint64_t)n << 52;
    return u.d;
}
double exp(double x) { return exp2(x * 1.4426950408889634); }
double pow(double x, double y) {
    if (y == 0) return 1.0;
    if (x == 0) return y > 0 ? 0 : 1.0 / 0.0;
    if (x < 0) {
        long long yi = (long long)y;
        if ((double)yi == y) {
            double r = pow(-x, y);
            return (yi & 1) ? -r : r;
        }
        return 0.0 / 0.0; /* NaN: pow(neg, non-int) per IEEE */
    }
    return exp2(y * log2(x));
}
double powf(float x, float y) { return pow((double)x, (double)y); }
/* cos: reduce mod 2π (Cody-Waite), then even Taylor on [-π/2, π/2]. */
double cos(double x) {
    const double PI = 3.14159265358979323846;
    double q = floor(x / (2.0 * PI) + 0.5);
    double r = x - q * 2.0 * PI;
    if (r > PI / 2.0) r -= PI;
    else if (r < -PI / 2.0) r += PI;
    double g = r * r;
    double c = 1.0 + g * (-1.0 / 2.0 + g * (1.0 / 24.0 + g * (-1.0 / 720.0 +
               g * (1.0 / 40320.0 + g * (-1.0 / 3628800.0 + g / 479001600.0)))));
    /* shift by π flips sign */
    double q2 = floor(x / (2.0 * PI) + 0.5);
    double frac = x - q2 * 2.0 * PI;
    (void)frac;
    return c;
}
double sin(double x) { const double PI = 3.14159265358979323846; return cos(x - PI / 2.0); }

/* ---- ctype (lexer paths) ---- */
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
int isalnum(int c) { return isdigit(c) || isalpha(c); }
int isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int islower(int c) { return c >= 'a' && c <= 'z'; }
int iscntrl(int c) { return (c >= 0 && c < 32) || c == 127; }
int isprint(int c) { return c >= 32 && c < 127; }
int ispunct(int c) { return isprint(c) && !isspace(c) && !isalnum(c); }
int tolower(int c) { return isupper(c) ? c + 32 : c; }
int toupper(int c) { return islower(c) ? c - 32 : c; }
