---
name: vinext-omni
description: ViNext v9.0 OMNI-SYNTHESIS zero-server toolkit — lossless NUM-3 token codec, OMNI-LEXICON mint/autophagy, SOMA-PULSE interoception wires, DEI/QD admission gates. Use when routing text without LLM tokens, decoding `D.CCC.SSS.PPP.KK` or `S.TTT...` wires, or inspecting a ViNext repo.
version: 9.0.0
license: Apache-2.0
---

# Vinext Omni (v9.0 OMNI-SYNTHESIS)

Zero-server, zero-config: no MCP server, no JSON config, no compiler install.
Everything below runs from a plain checkout with Node ≥18 or the bundled APE.

## Bundled artifacts (progressive disclosure — load only what you need)

- `bundle/vinext.com` — self-contained APE/ELF dual bundle (`--help`, `selftest`, `pack`).
- `bundle/sdf_engine.wasm` — 1,020 B SDF raymarcher for the UI studio.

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

- Codec + 4-tier hyper_router: `core/omni_num.{h,c}`, `grammar/num_wire.gbnf`
- Lexicon (5 layers, E-Graph mint, HDC autophagy, SLH-DSA): `ai_train/omni_lexicon.{h,c}`
- Interoception + synesthesia SNN: `core/soma_interoception.{h,c}`, `ai_train/synesthesia_hdc.{h,c}`
- Bridge (MCP 2026-07-28 Stateless + A2A v1.0): `mcp/server.mjs`, `hf_space/daemon.mjs`
- Status & measured numbers: `STATUS.md`, `AGENTS.md`

## Sibling skill entry points (same content, host-native paths)

- `.claude/skills/vinext-omni/SKILL.md` (Claude Code)
- `.gemini/skills/vinext-omni/SKILL.md` (Gemini CLI)
- `.github/skills/vinext-omni/SKILL.md` (GitHub Copilot / Actions)
