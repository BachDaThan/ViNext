#!/usr/bin/env node
/**
 * ViNext v10.1 — Meta-Harness EVOLVE-BLOCK optimizer.
 *
 * Reads the `<!-- EVOLVE-BLOCK id=... params={...} -->` markers in
 * `.agents/skills/vinext-omni/SKILL.md`, consumes the execution error
 * trace (`build/evolve_block_trace.jsonl` — one JSON line per tool-call
 * outcome: {block, strategy, ok, error?}), and re-optimizes each block's
 * tool-calling strategy with the SAME epsilon-greedy bandit implemented in
 * `core/omni_num.c:hyper_router_block_*` (C and JS must agree — the test
 * cross-checks both).
 *
 * Outputs:
 *   build/evolve_block_state.json   — per-block counts + chosen strategy
 *   with --apply: rewrites the params{} of each block in SKILL.md
 *   (preferred <- winner, epsilon decays x0.8, floor 5%).
 *
 * no-egress: local files only (no network primitives below).
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const SKILL = path.join(ROOT, '.agents', 'skills', 'vinext-omni', 'SKILL.md');
const TRACE = path.join(ROOT, 'build', 'evolve_block_trace.jsonl');
const STATE = path.join(ROOT, 'build', 'evolve_block_state.json');

export function parseBlocks(skillText) {
  const blocks = [];
  const re = /<!-- EVOLVE-BLOCK id=([A-Za-z0-9_]+) params=(\{[^}]*\}) -->/g;
  let m;
  while ((m = re.exec(skillText)) !== null) {
    let params = {};
    try { params = JSON.parse(m[2]); } catch { params = {}; }
    blocks.push({ id: m[1], params, index: m.index,
                  openLen: m[0].length });
  }
  return blocks;
}

export function loadTrace(tracePath) {
  if (!fs.existsSync(tracePath)) return [];
  const out = [];
  for (const line of fs.readFileSync(tracePath, 'utf8').split('\n')) {
    if (!line.trim()) continue;
    try {
      const e = JSON.parse(line);
      if (typeof e.block === 'string' && typeof e.strategy === 'string' &&
          typeof e.ok === 'boolean')
        out.push(e);
    } catch { /* malformed trace lines are ignored (fail-closed) */ }
  }
  return out;
}

/** Epsilon-greedy over strategies — mirrors hyper_router_block_observe. */
export function optimize(blockId, trace, epsilonPct, strategies) {
  const counts = new Map();
  const stratList = strategies && strategies.length
    ? [...strategies] : [];
  for (const e of trace) {
    if (e.block !== blockId) continue;
    if (!counts.has(e.strategy))
      counts.set(e.strategy, { ok: 0, fail: 0 });
    const c = counts.get(e.strategy);
    if (e.ok) c.ok++; else c.fail++;
    if (!stratList.includes(e.strategy)) stratList.push(e.strategy);
  }
  if (stratList.length === 0)
    return { block: blockId, strategies: {}, preferred: null, epsilon: epsilonPct };

  /* Laplace-smoothed best; ties keep the first-listed incumbent */
  let preferred = stratList[0];
  let bestRate = -1;
  for (const s of stratList) {
    const c = counts.get(s) || { ok: 0, fail: 0 };
    const rate = (c.ok + 1) / (c.ok + c.fail + 2);
    if (rate > bestRate + 1e-9) { bestRate = rate; preferred = s; }
  }
  const stratObj = {};
  for (const s of stratList) {
    const c = counts.get(s) || { ok: 0, fail: 0 };
    stratObj[s] = { ok: c.ok, fail: c.fail,
                    rate: Number(((c.ok + 1) / (c.ok + c.fail + 2)).toFixed(4)) };
  }
  return { block: blockId, strategies: stratObj, preferred,
           epsilon: epsilonPct,
           observations: trace.filter((e) => e.block === blockId).length };
}

export function applyToSkill(skillText, decisions) {
  let out = skillText;
  for (const d of decisions) {
    if (!d.preferred) continue;
    const re = new RegExp(
      `(<!-- EVOLVE-BLOCK id=${d.block} params=)(\\{[^}]*\\})( -->)`);
    const m = out.match(re);
    if (!m) continue;
    let params;
    try { params = JSON.parse(m[2]); } catch { params = {}; }
    params.preferred = d.preferred;
    const eps = Number(params.epsilon ?? 0);
    params.epsilon = Math.max(5, Math.round(eps * 0.8));
    out = out.replace(re, `$1${JSON.stringify(params)}$3`);
  }
  return out;
}

function main() {
  const args = process.argv.slice(2);
  const apply = args.includes('--apply');
  const skillText = fs.readFileSync(SKILL, 'utf8');
  const blocks = parseBlocks(skillText);
  const trace = loadTrace(TRACE);

  const decisions = blocks.map((b) =>
    optimize(b.id, trace, b.params.epsilon ?? 0,
             b.params.strategies));

  const state = {
    version: '10.1.0-evolve-block',
    trace_lines: trace.length,
    blocks: decisions,
  };
  fs.mkdirSync(path.dirname(STATE), { recursive: true });
  fs.writeFileSync(STATE, JSON.stringify(state, null, 2) + '\n');

  for (const d of decisions) {
    const n = d.observations ?? 0;
    console.log(`[evolve-block] ${d.block}: ${n} obs -> preferred=` +
                `${d.preferred ?? 'n/a'} epsilon=${d.epsilon}%`);
  }
  if (apply) {
    const updated = applyToSkill(skillText, decisions);
    fs.writeFileSync(SKILL, updated);
    console.log('[evolve-block] SKILL.md params updated (--apply)');
  }
}

if (process.argv[1] &&
    path.resolve(process.argv[1]) === fileURLToPath(import.meta.url))
  main();
