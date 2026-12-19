import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
const bin = process.argv[2] ?? 'build/evolve_engine';
const run = () => execFileSync(bin, ['--dynamic-curriculum', '--aeon', '--seed', '42'], { encoding: 'utf8' });
const raw = run();
const report = JSON.parse(raw);
assert.equal(run(), raw);
assert.equal(report.archive.composed_depth, 8);
assert.ok(report.archive.mspd_max > 0 && report.archive.mspd_max <= 13770);
assert.equal(report.civitas.accepted, report.discoveries.length);
for (const d of report.discoveries) assert.ok(d.solved > 0 && d.solved < report.trials);
console.log(`[mspd] deterministic curriculum, depth ${report.archive.composed_depth}, maximum divergence ${report.archive.mspd_max}`);

let chain = report.archive.chain;
for (const seed of [43, 44, 45, 46]) {
  const next = JSON.parse(execFileSync(bin, ['--dynamic-curriculum', '--aeon', '--seed', String(seed),
    '--aeon-chain', chain], { encoding: 'utf8' }));
  const previousDepth = chain.length / 24;
  assert.equal(next.archive.inherited_depth, previousDepth);
  assert.ok(next.archive.chain.startsWith(chain));
  assert.ok(next.archive.composed_depth >= previousDepth && next.archive.composed_depth <= Math.min(previousDepth + 8, 32));
  assert.equal(next.archive.chain.length, 24 * next.archive.composed_depth);
  chain = next.archive.chain;
}
assert.equal(chain.length, 32 * 24);
const corrupt = chain.slice(0, 17) + String((Number(chain[17]) + 1) % 4) + chain.slice(18);
assert.equal(spawnSync(bin, ['--dynamic-curriculum', '--aeon', '--aeon-chain', corrupt]).status, 2);
assert.equal(spawnSync(bin, ['--dynamic-curriculum', '--aeon', '--aeon-chain', chain + chain.slice(0, 24)]).status, 2);
console.log('[aeon] chain grew across epochs to 32, rejected altered and oversized persisted state');
