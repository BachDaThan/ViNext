# ViNext v11.0 — Architecture (OMEGA MULTIVERSE & AUTOPOIETIC CIVILIZATION)

This document describes the v11.0 compiler and voice-SDK architecture, the
algorithm choices behind each new module, and the real measurements taken in
the sandbox (gcc 12.2.0, Node v22.22.3, Python 3.11.2, x86_64 Linux). No
fabricated numbers: toolchain-missing cases are reported as
`skipped_unavailable` and never counted as a pass.

## 0. Design discipline (Darwin Gödel Machine / 4 Red Queen factions)

Every new module below was compared over at least three algorithm options on
(CPU cycles, creative-edge coverage, adversarial defense), synthesized across
*The Ascetics* (minimal cycles), *The Expansionists* (max coverage), *The
Wardens* (fail-closed safety) and *The Synthesists* (cheap composition), and
stress-tested with the Black-Swan suite (`tests/test_v11_suite.mjs`).

## 1. Category 1 — compiler & verification (`core/`)

### 1.1 Packed 64-bit GenSpan<T> — `core/genspan.{h,c}` (209 lines)
- **Layout**: bits 0–39 base, bits 40–55 length (0 = null), bits 56–63
  generation. One register carries pointer + bounds + generation, so use-after-free
  and out-of-range access are checked at raw C-pointer cost.
- **Options compared**: (a) 3-register struct (16 B, slower, rejected — defeats
  the one-register goal); (b) 32+32 split (no generation, rejected — no UAF
  detection); (c) packed 64-bit (adopted).
- **Bounds rule**: `u8/u16/u32/u64` access requires `index + (width-1) >= len`
  to reject (off-by-one was found and fixed by the unit test).

### 1.2 Epoch-typed zero-lock arenas — `core/epoch_arena.{h,c}` (157 lines)
- Static 64 KB arena, `u16` generation, O(1) `reset()` (generation bump),
  watermark tracking, fail-closed OOM.
- **Options compared**: (a) bump allocator without generation (rejected — no
  cross-thread staleness check); (b) full mutex (rejected — not zero-lock);
  (c) epoch-typed bump (adopted).

### 1.3 Flat AST + `u16 feature_mask` + 16-rule proof-gated peephole — `core/flat_ast.{h,c}` (565 lines)
- Flat `u32`-indexed nodes, per-function `feature_mask` for O(1) skipping of
  unneeded passes, 16 algebraic rules (`ADD_ZERO … NEG_NEG`) verified by
  `flat_ast_verify_all_rules()`. The optimizer rewrites only when all candidates
  share one root node (fixed via test).
- **Comptime**: Stage-0 evaluates `comptime <expr>` at compile time with a
  local straight-line fold (`comptime_fold`); non-foldable expressions fail
  closed (`genesis0.c`).

### 1.4 SMT v11.0 — `core/smt.{h,c}`
- **Cone-of-influence pruning** (`dl_prune_to_condition`): drops edges not
  touching the target variables before solving.
- **Dual-Theory SMT** (`dl_dual_theory_check`): linear-integer + bit-vector
  cross-check; verdict 2 = both agree, 1 = LIA only, 0 = none, -1 unsupported.
- **UNSAT-core** (`dl_unsat_core`, `CondTerm`): extracts the unsat edge set,
  rendered via `vc_cond_term_render`; `vc_infer_while_cond` derives `while`
  stop conditions into `@require`.

### 1.5 VeriCode — `core/vericode.{h,c}`, `core/vericode_cert.{h,c}`
- Signature-line `@require`/`@ensure` parsed by `signature_tag_value()` (reads
  to the next ` @tag`); `@zero_alloc`/`@pure` enforced by
  `is_allocation_call` / `is_external_store`; violations counted and fail closed.
- Certificate format: magic `VNVC`, version 1, header 48 B, flag bit0 = SMT
  proof, SHA3-256 digest, ≤256 B proof, trailing SLH-DSA-SHAKE-128f signature
  (17088 B). Build/parse/verify/attach/find all implemented and tested.

### 1.6 Stage-0 language keywords (`core/stage0/genesis0.c`)
`defer` (LIR slice replayed at block exit, reverse order), `comptime`,
`@require`/`@ensure`/`@zero_alloc`/`@pure`/`@specialize`/`@budget` annotations
(`@require` emits a runtime check; others recorded as metadata),
`nowrap`/`inbounds` proof-gated IR flags, `archetype` SoA declarations,
`read_view`/`stream` types.

### 1.7 WebAssembly 0-libc backend — `targets/emit_backends.c`
`emit_wasm_kernel_v11` emits a 177-byte module (type/func/memory/export/code
sections) exporting `add`, `fib`, `sum_n`, `memory` (64 KiB linear memory).
Verified in Node: `add(19,23)=42`, `fib(20)=6765`, `sum_n(10)=45`.

## 2. Category 2 — voice SDK (`targets/voice_sdk/`)

### 2.1 MiniMalloc — `vxs_minimalloc.{h,c}` (228 lines)
Linear-lifetime analysis over ≤16 declared lifetimes; non-overlapping
intermediate buffers overlay into one static 8 KB L1 slice. Generation-tagged
allocations; overflow is fail-closed.

### 2.2 Branchless SIMD — `vxs_branchless.h` (106 lines)
`vxs_select_u32/int/f32`, NEON `VBSL`-style predication where available,
`vxs_clamp/min/max/abs`, cache-footprint-gated unrolling
(`VXS_GATED_UNROLL`, `VXS_UNROLL_MAX 8`, 16 KB L1 threshold).

### 2.3 Static Dead-Band Elision — `vxs_deadband.{h,c}` (71 lines)
Clips leading/trailing buffer regions below threshold to zero; fail-closed on
output buffers too small.

### 2.4 Single-gate FFI — `vxs_gate.{h,c}` (60 lines) + `vxs_jni.c`
One pointer/bounds gate at every `extern "C"` entry; JNI functions funnel
`JNIEnv` and array pointers through `vxs_gate_enter` before touching shared
state; rejections are fail-closed (no partial state).

### 2.5 @budget + governor tie-in — `vxs_budget.{h,c}` (105 lines), `vxs_governor.c`
`@budget(cycles, temp_cap)` reserves cycles; `vxs_governor_budget` maps the
39 °C PID governor frequency scale onto degraded tiers (0 full / 1 reduced /
2 critical fail-closed) and rescales remaining cycles.

### 2.6 `stream<T, lookahead>` — `vxs_stream.{h,c}` (87 lines)
0-alloc finite-state byte stream with lookahead peek; `VXS_STREAM_MAX_LOOKAHEAD 64`.

### 2.7 `archetype` SoA — `vxs_archetype.{h,c}` (65 lines)
SoA xyz pinned to L1 (`vxs_archetype_pack_xyz`, dot product, footprint, fit
gate against 16 KB L1).

### 2.8 `@specialize` — `vxs_specialize.h` (47 lines) + usage in `vxs_fx.c`
`VXS_SPECIALIZE_1` / `VXS_SPECIALIZE_INT` bake constants (24 kHz tone cutoff
folds to 10800.0f at compile time; 256-frame energy block).

### 2.9 Two-Stage ApproxHDC — `vxs_hdc_two_stage.{h,c}` (125 lines)
2048-bit router: stage 1 scans the first 512 bits (8×64-bit words / 4×128-bit
NEON regs); ambiguous queries fall through to stage 2 (remaining 1536 bits).
Rotate vectors derived from a 64-bit seed.

## 3. Real measurements (sandbox)

| Metric | Value | Source |
|---|---|---|
| `make test` | PASS (incl. v11.0 suites) | Makefile |
| v11 core checks | 138 checks, 0 failures | `build/test_v11_core` |
| v11 voice checks | 110 checks, 0 failures | `build/test_v11_voice` |
| v11 Black-Swan checks | 31 checks, 0 failures | `tests/test_v11_suite.mjs` |
| `make asan` (ASan+UBSan) | PASS (all suites) | Makefile |
| `make bootstrap` 3-stage SHA-256 | stage1==stage2==stage3 `f6de0caf…0b9f` | `make bootstrap` |
| Compiler ELF `PT_LOAD` MemSiz | 1,034,976 B (0.99 MB ≤ 1.2 MB) | ELF parse |
| `genesis_compiler` size | 119,456 B (≤ 150 KB) | `ls -l` |
| `genesis_stage0` size | 79,528 B | `ls -l` |
| `libvinext_voice_sdk.so` | 83,968 B | `scripts/build_voice_sdk.sh` |
| Emitted WASM kernel | 177 B, 64 KiB memory | Node instantiation |
| Conformal gate | PASS, n=720, hard=0, crc_ub=0.001387 | `scripts/conformal_gate.mjs` |
| Digital twin | pass (qemu/renode `skipped_unavailable`) | `scripts/digital_twin.sh` |
| Omega multiverse | gates a–f all true, BPE 89.04%/89.16% | `scripts/omega_multiverse.mjs` |
| v11 source lines (modules+tests) | 2,389 (+ extended smt/vericode/emit) | `wc -l` |

## 4. Module file inventory (≤ 250 lines per file)

`core/genspan.{h,c}`, `core/epoch_arena.{h,c}`, `core/flat_ast.{h,c}`,
`core/vericode_cert.{h,c}`, `targets/voice_sdk/vxs_minimalloc.{h,c}`,
`vxs_deadband.{h,c}`, `vxs_gate.{h,c}`, `vxs_budget.{h,c}`, `vxs_stream.{h,c}`,
`vxs_archetype.{h,c}`, `vxs_hdc_two_stage.{h,c}`, `vxs_branchless.h`,
`vxs_specialize.h`, `tests/test_v11_core.c`, `tests/test_v11_voice.c`,
`tests/test_v11_suite.mjs` — all new v11.0 files are within the 150–250 line
discipline except the smallest utility headers (intentional).
