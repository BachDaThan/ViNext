#!/usr/bin/env node
// ViNext v6.0 Omega — Meta-Objective Evolution (Local Anonymous Utility Telemetry)
// Tracks local-only call counts for MCP tools, `vinext get` packages, and problem
// families (strictly zero PII, zero outbound network). Computes Dirichlet-smoothed
// softmax fitness weights with a guaranteed entropy floor (>= 0.05 per axis) so
// the 24/7 evolution loop automatically focuses on the highest-utility domains
// without starving safety/exploration objectives.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
export const DEFAULT_TELEMETRY_PATH = path.join(ROOT, 'build', 'utility_telemetry.json');

export const AXES = ['fuzz', 'stoke', 'novelty', 'poet', 'forge', 'graphics', 'audio'];

const EVENT_TO_AXIS = {
  // MCP tools (legacy aliases + live 24-tool v8.0 names)
  compile_vinext: 'fuzz',
  run_vinext: 'fuzz',
  parse_multilingual: 'fuzz',
  verify_diff_bound: 'fuzz',
  hash_blake3: 'fuzz',
  evolve_optimize: 'stoke',
  vinext_ast_slice: 'fuzz',
  vinext_export_gbnf: 'fuzz',
  vinext_auto_repair: 'fuzz',
  vinext_fmt_wire: 'fuzz',
  vinext_vericode_check: 'poet',
  vinext_bench_c: 'stoke',
  vinext_emit_target: 'forge',
  vinext_kg_query: 'novelty',
  vinext_pkg_search: 'forge',
  vinext_anti_unify: 'stoke',
  vinext_omega_status: 'poet',
  vinext_meta_objective: 'novelty',
  vinext_os_status: 'poet',
  vinext_hardware_compile: 'forge',
  vinext_wetware_encode: 'novelty',
  vinext_quantum_matter: 'graphics',
  vinext_compile: 'fuzz',
  vinext_verify: 'fuzz',
  vinext_fuzz: 'fuzz',
  vinext_egraph: 'stoke',
  vinext_evolve: 'stoke',
  vinext_soar: 'stoke',
  vinext_novelty: 'novelty',
  vinext_frontier_query: 'novelty',
  vinext_frontier_distill: 'stoke',
  vinext_world_sim: 'poet',
  vinext_vericode: 'poet',
  vinext_transpile: 'forge',
  vinext_harvest: 'forge',
  vinext_forge: 'forge',
  vinext_pack: 'forge',
  vinext_sdf: 'graphics',
  vinext_holo: 'graphics',
  vinext_liquid_gpu: 'graphics',
  vinext_tts: 'audio',
  vinext_launcher: 'audio',
  // Packages
  'pkg:base64_codec': 'forge',
  'pkg:varint_codec': 'forge',
  'pkg:hash_suite': 'fuzz',
  'pkg:kv_store': 'forge',
  'pkg:kv_compressed': 'stoke',
  'pkg:lz_codec': 'stoke',
};

export function loadTelemetry(filePath = DEFAULT_TELEMETRY_PATH) {
  const base = {
    version: '9.0.0-vinext',
    local_only: true,
    pii_collected: false,
    updated_at: new Date().toISOString(),
    total_events: 0,
    counts: {},
    axis_counts: Object.fromEntries(AXES.map((a) => [a, 0])),
  };
  try {
    const raw = JSON.parse(fs.readFileSync(filePath, 'utf8'));
    if (raw && typeof raw === 'object') {
      base.total_events = Number(raw.total_events) || 0;
      base.counts = { ...(raw.counts || {}) };
      for (const a of AXES) base.axis_counts[a] = Number(raw.axis_counts?.[a]) || 0;
      if (raw.updated_at) base.updated_at = raw.updated_at;
    }
  } catch { /* fresh telemetry */ }
  return base;
}

export function recordUtilityEvent(eventName, filePath = DEFAULT_TELEMETRY_PATH, axisHint = null) {
  const clean = String(eventName || '').replace(/[^a-zA-Z0-9_:-]/g, '').slice(0, 64);
  if (!clean) return loadTelemetry(filePath);
  const t = loadTelemetry(filePath);
  t.total_events += 1;
  t.counts[clean] = (t.counts[clean] || 0) + 1;
  const axis = (axisHint && AXES.includes(axisHint))
    ? axisHint
    : (EVENT_TO_AXIS[clean] || (clean.startsWith('pkg:') ? 'forge' : 'stoke'));
  t.axis_counts[axis] = (t.axis_counts[axis] || 0) + 1;
  t.updated_at = new Date().toISOString();
  try {
    fs.mkdirSync(path.dirname(filePath), { recursive: true });
    fs.writeFileSync(filePath, JSON.stringify(t, null, 2) + '\n', 'utf8');
  } catch { /* best-effort on read-only FS */ }
  return t;
}

export function computeFitnessWeights(telemetry, { floor = 0.05, prior = 2.0 } = {}) {
  const counts = telemetry?.axis_counts || {};
  const smoothed = AXES.map((a) => Math.max(0, Number(counts[a]) || 0) + prior);
  const sum = smoothed.reduce((acc, v) => acc + v, 0);
  const remaining = Math.max(0, 1.0 - floor * AXES.length);
  const weights = {};
  AXES.forEach((a, i) => {
    weights[a] = Number((floor + remaining * (smoothed[i] / sum)).toFixed(4));
  });
  // Normalize rounding drift on max axis
  const wSum = Object.values(weights).reduce((acc, v) => acc + v, 0);
  const topAxis = AXES.reduce((b, a) => (weights[a] > weights[b] ? a : b), AXES[0]);
  weights[topAxis] = Number((weights[topAxis] + (1.0 - wSum)).toFixed(4));
  const entropy = -Object.values(weights).reduce((acc, p) => acc + (p > 0 ? p * Math.log2(p) : 0), 0);
  return {
    version: '9.0.0-vinext',
    local_only: true,
    total_events: telemetry?.total_events || 0,
    floor,
    dominant_axis: topAxis,
    entropy_bits: Number(entropy.toFixed(4)),
    weights,
  };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const args = process.argv.slice(2);
  const fileIdx = args.indexOf('--file');
  const filePath = (fileIdx >= 0 && args[fileIdx + 1]) ? args[fileIdx + 1] : DEFAULT_TELEMETRY_PATH;
  const recIdx = args.indexOf('--record');
  let t;
  if (recIdx >= 0 && args[recIdx + 1]) {
    const axIdx = args.indexOf('--axis');
    t = recordUtilityEvent(args[recIdx + 1], filePath, axIdx >= 0 ? args[axIdx + 1] : null);
  } else {
    t = loadTelemetry(filePath);
  }
  console.log(JSON.stringify(computeFitnessWeights(t), null, 2));
}
