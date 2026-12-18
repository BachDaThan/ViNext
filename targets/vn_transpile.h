/*
 * ViNext v5.0 — Universal Official-Language Backend Emitter
 * Parses multilingual ViNext source (EN/VI/JA/KO) into a typed AST, runs basic
 * static checks (undefined callee warning, arity, loop break/continue), and
 * emits clean target artifacts directly from the verified AST:
 *   - C11       (--emit c)    : portable -Wall -Wextra -Werror C11
 *   - Safe Rust (--emit rust) : #![forbid(unsafe_code)] idiomatic Rust
 *   - TypeScript(--emit ts)   : strict TypeScript w/ BigInt.asIntN(64) parity
 *   - WASI 0.3  (--emit wasi) : WIT package + valid core .wasm + component envelope
 */
#ifndef VINEXT_TRANSPILE_H
#define VINEXT_TRANSPILE_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    VN_EMIT_C = 0,
    VN_EMIT_RUST = 1,
    VN_EMIT_TS = 2,
    VN_EMIT_WASI = 3
} vn_emit_target_t;

typedef struct {
    int  ok;
    int  fn_count;
    int  struct_count;
    int  const_count;
    int  wasm_fn_count;
    size_t wasm_bytes;
    size_t component_bytes;
    char error[256];
} vn_emit_result_t;

/* Transpile ViNext source into a newly malloc'd string (caller frees) for C/Rust/TS,
 * or WIT text for VN_EMIT_WASI. For VN_EMIT_WASI, also writes sibling `.wasm` and
 * `.component.wasm` when `wasm_out_path` / `comp_out_path` are non-NULL. */
char *vn_transpile_source(const char *src, const char *pkg_name,
                          vn_emit_target_t target,
                          const char *wasm_out_path,
                          const char *comp_out_path,
                          vn_emit_result_t *res);

#endif
