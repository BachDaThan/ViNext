#ifndef VINEXT_FFI_RUNTIME_H
#define VINEXT_FFI_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v4.0 — Cross-Platform Dynamic C-ABI FFI Runtime
 * Host bridge complementing pure-ViNext core/ffi_loader.vn:
 *  - POSIX: dlopen / dlsym / dlclose (.so / .dylib)
 *  - Windows: LoadLibraryA / GetProcAddress / FreeLibrary (.dll)
 *  - Zero-dependency declaration parser & ELF64 export inspector
 */
#define VN_FFI_MAX_LIBS 32
#define VN_FFI_MAX_ARGS 6

typedef enum {
    FFI_TY_VOID = 0,
    FFI_TY_I64  = 1,
    FFI_TY_PTR  = 2,
    FFI_TY_F64  = 3
} vn_ffi_type_t;

typedef struct {
    char          name[64];
    char          lib[128];
    vn_ffi_type_t ret;
    int           nargs;
    vn_ffi_type_t args[VN_FFI_MAX_ARGS];
} vn_ffi_sig_t;

typedef struct {
    void *handles[VN_FFI_MAX_LIBS];
    char  names[VN_FFI_MAX_LIBS][128];
    int   count;
} vn_ffi_ctx_t;

void    vn_ffi_init(vn_ffi_ctx_t *ctx);
void    vn_ffi_shutdown(vn_ffi_ctx_t *ctx);
int     vn_ffi_open(vn_ffi_ctx_t *ctx, const char *path);
void   *vn_ffi_sym(vn_ffi_ctx_t *ctx, int lib_id, const char *symbol);
int     vn_ffi_close(vn_ffi_ctx_t *ctx, int lib_id);
int     vn_ffi_invoke_i64(void *fn_ptr, int nargs, const int64_t *args, int64_t *ret_out);
int     vn_ffi_invoke_f64_1(void *fn_ptr, double a, double *ret_out);
int     vn_ffi_invoke_f64_2(void *fn_ptr, double a, double b, double *ret_out);
int     vn_ffi_parse_decl(const char *decl, vn_ffi_sig_t *sig_out);
int     vn_ffi_inspect_elf_exports(const char *path, char names[][64], int max_names);

#endif
