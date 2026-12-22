#!/usr/bin/env bash
# ViNext v10.1 — self-provisioned sandbox toolchain (/tmp/tools).
#
# Downloads REAL toolchains from hosts the sandbox allows (PyPI wheels +
# GitHub API/release metadata) and installs shims on PATH:
#   zig      0.17.1  (PyPI `ziglang` wheel)  -> real PE32+ cross builds
#   wasmtime 51.x    (PyPI `wasmtime` wheel) -> real WASM execution
#   qemu-user         — see GATE (h) below: honest skipped_unavailable
#
# GATES (honesty contract):
#   (g) zig present       -> native PE32+ buildable (native_pe:1)
#   (h) qemu-user present -> only when a prebuilt binary can be fetched
#       from an allowed host; github release assets redirect to
#       objects.githubusercontent.com which the sandbox blocks, and
#       PyPI/npm ship no qemu-user-static -> recorded skipped_unavailable.
# Never fabricate a pass: every missing tool stays skipped_unavailable
# and is NEVER counted as pass (directive item 1).
set -u

TOOLS=/tmp/tools
BIN="$TOOLS/bin"
mkdir -p "$BIN"

echo "[provision] tools dir: $TOOLS"

# ---- zig (PyPI wheel, works without root / PEP-668) -------------------
if [ -x "$BIN/zig" ] && "$BIN/zig" version >/dev/null 2>&1; then
  echo "[provision] zig already present: $("$BIN/zig" version)"
else
  echo "[provision] installing ziglang wheel into $TOOLS/venv"
  python3 -m venv "$TOOLS/venv" 2>/dev/null || true
  "$TOOLS/venv/bin/pip" install --quiet ziglang wasmtime || {
    echo "[provision] pip install failed (network?)" >&2
  }
  cat > "$BIN/zig" <<'EOF'
#!/bin/sh
exec /tmp/tools/venv/bin/python -m ziglang "$@"
EOF
  cat > "$BIN/wasmtime" <<'EOF'
#!/bin/sh
exec /tmp/tools/venv/bin/python /home/user/ViNext/scripts/wasmtime_shim.py "$@"
EOF
  chmod +x "$BIN/zig" "$BIN/wasmtime"
fi

"$BIN/zig" version 2>/dev/null && echo "[provision] (g) zig OK -> native_pe:1 possible" \
  || echo "[provision] (g) zig MISSING -> native_pe stays skipped_unavailable"

# ---- wasmtime ----------------------------------------------------------
if "$BIN/wasmtime" 2>&1 | grep -q usage; then
  echo "[provision] wasmtime shim OK -> real wasm execution"
else
  echo "[provision] wasmtime MISSING -> wasm run stays skipped_unavailable"
fi

# ---- qemu-user (honest attempt, allowed hosts only) --------------------
QEMU_OK=0
for url in \
  "https://github.com/multiarch/qemu-user-static/releases/download/v7.2.0-1/qemu-x86_64-static" \
  "https://github.com/multiarch/qemu-user-static/releases/download/v7.2.0-1/qemu-arm-static"; do
  name=$(basename "$url")
  # release assets redirect to objects.githubusercontent.com — blocked in
  # this sandbox; probe and record instead of pretending.
  code=$(curl -s -m 20 -o "$BIN/$name" -w "%{http_code}" -L "$url" 2>/dev/null || echo 000)
  if [ "$code" = "200" ] && [ -s "$BIN/$name" ] && head -c4 "$BIN/$name" | grep -q $'\x7fELF'; then
    chmod +x "$BIN/$name"
    QEMU_OK=1
  else
    rm -f "$BIN/$name"
  fi
done
if [ "$QEMU_OK" = "1" ]; then
  echo "[provision] qemu-user installed"
else
  echo "[provision] (h) qemu-user UNAVAILABLE (github asset redirect " \
       "blocked; pypi/npm ship none) -> skipped_unavailable (not a pass)"
fi

echo "[provision] done. Add to PATH: export PATH=$BIN:\$PATH"
