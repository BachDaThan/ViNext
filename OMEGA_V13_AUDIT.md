# ViNext v13.0 OMEGA AEGIS & HYPER-SUBSTRATE — Audit Report

Branch `arena/2e5f1b1f-vinext`, base `main` after v12.0. Three fused
subsystems, all C11, all functional (no stubs), reusing the v12 cores
(`hyper_space`, `vacuum_sea`, `world_tree`, `causal_weaver`,
`multiverse_law`, `q_entropy`) plus `security/heracles.c`,
`core/smocq_cov.c`, the entropy approach of `compression/entropy.c`,
`security/pq_sig.c` (SLH-DSA) and `ai_train/hdc_memory.c` (FlashDB v2
link surface). Discipline preserved: 0-malloc hot paths, 0-float C11
cores (grep-enforced incl. floating literals in code), Sandbox vs
GitHub Actions CI measurements kept strictly separate per `AGENTS.md`.

## 1. Per-module approach comparison (4 viewpoints)

Viewpoints: **Ascetics** (minimalism, fixed memory, zero deps),
**Expansionists** (scale, expressiveness), **Wardens** (fail-closed
safety, auditability), **Synthesists** (composability with the tree).

### 1.1 `core/vhsr_router.{h,c}` — hyper-space tool routing + code mode
| Approach | Verdict |
|---|---|
| A. TF-IDF/cosine float vectors over tool descriptions | Rejected: float banned in core; corpus must cross the JS/C boundary and stay in sync by hand. |
| B. Remote embedding-model routing | Rejected: network egress, nondeterministic, unusable offline/in-capsule. |
| C. **Chosen:** HDC-2048 integer hypervectors (name+keywords → token PRNG vectors → majority bundle, order-free bag-of-tokens) + popcnt Hamming Top-3; code-mode programs law-vetted (dual SMT + CRC α=0.01) before any dispatch, SLH-DSA VNM1 receipt after. |

Measured routing quality (sandbox): dice query → `vinext_qdice`
(ham 472 vs next >900), scan query → `vinext_file_scan` (446),
sandbox query → `vinext_chrono_sandbox` (290), zx query →
`vinext_vacuum_sea` (378), world-tree query → `vinext_world_tree`
(274). Scan-only latency best-of-6 = **935 ns** (<1 µs target met for
the table scan itself, x86 `popcnt` path with portable fallback);
query encode averages ~11.2 µs on this 2-vCPU sandbox — reported
as-is, no blanket <1 µs claim for the full route.

### 1.2 `security/file_guard.{h,c}` — VAZE offline file guard
| Approach | Verdict |
|---|---|
| A. Cloud AV signature lookup | Rejected: egress, stale, unbounded. |
| B. Float entropy (`compression/entropy.c` `shannon_entropy_bpb`) at face value | Rejected for this core: v13 discipline is 0-float; **the same Shannon approach** is kept but recomputed in Q16 fixed point (known-value tests: 0 / 65536 / 524288). |
| C. **Chosen:** static magic+deep-payload sweep (PE via e_lfanew→`PE\0\0`, ELF class/data check, DEX header, script tags, ZIP EOCD), sliding-block Q16 entropy, MalHDC-2048 fingerprint vs canonical known-bad templates, 10 CAPA-style rules, SHA3-256 + optional SLH-DSA sidecar verify, VI/EN explain + VNM1 receipt. |

Measured (sandbox): 4 KiB synthetic PDF+PE polyglot → verdict
MALICIOUS risk 75% in **820 µs** (<1 ms), embedded PE offset exact;
clean PDF → CLEAN risk 0; pure PE with `.exe` → CLEAN (honest format
is not flagged); PE bytes named `.pdf` → mismatch flagged.

### 1.3 `security/chrono_sandbox.{h,c}` — time-travel sandbox
| Approach | Verdict |
|---|---|
| A. QEMU/VM detonation | Rejected at this layer: images/devices, not embeddable, slow. |
| B. ptrace/seccomp host tracing | Rejected: kernel-dependent, cannot virtualise time, unsafe. |
| C. **Chosen:** in-memory virtual-op interpreter fusing HERACLES cfg guard-verify + digest-sealed CoW checkpoint/rollback (5 dirty-tracked pages, tamper → `CS_E_FAULT`), smocq_cov equivalence proof of the dilation accounting, causal_weaver bi-temporal op log, q_entropy physical bracketing, world_tree environment forks, honey-twin Temp/Run-key/sockets, multiverse-law CRC gate. Both-environment runs diff executed-op masks to expose sandbox-evading payloads. |

Measured (sandbox): `sizeof(cs_sandbox_t)` = **19,664 B ≤ 64 KiB**
(static-asserted); SLEEP 5000 ms → virtual 5.0e9 ns vs ~190 µs real
(dilation ×1000 ≈ 2.6e7); hidden-payload program: sandbox-env skips
3 ops, bare-env exposes them, EXEC of a written file faults and
heals via rollback (rollbacks=1, causal_violations=0,
wt_verify_all=0); honeypot-only program → CRC BLOCKED.

## 2. Changed files

New: `core/vhsr_router.{h,c}`, `security/file_guard.{h,c}`,
`security/chrono_sandbox.{h,c}`, `core/vinext_v13_tool.c`,
`tests/test_v13_core.c` (98 checks), `tests/test_v13_suite.mjs`,
`OMEGA_V13_AUDIT.md`.

Modified: `Makefile` (`V13_SRC`, `vinext_v13_tool` rule, test/asan
recipes, banner), `vinext` (route/code-exec/scan-file/sandbox-run),
`mcp/server.mjs` (+4 tools = 37, VHSR deferred `tools/list` via
`params._meta.vhsr_query`, initialize `_meta.vhsr`, dispatch to
`build/vinext_v13_tool`), `mcp/agent-card.json` + `mcp/agent.json{,.pk,.slhsig}`
(version **13.0.0**, tools_count **37**, re-signed SLH-DSA),
`mcp/test_mcp.mjs` (37-tool + VHSR assertions), 4× Skill `SKILL.md`
(v13.0 section; `.agents` version 13.0.0),
`.github/workflows/release-omega.yml` (B5 also builds/selftests
`vinext_v13_tool`), `README.md` + `STATUS.md` (v13.0 header blocks,
v12.0-and-below preserved), and version/tool-count pins in
`tests/test_v{10,31,103,104,105}_suite.mjs` (12.0.0→13.0.0, 33→37)
with the usual treatment (no other test semantics changed).

## 3. Sandbox measurements (Arena sandbox, GCC 12.2, Node 22.22, 2 vCPU)

- `make test` — **PASS** (5m54s wall). v13 portion:
  `V13-CORE checks=98 failures=0`, `V13-SELFTEST failures=0 tools=37`,
  node suite all-pass (route/code-exec live+deny/scan-file/sandbox-run/
  discipline greps/MCP 37 + deferred list). `mcp/test_mcp.mjs` PASS
  standalone once `genesis_cli`/`genesis_compiler` are built (they are
  built by `make all` in the full run).
- `make asan` — **PASS** (6m06s incl. `test_v13_core_asan`).
- `-O3 -Wall -Wextra -Werror`: vhsr_router/file_guard/chrono_sandbox
  compile clean; v13 tool selftest passes at `-O3`.
- Sizes (honest): `build/vinext_v13_tool` @`-O2` = **206,624 B**,
  @`-O3` = 308,040 B — this is a composite tool binary linking ten+
  cores; the ≤150 KB budget in `AGENTS.md` applies to
  `genesis_compiler`, which is unchanged. PT_LOAD MemSiz sum @`-O2` =
  **863,377 B ≤ 1.2 MB** (after trimming the scan buffer to 256 KiB;
  an earlier 1 MiB buffer measured 1,649,817 B and was reduced).
- Route: scan best-of-6 **935 ns** (C test), node-measured scan
  1.9–13.7 µs on first calls (warm-up); encode avg ~11.2 µs.
- VAZE: 4 KiB polyglot scan **820 µs** (<1 ms); 27 B clean PDF
  ~489 µs first-call (template fingerprint build included).
- Chrono: state **19,664 B**; dilation example virt 5.0e9 ns vs
  real ~190 µs (×1000 ≈ 2.6e7).
- Environment note: `gpt-tokenizer@4.1.2` installed `--no-save`
  exactly as `.github/workflows/ci.yml` (same as v12; proven
  unrelated to v13 code).

## 4. GitHub Actions CI measurements

Measured via `gh run view` on PR #47 (head `dc7baee`) — kept strictly
separate from §3 Sandbox numbers (different machines/toolchains):

- **Genesis Guardian Bot (CI & Verification)** — run `52459898308`:
  ✓ *Build, Self-Host Bootstrap & 9-Dir Tests* in **7m10s**;
  ✓ *ASan + UBSan Safety Audit* in **4m33s**;
  ✓ *Android Launcher APK (4 ABIs)* in **1m36s**.
- **ViNext Voice SDK native** — run `52459898205`: ✓ `android-arm`
  **38s**, ✓ `host-c11` **10s**.

CI installs `gpt-tokenizer@4.1.2 --no-save` before the test step
exactly as mirrored in Sandbox §3. PR #47 was **not** auto-merged;
it awaits human review per the v13.0 task instruction.

## 5. Self-verification loop (3 rounds used)

- **Round 1:** code-mode gate initially denied everything
  (`@ensure` not entailed → `ML_GATE_DENY_INCONSISTENT`) → law made
  entailment-true; route query sensitivity to word order → bag-of-
  tokens bundle + fixed tie vector (order-free property test added);
  receipt verify convention (`QE_OK`=0) confirmed against source.
- **Round 2:** include-path normalization to the v12 relative style;
  scan timing honesty (popcnt fast path with arch guard: 26 µs →
  935 ns best); node discipline grep false-positive on `alpha=0.01`
  inside a string literal → strings stripped for the literal check.
- **Round 3:** full `make test` + `make asan` green; `-O3` recheck;
  PT_LOAD trimmed under 1.2 MB; launcher smokes (`./vinext route`,
  `./vinext sandbox-run -`) green; MCP JSON-RPC incl. VHSR deferred
  list green (37 tools).
