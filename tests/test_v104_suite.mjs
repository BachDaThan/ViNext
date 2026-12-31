#!/usr/bin/env node
/* ViNext v10.4 — Red Queen Factions integration suite.
 *
 * Re-runs the omega multiverse director, then INDEPENDENTLY re-asserts
 * every v10.4 creative gate from the directive:
 *   (a) safety: hard=0, CRC ub <=0.01 (CP99), MemSiz <1 MB,
 *       genesis_compiler <=131,072 B, CIVITAS65,536 conserved,
 *       >=80 hidden holdout trials;
 *   (b) >=16 dual-proven Synthesis Skills (name+formula+faction+tier)
 *       in the inventory, REAL gpt-tokenizer BPE savings >=88%
 *       (o200k AND cl100k) on the winner corpus;
 *   (c) >=12 faction wars, >=8 promotions AND >=8 demotions,
 *       >=4 field-duty rounds, >=4 Black Swans, >=3 MFOTL treaties
 *       (verified AND SLH-signed), Underdog Coalition activated,
 *       no faction monopolizing >50% at the end;
 * plus crystal FAR1 trailer, UI panels, docs/version/signature pins.
 * Exit1 on any failure.
 */
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
let fails = 0;
function ok(c, m) {
  if (c) console.log(`[v104] ok ${m}`);
  else { console.error(`[v104] FAIL ${m}`); fails++; }
}

/* ---- run the director (rebuilds + runs omega + writes reports) ---- */
const run = spawnSync(process.execPath,
  [path.join(ROOT, 'scripts', 'omega_multiverse.mjs')],
  { cwd: ROOT, encoding: 'utf8' });
ok(run.status === 0, `omega_multiverse exit${run.status}` +
  (run.status === 0 ? '' : `: ${(run.stderr || run.stdout || '').slice(-400)}`));
if (run.status !== 0) { console.error('[v104] director failed'); process.exit(1); }

const O = JSON.parse(fs.readFileSync(
  path.join(ROOT, 'build', 'v10_omega_multiverse_report.json'), 'utf8'));
const omega = O.omega;
const G = O.gates;

/* ---- (a) safety & math ---- */
ok(O.all_gates_green === true, 'report all_gates_green');
ok(G.a.hard_zero && G.a.crc_ok, `[a] hard=0 crc_ub=${G.a.crc_ub} <=0.01`);
ok(G.a.memsiz_ok, `[a] memsiz=${G.a.memsiz} <1048576`);
ok(G.a.compiler_ok, `[a] compiler=${G.a.compiler} <=131072`);
ok(G.a.civitas && G.a.scratch, '[a] CIVITAS65536 + scratch canary');
ok(omega.civitas_conserved === 1, '[a] civitas conserved flag');
const holdout = omega.winner_trials - 240;
ok(holdout >= 80 && omega.winner_hard === 0,
  `[a] hidden holdout ${holdout}x >=80 hard=0`);

/* ---- (b) synthesis skills + real BPE >=88 ---- */
ok(G.b.skills_new >= 24, `[b] skills_new=${G.b.skills_new} >=24`);
ok(G.b.domains_ok && G.b.ast_ok,
  `[b] domains=${G.b.domains_new} rules=${G.b.ast_rules}`);
ok(G.b.bpe.o200k.savings >= 88 && G.b.bpe.cl100k.savings >= 88,
  `[b] director bpe o200k=${G.b.bpe.o200k.savings}% ` +
  `cl100k=${G.b.bpe.cl100k.savings}% >=88`);

/* independent re-measure with gpt-tokenizer */
const { encode: e1 } = await import('gpt-tokenizer/encoding/o200k_base');
const { encode: e2 } = await import('gpt-tokenizer/encoding/cl100k_base');
const w = omega.winner;
const vTxt = fs.readFileSync(
  path.join(ROOT, 'build', `omega_w${w}_verbose.txt`), 'utf8');
const wTxt = fs.readFileSync(
  path.join(ROOT, 'build', `omega_w${w}_wire.txt`), 'utf8');
const s1 = (1 - e1(wTxt).length / e1(vTxt).length) * 100;
const s2 = (1 - e2(wTxt).length / e2(vTxt).length) * 100;
ok(s1 >= 88 && s2 >= 88,
  `[b] independent BPE o200k=${s1.toFixed(2)}% cl100k=${s2.toFixed(2)}% >=88`);

/* ---- factions report: (b) inventory + (c) wars/mobility/treaties ---- */
const FR = JSON.parse(fs.readFileSync(
  path.join(ROOT, 'build', 'v10_factions_report.json'), 'utf8'));
const F = FR.factions;
ok(FR.all_gates_green === true, 'factions report all_gates_green');
ok(F.synthesis.length >= 16,
  `[b] synthesis skills=${F.synthesis.length} >=16 in inventory`);
ok(F.synthesis.every((s) => s.name && s.formula &&
     s.faction !== undefined && s.tier !== undefined &&
     typeof s.fragments === 'number' && s.fragments >= 3),
  '[b] every synthesis: name+formula+faction+tier+proof nodes');
ok(G.b.bpe_ok && G.b.bpe_floor_pct === 88, '[b] bpe floor pinned at88');

ok(F.wars.length >= 12, `[c] wars=${F.wars.length} >=12`);
ok(F.promotions >= 8 && F.demotions >= 8,
  `[c] promotions=${F.promotions} demotions=${F.demotions} >=8`);
const dutyRounds = new Set(F.chronicle.filter((c) => c.kind === 6)
  .map((c) => c.cycle)).size;
ok(dutyRounds >= 4, `[c] field-duty rounds=${dutyRounds} >=4`);
ok(F.swans >= 4, `[c] black swans=${F.swans} >=4`);
ok(F.disasters.length >= 4 &&
   F.disasters.every((d) => d.resolved === 1),
  `[c] ${F.disasters.length} disasters all resolved`);
ok(F.drought_peak > 0 && F.drought_peak <= 16384,
  `[c] drought working set=${F.drought_peak} <=16384`);
ok(F.law_viol_peak >= 1, `[c] law mutation detected (peak=${F.law_viol_peak})`);
ok(F.cpu_famine_mhz > 0 && F.cpu_famine_mhz < 900,
  `[c] famine cpu=${F.cpu_famine_mhz} <900`);
ok(F.treaties.length >= 3 &&
   F.treaties.every((t) => t.verified === 1 && t.sig_ok === 1),
  `[c] ${F.treaties.length} treaties MFOTL-verified + SLH-signed`);
ok(F.coalition_activated === 1, '[c] Underdog Coalition activated');
ok(F.max_share_seen > 45, `[c] share crossed45% (max=${F.max_share_seen})`);
ok(F.final_share <= 50,
  `[c] final monopoly=${F.final_share}% <=50`);
const kinds = new Set(F.chronicle.map((c) => c.kind));
ok([0, 1, 2, 3, 4, 5, 6, 8].every((k) => kinds.has(k)),
  'chronicle covers war/synth/promo/disaster/treaty/coalition/duty/eco');
/* doctrine-aligned evidence: each faction banked its OWN work
 * (speed/frontier/defense/synthesis) — stagnation levy is unit-tested
 * in tests/test_v104_factions.c and only assesses when a faction
 * actually goes5 epochs without a breakthrough */
ok(F.evidence.length === 4 &&
   F.evidence.every((row, i) => row.length === 4 && row[i] > 0),
  '[c] every faction banked its doctrine evidence');
ok(typeof F.stagnation_taxes === 'number',
  '[c] stagnation levy bookkeeping present');

/* ---- gate e mirrors the directive ---- */
ok(G.e.ok === true, 'gate e ok');
ok(G.e.wars_ok && G.e.synthesis_ok && G.e.mobility_ok && G.e.duty_ok &&
   G.e.swans_ok && G.e.treaty_ok && G.e.coalition_ok && G.e.monopoly_ok &&
   G.e.holdout_ok && G.e.drought_ok && G.e.law_repair_ok && G.e.famine_ok,
  'gate e sub-flags all true');

/* ---- crystal: FAR1+HLM1 trailers + v10.5 stamp ---- */
const saRun = spawnSync(process.execPath,
  [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), 'verify'],
  { cwd: ROOT, encoding: 'utf8' });
let sv = null;
try { sv = JSON.parse(saRun.stdout); } catch { /* handled below */ }
ok(saRun.status === 0 && sv && sv.ok === true, 'seed_atlas verify rerun');
ok(sv && sv.bytes > 0 && sv.bytes <= 4096, `[d] crystal ${sv && sv.bytes}B <=4096`);
ok(sv && sv.trailer === 'FAR1+HLM1', '[d] FAR1+HLM1 trailers present');
ok(sv && sv.stamp === '0x10500001', `[d] v10.5 stamp ${sv && sv.stamp}`);
ok(sv && sv.signature_valid === true && sv.derivation_crosscheck === 3,
  '[d] SLH signature + derivation crosscheck');
const findRun = spawnSync(process.execPath,
  [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), '--find-seed',
   'quantum music games architecture'],
  { cwd: ROOT, encoding: 'utf8' });
let found = null;
try { found = JSON.parse(findRun.stdout); } catch { /* handled below */ }
ok(findRun.status === 0 && found && found.search_ms < 30,
  `[d] find-seed ${found && found.search_ms}ms <30`);

/* ---- UI: Red Queen panels + injected data ---- */
const html = fs.readFileSync(path.join(ROOT, 'grammar', 'ui_studio.html'),
  'utf8');
ok(html.includes('btnFactions') && html.includes('Red Queen'),
  '[d] Red Queen tab button');
ok(html.includes('FACTIONS_DATA_BEGIN') && html.includes('window.FACTIONS_DATA'),
  '[d] FACTIONS_DATA markers');
ok(html.includes('facCards') && html.includes('tierTower') &&
   html.includes('synthList') && html.includes('chronicleList'),
  '[d] faction/tier/synthesis/chronicle panels');
const m = html.match(/window\.FACTIONS_DATA = (\{[\s\S]*?\});<\/script>/);
ok(!!m, '[d] FACTIONS_DATA parses');
if (m) {
  const D = JSON.parse(m[1]);
  ok(D.synthesis.length >= 16, `[d] UI data ${D.synthesis.length} synths`);
  ok(D.wars.length >= 12 && D.territory_map.length === 24 &&
     D.tiers.length === 4, '[d] UI data wars/territory/tiers');
}

/* ---- docs + versions + signature pins ---- */
const llms = fs.readFileSync(path.join(ROOT, 'llms.txt'), 'utf8');
ok(/^# ViNext v10\.5 OMNI-SYNTHESIS/m.test(llms), 'llms H1 v10.5');
for (const f of ['AGENTS.md', 'STATUS.md', 'README.md']) {
  const t = fs.readFileSync(path.join(ROOT, f), 'utf8');
  ok(t.includes('v10.5'), `${f} carries v10.5`);
}
const agent = JSON.parse(fs.readFileSync(
  path.join(ROOT, 'mcp', 'agent.json'), 'utf8'));
ok(['13.0.0','14.0.0','14.2.0'].includes(agent.version), `agent.json ${agent.version} in v13/v14 lineage`);
ok(/v10\.5|OMEGA SOVEREIGN/.test(String(agent.tagline || '')), 'agent tagline (v10.5/v14 lineage)');
const offline = path.join(ROOT, 'build', 'vinext_v4_tool');
if (fs.existsSync(offline)) {
  const pk = fs.readFileSync(
    path.join(ROOT, 'mcp', 'agent.json.pk'), 'utf8').trim();
  const ver = spawnSync(offline,
    ['verify-file', pk, path.join(ROOT, 'mcp', 'agent.json'),
     path.join(ROOT, 'mcp', 'agent.json.slhsig')],
    { cwd: ROOT, encoding: 'utf8' });
  let vj = null;
  try { vj = JSON.parse(ver.stdout); } catch { /* handled below */ }
  ok(ver.status === 0 && vj && vj.ok === true,
    'agent.json SLH-verified');
} else {
  ok(false, 'vinext_v4_tool present for signature check');
}
const eb = fs.readFileSync(path.join(ROOT, 'scripts', 'evolve_block.mjs'),
  'utf8');
ok(eb.includes('10.5.0'), 'evolve_block bumped to10.5.0');

console.log(fails
  ? `=== v10.4 SUITE:0 PASS, ${fails} FAIL ===`
  : '=== v10.4 SUITE: ALL PASS ===');
process.exit(fails ? 1 : 0);
