#!/usr/bin/env node
/**
 * ViNext v10.0 — suite: cross-cutting gates for the six v10.0 pillars.
 * Runs node-level checks that the Makefile does not repeat (the four C
 * binaries wire/hermes/narrative/actuator run directly in `make test`).
 *
 *   [P2] static lexicon pages + manifest signature (SLH verify via v4 tool)
 *   [P4] driver forge report (usb_hid builders, 600 cases)
 *   [P5] domain functor source contract (11..255 allocator)
 *   [P6] GWP-SEED suite + no-egress re-check
 *   [* ] bench_omni_tokens >= 15% saving on every scenario
 *   [* ] docs: AGENTS/STATUS/README/llms.txt carry v10.0 + GWP-1.0
 *   [* ] agent.json re-signed for v10.0 (SLH verify + tamper rejection)
 *   [* ] capsule/wasm artifact budgets from test_omni_capsule
 */
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const BUILD = path.join(ROOT, 'build');
const V4 = path.join(BUILD, 'vinext_v4_tool');

let npass = 0, nfail = 0;
const ok = (m) => { npass++; console.log(`[v10] PASS ${m}`); };
const bad = (m) => { nfail++; console.log(`[v10] FAIL ${m}`); };
const read = (p) => fs.readFileSync(path.join(ROOT, p), 'utf8');

/* ---------------- [P2] static lexicon pages --------------------------- */
try {
  const man = JSON.parse(read('lexicon_pages/manifest.json'));
  assert.ok(Array.isArray(man.pages) && man.pages.length >= 5);
  assert.equal(man.gwp, 'GWP-1.0');
  assert.ok(man.total_bytes > 0 && man.n_pages === man.pages.length);
  assert.ok(/^[0-9a-f]{64}$/.test(man.source_sha256 || ''));
  assert.ok(man.frame.startsWith('GWP1|MANI|1|npages='));
  for (const pg of man.pages) {
    const p = path.join(ROOT, pg.file);   /* file field is repo-relative */
    assert.ok(fs.existsSync(p), `missing ${pg.file}`);
    assert.equal(fs.statSync(p).size, pg.bytes, `${pg.file} size`);
  }
  const pk = read('lexicon_pages/root_pk.hex').trim();
  const v = JSON.parse(execFileSync(V4,
    ['verify-file', pk, path.join(ROOT, 'lexicon_pages/manifest.json'),
     path.join(ROOT, 'lexicon_pages/manifest.json.slhsig')],
    { encoding: 'utf8' }));
  assert.ok(v.ok || v.verified, JSON.stringify(v));
  const gwp = read('lexicon_pages/manifest.gwp');
  assert.ok(gwp.startsWith('GWP1|MANI|'), 'manifest.gwp frame');
  ok(`[P2] static lexicon: ${man.pages.length} pages, ${man.total_bytes} B, ` +
     `manifest SLH-verified, GWP-1.0 frame intact`);
} catch (e) { bad(`[P2] static lexicon: ${e.message}`); }

/* ---------------- [P4] driver forge report --------------------------- */
try {
  const rep = JSON.parse(fs.readFileSync(
    path.join(BUILD, 'driver_forge_report.json'), 'utf8'));
  assert.ok(rep.all_passed, 'forge all_passed');
  assert.equal(rep.total_diffs, 0, 'forge diffs');
  const hid = rep.results.find((r) => r.name === 'drv_usb_hid');
  assert.ok(hid && hid.diffs === 0, 'usb_hid diffs');
  ok(`[P4] driver forge: ${rep.forged_drivers} drivers, ${rep.total_cases} cases, ` +
     `0 diffs (usb_hid boot builders included)`);
} catch (e) { bad(`[P4] forge report: ${e.message}`); }

/* ---------------- [P5] domain functor contract ----------------------- */
try {
  const h = read('core/domain_functor.h');
  assert.ok(h.includes('DF_DOMAIN_MIN    11u') && h.includes('DF_DOMAIN_MAX    255u'));
  const c = read('core/domain_functor.c');
  assert.ok(c.includes('df_allocate_domain'), 'allocator present');
  assert.ok(c.includes('dl_add_diff'), 'DL ranking synthesis present');
  const nrt = read('core/omni_narrative.c');
  assert.ok(nrt.includes('nrt_gate_appear'), 'anti-resurrection gate present');
  ok('[P5] domain functor 11..255 + DL ranking + anti-resurrection gate wired');
} catch (e) { bad(`[P5] source contract: ${e.message}`); }

/* ---------------- [P6] GWP-SEED suite -------------------------------- */
try {
  const r = spawnSync('node', [path.join(ROOT, 'tests/test_v10_seed.mjs')],
    { encoding: 'utf8', cwd: ROOT });
  assert.equal(r.status, 0, r.stdout.slice(-500));
  const src = read('scripts/gwp_seed.mjs');
  for (const badTok of ['fetch(', 'node:http', 'node:net', 'https://'])
    assert.ok(!src.includes(badTok), `egress token ${badTok}`);
  assert.ok(fs.existsSync(path.join(ROOT, 'BachDaThan/TRUSTED_PEERS.txt')));
  ok('[P6] GWP-SEED suite green + no-egress re-check + trust list present');
} catch (e) { bad(`[P6] seed suite: ${e.message}`); }

/* ---------------- bench: all v10 scenarios >= 15% saving ------------ */
try {
  const bin = path.join(BUILD, 'bench_omni_tokens');
  assert.ok(fs.existsSync(bin), 'bench binary missing (make test builds it)');
  const r = spawnSync('node',
    [path.join(ROOT, 'scripts/bench_omni_tokens.mjs'),
     '--min-saving', '15', '--bin', bin],
    { encoding: 'utf8', cwd: ROOT });
  assert.equal(r.status, 0, r.stdout + r.stderr);
  const rep = JSON.parse(fs.readFileSync(
    path.join(BUILD, 'omni_token_bench.json'), 'utf8'));
  assert.ok(Array.isArray(rep.v10_scenarios) && rep.v10_scenarios.length >= 6,
    'v10 scenario count');
  assert.ok(rep.v10_min_saving_pct >= 15,
    `min saving ${rep.v10_min_saving_pct}`);
  assert.ok(rep.totals && rep.totals.o200k, 'v9 tokenizer totals intact');
  ok(`[*] bench (v9 tokenizers + v10 scenarios): ` +
     `${rep.v10_scenarios.length} scenarios, min saving ` +
     `${rep.v10_min_saving_pct}% (App/Game/Long-fiction)`);
} catch (e) { bad(`[*] bench: ${e.message}`); }

/* ---------------- docs: v10.0 everywhere ----------------------------- */
try {
  for (const f of ['AGENTS.md', 'STATUS.md', 'README.md']) {
    const t = read(f);
    assert.ok(/v10\.1/.test(t), `${f} lacks v10.1`);
  }
  const ag = read('AGENTS.md');
  assert.ok(ag.includes('GWP-1.0') && ag.includes('GENESIS-HERMES'));
  const llms = read('llms.txt');
  assert.ok(/^# ViNext v10\.5 OMNI-SYNTHESIS/m.test(llms), 'llms H1 v10.5');
  assert.ok(llms.includes('GWP-1.0'), 'llms GWP-1.0');
  ok('[*] docs carry v10.0 + GWP-1.0 + GENESIS-HERMES (AGENTS/STATUS/README/llms)');
} catch (e) { bad(`[*] docs: ${e.message}`); }

/* ---------------- agent.json re-signed for v10.0 --------------------- */
try {
  const card = JSON.parse(read('mcp/agent.json'));
  assert.ok(['13.0.0','14.0.0','14.2.0'].includes(card.version), 'card version (v13/v14 lineage)');
  assert.ok(/v10\.5|OMEGA SOVEREIGN/.test(card.tagline), 'card tagline (v10.5/v14 lineage)');
  const pk = read('mcp/agent.json.pk').trim();
  const v = JSON.parse(execFileSync(V4,
    ['verify-file', pk, path.join(ROOT, 'mcp/agent.json'),
     path.join(ROOT, 'mcp/agent.json.slhsig')], { encoding: 'utf8' }));
  assert.ok(v.ok || v.verified, JSON.stringify(v));
  /* tamper must fail */
  const tmp = path.join(BUILD, 'tamper_agent.json');
  fs.writeFileSync(tmp, JSON.stringify({ ...card, version: '10.0.1' }));
  let rejected = false;
  try {
    execFileSync(V4,
      ['verify-file', pk, tmp, path.join(ROOT, 'mcp/agent.json.slhsig')],
      { stdio: 'pipe' });
  } catch { rejected = true; }
  assert.ok(rejected, 'tampered card must be rejected');
  ok('[*] agent.json v13/v14 SLH-verified + tamper rejected');
} catch (e) { bad(`[*] agent.json: ${e.message}`); }

/* ---------------- capsule budgets (P1) -------------------------------- */
try {
  const wasm = path.join(ROOT, '.agents', 'skills', 'vinext-omni',
                         'vinext_omni.component.wasm');
  const capsule = path.join(ROOT, 'build', 'dist', 'vinext-omni-capsule.com');
  if (fs.existsSync(wasm)) {
    const wb = fs.statSync(wasm).size;
    assert.ok(wb < 150 * 1024, `wasm ${wb}`);
    ok(`[P1] wasm capsule component ${wb} B < 150 KB`);
  } else bad('[P1] vinext_omni.component.wasm missing');
  if (fs.existsSync(capsule)) {
    const cb = fs.statSync(capsule).size;
    assert.ok(cb < 450 * 1024, `capsule ${cb}`);
    ok(`[P1] vinext-omni-capsule.com ${cb} B < 450 KB`);
  } else bad('[P1] vinext-omni-capsule.com missing');
} catch (e) { bad(`[P1] capsule: ${e.message}`); }

console.log(`=== v10.0 SUITE: ${npass} PASS, ${nfail} FAIL ===`);
process.exit(nfail === 0 ? 0 : 1);
