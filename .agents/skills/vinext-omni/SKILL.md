---
name: vinext-omni
description: ViNext v9.0 OMNI-SYNTHESIS zero-server toolkit — lossless NUM-3 token codec, OMNI-LEXICON mint/autophagy, SOMA-PULSE interoception wires, DEI/QD admission gates. Use when routing text without LLM tokens, decoding `D.CCC.SSS.PPP.KK` or `S.TTT...` wires, or inspecting a ViNext repo.
version: 10.1.0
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
