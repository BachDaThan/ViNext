#include "ffi_runtime.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

void vn_ffi_init(vn_ffi_ctx_t *ctx) {
    if (ctx) memset(ctx, 0, sizeof(*ctx));
}

void vn_ffi_shutdown(vn_ffi_ctx_t *ctx) {
    if (!ctx) return;
    for (int i = 0; i < VN_FFI_MAX_LIBS; i++) {
        if (ctx->handles[i]) {
#ifdef _WIN32
            FreeLibrary((HMODULE)ctx->handles[i]);
#else
            dlclose(ctx->handles[i]);
#endif
            ctx->handles[i] = NULL;
            ctx->names[i][0] = '\0';
        }
    }
    ctx->count = 0;
}

int vn_ffi_open(vn_ffi_ctx_t *ctx, const char *path) {
    if (!ctx || !path || !path[0]) return -1;
    int slot = -1;
    for (int i = 0; i < VN_FFI_MAX_LIBS; i++) {
        if (!ctx->handles[i]) { slot = i; break; }
    }
    if (slot < 0) return -1;
#ifdef _WIN32
    void *h = (void *)LoadLibraryA(path);
#else
    void *h = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
#endif
    if (!h) return -1;
    ctx->handles[slot] = h;
    snprintf(ctx->names[slot], sizeof(ctx->names[slot]), "%s", path);
    ctx->count++;
    return slot;
}

void *vn_ffi_sym(vn_ffi_ctx_t *ctx, int lib_id, const char *symbol) {
    if (!ctx || lib_id < 0 || lib_id >= VN_FFI_MAX_LIBS || !ctx->handles[lib_id] || !symbol) return NULL;
#ifdef _WIN32
    FARPROC p = GetProcAddress((HMODULE)ctx->handles[lib_id], symbol);
    void *res = NULL;
    memcpy(&res, &p, sizeof(res));
    return res;
#else
    return dlsym(ctx->handles[lib_id], symbol);
#endif
}

int vn_ffi_close(vn_ffi_ctx_t *ctx, int lib_id) {
    if (!ctx || lib_id < 0 || lib_id >= VN_FFI_MAX_LIBS || !ctx->handles[lib_id]) return -1;
#ifdef _WIN32
    FreeLibrary((HMODULE)ctx->handles[lib_id]);
#else
    dlclose(ctx->handles[lib_id]);
#endif
    ctx->handles[lib_id] = NULL;
    ctx->names[lib_id][0] = '\0';
    if (ctx->count > 0) ctx->count--;
    return 0;
}

typedef int64_t (*fn0_t)(void);
typedef int64_t (*fn1_t)(int64_t);
typedef int64_t (*fn2_t)(int64_t, int64_t);
typedef int64_t (*fn3_t)(int64_t, int64_t, int64_t);
typedef int64_t (*fn4_t)(int64_t, int64_t, int64_t, int64_t);
typedef int64_t (*fn5_t)(int64_t, int64_t, int64_t, int64_t, int64_t);
typedef int64_t (*fn6_t)(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t);
typedef double  (*fd1_t)(double);
typedef double  (*fd2_t)(double, double);

int vn_ffi_invoke_i64(void *fn_ptr, int nargs, const int64_t *args, int64_t *ret_out) {
    if (!fn_ptr || nargs < 0 || nargs > VN_FFI_MAX_ARGS || (nargs > 0 && !args)) return -1;
    int64_t r = 0;
    if (nargs == 0) { fn0_t f; memcpy(&f, &fn_ptr, sizeof(f)); r = f(); }
    else if (nargs == 1) { fn1_t f; memcpy(&f, &fn_ptr, sizeof(f)); r = f(args[0]); }
    else if (nargs == 2) { fn2_t f; memcpy(&f, &fn_ptr, sizeof(f)); r = f(args[0], args[1]); }
    else if (nargs == 3) { fn3_t f; memcpy(&f, &fn_ptr, sizeof(f)); r = f(args[0], args[1], args[2]); }
    else if (nargs == 4) { fn4_t f; memcpy(&f, &fn_ptr, sizeof(f)); r = f(args[0], args[1], args[2], args[3]); }
    else if (nargs == 5) { fn5_t f; memcpy(&f, &fn_ptr, sizeof(f)); r = f(args[0], args[1], args[2], args[3], args[4]); }
    else { fn6_t f; memcpy(&f, &fn_ptr, sizeof(f)); r = f(args[0], args[1], args[2], args[3], args[4], args[5]); }
    if (ret_out) *ret_out = r;
    return 0;
}

int vn_ffi_invoke_f64_1(void *fn_ptr, double a, double *ret_out) {
    if (!fn_ptr) return -1;
    fd1_t f; memcpy(&f, &fn_ptr, sizeof(f));
    double r = f(a);
    if (ret_out) *ret_out = r;
    return 0;
}

int vn_ffi_invoke_f64_2(void *fn_ptr, double a, double b, double *ret_out) {
    if (!fn_ptr) return -1;
    fd2_t f; memcpy(&f, &fn_ptr, sizeof(f));
    double r = f(a, b);
    if (ret_out) *ret_out = r;
    return 0;
}

static vn_ffi_type_t parse_ty(const char *s, size_t n) {
    while (n > 0 && isspace((unsigned char)*s)) { s++; n--; }
    while (n > 0 && isspace((unsigned char)s[n - 1])) n--;
    if (n == 4 && memcmp(s, "void", 4) == 0) return FFI_TY_VOID;
    if (n == 3 && memcmp(s, "f64", 3) == 0) return FFI_TY_F64;
    if ((n == 3 && (memcmp(s, "ptr", 3) == 0 || memcmp(s, "str", 3) == 0))) return FFI_TY_PTR;
    return FFI_TY_I64;
}

int vn_ffi_parse_decl(const char *decl, vn_ffi_sig_t *sig_out) {
    if (!decl || !sig_out) return -1;
    memset(sig_out, 0, sizeof(*sig_out));
    sig_out->ret = FFI_TY_VOID;
    const char *fnp = strstr(decl, "fn ");
    if (!fnp) return -1;
    fnp += 3;
    while (*fnp && isspace((unsigned char)*fnp)) fnp++;
    const char *lp = strchr(fnp, '(');
    const char *rp = lp ? strchr(lp, ')') : NULL;
    if (!lp || !rp || lp == fnp) return -1;
    size_t nl = (size_t)(lp - fnp);
    while (nl > 0 && isspace((unsigned char)fnp[nl - 1])) nl--;
    if (nl == 0 || nl >= sizeof(sig_out->name)) return -1;
    memcpy(sig_out->name, fnp, nl);
    sig_out->name[nl] = '\0';

    const char *p = lp + 1;
    while (p < rp) {
        while (p < rp && isspace((unsigned char)*p)) p++;
        if (p >= rp) break;
        const char *cm = p;
        while (cm < rp && *cm != ',') cm++;
        const char *col = memchr(p, ':', (size_t)(cm - p));
        if (sig_out->nargs < VN_FFI_MAX_ARGS) {
            if (col) sig_out->args[sig_out->nargs++] = parse_ty(col + 1, (size_t)(cm - col - 1));
            else sig_out->args[sig_out->nargs++] = parse_ty(p, (size_t)(cm - p));
        }
        p = (cm < rp) ? cm + 1 : rp;
    }
    const char *arr = strstr(rp + 1, "->");
    const char *from = strstr(rp + 1, "from");
    if (arr && (!from || arr < from)) {
        const char *rs = arr + 2;
        const char *re = from ? from : (rs + strlen(rs));
        while (re > rs && (re[-1] == ';' || isspace((unsigned char)re[-1]))) re--;
        sig_out->ret = parse_ty(rs, (size_t)(re - rs));
    }
    if (from) {
        const char *q1 = strchr(from, '"');
        const char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
        if (q1 && q2 && (size_t)(q2 - q1 - 1) < sizeof(sig_out->lib)) {
            memcpy(sig_out->lib, q1 + 1, (size_t)(q2 - q1 - 1));
            sig_out->lib[q2 - q1 - 1] = '\0';
        }
    }
    return 0;
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }

int vn_ffi_inspect_elf_exports(const char *path, char names[][64], int max_names) {
    if (!path || !names || max_names <= 0) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz < 64 || sz > 16 * 1024 * 1024) { fclose(f); return -1; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return -1; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return -1; }
    fclose(f);
    size_t n = (size_t)sz;
    if (memcmp(buf, "\x7f""ELF", 4) != 0 || buf[4] != 2) { free(buf); return -1; }

    uint64_t shoff = rd64(buf + 40);
    uint16_t shent = rd16(buf + 58);
    uint16_t shnum = rd16(buf + 60);
    int found = 0;
    for (uint16_t i = 0; i < shnum; i++) {
        uint64_t off = shoff + (uint64_t)i * shent;
        if (off + 64 > n) break;
        if (rd32(buf + off + 4) != 11 /* SHT_DYNSYM */) continue;
        uint64_t sym_off = rd64(buf + off + 24);
        uint64_t sym_sz  = rd64(buf + off + 32);
        uint32_t link    = rd32(buf + off + 40);
        if (link >= shnum) continue;
        uint64_t loff = shoff + (uint64_t)link * shent;
        if (loff + 64 > n) continue;
        uint64_t str_off = rd64(buf + loff + 24);
        uint64_t str_sz  = rd64(buf + loff + 32);
        for (uint64_t so = 0; so + 24 <= sym_sz && sym_off + so + 24 <= n; so += 24) {
            const uint8_t *sym = buf + sym_off + so;
            uint32_t st_name = rd32(sym);
            uint8_t  st_info = sym[4];
            uint16_t st_shndx = rd16(sym + 6);
            uint8_t  bind = st_info >> 4;
            uint8_t  type = st_info & 0xf;
            if (st_shndx == 0 || (bind != 1 && bind != 2) || type != 2 /* STT_FUNC */) continue;
            if (st_name == 0 || st_name >= str_sz || str_off + st_name >= n) continue;
            if (found < max_names) {
                size_t k = 0;
                while (k < 63 && str_off + st_name + k < n && buf[str_off + st_name + k] != 0) {
                    names[found][k] = (char)buf[str_off + st_name + k];
                    k++;
                }
                names[found][k] = '\0';
                found++;
            }
        }
    }
    free(buf);
    return found;
}
