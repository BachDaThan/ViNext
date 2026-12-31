---
name: vinext-omni
description: ViNext v14.2 toolkit: adaptive VHSR 40 tools, scope gate, NUM-3, Secret Shield, HITL gate, browser firewall. Use for repo tasks.
version: 14.2.0
license: Apache-2.0
---

# Vinext Omni (v9.0 OMNI-SYNTHESIS)

Zero-server, zero-config: no MCP server, no JSON config, no compiler install.
Everything below runs from a plain checkout with Node ≥18 or the bundled APE.

## Bundled artifacts (progressive disclosure — load only what you need)

- `bundle/vinext.com` — self-contained APE/ELF dual bundle (`--help`, `selftest`, `pack`).
- `bundle/sdf_engine.wasm` — 1,020 B SDF raymarcher for the UI studio.
- `vinext_omni.component.wasm` — v9.1 sandbox capsule (<150 KB, 0 imports):
  NUM-3 + SOMA + OMNI-LEXICON seeds + SLH-DSA-SHAKE-128f verify.
- `vinext-omni-capsule.com` — v9.1 APE capsule (<450 KB) with offline lexicon
  verify, headless SDF `.ppm` and Vietnamese 6-tone TTS `.wav` previews.
- `vinext_omni_seed.v9l` + `root_pk.hex` + `root_sig.slhsig` — Kolmogorov-HDC
  lexicon tail for offline fail-closed verification.

<!-- EVOLVE-BLOCK id=capsule_dispatch params={"epsilon":20,"preferred":"native","fallback":"wasm"} -->
## v9.1 capsule dispatch (env-adaptive, zero-config)

```sh
.agents/skills/vinext-omni/run.sh selftest     # or: .agents/skills/vinext-omni/run.sh ...
.agents/skills/vinext-omni/run.sh verify
.agents/skills/vinext-omni/run.sh decode num3 1.778.000.012.83
.agents/skills/vinext-omni/run.sh lex code_ast
```

1. **Native first** — `./vinext-omni-capsule.com <cmd>` (ELF/PE, no extraction
   step beyond the APE stub's tmp exec).
2. **Silent wasm fallback** — if exec is blocked (ChatGPT/Claude/E2B sandboxes),
   the same commands run through `capsule_wasm.mjs` → `vinext_omni.component.wasm`
   (Node ≥18; Wasmtime-compatible module, Core Wasm 1.0 / WASI 0.3 hosts).
   Fail-closed: any tamper of lexicon/signature returns non-zero.

<!-- /EVOLVE-BLOCK -->
## Wire formats (the two contracts you must not guess)

- **NUM-3**: `D.CCC.SSS.PPP.KK` — domain `0..15`, concept/structure/param `000..999`,
  `KK` = two chained Verhoeff digits (fail-closed). Handles add `~LLL.NNN`.
- **SOMA-PULSE**: `S.TTT.EEE.HHH.PPP.FFF.BBB.D` — 7 fields + mod-10 checksum,
  `TTT = temp_centi/10 + 500` (−500.0..+499.0 °C×10 domain).

## Zero-config entry points (copy-paste)

```sh
node -e "import('./mcp/server.mjs').then(m=>console.log(m.num3Encode({domain:1,concept:200,structure:3,param:42})))"
node -e "import('./mcp/server.mjs').then(m=>console.log(JSON.stringify(m.num3Decode('1.200.003.042.43'))))"
node mcp/test_mcp.mjs          # 27-tool self-check
make test                      # full C11 suite (NUM-3, lexicon, DEI, SOMA)
```

## Deep references (load on demand)

<!-- EVOLVE-BLOCK id=route_strategy params={"epsilon":15,"preferred":"T0-local","on_error":"escalate-tier"} -->
- Codec + 4-tier hyper_router: `core/omni_num.{h,c}`, `grammar/num_wire.gbnf`
- EVOLVE-BLOCK meta-harness: execution error traces re-optimize the
  tool-calling strategy of each marked block (see `scripts/evolve_block.mjs`,
  C bandit in `hyper_router_block_*`).
<!-- /EVOLVE-BLOCK -->
- Lexicon (5 layers, E-Graph mint, HDC autophagy, SLH-DSA): `ai_train/omni_lexicon.{h,c}`
- Interoception + synesthesia SNN: `core/soma_interoception.{h,c}`, `ai_train/synesthesia_hdc.{h,c}`
- Bridge (MCP 2026-07-28 Stateless + A2A v1.0): `mcp/server.mjs`, `hf_space/daemon.mjs`
- Capsule (v9.1): `targets/omni_wasm_capsule.c`, `targets/omni_capsule_tool.c`,
  `targets/offline_delta.c`, `scripts/build_omni_wasm.sh`
- Status & measured numbers: `STATUS.md`, `AGENTS.md`

## Sibling skill entry points (same content, host-native paths)

- `.claude/skills/vinext-omni/SKILL.md` (Claude Code)
- `.gemini/skills/vinext-omni/SKILL.md` (Gemini CLI)
- `.github/skills/vinext-omni/SKILL.md` (GitHub Copilot / Actions)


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


## ViNext v13.0 OMEGA AEGIS & HYPER-SUBSTRATE

Native tool: `build/vinext_v13_tool` (behind `./vinext route|code-exec|scan-file|sandbox-run`
and MCP tools `vinext_route`, `vinext_code_mode`, `vinext_file_scan`,
`vinext_chrono_sandbox` — 37 total). All new cores C11, 0 malloc hot path,
0 float; crypto reuses FIPS 202 SHA3/SHAKE + FIPS 205 SLH-DSA unchanged.

- **VHSR router** (`core/vhsr_router.{h,c}`): HDC-2048 hypervectors hash all
  37 MCP tools into a static RAM table; Top-3 routing by Hamming distance
  (`tools/list` accepts `params._meta.vhsr_query` for deferred loading).
  `vinext code-exec` runs `.vn` Programmatic Tool Calling steps (≤16 KiB
  static buffer) after multiverse-law vetting (dual SMT + CRC α=0.01;
  denied programs execute nothing), ending with a SLH-DSA `VNM1` receipt.
- **VAZE file guard** (`security/file_guard.{h,c}`, `./vinext scan-file`):
  magic-spoof + polyglot/embedded PE/ELF/DEX/script scan, sliding Q16
  Shannon entropy, MalHDC-2048 fingerprint vs known templates, CAPA-style
  rules, SHA3-256/SLH-DSA sidecar checks, VI/EN explanation + `VNM1` receipt.
- **Chrono-Sandbox** (`security/chrono_sandbox.{h,c}`, `./vinext sandbox-run`):
  ≤64 KiB static state fusing HERACLES guard verify + CoW rollback,
  smocq_cov dilation proof, causal_weaver bi-temporal log, q_entropy
  physical clock, world_tree env forks, honey-twin Temp/registry/sockets
  and the multiverse-law CRC gate; both-environment runs expose payloads
  hidden behind sandbox checks.

Tests: `make test` (C suite `tests/test_v13_core.c` + node suite
`tests/test_v13_suite.mjs`), `make asan` runs the C suite under
ASan/UBSan. Measured numbers (Sandbox vs CI kept separate):
`OMEGA_V13_AUDIT.md`.


## ViNext v14.0 OMEGA SOVEREIGN

Native tool: `build/vinext_v14_tool` (MCP tools `vinext_secret_redact`,
`vinext_approve_action`, `vinext_browser_act` — 40 total). All new cores
C11, 0 malloc hot path, 0 float; crypto reuses FIPS 202 SHA3/SHAKE +
FIPS 205 SLH-DSA unchanged.

- **Secret Shield** (`security/secret_shield.{h,c}`): 0-malloc 1-pass
  state-machine scanner emitting `[REDACTED:<TYPE>]` for `sk-*`, `ghp_*`,
  `github_pat_*`, `hf_*`, `AIza*`, `Bearer`, high-entropy KEYVAL near
  key/secret/token/pass, internal IPv4, `/home/*`, `C:\Users\*`.
  NUM-3 / SOMA-PULSE / `GWP1|...` wire formats pass byte-identical.
  Gate C1 fires before `hlm_dag` Warm/Cold tier writes (count-only probe,
  staged rescan, fail-closed `-2` on truncation); gate C2 before MCP
  `structuredContent` (REDACT_TRUNCATED envelope, never half-shielded).
- **Approval Gate** (`core/approval_gate.{h,c}`): sensitive commands
  (`money_*`, `msg_*`, `file_write_outside_sandbox`, `browser_auth_action`,
  `exec_shell`) enter `GATE_PENDING_APPROVAL`, freeze state into the
  `chrono_sandbox` CoW snapshot, and commit only on a one-time 6-digit
  Verhoeff check digit over a SHA3-256 nonce (300 s TTL, 3 attempts,
  watchdog timeout) — wrong/expired code atomically rolls back.
- **Browser Actuator** (`targets/browser_actuator.{h,c}`): Set-of-Mark +
  TOON table compression (measured >75% token cut on attribute-heavy UI
  snapshots) with a DOM Prompt-Injection Firewall isolating `display:none`
  / background-colored text / meta-override channels (`[ISOLATED:HIDDEN:n]`,
  verdict CLEAN/SUSPICIOUS/HOSTILE).

Tests: `make test` (C suite `tests/test_v14_core.c` + node suite
`tests/test_v14_suite.mjs` incl. C↔JS shield cross-check), `make asan`.
Measured numbers (Sandbox vs CI kept separate): `OMEGA_V14_AUDIT.md`.


## ViNext v14.2 ADAPTIVE SWARM & DYNAMIC VHSR

Everything from v14.0 stays; the router itself becomes adaptive
(`core/vhsr_router.{h,c}`, still C11, 0 malloc hot path, 0 float).

- **Per-tool capability mask** — every one of the 40 HDC-2048 entries
  carries `uint32_t scope_mask` with `SCOPE_NET`, `SCOPE_FS_WRITE`,
  `SCOPE_CRYPTO`, `SCOPE_BROWSER`, `SCOPE_SANDBOX`, `SCOPE_READONLY`;
  the datum comes from one audited table (`vhsr_scope_of`) so both the
  37-tool v13 registry and the 40-tool v14 registry share it.
- **Pre-flight scope gate** — `vhsr_route_adaptive(reg, query,
  allowed_scope_mask, confidence_threshold)` drops every tool whose
  capability leaves the grant **before** any ranking, so a read-only
  caller never sees a write/delete tool at any rank. A grant of `0`
  means the safe `SCOPE_READONLY` default; an all-rejected grant fails
  closed with `n = 0`.
- **Dynamic Top-K** — rank by ascending Hamming distance, then: rank-1
  `ham <= confidence_threshold` → return **exactly Top-3** (token
  saving); otherwise the query is ambiguous → widen to **Top-5** so a
  target that lands at rank 4-5 is never missed, with
  `confidence_q15 = (2048 - ham1) * 32767 / 2048`. Default threshold
  `VHSR_CONF_HAM = 700` (measured: sharp intents 274..690, vague
  837..978, multi-intent 707..903).
- **MCP** — `tools/list` accepts `params._meta.vhsr_query` **and**
  `params._meta.allowed_scope` (name list, integer mask, `readonly`,
  `all`; an unknown token fails closed to `readonly`);
  `params._meta.vhsr_threshold` overrides the confidence edge. The
  `vinext_route` tool takes `query`, `allowed_scope`, `threshold`.
  CLI: `build/vinext_v14_tool route "<q>" [--scope=readonly|all|0xNN]
  [--threshold=N]` prints `window= widened= confidence_q15= threshold=
  scope_mask= scope_rejected= scan_ns=`.

Tests: `make test` (C `tests/test_v14_core.c` section
`[vhsr_adaptive]` + node `tests/test_v14_suite.mjs` §"v14.2 adaptive
Top-K window"), `make asan`. Measured numbers (sandbox vs CI kept
separate): `OMEGA_V14_AUDIT.md`.
