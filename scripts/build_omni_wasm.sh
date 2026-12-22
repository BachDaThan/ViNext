#!/usr/bin/env bash
# scripts/build_omni_wasm.sh — build vinext_omni.component.wasm (v9.1 Item 1).
# Requires the `ziglang` PyPI wheel (bundled zig compiler — no LLVM/GCC install).
#   python3 -m venv /tmp/zigenv && /tmp/zigenv/bin/pip install ziglang
# Regenerates the selfcheck hash first (native helper), then the wasm, then the
# component envelope (core module + custom section `vinext.wit`, per the repo's
# vn_transpile convention). Fails if size >= 150 KiB (gate: <150 KB).
set -euo pipefail
cd "$(dirname "$0")/.."
ZIGPY="${ZIGPY:-/tmp/zigenv/bin/python}"
OUT_CORE="build/vinext_omni.core.wasm"
OUT="build/vinext_omni.component.wasm"
SRCS="targets/omni_wasm_capsule.c targets/wasm_shim.c core/omni_num.c core/soma_interoception.c
ai_train/omni_lexicon.c security/mfotl_media.c ai_train/hdc_memory.c core/egraph.c core/smt.c
ai_train/hdc.c security/sha3.c security/pq_sig.c compression/entropy.c"
FLAGS="-target wasm32-freestanding -nostdlib -O2 -g0 -ffunction-sections -fdata-sections
-Wl,--gc-sections -Wl,--no-entry -Wl,-z,stack-size=131072 -I. -Itargets/freestanding"
mkdir -p build

# 1) native helper: verify/regenerate the embedded index selfcheck hash
gcc -O1 -I. -DNATIVE_HELPER -o build/omni_wasm_index targets/omni_wasm_capsule.c \
  core/omni_num.c core/soma_interoception.c ai_train/omni_lexicon.c security/mfotl_media.c \
  ai_train/hdc_memory.c core/egraph.c core/smt.c ai_train/hdc.c security/sha3.c \
  security/pq_sig.c compression/entropy.c -lm -w
IDX_LINE="$(build/omni_wasm_index)"
echo "selfcheck: $IDX_LINE"
EXPECT="$(grep -oE '[0-9a-f]{64}' targets/omni_wasm_capsule.c | head -1)"
ACTUAL="$(echo "$IDX_LINE" | sed 's/.*sha3=//')"
if [ "${#EXPECT}" -ge 6 ] && [ "$EXPECT" != "$ACTUAL" ]; then
  echo "FATAL: embedded selfcheck hash stale ($EXPECT != $ACTUAL)" >&2
  echo "  update the g_index_sha3 literal in targets/omni_wasm_capsule.c" >&2
  exit 1
fi

# 2) wasm core module (0 imports, freestanding)
"$ZIGPY" -m ziglang cc $FLAGS $SRCS -o "$OUT_CORE"

# 3) component envelope: core + custom section vinext.wit (UTF-8 WIT text)
python3 - "$OUT_CORE" "$OUT" <<'PY'
import sys
core = open(sys.argv[1], 'rb').read()
def leb(n):
    out = bytearray()
    while True:
        b = n & 0x7f; n >>= 7
        out.append(b | 0x80 if n else b)
        if not n: break
    return bytes(out)
WIT = b'''package vinext:omni@0.1.0;
interface capsule {
  omni-init: func() -> s32;
  omni-num3-decode: func(len: s32) -> s32;
  omni-num3-encode: func(domain: s32, concept: s32, structure: s32, param: s32) -> s32;
  omni-soma-decode: func(len: s32) -> s32;
  omni-soma-encode: func(soph: s32, temp: s32, energy: s32, heart: s32, pressure: s32, frag: s32, battery: s32) -> s32;
  omni-lexicon-lookup: func(len: s32) -> s32;
  omni-lexicon-count: func() -> s32;
  omni-lexicon-index: func() -> s32;
  omni-lexicon-selfcheck: func() -> s32;
  omni-slh-verify: func(msg-len: s32) -> s32;
  omni-pk-base: func() -> s32;
  omni-sig-base: func() -> s32;
  omni-msg-base: func() -> s32;
  omni-in-base: func() -> s32;
  omni-out-base: func() -> s32;
}
'''
name = b'vinext.wit'
payload = leb(len(name)) + name + leb(len(WIT)) + WIT
sec = bytes([0]) + leb(len(payload)) + payload
open(sys.argv[2], 'wb').write(core + sec)
print('component:', len(core) + len(sec), 'bytes')
PY
SIZE=$(stat -c %s "$OUT")
if [ "$SIZE" -ge 153600 ]; then
  echo "FATAL: $OUT = $SIZE B >= 150 KiB gate" >&2; exit 1
fi
echo "OK: $OUT = $SIZE B (<150 KiB)"
# ship copy for the skill bundle / capsule pack (committed artifact)
cp "$OUT" .agents/skills/vinext-omni/vinext_omni.component.wasm
