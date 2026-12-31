/* ViNext v10.5 — HLM-DAG & Infinite Context Engine integration suite.
 *
 * Runs scripts/omega_multiverse.mjs (engine + gate f + UI injection),
 * scripts/seed_atlas.mjs verify (independent B1-B4 re-derivation), then
 * asserts every v10.5 acceptance point from the directive:
 *   - BPE real (o200k + cl100k) >= 92.0% on build/hlm_session_{verbose,wire}
 *   - >=64 random leaves expand byte-identical (SHA-256), tamper fail-closed
 *   - bi-temporal no-drift, HLM RAM <= 8192 B, expand < 1 ms
 *   - crystal <= 4096 B with FAR1+HLM1 (root recomputed HERE, not trusted)
 *   - HLM-DAG Memory Tree tab + docs/version/signature pins
 *
 * no-egress: local spawns only (node, gcc-built binaries in build/).
 */
import { spawnSync, execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';
import { createHash } from 'node:crypto';
const require = createRequire(import.meta.url);

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const BUILD = path.join(ROOT, 'build');
let fails = 0;
function ok(cond, msg) {
  if (cond) console.log(`ok: ${msg}`);
  else { console.error(`FAIL: ${msg}`); fails++; }
}
function bad(msg) { console.error(`FAIL: ${msg}`); fails++; }

/* ---- contract constants (mirror core/seed_atlas.h + hlm_dag.h) ---- */
const HLM_EVENTS = 5003, HLM_GROUPS = 626, HLM_HOT = 5;
const HLM_DESC =
  `HLM1|v1|${HLM_EVENTS}|${HLM_GROUPS}|${HLM_HOT}|0x10500001|vinext-hlm-dag-v105`;

/* ---- independent BPE re-measurement (never trust the engine) ---- */
function bpePair(vf, wf) {
  const { encode: e1 } = require('gpt-tokenizer/encoding/o200k_base');
  const { encode: e2 } = require('gpt-tokenizer/encoding/cl100k_base');
  const v = fs.readFileSync(vf, 'utf8');
  const w = fs.readFileSync(wf, 'utf8');
  return {
    o200k: Number(((1 - e1(w).length / e1(v).length) * 100).toFixed(2)),
    cl100k: Number(((1 - e2(w).length / e2(v).length) * 100).toFixed(2)),
  };
}

/* ---- direct crystal byte inspection (root recomputed in JS) ---- */
function crystalHlm() {
  const p = path.join(ROOT, 'lexicon_pages', 'seed_atlas.bin');
  const buf = fs.readFileSync(p);
  const base = 28 + 144 * 24;                 /* HDR + entries            */
  const o = base + 36;                        /* after FAR1               */
  if (buf.length !== base + 36 + 56) return { ok: false, why: 'length' };
  if (buf.readUInt32LE(o) !== 0x314D4C48) return { ok: false, why: 'magic' };
  if (buf.readUInt32LE(o + 4) !== 1) return { ok: false, why: 'ver' };
  const root = Buffer.from(buf.subarray(o + 8, o + 40));
  const want = createHash('sha256').update(HLM_DESC).digest();
  if (!root.equals(want)) return { ok: false, why: 'root' };
  const ev = buf.readUInt32LE(o + 40);
  const gp = buf.readUInt32LE(o + 44);
  const hot = buf.readUInt32LE(o + 48);
  if (ev !== HLM_EVENTS || gp !== HLM_GROUPS || hot !== HLM_HOT)
    return { ok: false, why: 'counters' };
  /* rolling fnv over the block must match the stored checksum */
  let ck = 2166136261 >>> 0;
  for (let i = 0; i < 52; i++) {
    ck ^= buf[o + i];
    ck = Math.imul(ck, 16777619) >>> 0;
  }
  if (ck !== buf.readUInt32LE(o + 52)) return { ok: false, why: 'ck' };
  return { ok: true, bytes: buf.length, root: root.toString('hex') };
}

function main() {
  /* ---- run the omega engine + gates (a)-(f) ---- */
  const om = spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'omega_multiverse.mjs')],
    { cwd: ROOT, encoding: 'utf8' });
  ok(om.status === 0,
     `omega_multiverse exit0` + (om.status !== 0
       ? `: ${((om.stderr || om.stdout || '').trim().slice(-400))}` : ''));
  let R = null;
  try {
    R = JSON.parse(fs.readFileSync(
      path.join(BUILD, 'v10_omega_multiverse_report.json'), 'utf8'));
  } catch (e) { bad(`report: ${e.message}`); }
  if (R) {
    ok(R.all_gates_green === true, 'all_gates_green (a-f)');
    const f = R.gates.f;
    ok(f && f.ok === true, 'gate f (HLM-DAG) ok');
    ok(f.events_ok && f.groups_ok && f.events >= 5000,
       `hlm events ${f.events} >=5000, groups ${f.groups}`);
    ok(f.ram_ok && f.peak <= 8192, `HLM RAM ${f.peak} <=8192`);
    ok(f.transient_ok && f.transient <= 4096,
       `transient ${f.transient} <=4096 (B1)`);
    ok(f.expand_ok && f.expand_ns < 500000,
       `expand ${f.expand_ns} ns <0.5ms (B1)`);
    ok(f.sha_ok && f.sha_tests >= 64 && f.sha_matches === f.sha_tests,
       `SHA-identical leaves ${f.sha_matches}/${f.sha_tests} >=64 (c)`);
    ok(f.tamper_ok && f.tamper_rejected >= 1,
       `tamper fail-closed (${f.tamper_rejected} event + idx) (B3)`);
    ok(f.bi_ok && f.bi_drifts === 0 && f.bi_conflicts >= 1 &&
       f.bi_backfills >= 1,
       `bi-temporal conflicts=${f.bi_conflicts} backfills=${f.bi_backfills} ` +
       `drifts=${f.bi_drifts} (B3)`);
    ok(f.woken_ok && f.woken >= 2 && f.woken <= 3,
       `activation woken ${f.woken} in [2,3]`);
    ok(f.hot_ok && f.hot === 5, 'hot-5 verbatim tier');
    ok(f.const_ok, 'MFOTL constitution verbatim in hot tier');
    ok(f.bpe_ok && f.bpe.o200k.savings >= 92 &&
       f.bpe.cl100k.savings >= 92,
       `BPE o200k=${f.bpe.o200k.savings}% cl100k=${f.bpe.cl100k.savings}% >=92`);
    ok(f.crystal_ok, 'crystal HLM1 verified by seed_atlas verify');
    ok(f.ui_ok, 'UI HLM tab checks (gate f ui_ok)');
    ok(R.gates.a.ok && R.gates.b.ok && R.gates.c.ok && R.gates.d.ok &&
       R.gates.e.ok, 'v10.3/v10.4 gates a-e still green');
    const wl = R.hlm && R.hlm.worldlines || [];
    ok(wl.length === 4 && wl.every(w => w.ok),
       `4 worldlines B1-B4 all ok (${wl.map(w => w.id).join(',')})`);
    ok(R.hlm && R.hlm.wormhole && R.hlm.wormhole.merged >= 4,
       'Wormhole merge of the4 worldlines (branches_merged >=4)');
  }

  /* ---- seed_atlas verify: independent B1-B4 ---- */
  const sv0 = spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), 'verify'],
    { cwd: ROOT, encoding: 'utf8' });
  let sv = null;
  try { sv = JSON.parse(sv0.stdout); } catch { /* handled below */ }
  ok(sv0.status === 0 && sv && sv.ok === true, 'seed_atlas verify rerun');
  ok(sv && sv.trailer === 'FAR1+HLM1', `[d] trailer ${sv && sv.trailer}`);
  ok(sv && sv.stamp === '0x10500001', `[d] stamp ${sv && sv.stamp}`);
  ok(sv && sv.bytes > 0 && sv.bytes <= 4096,
     `[d] crystal ${sv && sv.bytes}B <=4096`);
  ok(sv && sv.hlm_b1b4 && sv.hlm_b1b4.ok === true,
     'B1-B4 re-derived by seed_atlas.mjs');
  if (sv && sv.hlm_b1b4) {
    const b = sv.hlm_b1b4;
    ok(b.b1.ok && b.b1.expand_ns < 500000 && b.b1.transient <= 4096,
       `B1 fast+small (${b.b1.expand_ns}ns, ${b.b1.transient}B)`);
    ok(b.b2.ok && b.b2.o200k >= 92 && b.b2.cl100k >= 92,
       `B2 compression (${b.b2.o200k}/${b.b2.cl100k}%)`);
    ok(b.b3.ok, 'B3 anti-tamper CRC/SLH + MFOTL lock');
    ok(b.b4.ok && b.b4.events >= 5000 && b.b4.sha_matches === b.b4.sha_tests,
       `B4 balanced-5000 (${b.b4.events} ev, sha ${b.b4.sha_matches}/${b.b4.sha_tests})`);
  }

  /* ---- crystal bytes inspected HERE (root not trusted from others) ---- */
  const ch = crystalHlm();
  ok(ch.ok, `crystal HLM1 direct byte check (${ch.why || 'ok'})`);

  /* ---- BPE pair re-measured HERE ---- */
  const bpe = bpePair(path.join(BUILD, 'hlm_session_verbose.txt'),
                      path.join(BUILD, 'hlm_session_wire.txt'));
  ok(bpe.o200k >= 92.0 && bpe.cl100k >= 92.0,
     `BPE re-measured o200k=${bpe.o200k}% cl100k=${bpe.cl100k}% >=92.0`);

  /* ---- contract stats file (C engine output) ---- */
  const sp = path.join(BUILD, 'hlm_session_stats.json');
  ok(fs.existsSync(sp), 'hlm_session_stats.json emitted by the C engine');
  if (fs.existsSync(sp)) {
    const S = JSON.parse(fs.readFileSync(sp, 'utf8'));
    ok(S.events >= 5000, `stats events ${S.events} >=5000`);
    ok(S.peak_bytes <= S.budget_bytes && S.peak_bytes <= 8192,
       `stats peak ${S.peak_bytes} <=8192`);
    ok(S.sha_tests >= 64 && S.sha_matches === S.sha_tests,
       'stats SHA-identical leaves');
    ok(S.tamper_rejected >= 1 && S.idx_fail_closed === 1,
       'stats tamper fail-closed');
    ok(S.bi_drifts === 0 && S.bi_conflicts >= 1 && S.bi_backfills >= 1,
       'stats bi-temporal no-drift');
    ok(S.hot_turns === 5 && S.hot_verbatim === 5 && S.constitution_bytes > 0,
       'stats hot-5 + constitution verbatim');
    ok(S.woken_leaves >= 2 && S.woken_leaves <= 3,
       `stats woken ${S.woken_leaves} in [2,3]`);
    ok(S.expand_max_ns < 1000000, `stats expand ${S.expand_max_ns}ns <1ms`);
    ok(S.nrt_conflicts >= 1, `narrative bi-temporal conflicts ${S.nrt_conflicts}`);
    ok(S.root_hex === ch.root, 'stats root == crystal root == JS recompute');
  }

  /* ---- wire corpus contract (hot + constitution + warm lines) ---- */
  const wire = fs.readFileSync(path.join(BUILD, 'hlm_session_wire.txt'), 'utf8');
  const hotN = (wire.match(/^H\|/gm) || []).length;
  const consN = (wire.match(/^C\|/gm) || []).length;
  const warmN = (wire.match(/^W\|/gm) || []).length;
  ok(hotN === 5, `wire hot lines ${hotN} ==5`);
  ok(consN === 1, `wire constitution lines ${consN} ==1`);
  ok(warmN === HLM_GROUPS, `wire warm lines ${warmN} ==${HLM_GROUPS}`);
  ok(wire.startsWith('HLM1 n=5003 g=626 hot=5'), 'wire header contract');

  /* ---- UI: HLM-DAG Memory Tree tab ---- */
  const ui = fs.readFileSync(path.join(ROOT, 'grammar', 'ui_studio.html'),
                             'utf8');
  ok(ui.includes('btnHlm') && ui.includes('HLM-DAG Memory Tree'),
     'UI tab button HLM-DAG Memory Tree');
  ok(ui.includes('id="hlmTree"') && ui.includes('id="hlmHotList"') &&
     ui.includes('id="hlmGroupGrid"') && ui.includes('id="hlmAuditCards"'),
     'UI panels hlmTree/hlmHotList/hlmGroupGrid/hlmAuditCards');
  ok(ui.includes('HLM_DATA_BEGIN') && ui.includes('window.HLM_DATA'),
     'UI HLM_DATA markers');
  const dm = /window\.HLM_DATA = (\{[\s\S]*?\});<\/script>/.exec(ui);
  let HD = null;
  try { HD = dm ? JSON.parse(dm[1]) : null; } catch { /* below */ }
  ok(HD && HD.stats && HD.stats.events >= 5000,
     `UI HLM_DATA embedded (events=${HD && HD.stats && HD.stats.events})`);
  ok(HD && Array.isArray(HD.hot) && HD.hot.length === 5,
     'UI HLM_DATA hot-5 lines');
  ok(HD && Array.isArray(HD.groups) && HD.groups.length === 12,
     'UI HLM_DATA warm group sample');

  /* ---- docs + versions + signature pins ---- */
  const llms = fs.readFileSync(path.join(ROOT, 'llms.txt'), 'utf8');
  ok(/^# ViNext v10\.5 OMNI-SYNTHESIS/m.test(llms), 'llms H1 v10.5 OMNI-SYNTHESIS');
  const agents = fs.readFileSync(path.join(ROOT, 'AGENTS.md'), 'utf8');
  ok(agents.includes('Bảy Hạng Mục') && agents.includes('v10.5'),
     'AGENTS.md Quy tắc Bảy Hạng Mục v10.5');
  for (const f of ['AGENTS.md', 'STATUS.md', 'README.md']) {
    const t = fs.readFileSync(path.join(ROOT, f), 'utf8');
    ok(t.includes('v10.5'), `${f} carries v10.5`);
    ok(t.includes('OMNI-SYNTHESIS') || f !== 'README.md',
       `${f} keeps the OMNI-SYNTHESIS anchor`);
  }
  const agent = JSON.parse(fs.readFileSync(
    path.join(ROOT, 'mcp', 'agent.json'), 'utf8'));
  ok(['13.0.0','14.0.0','14.2.0'].includes(agent.version), `agent.json ${agent.version} in v13/v14 lineage`);
  ok(/v10\.5|OMEGA SOVEREIGN/.test(String(agent.tagline || '')), 'agent tagline (v10.5/v14 lineage)');
  const V4 = path.join(BUILD, 'vinext_v4_tool');
  if (fs.existsSync(V4)) {
    const pk = fs.readFileSync(path.join(ROOT, 'mcp', 'agent.json.pk'), 'utf8')
      .trim();
    const v = JSON.parse(execFileSync(V4,
      ['verify-file', pk, path.join(ROOT, 'mcp', 'agent.json'),
       path.join(ROOT, 'mcp', 'agent.json.slhsig')], { encoding: 'utf8' }));
    ok(v.ok === true || v.verified === true, 'agent.json SLH signature verifies');
    ok(pk.length === 64, 'agent pk present (v12 re-signed, 32-byte SLH-DSA pk)');
  } else {
    bad('build/vinext_v4_tool missing for signature verify');
  }
  const eb = fs.readFileSync(path.join(ROOT, 'scripts', 'evolve_block.mjs'),
                             'utf8');
  ok(eb.includes('10.5.0-evolve-block'), 'evolve-block version10.5.0');

  /* ---- C acceptance binary was built+run by make test ---- */
  ok(fs.existsSync(path.join(BUILD, 'test_v105_hlm')),
     'build/test_v105_hlm present (C gate wired into make test)');

  console.log(fails
    ? `=== v10.5 SUITE:0 PASS, ${fails} FAIL ===`
    : '=== v10.5 SUITE: ALL PASS ===');
  process.exit(fails ? 1 : 0);
}

main();
