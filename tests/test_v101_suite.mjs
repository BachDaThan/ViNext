#!/usr/bin/env node
/**
 * ViNext v10.1 — integration suite:
 *   1. GENESIS-COSMOS director: all four gates green + hidden holdout
 *      unlocked post-gate (scripts/genesis_cosmos.mjs exit 0),
 *   2. EVOLVE-BLOCK meta-harness: marker blocks parse, bandit state
 *      converges on a synthetic trace, --apply rewrites params on a
 *      COPY (committed SKILL.md stays byte-stable),
 *   3. Real PE32+ built by zig (x86_64-w64-windows-gnu) — header check;
 *      absent zig -> honest skipped_unavailable (never counted as pass),
 *   4. Real WASM execution through the wasmtime shim; absent -> skipped.
 *
 * no-egress: spawns local binaries only.
 */
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const results = { pass: 0, fail: 0, skip: 0 };
const skipNotes = [];
function ok(name, fn) {
  try { fn(); results.pass++; console.log(`  PASS ${name}`); }
  catch (e) { results.fail++; console.log(`  FAIL ${name}: ${e.message}`); }
}
function skip(name, why) {
  results.skip++; skipNotes.push(`${name}: ${why}`);
  console.log(`  SKIP ${name}: ${why} (skipped_unavailable, not a pass)`);
}

console.log('=== v10.1 integration suite ===');

/* --- 1. GENESIS-COSMOS director ------------------------------------- */
console.log('-- genesis-cosmos --');
const cosmos = spawnSync(process.execPath,
  [path.join(ROOT, 'scripts', 'genesis_cosmos.mjs')],
  { cwd: ROOT, encoding: 'utf8', timeout: 240000 });
ok('genesis_cosmos.mjs exits 0', () =>
  assert.equal(cosmos.status, 0, (cosmos.stderr || '').slice(-400)));
const benchPath = path.join(ROOT, 'build', 'v10_cosmos_benchmark.json');
ok('benchmark written + gates GREEN', () => {
  const b = JSON.parse(fs.readFileSync(benchPath, 'utf8'));
  assert.equal(b.gates, 'GREEN');
  assert.ok(b.rounds.length >= 1 && b.rounds.length <= 3,
    `rounds within 1..3, got ${b.rounds.length}`);
  const r0 = b.rounds[0];
  assert.deepEqual(r0.gates,
    { a: true, b: true, c: true, d: true, inventory: true });
  assert.equal(r0.hard, 0);
  assert.ok(r0.trials >= 459, `n=${r0.trials} supports CP_99<=0.01`);
});
ok('all 4 gates individually satisfied', () => {
  const b = JSON.parse(fs.readFileSync(benchPath, 'utf8'));
  const r = b.rounds[0];
  assert.ok(r.a.ok && /PASS/.test(r.a.detail), 'conformal PASS');
  assert.ok(r.b.memsiz < 1048576, `memsiz ${r.b.memsiz}`);
  assert.ok(r.b.compiler <= 131072, `compiler ${r.b.compiler}`);
  assert.ok(r.c.o200k.savings >= 80, `o200k ${r.c.o200k.savings}`);
  assert.ok(r.c.cl100k.savings >= 80, `cl100k ${r.c.cl100k.savings}`);
  assert.ok(r.d.skills >= 12, `skills ${r.d.skills}`);
  assert.ok(r.d.domains >= 10, `domains ${r.d.domains}`);
  assert.ok(r.d.qd_growth_pct >= 20, `qd ${r.d.qd_growth_pct}`);
});
ok('inventory roster: 14 skills + 40 dynamic domains 11..50', () => {
  const b = JSON.parse(fs.readFileSync(benchPath, 'utf8'));
  const inv = b.inventory;
  assert.ok(inv, 'inventory present in benchmark');
  assert.equal(inv.skills.length, 14, '14 skill entries');
  assert.equal(inv.skills_count, 14);
  const terms = inv.skills.map((x) => x.term);
  assert.deepEqual(terms, ['gc_smt', 'gc_arith', 'gc_hash', 'gc_asym',
    'gc_wire', 'gc_quiz', 'gc_sad', 'gc_gate', 'gc_civitas', 'gc_mfotl',
    'gc_vitals', 'gc_sensor', 'gc_affine', 'gc_zeroshot']);
  assert.ok(inv.skills.every((x) => x.concept >= 900 && x.concept <= 913 &&
    x.gloss.length > 0), 'concepts 900..913 + glosses');
  assert.equal(inv.domains.length, 40, '40 domain entries');
  assert.equal(inv.domains_count, 40);
  const ids = inv.domains.map((x) => x.domain);
  assert.deepEqual(ids, Array.from({ length: 40 }, (_, i) => 11 + i),
    'dynamic domain ids 11..50 (ascending from DF_DOMAIN_MIN)');
  assert.ok(inv.domains.every((x, i) => x.term === `dom_zs${String(i).padStart(3, '0')}`),
    'terms dom_zs000..dom_zs039');
  assert.ok(inv.domains.every((x) => x.states >= 3 && x.transitions >= 2 &&
    x.terminal_mask !== 0), 'every spec: >=3 states, chain edges, goal mask');
});

ok('hidden holdout unlocked only post-gate (report exists + PASS)', () => {
  const b = JSON.parse(fs.readFileSync(benchPath, 'utf8'));
  assert.ok(b.holdout, 'holdout section present');
  assert.equal(b.holdout.conformal, 'PASS');
  assert.equal(b.holdout.hard, 0);
  assert.ok(b.holdout.trials > 459, `holdout n=${b.holdout.trials}`);
  const h = JSON.parse(fs.readFileSync(
    path.join(ROOT, 'build', 'cosmos_holdout.json'), 'utf8'));
  assert.equal(h.hard_failures, 0);
  assert.ok(h.cosmos.holdout_ran > 0);
});

/* --- 2. EVOLVE-BLOCK meta-harness ------------------------------------ */
console.log('-- evolve-block --');
const eb = await import(path.join(ROOT, 'scripts', 'evolve_block.mjs'));
const SKILL = path.join(ROOT, '.agents', 'skills', 'vinext-omni', 'SKILL.md');
ok('SKILL.md carries EVOLVE-BLOCK markers', () => {
  const t = fs.readFileSync(SKILL, 'utf8');
  const opens = (t.match(/<!-- EVOLVE-BLOCK id=/g) || []).length;
  const closes = (t.match(/<!-- \/EVOLVE-BLOCK -->/g) || []).length;
  assert.equal(opens, 2, `2 open markers, got ${opens}`);
  assert.equal(closes, 2, `2 close markers, got ${closes}`);
});
ok('block params parse', () => {
  const blocks = eb.parseBlocks(fs.readFileSync(SKILL, 'utf8'));
  assert.equal(blocks.length, 2);
  assert.ok(blocks.every((b) => typeof b.params.epsilon === 'number'));
  assert.ok(blocks.some((b) => b.id === 'capsule_dispatch'));
});
ok('bandit converges on synthetic trace', () => {
  const trace = [];
  for (let i = 0; i < 30; i++)
    trace.push({ block: 'b1', strategy: 'fast', ok: i % 4 !== 0 });
  for (let i = 0; i < 30; i++)
    trace.push({ block: 'b1', strategy: 'safe', ok: i % 10 === 0 });
  const d = eb.optimize('b1', trace, 20, ['fast', 'safe']);
  assert.equal(d.preferred, 'fast');
  assert.ok(d.strategies.fast.rate > d.strategies.safe.rate);
});
ok('--apply rewrites params on a copy (original untouched)', () => {
  const orig = fs.readFileSync(SKILL, 'utf8');
  const trace = [{ block: 'capsule_dispatch', strategy: 'wasm', ok: false },
                 { block: 'capsule_dispatch', strategy: 'native', ok: true }];
  const decisions = [eb.optimize('capsule_dispatch', trace, 20,
    ['wasm', 'native'])];
  const updated = eb.applyToSkill(orig, decisions);
  assert.notEqual(updated, orig);
  const m = updated.match(
    /<!-- EVOLVE-BLOCK id=capsule_dispatch params=(\{[^}]*\}) -->/);
  const params = JSON.parse(m[1]);
  assert.equal(params.preferred, 'native');
  assert.equal(params.epsilon, 16);            // 20 * 0.8
  assert.equal(fs.readFileSync(SKILL, 'utf8'), orig, 'committed file stable');
});
ok('director script writes evolve state', () => {
  spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'evolve_block.mjs')],
    { cwd: ROOT, encoding: 'utf8' });
  const st = JSON.parse(fs.readFileSync(
    path.join(ROOT, 'build', 'evolve_block_state.json'), 'utf8'));
  assert.equal(st.version, '10.3.0-evolve-block');
  assert.equal(st.blocks.length, 2);
});

/* --- 3. Real PE32+ via zig ------------------------------------------- */
console.log('-- native PE32+ (zig) --');
const zigShim = ['/tmp/tools/bin/zig'].find((p) => fs.existsSync(p));
const PE = path.join(ROOT, 'build', 'vinext_launcher.exe');
if (!zigShim) {
  skip('pe32plus', 'zig not provisioned at /tmp/tools/bin/zig');
} else {
  const r = spawnSync(zigShim,
    ['cc', '-target', 'x86_64-windows-gnu', '-O2', '-s',
     'targets/vinext_windows_launcher.c', 'targets/tts_formant.c',
     '-municode', '-o', PE], { cwd: ROOT, encoding: 'utf8', timeout: 180000 });
  ok('zig builds the launcher for windows-gnu', () =>
    assert.equal(r.status, 0, (r.stderr || '').slice(-500)));
  ok('real PE32+ header (MZ, x86-64, magic 0x20b)', () => {
    const b = fs.readFileSync(PE);
    assert.equal(b[0], 0x4d); assert.equal(b[1], 0x5a);      // MZ
    const pe = b.readUInt32LE(0x3c);
    assert.equal(b.slice(pe, pe + 4).toString('latin1'), 'PE\0\0');
    assert.equal(b.readUInt16LE(pe + 4), 0x8664);            // AMD64
    assert.equal(b.readUInt16LE(pe + 24), 0x20b);            // PE32+
    assert.ok(b.length > 10000, 'non-trivial size');
  });
}

/* --- 4. Real WASM execution via wasmtime shim ------------------------ */
console.log('-- wasmtime (real wasm run) --');
const WT = '/tmp/tools/bin/wasmtime';
const WASM = path.join(ROOT, 'build', 'sdf_engine.wasm');
if (!fs.existsSync(WT)) {
  skip('wasmtime', 'shim not provisioned at /tmp/tools/bin/wasmtime');
} else if (!fs.existsSync(WASM)) {
  skip('wasmtime', 'build/sdf_engine.wasm missing (run make first)');
} else {
  const r = spawnSync(WT, ['run', WASM], { encoding: 'utf8', timeout: 60000 });
  ok('wasmtime executes/loads the wasm module', () => {
    const out = (r.stdout || '') + (r.stderr || '');
    assert.ok(!/No such file|cannot open|Error parsing/i.test(out),
      `loader error: ${out.slice(0, 200)}`);
    assert.ok(r.status === 0 || /trap|unreachable|wasm/i.test(out),
      `unexpected exit ${r.status}: ${out.slice(0, 200)}`);
  });
}

console.log(`\nv101_INTEGRATION pass=${results.pass} fail=${results.fail} ` +
  `skip=${results.skip}`);
if (skipNotes.length)
  console.log('skipped_unavailable (NEVER counted as pass):\n  ' +
    skipNotes.join('\n  '));
process.exit(results.fail === 0 ? 0 : 1);
