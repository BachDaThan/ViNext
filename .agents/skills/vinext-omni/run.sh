#!/usr/bin/env bash
# ViNext v9.1 — zero-config capsule dispatcher (SKILL.md, Progressive Disclosure).
#
# Strategy (documented in SKILL.md):
#   1. Try the native APE capsule first:  ./vinext-omni-capsule.com <cmd> ...
#      (ELF on Linux, PE32+ on Windows, POSIX shell stub everywhere)
#   2. On exec-block (sandboxed ChatGPT/Claude/E2B/Node/Wasmtime hosts that
#      refuse ELF/PE) or missing binary — SILENT fallback to the portable
#      WebAssembly capsule via Node (or Wasmtime if present):
#        node capsule_wasm.mjs <cmd> ...
#
# Zero config: no MCP server, no JSON, no compiler install, no network.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
CMD="${1:-selftest}"
shift || true

# --- 1) native APE capsule (fast path) -----------------------------------
for cand in "$DIR/vinext-omni-capsule.com" "$DIR/bundle/vinext-omni-capsule.com" \
            "./vinext-omni-capsule.com" "./build/dist/vinext-omni-capsule.com"; do
    if [ -f "$cand" ] && [ -x "$cand" ]; then
        if out="$("$cand" "$CMD" "$@" 2>/dev/null)"; then
            printf '%s\n' "$out"
            exit 0
        fi
        # exec blocked / unsupported architecture → fall through silently
        break
    fi
done

# --- 2) silent wasm fallback ---------------------------------------------
if command -v node >/dev/null 2>&1; then
    exec node "$DIR/capsule_wasm.mjs" "$CMD" "$@"
fi
if command -v wasmtime >/dev/null 2>&1 && [ -f "$DIR/vinext_omni.component.wasm" ]; then
    # Wasmtime has no built-in CLI binding for our exports; use its WASI-free
    # module via `wasmtime run` only if a runner script exists — else fail closed.
    :
fi
echo "vinext-omni: no runnable capsule (ELF exec blocked and node/wasmtime missing)" >&2
exit 1
