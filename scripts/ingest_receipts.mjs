#!/usr/bin/env node
/**
 * ViNext v3.0 — Cryptographic Receipt Inbox Ingester & Monotonic Gem Merger
 * Verifies every *.shard + *.receipt pair via build/proofgrid_node (FIPS 205
 * SLH-DSA-SHAKE-128f + SHA3-256 + deterministic bytecode re-execution),
 * monotonically merges strictly better SOAR gems and unique novel discoveries
 * into core/soar_gems.json, preserving single-line formatting for load_prev_gem().
 */
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';

function parseArgs(argv) {
  const opts = {
    inbox: 'receipts_inbox',
    trust: 'receipts_inbox/TRUSTED_PEERS.txt',
    gems: 'core/soar_gems.json',
    report: 'build/ingest_report.json',
    verifier: 'build/proofgrid_node',
    mergeFrom: null,
    keep: false,
  };
  for (let i = 2; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--inbox' && argv[i + 1]) opts.inbox = argv[++i];
    else if (a === '--trust' && argv[i + 1]) opts.trust = argv[++i];
    else if (a === '--gems' && argv[i + 1]) opts.gems = argv[++i];
    else if (a === '--report' && argv[i + 1]) opts.report = argv[++i];
    else if (a === '--verifier' && argv[i + 1]) opts.verifier = argv[++i];
    else if (a === '--merge-from' && argv[i + 1]) opts.mergeFrom = argv[++i];
    else if (a === '--keep') opts.keep = true;
  }
  return opts;
}

function countTrustedPeers(trustPath) {
  if (!trustPath || !fs.existsSync(trustPath)) return 0;
  let n = 0;
  for (const raw of fs.readFileSync(trustPath, 'utf8').split(/\r?\n/)) {
    const line = raw.trim();
    if (!line || line.startsWith('#')) continue;
    if (/^[0-9a-fA-F]{64}(\s|$)/.test(line)) n++;
  }
  return n;
}

function formatGemsJson(data) {
  const q = (s) => JSON.stringify(s);
  const eg = data.egraph || { merges: 0, nodes: 0, classes: 0, cases: [] };
  const ab = data.anti_bloat || { tokens_before: 120, tokens_after: 120, rules_extracted: 0, saved: 0, roundtrip_verified: true };
  const abd = data.anti_bloat_distillation || {
    tokens_before: 0, tokens_after: 0, rules_extracted: 0, max_depth: 0, saved: 0, roundtrip_verified: true, macros: [],
  };
  const ns = data.novelty_stats || { steps: 0, unique_behaviors: 0, archive_size: (data.novelty_archive || []).length };
  const lines = [];
  lines.push('{');
  lines.push(`  "engine": ${q(data.engine || 'INFINITE-GENESIS evolve_engine v3.0 (Zero-API)')},`);
  lines.push('  "egraph": {');
  lines.push(`    "merges": ${eg.merges ?? 0},`);
  lines.push(`    "nodes": ${eg.nodes ?? 0},`);
  lines.push(`    "classes": ${eg.classes ?? 0},`);
  lines.push('    "cases": [');
  (eg.cases || []).forEach((c, i, arr) => {
    lines.push(`      {"expr": ${q(c.expr)}, "best": ${q(c.best)}, "cost_before": ${c.cost_before}, "cost_after": ${c.cost_after}}${i + 1 < arr.length ? ',' : ''}`);
  });
  lines.push('    ]');
  lines.push('  },');
  lines.push(`  "anti_bloat": {"tokens_before": ${ab.tokens_before}, "tokens_after": ${ab.tokens_after}, "rules_extracted": ${ab.rules_extracted}, "saved": ${ab.saved}, "roundtrip_verified": ${Boolean(ab.roundtrip_verified)}},`);
  lines.push('  "anti_bloat_distillation": {');
  lines.push(`    "tokens_before": ${abd.tokens_before},`);
  lines.push(`    "tokens_after": ${abd.tokens_after},`);
  lines.push(`    "rules_extracted": ${abd.rules_extracted},`);
  lines.push(`    "max_depth": ${abd.max_depth},`);
  lines.push(`    "saved": ${abd.saved},`);
  lines.push(`    "roundtrip_verified": ${Boolean(abd.roundtrip_verified)},`);
  lines.push(`    "macros": [${(abd.macros || []).map(q).join(', ')}]`);
  lines.push('  },');
  lines.push(`  "novelty_stats": {"steps": ${ns.steps ?? 0}, "unique_behaviors": ${ns.unique_behaviors ?? 0}, "archive_size": ${(data.novelty_archive || []).length}},`);
  lines.push('  "novelty_archive": [');
  (data.novelty_archive || []).forEach((e, i, arr) => {
    const score = Number(e.novelty_score ?? 0).toFixed(2);
    lines.push(`    {"fingerprint": ${q(e.fingerprint)}, "alg_class": ${q(e.alg_class)}, "alg_flags": ${e.alg_flags ?? 0}, "ops": ${e.ops}, "novelty_score": ${score}, "collision_pct": ${e.collision_pct ?? 0}, "program": ${q(e.program)}}${i + 1 < arr.length ? ',' : ''}`);
  });
  lines.push('  ],');
  lines.push('  "soar_gems": [');
  (data.soar_gems || []).forEach((g, i, arr) => {
    lines.push(`    {"name": ${q(g.name)}, "verified": ${Boolean(g.verified)}, "ops": ${g.ops}, "baseline_cost": ${g.baseline_cost}, "map_elites_cells": ${g.map_elites_cells ?? 0}, "program": ${q(g.program)}}${i + 1 < arr.length ? ',' : ''}`);
  });
  lines.push('  ],');
  if (data.cascade_bounds) lines.push(`  "cascade_bounds": ${JSON.stringify(data.cascade_bounds)},`);
  if (data.expevolve) lines.push(`  "expevolve": ${JSON.stringify(data.expevolve)},`);
  lines.push(`  "blake3": ${q(data.blake3 || '')}`);
  lines.push('}');
  return lines.join('\n') + '\n';
}

function mergeNovelty(target, incoming, stats, maxKeep = 48) {
  const byFp = new Map();
  for (const e of target.novelty_archive || []) {
    if (e && typeof e.fingerprint === 'string') byFp.set(e.fingerprint, e);
  }
  for (const rec of incoming || []) {
    if (!rec || typeof rec.fingerprint !== 'string' || !rec.program) continue;
    const prev = byFp.get(rec.fingerprint);
    const entry = {
      fingerprint: rec.fingerprint,
      alg_class: rec.alg_class || 'general_kernel',
      alg_flags: Number(rec.alg_flags ?? 0),
      ops: Number(rec.ops),
      novelty_score: Number(rec.novelty_score ?? 0),
      collision_pct: Number(rec.collision_pct ?? 0),
      program: rec.program,
    };
    if (!prev) {
      byFp.set(rec.fingerprint, entry);
      stats.novel_added++;
    } else if (entry.ops > 0 && entry.ops < prev.ops) {
      byFp.set(rec.fingerprint, entry);
      stats.novel_shortened++;
    } else if (entry.novelty_score > prev.novelty_score) {
      prev.novelty_score = entry.novelty_score;
    }
  }
  const merged = Array.from(byFp.values())
    .sort((a, b) => (b.novelty_score - a.novelty_score) || (a.ops - b.ops) || a.fingerprint.localeCompare(b.fingerprint))
    .slice(0, maxKeep);
  target.novelty_archive = merged;
}

function mergeSoarGem(target, rec, stats) {
  if (!Array.isArray(target.soar_gems)) target.soar_gems = [];
  const idx = target.soar_gems.findIndex((g) => g.name === rec.name);
  if (idx < 0) {
    target.soar_gems.push({
      name: rec.name,
      verified: true,
      ops: Number(rec.ops),
      baseline_cost: Number(rec.baseline_cost || 5),
      map_elites_cells: Number(rec.map_elites_cells || 1),
      program: rec.program,
    });
    stats.gems_improved++;
  } else {
    const prev = target.soar_gems[idx];
    if (!prev.verified || Number(rec.ops) < Number(prev.ops)) {
      prev.verified = true;
      prev.ops = Number(rec.ops);
      prev.program = rec.program;
      if (rec.baseline_cost) prev.baseline_cost = Number(rec.baseline_cost);
      stats.gems_improved++;
    }
  }
}

function main() {
  const opts = parseArgs(process.argv);
  const trustedCount = countTrustedPeers(opts.trust);
  const report = {
    scheme: 'SLH-DSA-SHAKE-128f',
    trust_mode: trustedCount > 0 ? 'strict_allowlist' : 'self_signed_math_verified',
    trusted_peers: trustedCount,
    scanned: 0,
    accepted: 0,
    rejected: 0,
    gems_improved: 0,
    novel_added: 0,
    novel_shortened: 0,
    details: [],
  };

  let gemsData = fs.existsSync(opts.gems)
    ? JSON.parse(fs.readFileSync(opts.gems, 'utf8'))
    : { soar_gems: [], novelty_archive: [] };
  if (!Array.isArray(gemsData.novelty_archive)) gemsData.novelty_archive = [];
  if (!Array.isArray(gemsData.soar_gems)) gemsData.soar_gems = [];

  if (opts.mergeFrom && fs.existsSync(opts.mergeFrom)) {
    const extra = JSON.parse(fs.readFileSync(opts.mergeFrom, 'utf8'));
    mergeNovelty(gemsData, extra.novelty_archive || [], { novel_added: 0, novel_shortened: 0 });
    for (const g of extra.soar_gems || []) {
      if (g.verified) mergeSoarGem(gemsData, g, { gems_improved: 0 });
    }
  }

  const inboxFiles = fs.existsSync(opts.inbox)
    ? fs.readdirSync(opts.inbox).filter((f) => f.endsWith('.shard')).sort()
    : [];

  let dirty = false;
  for (const sf of inboxFiles) {
    report.scanned++;
    const base = sf.slice(0, -6);
    const shardPath = path.join(opts.inbox, sf);
    const recPath = path.join(opts.inbox, `${base}.receipt`);
    if (!fs.existsSync(recPath)) {
      report.rejected++;
      report.details.push({ file: sf, status: 'MISSING_RECEIPT' });
      continue;
    }
    const args = ['verify', '--shard', shardPath, '--receipt', recPath];
    if (trustedCount > 0) args.push('--trust', opts.trust);
    else args.push('--allow-self-signed');

    let parsed = null;
    try {
      const out = execFileSync(opts.verifier, args, { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
      parsed = JSON.parse(out.trim());
    } catch (err) {
      const stdout = err && err.stdout ? String(err.stdout).trim() : '';
      try { parsed = stdout ? JSON.parse(stdout) : null; } catch { parsed = null; }
      report.rejected++;
      report.details.push({ file: sf, status: parsed?.status || 'VERIFY_FAILED' });
      continue;
    }

    if (!parsed || parsed.verified !== true) {
      report.rejected++;
      report.details.push({ file: sf, status: parsed?.status || 'REJECTED' });
      continue;
    }

    report.accepted++;
    const beforeImp = report.gems_improved;
    const beforeNov = report.novel_added + report.novel_shortened;
    if (parsed.kind === 'evolve_discovery' && Array.isArray(parsed.discoveries)) {
      const novs = [];
      for (const d of parsed.discoveries) {
        if (d.spec_id > 0) mergeSoarGem(gemsData, d, report);
        else novs.push(d);
      }
      mergeNovelty(gemsData, novs, report);
    }
    if (report.gems_improved > beforeImp || (report.novel_added + report.novel_shortened) > beforeNov) {
      dirty = true;
    }
    report.details.push({
      file: sf,
      status: 'OK',
      kind: parsed.kind,
      trusted_peer: Boolean(parsed.trusted_peer),
      pk_prefix: String(parsed.pk || '').slice(0, 16),
      discoveries: Array.isArray(parsed.discoveries) ? parsed.discoveries.length : 0,
    });
    if (!opts.keep) {
      fs.unlinkSync(shardPath);
      fs.unlinkSync(recPath);
    }
  }

  if (dirty || opts.mergeFrom) {
    fs.writeFileSync(opts.gems, formatGemsJson(gemsData), 'utf8');
  }

  if (opts.report) {
    fs.mkdirSync(path.dirname(opts.report), { recursive: true });
    fs.writeFileSync(opts.report, JSON.stringify(report, null, 2) + '\n', 'utf8');
  }

  console.log(
    `[ingest] scanned=${report.scanned} accepted=${report.accepted} rejected=${report.rejected} ` +
    `mode=${report.trust_mode} gems_improved=${report.gems_improved} ` +
    `novel_added=${report.novel_added} novel_shortened=${report.novel_shortened}`
  );
}

main();
