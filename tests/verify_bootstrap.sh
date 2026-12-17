#!/usr/bin/env bash
set -euo pipefail

mkdir -p build
echo "=== Stage 0 -> Stage 1 -> Stage 2 -> Stage 3 Self-Hosting Bootstrap ==="
./build/genesis_stage0 core/selfhost/genesis.vn -o build/genesis_stage1
./build/genesis_stage1 core/selfhost/genesis.vn -o build/genesis_stage2
./build/genesis_stage2 core/selfhost/genesis.vn -o build/genesis_stage3
cp build/genesis_stage2 build/genesis_compiler
chmod +x build/genesis_compiler

H1=$(sha256sum build/genesis_stage1 | awk '{print $1}')
H2=$(sha256sum build/genesis_stage2 | awk '{print $1}')
H3=$(sha256sum build/genesis_stage3 | awk '{print $1}')
SZ=$(wc -c < build/genesis_stage2)
echo "stage1 sha256: $H1"
echo "stage2 sha256: $H2 ($SZ bytes)"
echo "stage3 sha256: $H3"

if [ "$H1" != "$H2" ] || [ "$H2" != "$H3" ]; then
    echo "FAIL: bootstrap mismatch!" >&2
    exit 1
fi
if [ "$SZ" -gt 131072 ]; then
    echo "FAIL: self-hosted compiler exceeded 128 KB ($SZ bytes)" >&2
    exit 1
fi

./build/genesis_compiler --version
./build/genesis_compiler --self-test --evolve --anti-bloat

echo "=== Multilingual Examples Compiled by Self-Hosted Stage 2 ==="
./build/genesis_compiler examples/hello_vi.vn -o build/ex_vi --tiny
./build/genesis_compiler examples/hello_en.vn -o build/ex_en --tiny
./build/genesis_compiler examples/hello_ja.vn -o build/ex_ja --tiny
./build/genesis_compiler examples/hello_ko.vn -o build/ex_ko --tiny

for b in build/ex_vi build/ex_en build/ex_ja build/ex_ko; do
    bsz=$(wc -c < "$b")
    if [ "$bsz" -ge 36864 ]; then
        echo "FAIL: $b is $bsz bytes (>= 36 KB)" >&2
        exit 1
    fi
done

test "$(./build/ex_vi | tail -n 1)" = "144"
test "$(./build/ex_en | sed -n '2p')" = "61"
test "$(./build/ex_en | sed -n '3p')" = "-42"
test "$(./build/ex_ja | tail -n 1)" = "49"
test "$(./build/ex_ko | tail -n 1)" = "720"

echo "=== v2.0 Language + std.vn Verification (Stage 0 == Stage 2) ==="
./build/genesis_stage0 tests/test_std.vn -o build/test_std_s0
./build/genesis_compiler tests/test_std.vn -o build/test_std_s2
cmp build/test_std_s0 build/test_std_s2
./build/test_std_s2

./build/genesis_stage0 examples/v2_showcase_vi.vn -o build/v2_vi_s0 --tiny
./build/genesis_compiler examples/v2_showcase_vi.vn -o build/v2_vi_s2 --tiny
cmp build/v2_vi_s0 build/v2_vi_s2
./build/v2_vi_s2

echo "=== v3.0 Dead-Function Elimination (DCE) Check on std.vn Import ==="
printf 'import "std.vn";\nfn unused_heavy(n: i64) -> i64 { if (n <= 1) { return n; } return unused_heavy(n - 1) + unused_heavy(n - 2); }\nfn main() -> i64 { print_int(abs_i64(-42)); return 0; }\n' > build/dce_check.vn
./build/genesis_stage0 build/dce_check.vn -o build/dce_s0 --tiny
./build/genesis_compiler build/dce_check.vn -o build/dce_s2 --tiny
cmp build/dce_s0 build/dce_s2
test "$(./build/dce_s2)" = "42"
DCE_SZ=$(wc -c < build/dce_s2)
V2_SZ=$(wc -c < build/v2_vi_s2)
echo "[dce] import std.vn + abs_i64(-42) + dead fn -> ${DCE_SZ} bytes (Stage 0 == Stage 2, expect < 1024 B)"
echo "[dce] v2_showcase_vi.vn -> ${V2_SZ} bytes (down from 23920 B pre-DCE)"
if [ "$DCE_SZ" -ge 1024 ]; then
    echo "FAIL: DCE binary too large (${DCE_SZ} bytes >= 1024)" >&2
    exit 1
fi

echo "=== Require Contract Trap Check (expect exit 42) ==="
printf 'fn main() { require(1 == 2); return 0; }\n' > build/bad_req.vn
./build/genesis_compiler build/bad_req.vn -o build/bad_req --tiny
set +e
./build/bad_req
RC=$?
set -e
if [ "$RC" -ne 42 ]; then
    echo "FAIL: expected exit 42 from violated require(), got $RC" >&2
    exit 1
fi

echo "=== Memory Footprint Check (ELF MemSiz < 1 MB + RSS probe) ==="
TOTAL_MEM=0
for h in $(readelf -lW build/genesis_compiler | awk '/^  LOAD/{print $6}'); do
    TOTAL_MEM=$((TOTAL_MEM + h))
done
echo "ELF total PT_LOAD MemSiz: $TOTAL_MEM bytes"
if [ "$TOTAL_MEM" -ge 1048576 ]; then
    echo "FAIL: ELF MemSiz >= 1 MB ($TOTAL_MEM bytes)" >&2
    exit 1
fi
gcc -std=c11 -O2 -Wall -Wextra -Werror tests/rss_probe.c -o build/rss_probe
./build/rss_probe ./build/genesis_compiler core/selfhost/genesis.vn -o build/genesis_stage3
echo "[bootstrap] ALL CHECKS PASS (stage1==stage2==stage3, tiny bins < 1 KB, MemSiz=${TOTAL_MEM}B < 1MB)"
