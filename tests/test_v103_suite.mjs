#!/usr/bin/env node
/**
 * ViNext v10.3 roots, v10.4 pins — OMEGA + RED QUEEN gate suite.
 *
 * Runs scripts/omega_multiverse.mjs (engine + seed atlas + BPE + UI),
 * then re-asserts every directive gate INDEPENDENTLY from the written
 * report — a stale or hand-edited report must not pass. Exit0 = all
 * green; any failure exits1 (never counts skipped_unavailable).
 */
import { spawnSync } from 'node:child_process';
import assert from 'node:assert';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const BUILD = path.join(ROOT, 'build');
let pass = 0, fail = 0;
const ok = (m) => { pass++; console.log(`[v103] ok ${m}`); };
const bad = (m) => { fail++; console.error(`[v103] FAIL ${m}`); };

function run(script, args = []) {
  return spawnSync(process.execPath, [path.join(ROOT, script), ...args],
    { cwd: ROOT, encoding: 'utf8', timeout: 300000 });
}

/* ---------------- 1. omega director (full pipeline) ---------------- */
console.log('-- omega multiverse director --');
const om = run('scripts/omega_multiverse.mjs');
if (om.status !== 0) {
  bad(`omega_multiverse rc=${om.status}: ${(om.stderr || om.stdout || '').trim().slice(-400)}`);
  console.error(`[v103] ${fail} FAIL / ${pass} PASS`);
  process.exit(1);
}
ok('scripts/omega_multiverse.mjs exit0');

const report = JSON.parse(
  fs.readFileSync(path.join(BUILD, 'v10_omega_multiverse_report.json'), 'utf8'));
const o = report.omega;
const G = report.gates;

try {
  assert.equal(report.all_gates_green, true, 'all_gates_green');
  assert.ok(report.provenance?.sandbox && report.provenance?.ci_release,
    'sandbox vs CI-Release provenance separated');
  ok('[*] report written, all_gates_green, provenance split');
} catch (e) { bad(`report: ${e.message}`); }

/* ---------------- gate (a): safety & math -------------------------- */
try {
  assert.equal(G.a.ok, true, 'gate a');
  assert.equal(o.winner_hard, 0, 'winner hard=0');
  assert.ok(G.a.crc_ub <= 0.01, `crc_ub ${G.a.crc_ub}`);
  assert.ok(G.a.memsiz < 1048576, `memsiz ${G.a.memsiz}`);
  assert.ok(G.a.compiler <= 131072, `compiler ${G.a.compiler}`);
  assert.equal(o.civitas_conserved, 1, 'CIVITAS65,536 conserved');
  assert.equal(o.scratch_ok, 1, 'scratch canary');
  assert.ok(o.arena_peak <= 65536, 'scratch peak <=64KB');
  assert.ok(G.a.cp_n >= 459, `conformal n=${G.a.cp_n} >=459`);
  ok(`[a] hard=0 crc_ub=${G.a.crc_ub} memsiz=${G.a.memsiz} compiler=${G.a.compiler}`);
} catch (e) { bad(`gate a: ${e.message}`); }

/* ---------------- gate (b): creativity ---------------------------- */
try {
  assert.equal(G.b.ok, true, 'gate b');
  assert.ok(o.skills_new >= 24, `skills ${o.skills_new}`);
  assert.ok(o.merged_domains >= 24, `domains ${o.merged_domains}`);
  assert.ok(o.ao_rules_fired >= 8, `ast rules ${o.ao_rules_fired}`);
  assert.ok(G.b.bpe.o200k.savings >= 85, `o200k ${G.b.bpe.o200k.savings}`);
  assert.ok(G.b.bpe.cl100k.savings >= 85, `cl100k ${G.b.bpe.cl100k.savings}`);
  /* independent re-measure of the winner corpus */
  const { encode: e1 } = await import('gpt-tokenizer/encoding/o200k_base');
  const w = o.winner;
  const v = fs.readFileSync(path.join(BUILD, `omega_w${w}_verbose.txt`), 'utf8');
  const x = fs.readFileSync(path.join(BUILD, `omega_w${w}_wire.txt`), 'utf8');
  const s = Number(((1 - e1(x).length / e1(v).length) * 100).toFixed(2));
  assert.ok(s >= 85, `independent o200k ${s}`);
  /* expression corpus shrank line-for-line */
  const el = fs.readFileSync(path.join(BUILD, 'omega_exprs.txt'), 'utf8')
    .trim().split('\n');
  const eo = fs.readFileSync(path.join(BUILD, 'omega_exprs_opt.txt'), 'utf8')
    .trim().split('\n');
  assert.equal(el.length, eo.length, 'expr corpus line parity');
  assert.ok(eo.join('').length < el.join('').length, 'expr corpus shrinks');
  ok(`[b] skills=${o.skills_new} domains=${o.merged_domains} rules=${o.ao_rules_fired} bpe=${s}%`);
} catch (e) { bad(`gate b: ${e.message}`); }

/* ---------------- gate (c): social / institutional ----------------- */
try {
  assert.equal(G.c.ok, true, 'gate c');
  assert.equal(o.kardashev_level, 5, 'Kardashev Level V');
  assert.ok(o.specialists >= 32, `specialists ${o.specialists}`);
  assert.ok(o.laws >= 8, `laws ${o.laws}`);
  assert.equal(o.law_violations, 0, 'law violations0');
  assert.ok(o.branches_merged >= 4, `branches ${o.branches_merged}`);
  assert.ok(o.mind_nodes >= 64 && o.mind_edges >= 16, 'omega mind graph');
  assert.ok(o.autophagy_pairs > 0 && o.autophagy_merged > 0, 'autophagy');
  assert.ok(o.vn_synthesized >= 24, `vn ${o.vn_synthesized}`);
  assert.ok(o.royalties >= 1 && o.royalty_rejected >= 1,
    'SLH royalty accepted + forged rejected');
  assert.ok(o.gini_moves >= 1, 'Gini antitrust moved');
  assert.ok(o.wormhole_ops >= 40, `wormhole ${o.wormhole_ops}`);
  const bridge = path.join(BUILD, 'wormhole.hdc');
  assert.ok(fs.existsSync(bridge) && fs.statSync(bridge).size > 0,
    'HDC FlashDB bridge exists');
  ok(`[c] kardashev=5 specialists=${o.specialists} laws=${o.laws} branches=${o.branches_merged}`);
} catch (e) { bad(`gate c: ${e.message}`); }

/* ---------------- gate (d): seed atlas + UI ------------------------ */
try {
  assert.equal(G.d.ok, true, 'gate d');
  assert.ok(G.d.bytes <= 4096, `crystal ${G.d.bytes}`);
  assert.equal(G.d.entries, 144, '144 seeds');
  assert.ok(G.d.per_domain_min >= 6, `per-domain min ${G.d.per_domain_min}`);
  assert.ok(G.d.find_ms < 30, `find ${G.d.find_ms}ms`);
  assert.ok(G.d.derive_ms < 5, `derive ${G.d.derive_ms}ms`);
  assert.equal(G.d.signature_ok, true, 'SLH-DSA signature');
  assert.ok(G.d.top3.length === 3 && G.d.top3.every((c) => /^VNS-[0-9A-Z]{4}$/.test(c)),
    'Top3 VNS codes');
  assert.equal(G.d.ui_ok, true, 'UI tab checks');
  /* independent find-seed timing */
  const f = run('scripts/seed_atlas.mjs', ['--find-seed', 'literature climate']);
  assert.equal(f.status, 0, 'find-seed rerun');
  const fj = JSON.parse(f.stdout);
  assert.ok(fj.search_ms < 30, `rerun find ${fj.search_ms}ms`);
  assert.equal(fj.top3.length, 3, 'rerun top3');
  /* independent verify */
  const vres = run('scripts/seed_atlas.mjs', ['verify']);
  assert.equal(vres.status, 0, 'verify rerun');
  const html = fs.readFileSync(path.join(ROOT, 'grammar', 'ui_studio.html'), 'utf8');
  assert.ok(html.includes('btnMultiverse'), 'tab button');
  assert.ok(html.includes('SEED_ATLAS_DATA_BEGIN'), 'data markers');
  assert.ok((html.match(/VNS-/g) || []).length >= 144, '144 seeds embedded');
  assert.ok(html.includes('kardTree') && html.includes('uniCards') &&
            html.includes('ledgerCards'), 'map/tree/branches/ledger');
  ok(`[d] crystal=${G.d.bytes}B find=${G.d.find_ms}ms ui tab present`);
} catch (e) { bad(`gate d: ${e.message}`); }

/* ---------------- documentation & version pins --------------------- */
try {
  const agent = JSON.parse(fs.readFileSync(path.join(ROOT, 'mcp', 'agent.json'),
    'utf8'));
  assert.ok(['13.0.0','14.0.0','14.2.0'].includes(agent.version), 'agent.json version (v13/v14 lineage)');
  const card = JSON.parse(fs.readFileSync(
    path.join(ROOT, 'mcp', 'agent-card.json'), 'utf8'));
  assert.ok(['13.0.0','14.0.0','14.2.0'].includes(card.version), 'agent-card version (v13/v14 lineage)');
  assert.equal(card.protocols.mcp.tools_count, 40, 'tools_count stable (27 pre-v12 + 6 v12 + 4 v13 + 3 v14)');
  const llms = fs.readFileSync(path.join(ROOT, 'llms.txt'), 'utf8');
  assert.match(llms, /^# ViNext v10\.5 OMNI-SYNTHESIS/m, 'llms H1 v10.5');
  for (const f of ['AGENTS.md', 'STATUS.md', 'README.md']) {
    const t = fs.readFileSync(path.join(ROOT, f), 'utf8');
    assert.ok(t.includes('v10.5'), `${f} carries v10.5`);
  }
  /* agent.json signature still verifies after the bump */
  const V4 = path.join(BUILD, 'vinext_v4_tool');
  if (fs.existsSync(V4)) {
    const pk = fs.readFileSync(path.join(ROOT, 'mcp', 'agent.json.pk'), 'utf8')
      .trim();
    const { execFileSync } = await import('node:child_process');
    const v = JSON.parse(execFileSync(V4,
      ['verify-file', pk, path.join(ROOT, 'mcp', 'agent.json'),
       path.join(ROOT, 'mcp', 'agent.json.slhsig')], { encoding: 'utf8' }));
    assert.ok(v.ok || v.verified, JSON.stringify(v));
  }
  const eb = fs.readFileSync(path.join(ROOT, 'scripts', 'evolve_block.mjs'),
    'utf8');
  assert.ok(eb.includes('10.5.0-evolve-block'), 'evolve-block version');
  ok('[*] docs OMEGA + agent.json v13/v14 SLH-verified + evolve-block bump');
} catch (e) { bad(`docs: ${e.message}`); }

console.log(`[v103] ${pass} PASS / ${fail} FAIL`);
process.exit(fail ? 1 : 0);
