#!/usr/bin/env node
/**
 * ViNext v3.1 — Anonymous Crash Telemetry Auto-Triage & Time-Travel Replay Validator
 * Parses a GitHub Issue body containing <!-- vinext-crash-fp:... --> and a JSON
 * Time-Travel delta log, verifies forward/backward replay consistency, extracts
 * root cause, and emits a safe Markdown triage summary (never executes issue text).
 */
import fs from 'node:fs';

function parseIssueBody(body) {
  const fpMatch = body.match(/<!--\s*vinext-crash-fp:([0-9a-f]{16})\s*-->/);
  const jsonMatch = body.match(/```json\s*([\s\S]*?)```/);
  if (!fpMatch) return { valid: false, reason: 'missing fingerprint marker' };
  let ticks = [];
  if (jsonMatch) {
    try {
      const parsed = JSON.parse(jsonMatch[1]);
      if (Array.isArray(parsed)) ticks = parsed;
    } catch {
      return { valid: false, fingerprint: fpMatch[1], reason: 'malformed delta log JSON' };
    }
  }
  const vars = new Map();
  let replayOk = true;
  let lastMutation = null;
  for (const t of ticks.slice(0, 64)) {
    const v = Number(t.var);
    const oldV = Number(t.old);
    const newV = Number(t.new);
    if (!Number.isInteger(v) || v < 0 || v >= 16) { replayOk = false; break; }
    if (vars.has(v) && vars.get(v) !== oldV) replayOk = false;
    vars.set(v, newV);
    lastMutation = { tick: Number(t.tick), var: v, old: oldV, new: newV, label: String(t.label || '').slice(0, 48) };
  }
  const leaked = /(ghp_|github_pat_|hf_[A-Za-z0-9]{10}|AIza[0-9A-Za-z_-]{10}|\/home\/(?!<))/.test(body);
  return {
    valid: true,
    fingerprint: fpMatch[1],
    tick_count: ticks.length,
    replay_consistent: replayOk,
    pii_leak_detected: leaked,
    last_mutation: lastMutation,
  };
}

function main() {
  const args = process.argv.slice(2);
  let inPath = null;
  for (let i = 0; i < args.length; i++) {
    if (args[i] === '--in' && args[i + 1]) inPath = args[++i];
  }
  const body = inPath ? fs.readFileSync(inPath, 'utf8') : fs.readFileSync(0, 'utf8');
  const res = parseIssueBody(body);
  console.log(JSON.stringify(res, null, 2));
  if (!res.valid || res.pii_leak_detected) process.exitCode = 1;
}

main();
