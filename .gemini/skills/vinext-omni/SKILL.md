---
name: vinext-omni
description: Host entry point for ViNext v9.0 OMNI-SYNTHESIS (NUM-3 codec, OMNI-LEXICON, SOMA-PULSE). Loads the canonical skill at .agents/skills/vinext-omni/SKILL.md.
---

# Vinext Omni — host entry

Canonical skill (progressive disclosure root):
[`../../../.agents/skills/vinext-omni/SKILL.md`](../../../.agents/skills/vinext-omni/SKILL.md)

Read that file first; it links to the `core/`, `ai_train/`, `mcp/` deep references
and the bundled APE + WASM under `.agents/skills/vinext-omni/bundle/`.

v9.1 capsule: `.agents/skills/vinext-omni/run.sh <selftest|verify|decode|lex>` — native APE first, silent wasm fallback (0 imports).


## ViNext v12.0 OMEGA MULTIVERSE (six cores)

Native tool: `build/vinext_v12_tool` (behind `./vinext <cmd>` and the
`vinext_*` MCP tools). All cores are C11, 0 malloc, fixed pools; crypto
reuses FIPS 202 SHA3/SHAKE (`security/sha3.c`) and FIPS 205
SLH-DSA-SHAKE-128f (`security/pq_sig.c`) unchanged.

- **qdice** — `security/q_entropy.{h,c}`, `./vinext qdice --sides N --count K`:
  multi-source physical jitter (RDTSC/CNTVCT + monotonic clocks + L1 cache
  contention) → NIST SP 800-90B gate (RCT / APT / 3rd-derivative stuck test,
  fail-closed `QE_E_FROZEN` on cloned/frozen clocks) → SHAKE-256 conditioning
  → Lemire unbiased faces d2..d1000 → anti-reroll hash chain → SLH-DSA VNM1
  receipt. Capsule: `dist/vinext_qdice.wasm` (589 B, 0 imports) +
  `dist/vinext_qdice.h` single header (`make qdice-wasm`).
- **vacuum-sea** — `core/vacuum_sea.{h,c}`: ZX spider-graph rewriting
  (fusion / H-cancel / H-pair) fused with a bond-4 Q15 MPS over a 128-qubit
  bitset sea (exact 8 KiB tensor store, SVD truncation accounted).
- **hyper-space** — `core/hyper_space.{h,c}`: octonion 8D (Fano table),
  CGA R^(4,1) (null points, spheres, meet circles, motors) and HDC-2048
  NUM-8 — strictly integer (Q16), 0 float.
- **world-tree** — `core/world_tree.{h,c}`: persistent CoW Merkle-HDC DAG;
  O(1) forks share the pool, propagate rebuilds only the descendant cone,
  categorical lenses with computed GetPut/PutGet/PutPut laws.
- **causal-weaver** — `core/causal_weaver.{h,c}`: bi-temporal events
  (valid vs transaction time from q_entropy), `state_at` replay, what-if
  counterfactuals recomputing only the affected cone (<1 ms at pool size),
  do-interventions. What-if == brute-force replay is property-tested.
- **multiverse-law** — `core/multiverse_law.{h,c}`: `.vn` world laws
  (`@require`/`@require_once`/`@ensure`) → LIA+ BV dual-theory SMT verdicts
  (reusing `core/smt.c`) → conformal-risk CRC gate (alpha=0.01) → GWP-1.0
  packets signed SLH-DSA and bound to the law digest.

MCP: `vinext_qdice`, `vinext_vacuum_sea`, `vinext_hyper_space`,
`vinext_world_tree`, `vinext_causal_weaver`, `vinext_multiverse_law`
(in `mcp/server.mjs`). Tests: `make test` (C suite `tests/test_v12_core.c`
+ node suite `tests/test_v12_suite.mjs`), `make asan` runs the C suite
under ASan/UBSan. Measured numbers: `OMEGA_V12_AUDIT.md`.
