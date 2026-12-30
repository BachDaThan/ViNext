#!/usr/bin/env node
/**
 * ViNext v10.3 — OMEGA MULTIVERSE gate director (directive item 5).
 *
 * Runs the full pipeline and enforces the four creative gates with
 * process.exit(1) on any failure — never counts skipped_unavailable:
 *
 *   (a) safety & math : winner hard_failures == 0, Clopper-Pearson crc
 *       ub <= 0.01 (n = winner public trials), PT_LOAD MemSiz < 1,048,576,
 *       genesis_compiler <= 131,072 B, CIVITAS65,536 conserved,
 *       scratch canary intact;
 *   (b) creativity    : skills_new >= 24, merged dynamic domains >= 24,
 *       AST/DSL rules fired >= 8, REAL gpt-tokenizer BPE savings
 *       (o200k AND cl100k) >= 85% on the WINNER wire corpus;
 *   (c) social        : Kardashev Level V, mitosis specialists >= 32,
 *       evolved MFOTL laws >= 8 with 0 violations, branches merged >= 4;
 *   (d) seed atlas    : crystal <= 4096 B, 144 entries, >= 6 per each of
 *       24 domains, find-seed < 30 ms, show derive < 5 ms, signature
 *       verifies, "Multiverse & Seed Map" tab present in ui_studio.html.
 *
 * Writes build/v10_omega_multiverse_report.json (all measurements,
 * sandbox vs CI-Release kept as separate provenance fields).
 *
 * no-egress: local spawns only (gcc, node).
 */
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const BIN = path.join(ROOT, 'build', 'genesis_cosmos');
const REPORT = path.join(ROOT, 'build', 'v10_omega_multiverse_report.json');

function fail(msg) {
  console.error(`[omega] FAIL: ${msg}`);
  process.exit(1);
}

function buildArena() {
  const src = [
    'core/genesis_cosmos_run.c', 'core/genesis_cosmos.c',
    'core/scratch_arena.c', 'core/omni_narrative.c',
    'core/domain_functor.c', 'core/omni_num.c', 'core/egraph.c',
    'core/smt.c', 'core/dgm_archive.c', 'ai_train/omni_lexicon.c',
    'ai_train/hdc.c', 'ai_train/hdc_memory.c', 'ai_train/hdc_snapshot.c',
    'security/sha3.c', 'security/pq_sig.c', 'security/mfotl_media.c',
    'core/society.c', 'core/seed_atlas.c', 'core/ast_opt.c',
    'core/factions.c', 'core/proof_dag.c', 'core/hlm_dag.c',
  'security/secret_shield.c',
  ];
  const stale = !fs.existsSync(BIN) ||
    src.some((f) => fs.statSync(path.join(ROOT, f)).mtimeMs >
                    fs.statSync(BIN).mtimeMs);
  if (!stale) return true;
  const r = spawnSync('gcc',
    ['-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', ...src,
     '-lm', '-o', BIN], { cwd: ROOT, stdio: 'inherit' });
  return r.status === 0;
}

function elfMemsiz(file) {
  const b = fs.readFileSync(file);
  if (b[0] !== 0x7f || b[1] !== 0x45) return null;
  const phoff = Number(b.readBigUInt64LE(32));
  const phentsize = b.readUInt16LE(54);
  const phnum = b.readUInt16LE(56);
  let sum = 0;
  for (let i = 0; i < phnum; i++) {
    const o = phoff + i * phentsize;
    if (b.readUInt32LE(o) === 1) sum += Number(b.readBigUInt64LE(o + 40));
  }
  return sum;
}

function bpe(verbose, wire) {
  const { encode: e1 } = require('gpt-tokenizer/encoding/o200k_base');
  const { encode: e2 } = require('gpt-tokenizer/encoding/cl100k_base');
  const v = fs.readFileSync(verbose, 'utf8');
  const w = fs.readFileSync(wire, 'utf8');
  const o1 = e1(v).length, o2 = e1(w).length;
  const c1 = e2(v).length, c2 = e2(w).length;
  return {
    o200k: { verbose: o1, wire: o2,
             savings: Number(((1 - o2 / o1) * 100).toFixed(2)) },
    cl100k: { verbose: c1, wire: c2,
              savings: Number(((1 - c2 / c1) * 100).toFixed(2)) },
  };
}

/* exact Clopper-Pearson one-sided99% upper bound for k = 0:
 * ub = 1 - alpha^(1/n). For k > 0 we fail-closed (gate requires k == 0),
 * so the general beta quantile is never needed. */
function cpUpper0(n, alpha = 0.01) {
  return 1 - Math.pow(alpha, 1 / n);
}

function main() {
  if (!buildArena()) fail('cannot build genesis_cosmos arena');

  /* ---- run the omega engine ---- */
  const outJson = path.join(ROOT, 'build', 'omega_report.json');
  const run = spawnSync(BIN, ['omega', '--out', outJson],
    { cwd: ROOT, encoding: 'utf8' });
  if (run.status !== 0)
    fail(`omega engine rc=${run.status}: ${(run.stderr || '').trim()}`);
  let omega;
  try { omega = JSON.parse(fs.readFileSync(outJson, 'utf8')).omega; }
  catch (e) { fail(`bad omega json: ${e}`); }

  /* ---- seed atlas: build + verify + timings ---- */
  const saBuild = spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), 'build'],
    { cwd: ROOT, encoding: 'utf8' });
  if (saBuild.status !== 0)
    fail(`seed_atlas build: ${(saBuild.stderr || saBuild.stdout || '').trim()}`);
  let saBuilt;
  try { saBuilt = JSON.parse(saBuild.stdout); } catch { fail('sa build json'); }

  const saVerify = spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), 'verify'],
    { cwd: ROOT, encoding: 'utf8' });
  if (saVerify.status !== 0)
    fail(`seed_atlas verify: ${(saVerify.stderr || saVerify.stdout || '').trim()}`);
  let saVerified;
  try { saVerified = JSON.parse(saVerify.stdout); } catch { fail('sa verify json'); }

  const findRes = spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), '--find-seed',
     'quantum music games architecture'],
    { cwd: ROOT, encoding: 'utf8' });
  if (findRes.status !== 0) fail('find-seed failed');
  let found;
  try { found = JSON.parse(findRes.stdout); } catch { fail('find json'); }

  const showRes = spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), '--show', found.top3[0].vns],
    { cwd: ROOT, encoding: 'utf8' });
  if (showRes.status !== 0) fail('show failed');
  let shown;
  try { shown = JSON.parse(showRes.stdout); } catch { fail('show json'); }

  /* ---- UI tab injection + presence check ---- */
  const uiRes = spawnSync(process.execPath,
    [path.join(ROOT, 'scripts', 'seed_atlas.mjs'), '--write-ui'],
    { cwd: ROOT, encoding: 'utf8' });
  if (uiRes.status !== 0) fail(`write-ui: ${(uiRes.stderr || '').trim()}`);
  const facRawPath = path.join(ROOT, 'build', 'v10_factions_raw.json');
  let facRaw = null;
  try { facRaw = JSON.parse(fs.readFileSync(facRawPath, 'utf8')).factions; }
  catch (e) { fail(`factions raw report missing: ${e}`); }
  const dutyRounds = new Set(
    (facRaw.chronicle || []).filter((c) => c.kind === 6)
      .map((c) => c.cycle)).size;

  /* ---- inject FACTIONS_DATA into the Multiverse tab ---- */
  const uiData = {
    generated: 'v10.4',
    names: facRaw.names, members: facRaw.members,
    treasury: facRaw.treasury, wins: facRaw.wins,
    territory: facRaw.territory, evidence: facRaw.evidence,
    coalition: facRaw.coalition_activated,
    max_share: facRaw.max_share_seen, final_share: facRaw.final_share,
    tiers: omega.fac_tiers,
    wars: facRaw.wars, synthesis: facRaw.synthesis,
    events: facRaw.events, disasters: facRaw.disasters,
    treaties: facRaw.treaties, chronicle: facRaw.chronicle,
    territory_map: facRaw.territory_map,
    counters: {
      wars: facRaw.wars.length, synthesis: facRaw.synthesis.length,
      promotions: facRaw.promotions, demotions: facRaw.demotions,
      duty_rounds: dutyRounds, swans: facRaw.swans,
      treaties: (facRaw.treaties || []).length,
      stagnation_taxes: facRaw.stagnation_taxes,
    },
  };
  /* v10.5 HLM stats + independently re-measured BPE pair (defined before
   * the UI injection so HLM_DATA carries them) */
  const hlmStatsPath = path.join(ROOT, 'build', 'hlm_session_stats.json');
  const hlmS = fs.existsSync(hlmStatsPath)
    ? JSON.parse(fs.readFileSync(hlmStatsPath, 'utf8')) : null;
  const hlmBpe = hlmS
    ? bpe(path.join(ROOT, 'build', 'hlm_session_verbose.txt'),
          path.join(ROOT, 'build', 'hlm_session_wire.txt')) : null;
  const hlmTransient = hlmS ? hlmS.peak_bytes - hlmS.state_bytes : -1;

  const FAC_BEGIN = '<!-- FACTIONS_DATA_BEGIN -->';
  const FAC_END = '<!-- FACTIONS_DATA_END -->';
  const FACTIONS_END_PLACEHOLDER = FAC_END;
  const uiPath = path.join(ROOT, 'grammar', 'ui_studio.html');
  let html = fs.readFileSync(uiPath, 'utf8');
  const block = FAC_BEGIN + '\n<script>window.FACTIONS_DATA = ' +
    JSON.stringify(uiData) + ';</script>\n' + FAC_END;
  if (html.includes(FAC_BEGIN)) {
    html = html.replace(
      new RegExp(FAC_BEGIN + '[\\s\\S]*?' + FAC_END), block);
  } else {
    html = html.replace('<!-- SEED_ATLAS_DATA_END -->',
      '<!-- SEED_ATLAS_DATA_END -->\n' + block);
  }
  /* ---- v10.5 HLM-DAG dataset (stats + wire tree sample) ---- */
  const HLM_BEGIN = '<!-- HLM_DATA_BEGIN -->';
  const HLM_END = '<!-- HLM_DATA_END -->';
  {
    const wirePath = path.join(ROOT, 'build', 'hlm_session_wire.txt');
    const hot = [], groups = [];
    if (fs.existsSync(wirePath)) {
      for (const line of fs.readFileSync(wirePath, 'utf8').split('\n')) {
        if (line.startsWith('H|') && hot.length < 5) hot.push(line.slice(2));
        else if (line.startsWith('W|') && groups.length < 12) {
          const m = /^W\|g(\d+)\|([^|]*)\|s:([^|]*)\|a(\d+)\|([0-9a-f]+)$/
            .exec(line);
          if (m) groups.push({ g: Number(m[1]), ev: m[2], s: m[3],
                               a: 'a' + m[4], tag: m[5] });
        }
      }
    }
    const hlmUi = {
      generated: 'v10.5', stats: hlmS, groups, hot,
      bpe_o200k: hlmBpe ? hlmBpe.o200k.savings : 0,
      bpe_cl100k: hlmBpe ? hlmBpe.cl100k.savings : 0,
      root_hex: saVerified.hlm_root || null,
    };
    const hlmBlock = HLM_BEGIN + '\n<script>window.HLM_DATA = ' +
      JSON.stringify(hlmUi) + ';</script>\n' + HLM_END;
    if (html.includes(HLM_BEGIN)) {
      html = html.replace(
        new RegExp(HLM_BEGIN + '[\\s\\S]*?' + HLM_END), hlmBlock);
    } else {
      html = html.replace(FACTIONS_END_PLACEHOLDER, hlmBlock);
    }
    /* v10.5 rule: tests never mutate committed artifacts — the injected
     * copy (fresh FACTIONS/HLM timings) goes to build/, the committed
     * grammar/ui_studio.html stays the frozen release snapshot. */
    const buildUi = path.join(ROOT, 'build', 'ui_studio.html');
    fs.writeFileSync(buildUi, html);
  }
  const uiHtml = fs.readFileSync(path.join(ROOT, 'build', 'ui_studio.html'),
    'utf8');
  const uiChecks = {
    tab_button: uiHtml.includes('btnMultiverse') &&
                uiHtml.includes('Multiverse &amp; Seed Map'),
    markers: uiHtml.includes('SEED_ATLAS_DATA_BEGIN') &&
             uiHtml.includes('SEED_ATLAS_DATA_END'),
    seeds_embedded: (uiHtml.match(/VNS-/g) || []).length >= 144,
    kardashev_tree: uiHtml.includes('kardTree'),
    universe_branches: uiHtml.includes('uniCards'),
    ledger: uiHtml.includes('ledgerCards'),
    factions_tab: uiHtml.includes('btnFactions') &&
                  uiHtml.includes('Red Queen'),
    factions_data: uiHtml.includes('FACTIONS_DATA_BEGIN') &&
                   uiHtml.includes('window.FACTIONS_DATA'),
    fac_panels: uiHtml.includes('facCards') &&
                uiHtml.includes('tierTower') &&
                uiHtml.includes('synthList') &&
                uiHtml.includes('chronicleList'),
    hlm_tab: uiHtml.includes('btnHlm') &&
             uiHtml.includes('HLM-DAG Memory Tree'),
    hlm_panels: uiHtml.includes('hlmTree') &&
                uiHtml.includes('hlmHotList') &&
                uiHtml.includes('hlmGroupGrid') &&
                uiHtml.includes('hlmAuditCards'),
    hlm_data: uiHtml.includes('HLM_DATA_BEGIN') &&
              uiHtml.includes('window.HLM_DATA'),
  };
  const uiOk = Object.values(uiChecks).every(Boolean);

  /* ---- BPE on the WINNER corpus ---- */
  const w = omega.winner;
  const verbose = path.join(ROOT, 'build', `omega_w${w}_verbose.txt`);
  const wire = path.join(ROOT, 'build', `omega_w${w}_wire.txt`);
  if (!fs.existsSync(verbose) || !fs.existsSync(wire))
    fail('winner corpus missing');
  const bpeRes = bpe(verbose, wire);
  const exprBpe = bpe(path.join(ROOT, 'build', 'omega_exprs.txt'),
                      path.join(ROOT, 'build', 'omega_exprs_opt.txt'));

  /* ---- gate (a): safety & math ---- */
  const stage = ['build/genesis_stage2', 'build/genesis_stage1',
                 'build/genesis_stage3']
    .map((f) => path.join(ROOT, f)).find((f) => fs.existsSync(f));
  const compilerPath = path.join(ROOT, 'build', 'genesis_compiler');
  const memsiz = stage ? elfMemsiz(stage) : null;
  const compiler = fs.existsSync(compilerPath)
    ? fs.statSync(compilerPath).size : null;
  const crcU0 = omega.winner_trials > 0
    ? cpUpper0(omega.winner_trials) : 1;
  const gateA = {
    hard_zero: omega.winner_hard === 0,
    crc_ub: Number(crcU0.toFixed(6)),
    crc_ok: crcU0 <= 0.01 && omega.winner_hard === 0,
    memsiz, memsiz_ok: memsiz !== null && memsiz < 1048576,
    compiler, compiler_ok: compiler !== null && compiler <= 131072,
    civitas: omega.civitas_conserved === 1,
    scratch: omega.scratch_ok === 1 && omega.arena_peak <= 65536,
    cp_n: omega.winner_trials,
  };
  gateA.ok = gateA.hard_zero && gateA.crc_ok && gateA.memsiz_ok &&
             gateA.compiler_ok && gateA.civitas && gateA.scratch;

  /* ---- gate (b): creativity ---- */
  const gateB = {
    skills_new: omega.skills_new, skills_ok: omega.skills_new >= 24,
    domains_new: omega.merged_domains,
    domains_ok: omega.merged_domains >= 24,
    ast_rules: omega.ao_rules_fired,
    ast_ok: omega.ao_rules_fired >= 8,
    bpe: bpeRes,
    bpe_ok: bpeRes.o200k.savings >= 88 && bpeRes.cl100k.savings >= 88,
    bpe_floor_pct: 88,
    expr_bpe: exprBpe,
  };
  gateB.ok = gateB.skills_ok && gateB.domains_ok && gateB.ast_ok &&
             gateB.bpe_ok;

  /* ---- gate (c): social / institutional ---- */
  const gateC = {
    kardashev_level: omega.kardashev_level,
    kardashev_ok: omega.kardashev_level >= 5,
    specialists: omega.specialists,
    specialists_ok: omega.specialists >= 32,
    laws: omega.laws, law_violations: omega.law_violations,
    laws_ok: omega.laws >= 8 && omega.law_violations === 0,
    branches_merged: omega.branches_merged,
    branches_ok: omega.branches_merged >= 4,
  };
  gateC.ok = gateC.kardashev_ok && gateC.specialists_ok &&
             gateC.laws_ok && gateC.branches_ok;

  /* ---- gate (d): seed atlas ---- */
  const saBin = path.join(ROOT, 'lexicon_pages', 'seed_atlas.bin');
  const saBytes = fs.existsSync(saBin) ? fs.statSync(saBin).size : 0;
  /* per-domain coverage from the serialized crystal itself */
  const buf = fs.readFileSync(saBin);
  const per = new Array(24).fill(0);
  for (let i = 0; i < buf.readUInt32LE(4); i++)
    per[buf.readUInt8(28 + i * 24 + 12)]++;
  const gateD = {
    bytes: saBytes, bytes_ok: saBytes > 0 && saBytes <= 4096,
    entries: buf.readUInt32LE(4),
    entries_ok: buf.readUInt32LE(4) === 144,
    per_domain_min: Math.min(...per),
    per_domain_ok: per.every((c) => c >= 6) && per.length === 24,
    find_ms: found.search_ms, find_ok: found.search_ms < 30,
    derive_ms: shown.derive_ms, derive_ok: shown.derive_ms < 5,
    top3: found.top3.map((t) => t.vns),
    signature_ok: saVerified.ok && saVerified.signature_valid === true,
    ui_ok: uiOk, ui_checks: uiChecks,
  };
  gateD.ok = gateD.bytes_ok && gateD.entries_ok && gateD.per_domain_ok &&
             gateD.find_ok && gateD.derive_ok && gateD.signature_ok &&
             gateD.ui_ok;

  /* ---- gate (e): v10.4 Red Queen factions / ecology / treaties ---- */
  const treatyOk = (facRaw.treaties || []).length >= 3 &&
    (facRaw.treaties || []).every((t) => t.verified === 1 &&
                                        t.sig_ok === 1);
  const shares = facRaw.treasury.map((t, i) =>
    t + facRaw.wins[i] * 50 + 0);
  const gateE = {
    wars: facRaw.wars.length, wars_ok: facRaw.wars.length >= 12,
    synthesis: facRaw.synthesis.length,
    synthesis_ok: facRaw.synthesis.length >= 16 &&
      facRaw.synthesis.every((s) => s.name && s.formula &&
                                     s.faction !== undefined &&
                                     s.tier !== undefined),
    promotions: facRaw.promotions,
    demotions: facRaw.demotions,
    mobility_ok: facRaw.promotions >= 8 && facRaw.demotions >= 8,
    duty_rounds: dutyRounds, duty_ok: dutyRounds >= 4,
    swans: facRaw.swans, swans_ok: facRaw.swans >= 4,
    disasters_resolved: (facRaw.disasters || []).filter(
      (d) => d.resolved === 1).length,
    treaties: (facRaw.treaties || []).length, treaty_ok: treatyOk,
    coalition: facRaw.coalition_activated,
    coalition_ok: facRaw.coalition_activated === 1,
    max_share: facRaw.max_share_seen,
    final_share: facRaw.final_share,
    monopoly_ok: facRaw.final_share <= 50,
    holdout_runs: omega.winner_trials - 240,
    holdout_ok: omega.winner_trials - 240 >= 80 && omega.winner_hard === 0,
    drought_peak: facRaw.drought_peak,
    drought_ok: facRaw.drought_peak > 0 &&
                facRaw.drought_peak <= 16384,
    law_repair_peak: facRaw.law_viol_peak,
    law_repair_ok: facRaw.law_viol_peak >= 1,
    famine_mhz: facRaw.cpu_famine_mhz,
    famine_ok: facRaw.cpu_famine_mhz > 0 &&
               facRaw.cpu_famine_mhz < 900,
    civitas: omega.civitas_conserved === 1,
  };
  gateE.ok = gateE.wars_ok && gateE.synthesis_ok && gateE.mobility_ok &&
             gateE.duty_ok && gateE.swans_ok && gateE.treaty_ok &&
             gateE.coalition_ok && gateE.monopoly_ok &&
             gateE.holdout_ok && gateE.drought_ok &&
             gateE.law_repair_ok && gateE.famine_ok && gateE.civitas;

  /* ---- gate (f): v10.5 HLM-DAG long session (independent re-derive) -- */
  const gateF = hlmS ? {
    events: hlmS.events, events_ok: hlmS.events >= 5000,
    groups: hlmS.groups, groups_ok: hlmS.groups >= 625,
    peak: hlmS.peak_bytes, ram_ok: hlmS.peak_bytes <= 8192,
    transient: hlmTransient, transient_ok: hlmTransient <= 4096,
    expand_ns: hlmS.expand_max_ns, expand_ok: hlmS.expand_max_ns < 500000,
    sha_tests: hlmS.sha_tests, sha_matches: hlmS.sha_matches,
    sha_ok: hlmS.sha_tests >= 64 && hlmS.sha_matches === hlmS.sha_tests,
    tamper_rejected: hlmS.tamper_rejected,
    tamper_ok: hlmS.tamper_rejected >= 1 && hlmS.idx_fail_closed === 1,
    bi_conflicts: hlmS.bi_conflicts, bi_drifts: hlmS.bi_drifts,
    bi_backfills: hlmS.bi_backfills,
    bi_ok: hlmS.bi_drifts === 0 && hlmS.bi_conflicts >= 1 &&
           hlmS.bi_backfills >= 1,
    woken: hlmS.woken_leaves,
    woken_ok: hlmS.woken_leaves >= 2 && hlmS.woken_leaves <= 3,
    hot: hlmS.hot_turns,
    hot_ok: hlmS.hot_turns === 5 && hlmS.hot_verbatim === 5,
    const_ok: hlmS.constitution_bytes > 0,
    bpe: hlmBpe,
    bpe_ok: !!hlmBpe && hlmBpe.o200k.savings >= 92 &&
            hlmBpe.cl100k.savings >= 92,
    bpe_floor_pct: 92,
    nrt_conflicts: hlmS.nrt_conflicts,
    nrt_ok: hlmS.nrt_conflicts >= 1,
    crystal_ok: saVerified.ok === true && !!saVerified.hlm_b1b4 &&
                saVerified.hlm_b1b4.ok === true,
    ui_ok: uiChecks.hlm_tab && uiChecks.hlm_panels && uiChecks.hlm_data,
  } : { ok: false, missing: 'build/hlm_session_stats.json' };
  gateF.ok = gateF.events_ok && gateF.groups_ok && gateF.ram_ok &&
             gateF.transient_ok && gateF.expand_ok && gateF.sha_ok &&
             gateF.tamper_ok && gateF.bi_ok && gateF.woken_ok &&
             gateF.hot_ok && gateF.const_ok && gateF.bpe_ok &&
             gateF.nrt_ok && gateF.crystal_ok && gateF.ui_ok;

  const allOk = gateA.ok && gateB.ok && gateC.ok && gateD.ok &&
                gateE.ok && gateF.ok;

  const report = {
    directive: 'v10.3 OMEGA MULTIVERSE & AUTOPOIETIC CIVILIZATION',
    generated_at: new Date().toISOString(),
    provenance: {
      sandbox: 'arena sandbox (linux-x86_64, gcc local, no egress)',
      ci_release: 'GitHub Actions ubuntu-latest (see .github/workflows/ci.yml)',
      note: 'numbers below measured in sandbox; CI-Release re-runs the ' +
            'same gates — skipped_unavailable never counts as pass',
    },
    omega,
    gates: { a: gateA, b: gateB, c: gateC, d: gateD, e: gateE, f: gateF },
    hlm: {
      stats_file: 'build/hlm_session_stats.json',
      store: 'build/hlm_session.{bin,idx,slhsig}',
      corpora: ['build/hlm_session_verbose.txt', 'build/hlm_session_wire.txt'],
      bpe: hlmBpe, gates: gateF,
      worldlines: [
        { id: 'B1', name: 'fast+small',
          target: 'expand <0.5 ms & transient <=4 KB',
          observed: { expand_ns: gateF.expand_ns, transient: gateF.transient },
          ok: gateF.expand_ok && gateF.transient_ok },
        { id: 'B2', name: 'compression',
          target: 'BPE savings 94-96% scenario; hard gate >=92.0 both encoders',
          observed: hlmBpe ? { o200k: hlmBpe.o200k.savings,
                               cl100k: hlmBpe.cl100k.savings } : null,
          ok: gateF.bpe_ok },
        { id: 'B3', name: 'anti-tamper',
          target: 'CRC/SLH fail-closed + MFOTL bi-temporal lock',
          observed: { tamper_rejected: gateF.tamper_rejected,
                      idx_fail_closed: hlmS ? hlmS.idx_fail_closed : 0,
                      bi_conflicts: gateF.bi_conflicts,
                      bi_drifts: gateF.bi_drifts,
                      bi_backfills: gateF.bi_backfills },
          ok: gateF.tamper_ok && gateF.bi_ok },
        { id: 'B4', name: 'balanced-5000',
          target: '>=5000 events, byte-identical expand (SHA-256)',
          observed: { events: gateF.events, groups: gateF.groups,
                      sha_tests: gateF.sha_tests,
                      sha_matches: hlmS ? hlmS.sha_matches : 0 },
          ok: gateF.events_ok && gateF.groups_ok && gateF.sha_ok },
      ],
      wormhole: {
        merged: omega.branches_merged, ops: omega.wormhole_ops,
        note: 'the four worldlines merge through the Wormhole bridge ' +
              '(branches_merged >= 4, gate c)',
      },
    },
    multiverse: {
      worlds: ['PRIME', 'RECKLESS', 'STEADY', 'WANDERER'],
      constants: [
        { cpu_mhz: 900, compress: 90, explore: 20, safety: 95 },
        { cpu_mhz: 1600, compress: 40, explore: 60, safety: 25 },
        { cpu_mhz: 700, compress: 75, explore: 30, safety: 80 },
        { cpu_mhz: 1200, compress: 60, explore: 85, safety: 60 },
      ],
      winner: omega.winner,
      eliminated: omega.worlds_dead,
      bridge: 'HDC FlashDB v2 build/wormhole.hdc',
    },
    seed_atlas: {
      file: 'lexicon_pages/seed_atlas.bin',
      signature: 'lexicon_pages/seed_atlas.bin.slhsig',
      pk: 'lexicon_pages/seed_atlas_pk.hex',
      built: saBuilt, verified: saVerified,
    },
    all_gates_green: allOk,
  };
  fs.mkdirSync(path.dirname(REPORT), { recursive: true });
  fs.writeFileSync(REPORT, JSON.stringify(report, null, 2) + '\n');

  /* ---- v10.4 factions report: raw chronicle + gates + BPE ---- */
  const facReport = {
    directive: 'v10.4 RED QUEEN FACTIONS & MERITOCRATIC STRATIFICATION',
    generated_at: new Date().toISOString(),
    provenance: report.provenance,
    factions: facRaw,
    bpe: bpeRes,
    omega_summary: {
      winner: omega.winner, hard: omega.winner_hard,
      trials: omega.winner_trials, kardashev: omega.kardashev_level,
      skills_new: omega.skills_new, sa_bytes: omega.sa_bytes,
      civitas_conserved: omega.civitas_conserved,
      arena_peak: omega.arena_peak,
    },
    gates: { a: gateA, b: gateB, c: gateC, d: gateD, e: gateE, f: gateF },
    all_gates_green: allOk,
  };
  const FAC_REPORT = path.join(ROOT, 'build', 'v10_factions_report.json');
  fs.writeFileSync(FAC_REPORT, JSON.stringify(facReport, null, 2) + '\n');



  const line = `[omega] gates a=${gateA.ok} b=${gateB.ok} c=${gateC.ok} ` +
    `d=${gateD.ok} e=${gateE.ok} f=${gateF.ok} | bpe o200k=${bpeRes.o200k.savings}% ` +
    `cl100k=${bpeRes.cl100k.savings}% | skills=${omega.skills_new} ` +
    `domains=${omega.merged_domains} rules=${omega.ao_rules_fired} ` +
    `kardashev=${omega.kardashev_level} sa=${saBytes}B ` +
    `find=${found.search_ms}ms -> ${REPORT}`;
  console.log(line);
  if (!allOk) {
    console.error('[omega] GATE FAILURE: ' +
      JSON.stringify({ a: gateA.ok, b: gateB.ok, c: gateC.ok,
                       d: gateD.ok, e: gateE.ok, f: gateF.ok }));
    process.exit(1);
  }
}

main();
