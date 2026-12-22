#!/usr/bin/env node
/**
 * ViNext v5.0 — 24/7 Autonomous Background Evolution & Harvesting Daemon (HF Space)
 * - Runs bounded cycles of 3-way differential fuzzing, E-Graph saturation,
 *   STOKE/MAP-Elites synthesis, Open-Ended Novelty Search, and Anti-Bloat Distillation.
 * - Sleeps CYCLE_REST_MS between cycles to avoid saturating free 2 vCPU hardware.
 * - Packs verified new discoveries into FIPS 205 SLH-DSA-SHAKE-128f pg_receipt_t
 *   and pushes to GitHub /receipts_inbox when GH_TOKEN is set (gracefully skips if unset).
 * - Automatically attaches `Authorization: Bearer <HF_TOKEN>` to outbound HTTPS
 *   requests sent to huggingface.co or hf.co (including subdomains) when HF_TOKEN
 *   is configured in Space Secrets, and skips gracefully when unset.
 * - Serves a minimal read-only status page on 0.0.0.0:7860.
 * - Zero npm dependencies; never echoes secrets; never scans external networks.
 */
import crypto from 'node:crypto';
import { encodeDynamicReport } from './dynamic_receipt.mjs';
import { distillOmniModule } from './omni_modules.mjs';
import { proposeOmniTask } from './omni_cortex.mjs';
import { publishReceiptPair, swarmWorker } from './swarm_git.mjs';
import { callTool, mcpToolsList, mcpResourcesList, num3Decode, somaPulseDecodeWire } from '../mcp/server.mjs';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import { execFile } from 'node:child_process';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { promisify } from 'node:util';

const execFileAsync = promisify(execFile);
const HERE = path.dirname(fileURLToPath(import.meta.url));

const HOST = process.env.HOST || '0.0.0.0';
const PORT = Number(process.env.PORT || 7860);
const BIN_DIR = process.env.BIN_DIR || path.resolve(HERE, '..', 'build');
const STATE_DIR = process.env.STATE_DIR || '/tmp/vinext_state';
const SEED_GEMS = process.env.SEED_GEMS || path.resolve(HERE, '..', 'core', 'soar_gems.json');
const FUZZ_CASES = Math.max(0, Number(process.env.FUZZ_CASES || 1200));
const STANDALONE_CASES = Math.max(0, Number(process.env.STANDALONE_CASES || 60));
const STOKE_ITERS = Math.max(1000, Number(process.env.STOKE_ITERS || 80000));
const NOVELTY_STEPS = Math.max(500, Number(process.env.NOVELTY_STEPS || 35000));
const WORLD_EPISODES = Math.max(0, Number(process.env.WORLD_EPISODES || 120));
const CYCLE_REST_MS = Math.max(100, Number(process.env.CYCLE_REST_MS || 300000));
const MAX_CYCLES = Number(process.env.MAX_CYCLES || 0); /* 0 = run forever */

const GH_TOKEN = (process.env.GH_TOKEN || '').trim();
const GH_REPO = (process.env.GH_REPO || 'BachDaThan/ViNext').trim();
const GH_BRANCH = (process.env.GH_BRANCH || 'main').trim();
const WORKER = swarmWorker(process.env.WORKER_ID, process.env.WORKER_ROLE);
const LOCAL_SWARM_REMOTE = !GH_TOKEN && path.isAbsolute(process.env.SWARM_LOCAL_REMOTE || '')
  ? pathToFileURL(process.env.SWARM_LOCAL_REMOTE).href : null;
const VALID_REPO = /^[A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+$/.test(GH_REPO);

const RAW_HF_TOKEN = (process.env.HF_TOKEN || '').trim();
const HF_TOKEN = RAW_HF_TOKEN && !/[\r\n]/.test(RAW_HF_TOKEN) ? RAW_HF_TOKEN : '';
const HF_TOKEN_INVALID = Boolean(RAW_HF_TOKEN && !HF_TOKEN);
const HF_BASE_FETCH = Symbol.for('vinext.hfAuthBaseFetch');

const EVOLVE_BIN = path.join(BIN_DIR, 'evolve_engine');
const PG_BIN = path.join(BIN_DIR, 'proofgrid_node');
const WORLD_BIN = path.join(BIN_DIR, 'world_sim');
const CC_S0 = path.join(BIN_DIR, 'genesis_stage0');
const CC_S2 = path.join(BIN_DIR, 'genesis_compiler');
const INDEX_HTML = fs.readFileSync(path.join(HERE, 'index.html'));

const startedAt = Date.now();
let stopping = false;

const status = {
  version: '8.0.0-vinext',
  state: 'starting',
  cycle: 0,
  cycle_rest_ms: CYCLE_REST_MS,
  uptime_sec: 0,
  fuzz_total: 0,
  fuzz_failed: 0,
  fuzz_last_ms: 0,
  world_episodes_total: 0,
  world_hard_failures: 0,
  world_loss_sum: 0,
  world_crc_ub: 1.0,
  egraph_merges: 0,
  egraph_nodes: 0,
  soar_verified: 0,
  soar_total: 14,
  novel_archive_size: 0,
  novel_unique_total: 0,
  distill_bench_before: 120,
  distill_bench_after: 120,
  distill_lib_before: 0,
  distill_lib_after: 0,
  distill_rules: 0,
  slh_pk: '',
  receipts_emitted: 0,
  receipts_pushed: 0,
  gh_status: !GH_TOKEN ? 'skipped (GH_TOKEN unset)' : (VALID_REPO ? `configured (${GH_REPO})` : 'invalid GH_REPO'),
  hf_status: HF_TOKEN ? 'configured (HF_TOKEN set)' : (HF_TOKEN_INVALID ? 'ignored (invalid HF_TOKEN)' : 'anonymous (HF_TOKEN unset)'),
  loadavg_1m: '0.00',
  rss_mb: 0,
  top_novel: [],
  harness: { generation: 0, commits: 0, rollbacks: 0, best_reward: -1e9, params: null },
  events: [],
};

// Stage 3 Item 8: Safe Self-Modifying Harness with SHA-256 reversible snapshots
export class SelfModifyingHarness {
  constructor(stateDir, defaults) {
    this.dir = path.join(stateDir, 'harness_snaps');
    fs.mkdirSync(this.dir, { recursive: true });
    this.current = { ...defaults };
    this.generation = 0;
    this.commits = 0;
    this.rollbacks = 0;
    this.bestReward = -1e9;
    this.bestCrcUb = 1.0;
    this.pendingSnap = null;
    this.snapshots = [];
    this.snapshot('init');
  }
  snapshot(label) {
    const payload = JSON.stringify({ generation: this.generation, label, params: this.current }, null, 2);
    const sha256 = crypto.createHash('sha256').update(payload).digest('hex');
    const file = path.join(this.dir, `snap_${String(this.generation).padStart(4, '0')}_${sha256.slice(0, 8)}.json`);
    fs.writeFileSync(file, payload, 'utf8');
    const rec = { generation: this.generation, label, sha256, file, params: { ...this.current } };
    this.snapshots.push(rec);
    while (this.snapshots.length > 16) {
      const old = this.snapshots.shift();
      try { fs.rmSync(old.file, { force: true }); } catch { /* ignore */ }
    }
    return rec;
  }
  propose(cycle) {
    this.pendingSnap = this.snapshot(`pre_${cycle}`);
    const next = { ...this.current };
    const slot = cycle % 3;
    if (slot === 0) next.stoke_iters = Math.min(200000, Math.max(5000, Math.round(next.stoke_iters * (cycle % 2 === 0 ? 1.15 : 0.9))));
    else if (slot === 1) next.novelty_steps = Math.min(80000, Math.max(2000, Math.round(next.novelty_steps * (cycle % 4 === 1 ? 1.2 : 0.85))));
    else next.fuzz_cases = Math.min(1000, Math.max(100, next.fuzz_cases + (cycle % 2 === 0 ? 50 : -50)));
    this.current = next;
    this.generation++;
    return { ...this.current };
  }
  evaluate({ reward, hardFail = false, crcUb = 0.0 }) {
    if (!this.pendingSnap) return { action: 'noop', params: { ...this.current } };
    const improved = !hardFail && crcUb <= Math.max(0.01, this.bestCrcUb + 1e-6) && reward >= this.bestReward;
    if (improved) {
      this.bestReward = reward;
      this.bestCrcUb = Math.min(this.bestCrcUb, crcUb);
      this.commits++;
      this.pendingSnap = null;
      return { action: 'commit', generation: this.generation, params: { ...this.current } };
    }
    // Reversible rollback from verified SHA-256 snapshot on disk
    const snap = this.pendingSnap;
    const raw = fs.readFileSync(snap.file, 'utf8');
    const actual = crypto.createHash('sha256').update(raw).digest('hex');
    this.current = actual === snap.sha256 ? JSON.parse(raw).params : { ...snap.params };
    this.rollbacks++;
    this.pendingSnap = null;
    return { action: 'rollback', restored_sha256: snap.sha256, params: { ...this.current } };
  }
  summary() {
    return {
      generation: this.generation,
      commits: this.commits,
      rollbacks: this.rollbacks,
      best_reward: Number.isFinite(this.bestReward) && this.bestReward > -1e8 ? Number(this.bestReward.toFixed(4)) : null,
      snapshots_kept: this.snapshots.length,
      params: { ...this.current },
    };
  }
}

function log(msg) {
  const line = `[${new Date().toISOString().slice(11, 19)}] ${msg}`;
  status.events.unshift(line);
  if (status.events.length > 20) status.events.length = 20;
  console.log(line);
}

function sleep(ms) {
  return new Promise((resolve) => {
    const t = setTimeout(resolve, ms);
    const check = setInterval(() => {
      if (stopping) { clearTimeout(t); clearInterval(check); resolve(); }
    }, 100);
    t.unref?.();
    check.unref?.();
  });
}

async function ensureIdentity(keyPath, seedPath) {
  if (!fs.existsSync(keyPath)) {
    let seed = (process.env.PROOFGRID_SEED || '').trim();
    if (!seed) {
      if (fs.existsSync(seedPath)) {
        seed = fs.readFileSync(seedPath, 'utf8').trim();
      } else {
        seed = crypto.randomBytes(32).toString('hex');
        fs.writeFileSync(seedPath, seed + '\n', { mode: 0o600 });
      }
    }
    const { stdout } = await execFileAsync(PG_BIN, ['keygen', '--seed', seed, '--out-key', keyPath]);
    const info = JSON.parse(stdout.trim());
    status.slh_pk = info.pk;
    log(`SLH-DSA-SHAKE-128f key ready (stateless): ${info.pk.slice(0, 16)}...`);
  } else {
    const { stdout } = await execFileAsync(PG_BIN, ['pubkey', '--key', keyPath]);
    const info = JSON.parse(stdout.trim());
    status.slh_pk = info.pk;
    log(`SLH-DSA-SHAKE-128f key reloaded: ${info.pk.slice(0, 16)}...`);
  }
}

export function isHuggingFaceHost(hostname) {
  const h = String(hostname || '').toLowerCase().replace(/\.$/, '');
  return (
    h === 'huggingface.co' || h.endsWith('.huggingface.co') ||
    h === 'hf.co' || h.endsWith('.hf.co')
  );
}

export function isHuggingFaceUrl(input) {
  let u;
  try {
    if (input instanceof URL) u = input;
    else if (typeof input === 'string') u = new URL(input);
    else if (input && typeof input.url === 'string') u = new URL(input.url);
    else return false;
  } catch {
    return false;
  }
  return u.protocol === 'https:' && isHuggingFaceHost(u.hostname);
}

export function withHfAuth(input, init, token = HF_TOKEN) {
  if (!token || /[\r\n]/.test(token) || !isHuggingFaceUrl(input)) return init;
  const headers = init?.headers !== undefined
    ? new Headers(init.headers)
    : new Headers(input && typeof input === 'object' && 'headers' in input ? input.headers : undefined);
  if (headers.has('authorization')) return init;
  headers.set('Authorization', `Bearer ${token}`);
  return { ...(init || {}), headers };
}

export function hfFetch(input, init, fetchImpl = globalThis.fetch, token = HF_TOKEN) {
  return fetchImpl(input, withHfAuth(input, init, token));
}

export function installHfAuthFetch(token = HF_TOKEN, target = globalThis) {
  if (!target || typeof target.fetch !== 'function') return undefined;
  const baseFetch = target.fetch[HF_BASE_FETCH] || target.fetch;
  if (!token || /[\r\n]/.test(token)) return target.fetch;
  const wrapped = function hfAuthFetch(input, init) {
    return baseFetch.call(this, input, withHfAuth(input, init, token));
  };
  wrapped[HF_BASE_FETCH] = baseFetch;
  target.fetch = wrapped;
  return wrapped;
}



function loadSeenSet(seenPath) {
  try {
    return new Set(JSON.parse(fs.readFileSync(seenPath, 'utf8')));
  } catch {
    return new Set();
  }
}

function saveSeenSet(seenPath, set) {
  const arr = Array.from(set).slice(-4096);
  fs.writeFileSync(seenPath, JSON.stringify(arr), 'utf8');
}

/* Read local instrumentation only; cloud hosts generally expose neither
 * battery nor thermal readings. Missing configured sensors fail closed. */
async function updateSoph(paths) {
  const q = (v) => Math.round(Math.max(0, Math.min(1, Number.isFinite(v) ? v : 0)) * 4096);
  function instrument(name, convert) {
    const file = process.env[name];
    if (!file) return 1;
    try {
      const raw = fs.readFileSync(file, 'utf8').trim();
      return /^-?\d+$/.test(raw) ? convert(Number(raw)) : 0;
    } catch { return 0; }
  }
  const battery = instrument('SOPH_BATTERY_PATH', (v) => Math.max(0, Math.min(1, (v - 10) / 25)));
  const thermal = instrument('SOPH_THERMAL_PATH', (v) => Math.max(0, Math.min(1, (90000 - v) / 20000)));
  const energy = q(Math.min(battery, thermal));
  const integrity = status.fuzz_failed || status.world_hard_failures ? 1024 : 4096;
  const sensors = [q(battery), q(thermal), q(os.loadavg()[0] / os.availableParallelism()),
    integrity, q(status.world_crc_ub * 100), q(status.soar_verified / 14),
    q(status.civitas?.accepted / 64), q(status.aeon_archive?.composed_depth / 32)];
  const bin = path.join(BIN_DIR, 'soph_host');
  if (!fs.existsSync(bin) && !process.env.SOPH_BATTERY_PATH && !process.env.SOPH_THERMAL_PATH) return null;
  try {
    const { stdout } = await execFileAsync(bin, [paths.sophPath, ...[energy, integrity, ...sensors].map(String)],
      { timeout: 5000, maxBuffer: 4096 });
    return JSON.parse(stdout);
  } catch (err) {
    log(`SOPH stopped scheduling: ${err.code ?? err.message}`);
    return { energy, integrity, compute: 0, error: 'checkpoint or controller failure' };
  }
}

async function runCycle(cycle, paths, seenFps, harness) {
  status.cycle = cycle;
  status.worker = { id: WORKER.id, role: WORKER.role };
  status.state = 'evolving';
  const proposed = harness ? harness.propose(cycle) : { stoke_iters: STOKE_ITERS, novelty_steps: NOVELTY_STEPS, fuzz_cases: FUZZ_CASES };
  const hp = { ...proposed };
  if (WORKER.role === 'fast') {
    hp.stoke_iters = Math.min(hp.stoke_iters, 25000);
    hp.novelty_steps = Math.min(hp.novelty_steps, 6000);
  } else if (WORKER.role === 'deep') {
    hp.stoke_iters = Math.max(hp.stoke_iters, 60000);
    hp.novelty_steps = Math.max(hp.novelty_steps, 20000);
  }
  const control = status.soph;
  if (control) {
    const scale = (v, signal) => Math.ceil(v * Math.max(1024, signal) / 4096);
    hp.stoke_iters = scale(hp.stoke_iters, control.compute);
    hp.novelty_steps = scale(hp.novelty_steps, control.explore);
  }
  const seed = WORKER.seed(cycle, Date.now());
  log(`cycle ${cycle} start (seed=${seed}, fuzz=${hp.fuzz_cases}, novelty=${hp.novelty_steps}, stoke=${hp.stoke_iters})`);

  const args = [
    '--seed', String(seed),
    '--worker-role', WORKER.role,
    '--iters', String(hp.stoke_iters),
    '--novelty', String(hp.novelty_steps),
    '--compiler', CC_S2,
    '--ref-compiler', CC_S0,
    '--regress-dir', paths.regressDir,
    '--out', paths.gemsPath,
    '--out-discovery', paths.discPath,
    '--hdc-db', paths.hdcPath,
  ];
  if (hp.fuzz_cases > 0) {
    args.push('--fuzz', String(hp.fuzz_cases), '--standalone', String(STANDALONE_CASES), '--fuzz-report', paths.fuzzPath);
  }

  let evFailed = false;
  try {
    await execFileAsync(EVOLVE_BIN, args, { maxBuffer: 4 * 1024 * 1024 });
  } catch (err) {
    evFailed = true;
    log(`cycle ${cycle} evolve_engine exited ${err.code ?? 'err'} (checking reports)`);
  }

  let civitasTemp;
  try {
    civitasTemp = fs.mkdtempSync(path.join(STATE_DIR, '.civitas-'));
    const board = path.join(civitasTemp, 'epoch.hfdb');
    const output = path.join(STATE_DIR, 'dynamic-curriculum.json');
    const macroDb = path.join(STATE_DIR, 'dynamic-macros.hfdb');
    let library = '', chain = '';
    if (fs.existsSync(output)) {
      const previous = JSON.parse(fs.readFileSync(output, 'utf8'));
      if (!fs.existsSync(macroDb) && ((previous.format === 'ViNext-Dynamic-Codec' && previous.version === 1) ||
           (previous.format === 'ViNext-Dynamic-Curriculum' && previous.version === 2)) &&
          typeof previous.macro_encoding === 'string' && /^(?:[0-9a-z]{2}){0,32}$/.test(previous.macro_encoding))
        library = previous.macro_encoding;
      if (previous.archive?.chain !== undefined) {
        if (typeof previous.archive.chain !== 'string' || !/^(?:[0-9a-f]{16}[3-7][0-3.]{7}){0,32}$/.test(previous.archive.chain))
          throw new Error('invalid AEON archive chain');
        chain = previous.archive.chain;
      }
    }
    const { stdout } = await execFileAsync(EVOLVE_BIN,
      ['--dynamic-curriculum', '--aeon', '--aeon-chain', chain, '--seed', String(seed), '--dynamic-library', library, '--macro-db', macroDb, '--civitas-board', board],
      { maxBuffer: 1024 * 1024 });
    const curriculum = JSON.parse(stdout);
    if (curriculum.format !== 'ViNext-Dynamic-Curriculum' || curriculum.version !== 2)
      throw new Error('unsupported dynamic curriculum format');
    if (curriculum.discoveries.length > 0) {
      const payload = encodeDynamicReport(stdout);
      const digest = payload.subarray(8, 40).toString('hex');
      const temp = fs.mkdtempSync(path.join(paths.receiptsDir, '.dyn-'));
      try {
        const input = path.join(temp, 'report.bin');
        const shard = path.join(temp, 'report.shard');
        const receipt = path.join(temp, 'report.receipt');
        fs.writeFileSync(input, payload);
        const reportPath = path.join(temp, 'report.json');
        fs.writeFileSync(reportPath, stdout);
        await execFileAsync(PG_BIN, ['pack-dynamic', '--opt-in', '--key', paths.keyPath,
          '--in', input, '--out-shard', shard, '--out-receipt', receipt,
          '--job-id', String(cycle), '--shard-id', String(seed)]);
        const checked = JSON.parse((await execFileAsync(PG_BIN, ['verify', '--allow-self-signed',
          '--shard', shard, '--receipt', receipt, '--in', reportPath])).stdout);
        if (!checked.verified || checked.pk !== status.slh_pk || checked.report_sha3_256 !== digest)
          throw new Error('dynamic receipt verification mismatch');
        fs.unlinkSync(input);
        fs.renameSync(temp, path.join(paths.receiptsDir, `dyn_${Date.now()}_c${cycle}_${digest.slice(0, 12)}`));
        status.receipts_emitted++;
      } finally {
        fs.rmSync(temp, { recursive: true, force: true });
      }
    }
    fs.renameSync(board, path.join(STATE_DIR, 'civitas-latest.hfdb'));
    fs.writeFileSync(`${output}.tmp`, stdout, 'utf8');
    fs.renameSync(`${output}.tmp`, output);
    status.civitas = curriculum.civitas;
    status.aeon_archive = curriculum.archive;
  } catch (err) {
    log(`cycle ${cycle} dynamic curriculum failed: ${err.message}`);
  } finally {
    if (civitasTemp) fs.rmSync(civitasTemp, { recursive: true, force: true });
  }

  let cortex = null;
  try {
    cortex = await proposeOmniTask({ executable: process.env.OMNI_BITNET_CLI,
      model: process.env.OMNI_BITNET_GGUF, grammar: path.resolve(HERE, '../grammar/vinext.gbnf'), seed });
  } catch (err) {
    log(`cycle ${cycle} local OMNI cortex unavailable (${err.code ?? err.name}); using C11 seeds`);
  }
  for (const [domain, format] of [['graph', 'Graph'], ['utf8', 'UTF8'], ['protocol', 'Protocol']]) {
    try {
      const taskSeed = cortex?.domain === domain ? cortex.seed : seed;
      const { stdout } = await execFileAsync(EVOLVE_BIN, [`--omni-${domain}`, '--seed', String(taskSeed)],
        { maxBuffer: 16384 });
      const report = JSON.parse(stdout);
      if (report.format !== `ViNext-Omni-${format}` || report.version !== 1)
        throw new Error(`unsupported ${domain} forge report`);
      const output = path.join(STATE_DIR, `omni-${domain}.json`);
      fs.writeFileSync(`${output}.tmp`, stdout, 'utf8');
      fs.renameSync(`${output}.tmp`, output);
      const outDir = path.join(STATE_DIR, 'omni-modules');
      fs.mkdirSync(outDir, { recursive: true });
      await distillOmniModule({ domain, report, compiler: CC_S2, pg: PG_BIN, key: paths.keyPath,
        expectedKey: status.slh_pk, outDir, name: `${domain}_${Date.now()}_c${cycle}` });
    } catch (err) {
      log(`cycle ${cycle} ${domain} forge failed: ${err.message}`);
    }
  }

  if (fs.existsSync(paths.fuzzPath)) {
    try {
      const fz = JSON.parse(fs.readFileSync(paths.fuzzPath, 'utf8'));
      status.fuzz_total += Number(fz.total_cases || 0);
      status.fuzz_failed += Number(fz.failed_cases || 0);
      status.fuzz_last_ms = Math.round(Number(fz.elapsed_ms || 0));
    } catch { /* ignore transient parse error */ }
  }

  let hasFreshDiscovery = false;
  if (fs.existsSync(paths.gemsPath)) {
    try {
      const gm = JSON.parse(fs.readFileSync(paths.gemsPath, 'utf8'));
      status.egraph_merges = gm.egraph?.merges ?? 0;
      status.egraph_nodes = gm.egraph?.nodes ?? 0;
      status.soar_total = (gm.soar_gems || []).length;
      status.soar_verified = (gm.soar_gems || []).filter((g) => g.verified).length;
      status.novel_archive_size = (gm.novelty_archive || []).length;
      status.novel_unique_total += Number(gm.novelty_stats?.unique_behaviors || 0);
      status.distill_bench_before = gm.anti_bloat?.tokens_before ?? 120;
      status.distill_bench_after = gm.anti_bloat?.tokens_after ?? 120;
      status.distill_lib_before = gm.anti_bloat_distillation?.tokens_before ?? 0;
      status.distill_lib_after = gm.anti_bloat_distillation?.tokens_after ?? 0;
      status.distill_rules = gm.anti_bloat_distillation?.rules_extracted ?? 0;
      status.top_novel = (gm.novelty_archive || []).slice(0, 8);
      for (const n of gm.novelty_archive || []) {
        if (n.fingerprint && !seenFps.has(n.fingerprint)) {
          seenFps.add(n.fingerprint);
          hasFreshDiscovery = true;
        }
      }
      for (const g of gm.soar_gems || []) {
        if (g.verified && g.name) {
          const gk = `gem:${g.name}:${g.ops}`;
          if (!seenFps.has(gk)) {
            seenFps.add(gk);
            hasFreshDiscovery = true;
          }
        }
      }
      saveSeenSet(paths.seenPath, seenFps);
    } catch { /* ignore */ }
  }

  if (!evFailed && hasFreshDiscovery && fs.existsSync(paths.discPath)) {
    const tag = `ev_${Date.now()}_c${cycle}_w${WORKER.id}_${status.slh_pk.slice(0, 8)}`;
    const shardOut = path.join(paths.receiptsDir, `${tag}.shard`);
    const recOut = path.join(paths.receiptsDir, `${tag}.receipt`);
    try {
      const { stdout } = await execFileAsync(PG_BIN, [
        'pack-evolve', '--opt-in',
        '--key', paths.keyPath,
        '--in', paths.discPath,
        '--out-shard', shardOut,
        '--out-receipt', recOut,
        '--job-id', String(cycle),
        '--shard-id', String(seed & 0xffff),
      ]);
      const packed = JSON.parse(stdout.trim());
      if (packed.ok) {
        status.receipts_emitted++;
        log(`signed SLH-DSA receipt ${tag} (${packed.count} verified algos, ${packed.receipt_bytes} B)`);
        if (LOCAL_SWARM_REMOTE || (GH_TOKEN && VALID_REPO)) {
          try {
            await publishReceiptPair({ remote: LOCAL_SWARM_REMOTE || `https://github.com/${GH_REPO}.git`, branch: GH_BRANCH,
              tag, shard: fs.readFileSync(shardOut), receipt: fs.readFileSync(recOut), token: GH_TOKEN });
            status.receipts_pushed++;
            status.gh_status = `pushed (${status.receipts_pushed} ok)`;
            log(`pushed ${tag}.{shard,receipt} -> ${GH_REPO}/receipts_inbox`);
            fs.unlinkSync(shardOut);
            fs.unlinkSync(recOut);
          } catch (perr) {
            status.gh_status = `push retry pending (${perr.message})`;
            log(`GitHub push skipped/failed for ${tag}: ${perr.message} (kept locally)`);
          }
        }
      }
    } catch (e) {
      log(`pack-evolve skipped: ${e.code ?? e.message}`);
    }
  } else {
    log(`cycle ${cycle} done (no new discoveries to package; fuzz_total=${status.fuzz_total})`);
  }

  /* ViNext v5.0: Adversarial World Architect + Metamorphic Testing + OMNI-EPIC/POET Forge */
  if (WORLD_EPISODES > 0 && fs.existsSync(WORLD_BIN)) {
    const worldOut = path.join(STATE_DIR, 'world_report.json');
    try {
      await execFileAsync(WORLD_BIN, ['--seed', String(seed), '--episodes', String(WORLD_EPISODES), '--out', worldOut]);
      const wr = JSON.parse(fs.readFileSync(worldOut, 'utf8'));
      status.world_episodes_total += Number(wr.total_episodes || 0);
      status.world_hard_failures += Number(wr.hard_failures || 0);
      status.world_loss_sum += Number(wr.loss_sum || 0);
      status.world_crc_ub = Number(((status.world_loss_sum + 1) / (status.world_episodes_total + 1)).toFixed(6));
      if (wr.poet_forge) {
        status.poet_niches = Number(wr.poet_forge.niches_created || 0);
        status.poet_max_interestingness = Number(wr.poet_forge.max_interestingness || 0);
      }
      log(`world_sim ok (+${wr.total_episodes} ep, hf=${wr.hard_failures}, crc_ub=${status.world_crc_ub}, poet_niches=${status.poet_niches ?? 0})`);
    } catch (we) {
      status.world_hard_failures++;
      log(`world_sim flagged failure: ${we.code ?? we.message}`);
    }
  }

  /* ViNext v5.0: Autonomous SPDX-Firewall Harvester + Library Forging (every cycle 1 or % 4) */
  const repoRoot = path.resolve(HERE, '..');
  const harvScript = path.join(repoRoot, 'scripts', 'open_harvester.mjs');
  const forgeScript = path.join(repoRoot, 'scripts', 'forge_library.mjs');
  if ((cycle === 1 || cycle % 4 === 0) && fs.existsSync(harvScript)) {
    try {
      const hOut = path.join(STATE_DIR, 'harvest_report.json');
      const kgOut = path.join(STATE_DIR, 'knowledge_graph.hfdb');
      const { stdout } = await execFileAsync('node', [harvScript, '--live', '--kg', kgOut, '--out', hOut]);
      const hr = JSON.parse(stdout.trim());
      status.harvest_accepted = Number(hr.accepted || 0);
      status.harvest_rejected = Number(hr.rejected || 0);
      status.kg_triples = Number(hr.kg_triples_written || 0);
      log(`harvester ok (mode=${hr.mode}, acc=${hr.accepted}, rej=${hr.rejected}, kg+=${hr.kg_triples_written})`);
    } catch (he) {
      log(`harvester skipped: ${he.code ?? he.message}`);
    }
  }
  if (WORKER.role !== 'fast' && (cycle === 1 || cycle % 8 === 0) && fs.existsSync(forgeScript) && fs.existsSync(path.join(BIN_DIR, 'genesis_compiler'))) {
    try {
      const fOut = path.join(STATE_DIR, 'forge_report.json');
      await execFileAsync('node', [forgeScript, '--no-sign', '--out', fOut]);
      const fr = JSON.parse(fs.readFileSync(fOut, 'utf8'));
      status.forge_cases = Number(fr.total_cases || 0);
      status.forge_diffs = Number(fr.total_diffs || 0);
      log(`forge ok (${fr.forged_count} libs, ${fr.total_cases} cases, diffs=${fr.total_diffs})`);
    } catch (fe) {
      log(`forge skipped: ${fe.code ?? fe.message}`);
    }
  }

  /* ViNext v6.0 Omega: DGM Multi-Branch Archive + Meta-Objective Evolution */
  const omegaBin = path.join(BIN_DIR, 'vinext_omega');
  if (fs.existsSync(omegaBin)) {
    try {
      const dgmDb = path.join(STATE_DIR, 'dgm_archive.fdb');
      const { stdout } = await execFileAsync(omegaBin, ['dgm', '--db', dgmDb, '--steps', '4']);
      const dr = JSON.parse(stdout.trim());
      status.dgm = dr.archive;
      log(`dgm ok (nodes=${dr.archive.nodes}, acc=${dr.archive.accepted}, best=${dr.archive.best_fitness})`);
    } catch (de) {
      log(`dgm skipped: ${de.code ?? de.message}`);
    }
  }
  const metaScript = path.join(repoRoot, 'scripts', 'meta_objective.mjs');
  if (fs.existsSync(metaScript)) {
    try {
      const { stdout } = await execFileAsync('node', [metaScript]);
      status.meta_objective = JSON.parse(stdout.trim());
    } catch { /* ignore */ }
  }

  /* Keep local unpushed receipts directory bounded (max 16 pairs = ~320 KB) */
  try {
    const shards = fs.readdirSync(paths.receiptsDir).filter((f) => f.endsWith('.shard')).sort();
    while (shards.length > 16) {
      const old = shards.shift();
      fs.rmSync(path.join(paths.receiptsDir, old), { force: true });
      fs.rmSync(path.join(paths.receiptsDir, old.slice(0, -6) + '.receipt'), { force: true });
    }
  } catch { /* ignore */ }
}

/* ---------------------------------------------------------------------------
 * v9.0 OMNI-BRIDGE: MCP 2026-07-28 Stateless (POST /mcp) + A2A v1.0
 * (POST /a2a + GET /.well-known/agent.json) on the HF Space port.
 * Stateless = one JSON-RPC request per HTTP request, no session store.
 * ------------------------------------------------------------------------ */
function readBody(req, cap = 1024 * 1024) {
  return new Promise((resolve, reject) => {
    let size = 0;
    const chunks = [];
    req.on('data', (c) => {
      size += c.length;
      if (size > cap) { reject(new Error('payload too large')); req.destroy(); return; }
      chunks.push(c);
    });
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

async function handleMcpStateless(req, res) {
  let body;
  try { body = await readBody(req); } catch (e) {
    res.writeHead(413, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ jsonrpc: '2.0', id: null, error: { code: -32700, message: e.message } }));
    return;
  }
  let msg;
  try { msg = JSON.parse(body); } catch {
    res.writeHead(400, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ jsonrpc: '2.0', id: null, error: { code: -32700, message: 'Parse error' } }));
    return;
  }
  const reply = (obj) => {
    res.writeHead(200, {
      'Content-Type': 'application/json',
      'MCP-Protocol-Version': '2026-07-28',
      'Cache-Control': obj.id === undefined ? 'no-store' : 'no-store',
    });
    res.end(JSON.stringify(obj));
  };
  // notifications (no id): accepted, no body content
  if (msg.id === undefined && msg.method && msg.method.startsWith('notifications/')) {
    res.writeHead(202, { 'MCP-Protocol-Version': '2026-07-28' });
    res.end();
    return;
  }
  try {
    if (msg.method === 'initialize') {
      return reply({ jsonrpc: '2.0', id: msg.id, result: {
        protocolVersion: '2026-07-28',
        capabilities: { tools: {}, resources: {} },
        serverInfo: { name: 'vinext-hf-bridge', version: '9.0.0' },
        instructions: 'ViNext v9.0 OMNI-SYNTHESIS stateless MCP bridge. Stable surfaces are cache-pinned.',
        _meta: { cacheControl: { type: 'persistent' } },
      } });
    }
    if (msg.method === 'ping') return reply({ jsonrpc: '2.0', id: msg.id, result: {} });
    if (msg.method === 'tools/list') {
      const result = { tools: mcpToolsList(), _meta: { cacheControl: { type: 'persistent' } } };
      return reply({ jsonrpc: '2.0', id: msg.id, result });
    }
    if (msg.method === 'resources/list') {
      const result = { resources: mcpResourcesList().map(({ uri, name, mimeType }) => ({ uri, name, mimeType })),
                       _meta: { cacheControl: { type: 'persistent' } } };
      return reply({ jsonrpc: '2.0', id: msg.id, result });
    }
    if (msg.method === 'tools/call') {
      const text = callTool(msg.params?.name, msg.params?.arguments || {});
      const result = { content: [{ type: 'text', text }] };
      try {
        const parsed = JSON.parse(text);
        if (parsed && typeof parsed === 'object' && !Array.isArray(parsed)) result.structuredContent = parsed;
      } catch { /* text-only */ }
      return reply({ jsonrpc: '2.0', id: msg.id, result });
    }
    reply({ jsonrpc: '2.0', id: msg.id, error: { code: -32601, message: `Method not found: ${msg.method}` } });
  } catch (err) {
    reply({ jsonrpc: '2.0', id: msg.id, error: { code: -32000, message: err.message } });
  }
}

async function handleA2a(req, res) {
  let body;
  try { body = await readBody(req); } catch (e) {
    res.writeHead(413, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ jsonrpc: '2.0', id: null, error: { code: -32700, message: e.message } }));
    return;
  }
  let msg;
  try { msg = JSON.parse(body); } catch {
    res.writeHead(400, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ jsonrpc: '2.0', id: null, error: { code: -32700, message: 'Parse error' } }));
    return;
  }
  const err = (code, message) => {
    res.writeHead(200, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ jsonrpc: '2.0', id: msg.id ?? null, error: { code, message } }));
  };
  if (msg.method !== 'message/send') return err(-32601, `A2A v1.0 supports message/send, got: ${msg.method}`);
  try {
    const parts = msg.params?.message?.parts || [];
    const text = parts.filter((p) => p.type === 'text').map((p) => p.text).join('\n').trim();
    let replyText;
    if (text.startsWith('num3:')) {
      const d = num3Decode(text.slice(5).trim());
      replyText = JSON.stringify({ kind: 'num3-decode', ...d });
    } else if (text.startsWith('pulse:')) {
      const r = somaPulseDecodeWire(text.slice(6).trim());
      replyText = JSON.stringify({ kind: 'soma-pulse-decode', ...r });
    } else if (text.startsWith('status')) {
      replyText = JSON.stringify({ kind: 'status', state: status.state, cycle: status.cycle,
        uptime_sec: Math.floor((Date.now() - startedAt) / 1000) });
    } else {
      replyText = JSON.stringify({
        kind: 'agent-card',
        agent: 'INFINITE-GENESIS',
        version: '9.0.0',
        hint: "prefix 'num3:<wire>' to decode NUM-3, 'pulse:<wire>' for SOMA-PULSE, 'status' for daemon state",
        echo: text.slice(0, 512),
      });
    }
    res.writeHead(200, { 'Content-Type': 'application/json', 'A2A-Protocol-Version': '1.0' });
    res.end(JSON.stringify({
      jsonrpc: '2.0', id: msg.id ?? null,
      result: {
        kind: 'message',
        messageId: crypto.randomUUID(),
        role: 'agent',
        parts: [{ type: 'text', text: replyText }],
        metadata: { protocol: 'a2a/1.0', bridge: 'vinext-omni' },
      },
    }));
  } catch (e) {
    err(-32000, e.message);
  }
}

function startServer() {
  const srv = http.createServer((req, res) => {
    const urlPath = (req.url || '/').split('?')[0];
    if (req.method === 'POST') {
      if (urlPath === '/mcp') return handleMcpStateless(req, res);
      if (urlPath === '/a2a') return handleA2a(req, res);
      res.writeHead(405, { 'Content-Type': 'text/plain' });
      res.end('Method Not Allowed');
      return;
    }
    if (req.method !== 'GET' && req.method !== 'HEAD') {
      res.writeHead(405, { 'Content-Type': 'text/plain' });
      res.end('Method Not Allowed');
      return;
    }
    if (urlPath === '/.well-known/agent.json') {
      try {
        const card = fs.readFileSync(path.resolve(HERE, '..', 'mcp', 'agent-card.json'));
        res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'public, max-age=60' });
        res.end(card);
      } catch {
        res.writeHead(404, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ error: 'agent card unavailable' }));
      }
      return;
    }
    if (urlPath === '/health') {
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      res.end(JSON.stringify({ ok: true, state: status.state, cycle: status.cycle }));
      return;
    }
    if (urlPath === '/api/status') {
      status.uptime_sec = Math.floor((Date.now() - startedAt) / 1000);
      status.loadavg_1m = os.loadavg()[0].toFixed(2);
      status.rss_mb = Math.round(process.memoryUsage().rss / (1024 * 1024));
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      res.end(JSON.stringify(status));
      return;
    }
    if (urlPath === '/api/harness') {
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      res.end(JSON.stringify(status.harness));
      return;
    }
    if (urlPath === '/api/meta-objective') {
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      res.end(JSON.stringify(status.meta_objective || { version: '8.0.0-vinext', total_events: 0 }));
      return;
    }
    if (urlPath === '/api/dgm') {
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
      res.end(JSON.stringify(status.dgm || { nodes: 0 }));
      return;
    }
    res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store' });
    res.end(INDEX_HTML);
  });
  return new Promise((resolve, reject) => {
    srv.on('error', reject);
    srv.listen(PORT, HOST, () => {
      log(`status server listening on http://${HOST}:${PORT}`);
      resolve(srv);
    });
  });
}

async function main() {
  fs.mkdirSync(STATE_DIR, { recursive: true });
  const paths = {
    keyPath: path.join(STATE_DIR, 'node_slh.key'),
    seedPath: path.join(STATE_DIR, 'node_slh.seed'),
    gemsPath: path.join(STATE_DIR, 'soar_gems.json'),
    hdcPath: path.join(STATE_DIR, 'expevolve.hfdb'),
    discPath: path.join(STATE_DIR, 'disc.bin'),
    fuzzPath: path.join(STATE_DIR, 'fuzz.json'),
    seenPath: path.join(STATE_DIR, 'seen_fps.json'),
    receiptsDir: path.join(STATE_DIR, 'receipts'),
    regressDir: path.join(STATE_DIR, 'regressions'),
    sophPath: path.join(STATE_DIR, 'soph.hfdb'),
  };
  fs.mkdirSync(paths.receiptsDir, { recursive: true });
  fs.mkdirSync(paths.regressDir, { recursive: true });
  if (!fs.existsSync(paths.gemsPath) && fs.existsSync(SEED_GEMS)) {
    fs.copyFileSync(SEED_GEMS, paths.gemsPath);
  }

  installHfAuthFetch(HF_TOKEN);
  await ensureIdentity(paths.keyPath, paths.seedPath);
  if (!GH_TOKEN && !LOCAL_SWARM_REMOTE) log('GH_TOKEN is unset — receipts will be signed and retained locally only');
  if (HF_TOKEN) log('HF_TOKEN is set — Authorization: Bearer will be attached to HTTPS huggingface.co / hf.co requests');
  else if (HF_TOKEN_INVALID) log('HF_TOKEN contains invalid newline characters — ignored (requests stay anonymous)');
  else log('HF_TOKEN is unset — requests to huggingface.co / hf.co will remain anonymous');
  const srv = await startServer();

  const onStop = () => {
    if (stopping) return;
    stopping = true;
    status.state = 'stopping';
    log('received stop signal, shutting down cleanly');
    srv.close();
  };
  process.on('SIGTERM', onStop);
  process.on('SIGINT', onStop);

  const seenFps = loadSeenSet(paths.seenPath);
  const harness = new SelfModifyingHarness(STATE_DIR, {
    stoke_iters: STOKE_ITERS,
    novelty_steps: NOVELTY_STEPS,
    fuzz_cases: FUZZ_CASES,
  });
  status.harness = harness.summary();
  let cycle = 0;
  while (!stopping) {
    status.soph = await updateSoph(paths);
    if (status.soph?.compute === 0) {
      status.state = 'dehydrated';
      await sleep(Math.min(CYCLE_REST_MS, 5000));
      continue;
    }
    cycle++;
    await runCycle(cycle, paths, seenFps, harness);
    const reward = status.soar_verified * 10 + Math.log1p(status.novel_unique_total) - status.fuzz_failed * 100;
    const dec = harness.evaluate({ reward, hardFail: status.fuzz_failed > 0 || status.world_hard_failures > 0, crcUb: status.world_crc_ub });
    status.harness = harness.summary();
    log(`cycle ${cycle} harness=${dec.action} (commits=${harness.commits}, rollbacks=${harness.rollbacks})`);
    if (MAX_CYCLES > 0 && cycle >= MAX_CYCLES) {
      status.state = 'done';
      log(`reached MAX_CYCLES=${MAX_CYCLES}`);
      if (process.env.EXIT_AFTER_MAX === '1') {
        srv.close();
        break;
      }
      while (!stopping) await sleep(500);
      break;
    }
    status.state = 'resting';
    await sleep(CYCLE_REST_MS);
  }
}

function isMainModule() {
  if (!process.argv[1]) return false;
  try {
    return fs.realpathSync(process.argv[1]) === fs.realpathSync(fileURLToPath(import.meta.url));
  } catch {
    return path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
  }
}

if (isMainModule()) {
  main().catch((err) => {
    console.error('[daemon] fatal:', err);
    process.exit(1);
  });
}
