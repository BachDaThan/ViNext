#!/usr/bin/env node
// ViNext v6.0 Omega — End-to-End Integration & Adversarial Verification Suite
// Covers all 10 breakthroughs:
//  1. DGM multi-branch archive + HDC persistence + source analysis
//  2. SEAL-BitNet 1.58-bit Self-Edit ternary distillation + query
//  3. Neuro-Symbolic Reflex Loop (evolve_engine JSON) + Whole-Module AlphaEvolve
//  4. Asynchronous Frontier Distillation via MCP (20 tools, 10 resources, accept & reject)
//  5. Infinite Kolmogorov-HDC Paging (32 seeds in 8 KB static RAM, LRU eviction, HDC query)
//  6. Meta-Objective Evolution (local-only anonymous utility telemetry & Dirichlet weights)
//  7. Sub-1-bit Speculative MoE + Holographic PBR/RC/Shader Opt + Zero-Alloc Flex/Grid
//  8. Non-Invasive Phantom Launcher & Tri-Task Outdoor Co-Processor + static anti-cheat scan
//  9. Co-Evolutionary Living App OTA binary delta encode/sign/apply + tamper rollback + workflows
// 10. Hardware Health Telemetry + Zero-Fragmentation Compacting Arena (C11 & pure-ViNext 0-libc!)
import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const BIN = path.join(ROOT, 'build');
const CLI = path.join(ROOT, 'vinext');
const CC = path.join(BIN, 'genesis_compiler');
const OMEGA = path.join(BIN, 'vinext_omega');

function run(cmd, args = [], opts = {}) {
  return execFileSync(cmd, args, { cwd: ROOT, encoding: 'utf8', timeout: 30000, ...opts }).trim();
}

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vinext-v6-'));
let passed = 0;
function ok(label) { passed++; console.log(`  [PASS ${String(passed).padStart(2, '0')}] ${label}`); }

try {
  console.log('=== ViNext v6.0 Omega Verification Suite ===');

  // 1. CLI & Compiler version + self-hosted size < 150 KB
  assert.equal(run(CLI, ['version']), 'ViNext 9.0.0 (genesis 0.8.0-vinext)');
  assert.ok(fs.statSync(CC).size < 150 * 1024, 'compiler must stay < 150 KB');
  ok(`CLI & compiler 0.8.0-vinext (${fs.statSync(CC).size} B < 150 KB)`);

  // 2. DGM multi-branch archive CLI + source self-analysis
  const dgmDb = path.join(tmp, 'dgm.fdb');
  const dgm = JSON.parse(run(OMEGA, ['dgm', '--db', dgmDb, '--steps', '16']));
  assert.ok(dgm.archive.nodes === 17 && dgm.archive.accepted >= 5);
  assert.ok(dgm.source.lines > 200 && dgm.source.sha3.length === 64);
  ok(`DGM archive (${dgm.archive.nodes} nodes, acc=${dgm.archive.accepted}, best=${dgm.archive.best_fitness})`);

  // 3. SEAL-BitNet distill + query + persistence
  const sealFile = path.join(tmp, 'seal.bin');
  const sd = JSON.parse(run(OMEGA, ['seal-distill', sealFile, 'shift left multiply constant power2', '3']));
  assert.equal(sd.packed_bytes, 125);
  assert.ok(sd.loss_after <= sd.loss_before + 1e-4);
  const sq = JSON.parse(run(OMEGA, ['seal-query', sealFile, 'shift left multiply constant power2']));
  assert.equal(sq.probs.length, 10);
  ok(`SEAL-BitNet distill (loss ${sd.loss_before} -> ${sd.loss_after}, packed=${sd.packed_bytes} B)`);

  // 4. Whole-Module AlphaEvolve diff evolution vs gcc -O3 oracle
  const me = JSON.parse(run('node', ['scripts/oracle_gradient.mjs', '--module', '--quick']));
  assert.equal(me.variants.length, 3);
  assert.ok(me.variants.every((v) => v.exact_match), 'all coupled ring-buffer variants must match gcc -O3');
  assert.ok(me.winner);
  ok(`Whole-Module AlphaEvolve (${me.module}, winner=${me.winner}, speedup=${me.best_speedup}x)`);

  // 5. Infinite Kolmogorov-HDC Paging (32 seeds = 64 KB raw in 8 KB static RAM)
  const kp = JSON.parse(run(OMEGA, ['pager-demo', path.join(tmp, 'seeds.kpgr')]));
  assert.equal(kp.pager.seeds, 32);
  assert.ok(kp.pager.total_raw_bytes === 65536 && kp.pager.ram_cap === 8192);
  assert.ok(kp.pager.ram_used <= kp.pager.ram_cap && kp.pager.evictions >= 12 && kp.pager.hits >= 2);
  assert.ok(kp.pager.compression_ratio >= 3.0);
  ok(`Kolmogorov-HDC Pager (64 KB logical in 8 KB RAM, ratio=${kp.pager.compression_ratio}x, evict=${kp.pager.evictions})`);

  // 6. Sub-1-bit Speculative Big-Little MoE + Holographic Engine
  const moe = JSON.parse(run(OMEGA, ['spec-moe']));
  assert.equal(moe.vq_bpw, 0.5);
  assert.equal(moe.top_k, 2);
  assert.ok(moe.accept_rate >= 0.5);
  const holo = JSON.parse(run(OMEGA, ['holo', '--arch', 'adreno']));
  assert.equal(holo.shader_wg, 128);
  assert.ok(holo.vram_reduction_pct >= 90.0, `expected >=90% VRAM reduction, got ${holo.vram_reduction_pct}`);
  assert.ok(holo.rc_diff < holo.rc_full / 2);
  assert.ok(holo.cost_after < holo.cost_before);
  ok(`Spec-MoE (0.50 bpw, acc=${moe.accept_rate}) & Holo (VRAM -${holo.vram_reduction_pct}%, RC ${holo.rc_diff}/${holo.rc_full})`);

  // 7. Non-Invasive Phantom Launcher + STATIC ANTI-CHEAT AUDIT
  const lch = JSON.parse(run(OMEGA, ['launcher-demo']));
  assert.equal(lch.invasive_memory_access, false);
  assert.equal(lch.anti_cheat_safe, true);
  assert.ok(lch.modem_wake_reduction_pct >= 65.0);
  assert.equal(lch.coalesced_flushes, 3);
  const scanFiles = [
    'targets/phantom_launcher.h',
    'targets/phantom_launcher.c',
    'targets/mobile/android/PhantomLauncherActivity.kt',
    'targets/mobile/ios/PhantomLauncher.swift',
  ];
  const forbidden = /\b(ptrace|process_vm_readv|process_vm_writev|dlopen_ext|PTRACE_ATTACH|PTRACE_POKETEXT|LD_PRELOAD)\b/;
  for (const rel of scanFiles) {
    const src = fs.readFileSync(path.join(ROOT, rel), 'utf8').replace(/\/\/.*$/gm, '').replace(/\/\*[\s\S]*?\*\//g, '');
    assert.ok(!forbidden.test(src), `FORBIDDEN invasive API in ${rel}!`);
  }
  ok(`Phantom Launcher non-invasive (modem -${lch.modem_wake_reduction_pct}%, writes 12->3, 0 invasive APIs)`);

  // 8. MCP v6.0 (20 tools, 10 resources) + Frontier Distillation (accept & counterexample reject) + Meta-Objective
  const rpcIn = [
    { jsonrpc: '2.0', id: 1, method: 'initialize', params: {} },
    { jsonrpc: '2.0', id: 2, method: 'tools/list', params: {} },
    { jsonrpc: '2.0', id: 3, method: 'resources/list', params: {} },
    { jsonrpc: '2.0', id: 4, method: 'tools/call', params: { name: 'vinext_frontier_query', arguments: { limit: 3 } } },
    { jsonrpc: '2.0', id: 5, method: 'tools/call', params: { name: 'vinext_frontier_distill', arguments: { rule_text: 'mul15 equals shl4 minus self', opcode_class: 4, lhs_rpn: 'v0 15 *', rhs_rpn: 'v0 4 << v0 -' } } },
    { jsonrpc: '2.0', id: 6, method: 'tools/call', params: { name: 'vinext_frontier_distill', arguments: { rule_text: 'bogus identity', opcode_class: 1, lhs_rpn: 'v0 2 *', rhs_rpn: 'v0 3 *' } } },
    { jsonrpc: '2.0', id: 7, method: 'tools/call', params: { name: 'vinext_meta_objective', arguments: {} } },
    { jsonrpc: '2.0', id: 8, method: 'tools/call', params: { name: 'vinext_omega_status', arguments: {} } },
  ].map((o) => JSON.stringify(o)).join('\n') + '\n';
  const mcpOut = spawnSync('node', ['mcp/server.mjs'], { cwd: ROOT, input: rpcIn, encoding: 'utf8', timeout: 15000 });
  assert.equal(mcpOut.status, 0, mcpOut.stderr);
  const res = mcpOut.stdout.trim().split('\n').map((l) => JSON.parse(l));
  assert.ok(['9.0.0','13.0.0','14.0.0','14.2.0'].includes(res[0].result.serverInfo.version), 'serverInfo lineage');
  assert.ok(res[1].result.tools.length >= 20, `expected >=20 tools, got ${res[1].result.tools.length}`);
  assert.ok(res[2].result.resources.length >= 10, `expected >=10 resources, got ${res[2].result.resources.length}`);
  assert.equal(JSON.parse(res[3].result.content[0].text).count, 3);
  assert.equal(JSON.parse(res[4].result.content[0].text).accepted, true);
  assert.equal(JSON.parse(res[5].result.content[0].text).accepted, false);
  const mo = JSON.parse(res[6].result.content[0].text);
  assert.ok(Object.values(mo.weights).every((w) => w >= 0.05));
  assert.ok(mo.total_events >= 1);
  ok(`MCP 9.0.0 (${res[1].result.tools.length} tools, ${res[2].result.resources.length} resources, frontier verify+reject, meta-obj ok)`);

  // 9. Living App OTA binary differential delta + SLH-DSA + tamper rollback
  const baseBin = path.join(tmp, 'core_v1.bin');
  const tgtBin = path.join(tmp, 'core_v2.bin');
  const buf = fs.readFileSync(CC);
  fs.writeFileSync(baseBin, buf);
  const buf2 = Buffer.from(buf);
  Buffer.from('OMEGA6_HOTFIX').copy(buf2, 4096);
  fs.writeFileSync(tgtBin, buf2);
  const deltaPath = path.join(tmp, 'core.vndelta');
  const mfPath = path.join(tmp, 'ota.json');
  const ota = JSON.parse(run('node', ['scripts/build_ota_delta.mjs', '--base', baseBin, '--target', tgtBin, '--out', deltaPath, '--manifest', mfPath]));
  assert.equal(ota.verified_roundtrip, true);
  assert.ok(ota.ops_comp_bytes < 512, `expected tiny delta ops for 13B edit in 100KB bin, got ${ota.ops_comp_bytes}`);
  // Tamper 1 byte -> delta-apply must fail
  const badDelta = path.join(tmp, 'bad.vndelta');
  const db = fs.readFileSync(deltaPath);
  db[db.length - 1] ^= 0xff;
  fs.writeFileSync(badDelta, db);
  const badRes = spawnSync(OMEGA, ['delta-apply', ota.slh_dsa_pk, baseBin, badDelta, path.join(tmp, 'out.bin')], { cwd: ROOT, encoding: 'utf8' });
  assert.notEqual(badRes.status, 0);
  ok(`Living App OTA delta (${buf.length} B core -> ${ota.ops_comp_bytes} B ops + SLH-DSA sig, tamper rejected)`);

  // 10. Pack --launcher --ota decoupled release layout + pure-ViNext 0-libc std.vn vna_compact / kpage / seal_bitnet_step_q10
  const packDir = path.join(tmp, 'dist');
  run(CLI, ['pack', '--launcher', '--ota', '--out', packDir]);
  assert.ok(fs.existsSync(path.join(packDir, 'launcher/android/src/main/java/ai/vinext/PhantomLauncherActivity.kt')));
  assert.ok(fs.existsSync(path.join(packDir, 'launcher/android/src/main/java/ai/vinext/ViNextBridge.kt')));
  assert.ok(fs.existsSync(path.join(packDir, 'launcher/android/build.gradle.kts')));
  assert.ok(fs.existsSync(path.join(packDir, 'launcher/ios/PhantomLauncher.swift')));
  assert.ok(fs.existsSync(path.join(packDir, 'launcher/pc/launcher.json')));
  assert.ok(fs.existsSync(path.join(packDir, 'ota/core/genesis_compiler')));
  assert.ok(fs.existsSync(path.join(packDir, 'ota/shell/shell-meta.json')));

  const vnProg = path.join(ROOT, 'build', '_v6_std_check.vn');
  const vnBin = path.join(ROOT, 'build', '_v6_std_check');
  fs.writeFileSync(vnProg, `
import "../core/std.vn";
fn main() {
  let a = vna_init(1024);
  let h1 = vna_alloc(a, 128);
  let h2 = vna_alloc(a, 128);
  let h3 = vna_alloc(a, 128);
  store64(vna_deref(a, h2), 987654321);
  vna_free(a, h1);
  let fb = vna_frag_pct(a);
  vna_compact(a);
  let fa = vna_frag_pct(a);
  let val = load64(vna_deref(a, h2));
  let kp = kpage_init(2);
  kpage_insert(kp, 10, 100);
  kpage_insert(kp, 20, 200);
  kpage_insert(kp, 30, 300); // evicts 10
  let miss10 = kpage_lookup(kp, 10);
  let hit30 = kpage_lookup(kp, 30);
  let wb = mem_alloc(64);
  mem_zero(wb, 64);
  let act = seal_bitnet_step_q10(wb, 8, 42, 700);
  print_int(fb); print_str(" "); print_int(fa); print_str(" "); print_int(val);
  print_str(" "); print_int(miss10); print_str(" "); print_int(hit30);
  print_str(" "); print_int(act); print_str("\\n");
  return 0;
}
`, 'utf8');
  run(CC, [vnProg, '-o', vnBin]);
  const vnOut = run(vnBin).split(/\s+/).map(Number);
  assert.ok(vnOut[0] >= 30 && vnOut[1] === 0 && vnOut[2] === 987654321 && vnOut[3] === -1 && vnOut[4] === 300 && vnOut[5] === 8,
    `unexpected std.vn v6 output: ${vnOut.join(' ')}`);
  fs.rmSync(vnProg, { force: true });
  fs.rmSync(vnBin, { force: true });
  ok(`Pack --launcher/--ota + pure-ViNext 0-libc std.vn (frag ${vnOut[0]}%->${vnOut[1]}%, kpage LRU, seal Q10)`);

  // 11. Workflow YAML presence & health-demo
  assert.ok(fs.existsSync(path.join(ROOT, '.github/workflows/release-omega.yml')));
  const hh = JSON.parse(run(OMEGA, ['health-demo']));
  assert.equal(hh.auto_compacted, true);
  assert.equal(hh.health.frag_pct, 0);
  ok(`Release workflow + health-demo (frag ${hh.frag_before_pct}% -> 0%, auto_compacted=true)`);

  console.log(`=== ALL ${passed} ViNext v6.0 Omega CHECKS PASS ===`);
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
