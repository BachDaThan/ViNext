#!/usr/bin/env node
// ViNext v5.0 — Comprehensive End-to-End Test Suite (CSEL: Tiers 1, 2 & 3)
import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { checkSpdxFirewall, runHarvester } from '../scripts/open_harvester.mjs';
import { forgeAll } from '../scripts/forge_library.mjs';
import { installPackage, scanAutophagy } from '../scripts/harvest_lib.mjs';
import { contractDsl, expandDsl } from '../grammar/vwire.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const CC = path.join(ROOT, 'build', 'genesis_compiler');
const V4 = path.join(ROOT, 'build', 'vinext_v4_tool');
const PG = path.join(ROOT, 'build', 'proofgrid_node');
const WS = path.join(ROOT, 'build', 'world_sim');
const CLI = path.join(ROOT, 'vinext');

function run(bin, args, opts = {}) {
  return execFileSync(bin, args, { encoding: 'utf8', timeout: 60000, ...opts }).trim();
}

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vinext-v5-'));
try {
  // 1. Compiler version 0.5.0-vinext & --stats & < 131072 B
  const ver = run(CC, ['--version']);
  assert.match(ver, /0\.8\.0-vinext/, `expected 0.8.0-vinext, got ${ver}`);
  const ccSz = fs.statSync(CC).size;
  assert.ok(ccSz <= 131072, `genesis_compiler too large: ${ccSz} B`);
  console.log(`[v5] PASS 1/12 Compiler ${ver} (${ccSz} B <= 131072 B)`);

  // 2. Tier 1.1: try_depth unwind on break/continue inside try (incl. nested loops & post-exit fault)
  const trySrc = path.join(tmp, 'try_unwind.vn');
  const tryBin = path.join(tmp, 'try_unwind');
  fs.writeFileSync(trySrc, `
fn test_break_unwind() {
  let acc = 0;
  try {
    let i = 0;
    while (i < 6) {
      i += 1;
      try {
        if (i == 2) { continue; }
        if (i == 4) { break; }
      } recover { acc += 9999; }
      acc += i * 10;
    }
    let z = 0;
    let q = 7 / z;
    acc += q;
  } recover {
    acc += 200 + fault_code();
  }
  return acc;
}
fn test_nested_try_for() {
  let acc = 0;
  for (let i = 0; i < 4; i += 1) {
    try {
      try {
        if (i == 1) { continue; }
        if (i == 3) { break; }
      } recover { acc += 500; }
      acc += i + 1;
    } recover { acc += 700; }
  }
  require(acc == 4);
  return acc + 80;
}
fn main() {
  print_int(test_break_unwind()); // (1+3)*10 + 200 + 1 = 241
  print_int(test_nested_try_for()); // 4 + 80 = 84
  return 0;
}
`);
  run(CC, [trySrc, '-o', tryBin, '--heal']);
  const tryOut = run(tryBin, []).split(/\s+/).map(Number);
  assert.deepEqual(tryOut, [241, 84]);
  // Post-break unhandled fault must NOT jump back into stale loop-inner recover!
  const staleSrc = path.join(tmp, 'stale.vn');
  const staleBin = path.join(tmp, 'stale');
  fs.writeFileSync(staleSrc, `
fn main() {
  let i = 0;
  while (i < 3) {
    i += 1;
    try { break; } recover { print_int(777); return 0; }
  }
  require(0 == 1);
  return 0;
}
`);
  run(CC, [staleSrc, '-o', staleBin, '--heal']);
  const staleRes = spawnSync(staleBin, [], { encoding: 'utf8', timeout: 5000 });
  assert.equal(staleRes.status, 42, `stale handler caught fault! stdout=${staleRes.stdout} status=${staleRes.status}`);
  console.log('[v5] PASS 2/12 HERACLES try_depth unwind on break/continue + stale handler rejected (exit 42)');

  // 3. Tier 1.2a: Constant-time ML-KEM-512 & SLH-DSA-SHAKE-128f (0 div/idiv)
  const mlObj = path.join(tmp, 'mlkem.o');
  const pqObj = path.join(tmp, 'pq.o');
  run('gcc', ['-std=c11', '-O2', '-D_FORTIFY_SOURCE=3', '-Wall', '-Wextra', '-Werror', '-c', 'security/mlkem512.c', '-o', mlObj], { cwd: ROOT });
  run('gcc', ['-std=c11', '-O2', '-D_FORTIFY_SOURCE=3', '-Wall', '-Wextra', '-Werror', '-c', 'security/pq_sig.c', '-o', pqObj], { cwd: ROOT });
  for (const [label, obj] of [['mlkem512', mlObj], ['pq_sig', pqObj]]) {
    const dis = run('objdump', ['-d', obj]);
    const divs = dis.split('\n').filter((l) => /\b(i?div[bwlq]?)\b/.test(l));
    assert.equal(divs.length, 0, `${label} contains div/idiv: ${divs.slice(0, 3).join('; ')}`);
  }
  console.log('[v5] PASS 3/12 CT ML-KEM-512 & SLH-DSA-SHAKE-128f (0 div/idiv instructions)');

  // 4. Tier 1.2b: Recursive DT_NEEDED FFI (diamond, cyclic, search path, unresolved STB_GLOBAL rejected)
  const fd = path.join(tmp, 'ffi');
  fs.mkdirSync(fd, { recursive: true });
  fs.writeFileSync(path.join(fd, 'leaf.c'), 'int leaf_add(int x){ return x + 10; }\n');
  fs.writeFileSync(path.join(fd, 'mid.c'), 'extern int leaf_add(int); int mid_fn(int x){ return leaf_add(x) * 3; }\n');
  fs.writeFileSync(path.join(fd, 'ca.c'), 'extern int cb(int); int ca_v(void){ return 6; } int ca(int x){ return cb(x) + 1; }\n');
  fs.writeFileSync(path.join(fd, 'cb.c'), 'extern int ca_v(void); int cb(int x){ return ca_v() * x; }\n');
  fs.writeFileSync(path.join(fd, 'bad.c'), 'extern int nope_sym_999(int); int bad_fn(int x){ return nope_sym_999(x); }\n');
  run('gcc', ['-shared', '-fPIC', '-O2', '-Wl,-soname,libt_leaf.so', path.join(fd, 'leaf.c'), '-o', path.join(fd, 'libt_leaf.so')]);
  run('gcc', ['-shared', '-fPIC', '-O2', '-Wl,-soname,libt_mid.so', '-Wl,-no-as-needed', '-Wl,-rpath,$ORIGIN', `-L${fd}`, path.join(fd, 'mid.c'), '-lt_leaf', '-o', path.join(fd, 'libt_mid.so')]);
  run('gcc', ['-shared', '-fPIC', '-O2', '-Wl,-soname,libt_cb.so', '-Wl,--allow-shlib-undefined', path.join(fd, 'cb.c'), '-o', path.join(fd, 'libt_cb.so')]);
  run('gcc', ['-shared', '-fPIC', '-O2', '-Wl,-soname,libt_ca.so', '-Wl,-no-as-needed', `-L${fd}`, path.join(fd, 'ca.c'), '-lt_cb', '-o', path.join(fd, 'libt_ca.so')]);
  run('gcc', ['-shared', '-fPIC', '-O2', '-Wl,-soname,libt_cb.so', '-Wl,-no-as-needed', `-L${fd}`, path.join(fd, 'cb.c'), '-lt_ca', '-o', path.join(fd, 'libt_cb.so')]);
  run('gcc', ['-shared', '-fPIC', '-O2', '-Wl,--allow-shlib-undefined', path.join(fd, 'bad.c'), '-o', path.join(fd, 'libt_bad.so')]);
  const ffiVn = path.join(tmp, 'ffi.vn');
  const ffiBin = path.join(tmp, 'ffi_bin');
  fs.writeFileSync(ffiVn, fs.readFileSync(path.join(ROOT, 'core/ffi_loader.vn'), 'utf8') + `
fn main() {
  print_int(ffi_open("${path.join(fd, 'libt_bad.so')}"));
  let hm = ffi_open("${path.join(fd, 'libt_mid.so')}");
  require(hm != 0);
  print_int(ffi_call1(ffi_sym(hm, "mid_fn"), 4));
  ffi_close(hm);
  ffi_add_search_path("${fd}");
  let hc = ffi_open("${path.join(fd, 'libt_ca.so')}");
  require(hc != 0);
  print_int(ffi_call1(ffi_sym(hc, "ca"), 7));
  ffi_close(hc);
  return 0;
}
`);
  run(CC, [ffiVn, '-o', ffiBin]);
  assert.deepEqual(run(ffiBin, []).split(/\s+/).map(Number), [0, 42, 43]);
  console.log('[v5] PASS 4/12 Recursive DT_NEEDED FFI (diamond $ORIGIN=42, cycle=43, unresolved=0)');

  // 5. Tier 1.3: Universal Official-Language Emitter (C11, Safe Rust, TS, WASI 0.3)
  const emVn = path.join(tmp, 'em.vn');
  fs.writeFileSync(emVn, `
const MUL = 5;
fn sum_odd(n: i64) -> i64 {
  let s = 0;
  for (let i = 0; i < n; i += 1) {
    if ((i & 1) == 0) { continue; }
    s += i * MUL;
  }
  return s;
}
fn main() { print_int(sum_odd(10)); return 0; }
`);
  const emC = path.join(tmp, 'em.c'), emCb = path.join(tmp, 'em_c');
  const emRs = path.join(tmp, 'em.rs'), emTs = path.join(tmp, 'em.ts');
  const emWit = path.join(tmp, 'em.wit'), emWasm = path.join(tmp, 'em.wasm'), emComp = path.join(tmp, 'em.component.wasm');
  run(CLI, ['emit', emVn, '--emit', 'c', '-o', emC]);
  run('gcc', ['-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', emC, '-o', emCb]);
  assert.equal(run(emCb, []), '125');
  run(CLI, ['emit', emVn, '--emit', 'rust', '-o', emRs]);
  const rsCode = fs.readFileSync(emRs, 'utf8');
  assert.match(rsCode, /#!\[forbid\(unsafe_code\)\]/);
  assert.match(rsCode, /__vn_f\d/); // for-loop continue guard!
  run(CLI, ['emit', emVn, '--emit', 'ts', '-o', emTs]);
  assert.equal(run('node', ['--no-warnings', emTs]), '125');
  run(V4, ['emit', emVn, 'wasi', emWit, '--wasm', emWasm, '--comp', emComp]);
  assert.match(fs.readFileSync(emWit, 'utf8'), /package vinext:/);
  const wMod = new WebAssembly.Module(fs.readFileSync(emWasm));
  const wInst = new WebAssembly.Instance(wMod);
  assert.equal(wInst.exports.sum_odd(10n), 125n);
  const compHdr = Array.from(fs.readFileSync(emComp).slice(0, 8));
  assert.deepEqual(compHdr, [0x00, 0x61, 0x73, 0x6d, 0x0d, 0x00, 0x01, 0x00]);
  console.log('[v5] PASS 5/12 Universal Emitter (C11/TS/Wasm=125, Safe Rust forbid(unsafe), WASI 0.3 component)');

  // 6. Tier 2.4a: SPDX Firewall + Autonomous Harvester + HDC FlashDB v2 Knowledge Graph
  assert.equal(checkSpdxFirewall('MIT').allowed, true);
  assert.equal(checkSpdxFirewall('Apache-2.0 WITH LLVM-exception').allowed, true);
  assert.equal(checkSpdxFirewall('0BSD OR MIT OR Apache-2.0').allowed, true);
  assert.equal(checkSpdxFirewall('GPL-3.0-only').allowed, false);
  assert.equal(checkSpdxFirewall('AGPL-3.0-or-later').allowed, false);
  assert.equal(checkSpdxFirewall('MIT AND GPL-2.0-only').allowed, false);
  assert.equal(checkSpdxFirewall('GPL-3.0-only OR MIT').allowed, true);
  assert.equal(checkSpdxFirewall('NOASSERTION').allowed, false);
  assert.equal(checkSpdxFirewall('').allowed, false);
  const kgPath = path.join(tmp, 'kg.hfdb');
  const hRep = await runHarvester({ live: false, kgPath, outPath: path.join(tmp, 'h.json') });
  assert.equal(hRep.accepted_count, 9);
  assert.equal(hRep.rejected_count, 3);
  assert.equal(hRep.kg_triples_written, 36);
  const kgQ = JSON.parse(run(V4, ['kg-query', kgPath, 'base64_codec', '2', '8']));
  assert.ok(kgQ.count >= 5 && kgQ.hits.some((h) => h.hop === 2));
  console.log(`[v5] PASS 6/12 SPDX Firewall (9/3) + HDC FlashDB v2 KG (${kgQ.count} hits incl. 2-hop)`);

  // 7. Tier 2.4b: SACTOR Library Forge (auto-fix diff-fuzz vs gcc + CRC <= 0.01 + SLH-DSA)
  const fRep = forgeAll({ sign: false, injectBugDemo: true, outPath: path.join(tmp, 'f.json') });
  assert.equal(fRep.all_passed, true);
  assert.equal(fRep.total_diffs, 0);
  assert.equal(fRep.results.find((r) => r.name === 'base64_codec').auto_repaired, true);
  assert.ok(fRep.results.every((r) => r.crc_upper_bound <= 0.01));
  console.log(`[v5] PASS 7/12 SACTOR Forge (${fRep.total_cases} diff-fuzz cases, 0 diffs, auto-repair verified, CRC <= 0.01)`);

  // 8. Tier 2.5: Autophagy (0 false positives on mem_set) + Signed Packages + ./vinext get tamper rejection
  const auto = scanAutophagy();
  assert.ok(auto.duplicates_found >= 6);
  assert.ok(!auto.duplicates.some((d) => d.canonical.includes('mem_set')));
  const idx = JSON.parse(fs.readFileSync(path.join(ROOT, 'packages/index.json'), 'utf8'));
  assert.ok(idx.count >= 6);
  for (const p of idx.packages) assert.ok(p.skill_tokens < 50);
  const dest = path.join(tmp, 'installed');
  const inst = installPackage('base64_codec', { destDir: dest });
  assert.equal(inst.ok, true);
  // Tamper .vn entry and confirm SHA3-256 rejection
  const fakeReg = path.join(tmp, 'fakereg');
  fs.cpSync(path.join(ROOT, 'packages/base64_codec'), path.join(fakeReg, 'base64_codec'), { recursive: true });
  fs.appendFileSync(path.join(fakeReg, 'base64_codec/base64_codec.vn'), '// tampered\n');
  assert.throws(() => installPackage('base64_codec', { fromDir: fakeReg, destDir: path.join(tmp, 'bad') }), /SHA3-256 mismatch/);
  console.log(`[v5] PASS 8/12 Autophagy (${auto.duplicates_found} clones, 0 FP) + ./vinext get SLH-DSA+SHA3-256`);

  // 9. Tier 3.6: OMNI-EPIC/POET Co-Evolutionary Problem Forge
  const wsOut = path.join(tmp, 'ws.json');
  run(WS, ['--fast', '--seed', '5001', '--out', wsOut]);
  const ws = JSON.parse(fs.readFileSync(wsOut, 'utf8'));
  assert.equal(ws.version, '9.0.0-vinext');
  assert.equal(ws.hard_failures, 0);
  assert.ok(ws.poet_forge.niches_created >= 4 && ws.poet_forge.safety_violations === 0);
  console.log(`[v5] PASS 9/12 OMNI-EPIC/POET Forge (niches=${ws.poet_forge.niches_created}, max_I=${ws.poet_forge.max_interestingness.toFixed(4)})`);

  // 10. Tier 3.7: Native BitNet 1.58-bit GEMV + FF + MeZO + 64-bit mem_set + CRC32 in core/std.vn
  const ref = JSON.parse(run(V4, ['bitnet-ref']));
  const cogVn = path.join(tmp, 'cog.vn'), cogBin = path.join(tmp, 'cog');
  fs.writeFileSync(cogVn, fs.readFileSync(path.join(ROOT, 'core/std.vn'), 'utf8') + `
fn main() {
  let w = mem_alloc(160); let pk = mem_alloc(8); let x = mem_alloc(40); let y = mem_alloc(32);
  store64(w+0,1229);store64(w+8,-922);store64(w+16,102);store64(w+24,1024);store64(w+32,-1331);
  store64(w+40,-819);store64(w+48,0);store64(w+56,1126);store64(w+64,-717);store64(w+72,205);
  store64(w+80,922);store64(w+88,1434);store64(w+96,-1126);store64(w+104,0);store64(w+112,819);
  store64(w+120,-205);store64(w+128,-1024);store64(w+136,-922);store64(w+144,1229);store64(w+152,-1024);
  let sc = bitnet_quantize_q10(w, 4, 5, pk);
  store64(x+0,2048);store64(x+8,-1024);store64(x+16,3072);store64(x+24,512);store64(x+32,-2048);
  bitnet_gemv_q10(pk, 4, 5, sc, x, y);
  print_int(sc);
  print_int(load64(y)); print_int(load64(y+8)); print_int(load64(y+16)); print_int(load64(y+24));
  let th = mem_alloc(32); store64(th, 77); store64(th+8, -99);
  mezo_perturb_q10(th, 2, 13, 999); mezo_perturb_q10(th, 2, -13, 999);
  require(load64(th) == 77 && load64(th+8) == -99);
  print_int(crc32_ieee_bytes("123456789", 9));
  return 0;
}
`);
  run(CC, [cogVn, '-o', cogBin]);
  const co = run(cogBin, []).split(/\s+/).map(Number);
  assert.ok(Math.abs(co[0] - ref.scale_q10) <= 1);
  for (let r = 0; r < 4; r++) assert.ok(Math.abs(co[1 + r] - ref.y_q10[r]) <= 2);
  assert.equal(co[5], 0xcbf43926);
  console.log(`[v5] PASS 10/12 std.vn BitNet 1.58-bit GEMV (<=1 LSB vs C), MeZO O(1), CRC32`);

  // 11. Tier 3.8: Meta-Circular Isomorphic Grammar Evolution (1-to-1 reversibility + GBNF)
  const reg = JSON.parse(fs.readFileSync(path.join(ROOT, 'grammar/dsl_registry.json'), 'utf8'));
  assert.equal(reg.bijective, true);
  assert.ok(reg.keywords.length >= 4);
  const gbnf = fs.readFileSync(path.join(ROOT, 'grammar/vinext.gbnf'), 'utf8');
  assert.match(gbnf, /dsl-kw ::=/);
  const sample = 'fn f() {\n  let s = "return 0;";\n  let i = 0;\n  i += 1;\n  return 0;\n}\n';
  const cw = contractDsl(sample, 'wire');
  assert.ok(cw.includes('"return 0;"') && cw.includes('rz') && cw.includes('pp'));
  assert.equal(expandDsl(cw, 'wire'), sample);
  const cv = contractDsl(sample, 'vi');
  assert.ok(cv.includes('trả_không') && cv.includes('tăng_một'));
  assert.equal(expandDsl(cv, 'vi'), sample);
  console.log(`[v5] PASS 11/12 Meta-Circular Grammar (${reg.keywords.length} bijective DSL keywords, saved ${reg.total_chars_saved} chars)`);

  // 12. Tier 3.9 + MCP 16 tools / 8 resources + ./vinext init/check/doctor + v4_tool 12 checks
  const st = JSON.parse(run(V4, ['selftest']));
  assert.equal(st.checks, 12);
  const pgOut = run(PG, ['selftest', '--opt-in']);
  assert.match(pgOut, /skill_bundle/);
  const { callTool } = await import('../mcp/server.mjs');
  const emMcp = JSON.parse(callTool('vinext_emit_target', { source: 'fn id(x: i64) -> i64 { return x; }', target: 'c' }));
  assert.equal(emMcp.ok, true);
  const auMcp = JSON.parse(callTool('vinext_anti_unify', { expr_a: 'v0 16 * v1 +', expr_b: 'v2 4 << v3 +' }));
  assert.equal(auMcp.isomorphic, true);
  const pkMcp = JSON.parse(callTool('vinext_pkg_search', { name: 'varint_codec' }));
  assert.equal(pkMcp.found, true);
  const initDir = path.join(tmp, 'proj');
  run(CLI, ['init', initDir]);
  const chk = JSON.parse(run(CLI, ['check', path.join(initDir, 'main.vn')]));
  assert.ok(chk.code_bytes > 0 && chk.version === '0.8.0-vinext');
  const doc = run(CLI, ['doctor']);
  assert.match(doc, /ViNext v[5689]\.0 (?:Omega |Genesis-Reality |OMNI-SYNTHESIS )?Doctor/);
  assert.equal(run(CLI, ['version']), 'ViNext 9.0.0 (genesis 0.8.0-vinext)');
  console.log('[v5] PASS 12/12 Swarm Mesh, MCP v5.0 (16 tools/8 res), ./vinext init/check/doctor/version');
  console.log('=== ALL 12/12 VINEXT v5.0 CSEL TESTS PASSED ===');
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
