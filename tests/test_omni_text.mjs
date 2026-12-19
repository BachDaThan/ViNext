import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
const bin = process.argv[2] ?? 'build/evolve_engine';
const run = (domain, seed) => JSON.parse(execFileSync(bin, [`--omni-${domain}`, '--seed', String(seed)], { encoding: 'utf8' }));
const utf8 = run('utf8', 42);
assert.deepEqual(utf8, run('utf8', 43));
assert.equal(utf8.format, 'ViNext-Omni-UTF8');
assert.equal(utf8.version, 1);
assert.equal(utf8.guards, 7);
assert.equal(utf8.prefixes_checked, 128 + 72 + 32 * 64 + 16 * 64 ** 2 + 8 * 64 ** 3);
const u64 = n => BigInt.asUintN(64, n);
function mix(n) {
  let x = u64(BigInt(n) + 0x9e3779b97f4a7c15n);
  x = u64((x ^ (x >> 30n)) * 0xbf58476d1ce4e5b9n);
  x = u64((x ^ (x >> 27n)) * 0x94d049bb133111ebn);
  return x ^ (x >> 31n);
}
const variants = new Set();
for (let seed = 0; seed < 16; ++seed) {
  const report = run('protocol', seed);
  const id = mix(seed);
  assert.equal(report.format, 'ViNext-Omni-Protocol');
  assert.equal(report.version, 1);
  assert.equal(report.tag, Number((id >> 8n) & 255n));
  assert.equal(report.variant, Number(id & 3n));
  assert.equal(report.records_checked, 65536);
  variants.add(report.variant);
}
assert.equal(variants.size, 4);
assert.equal(spawnSync(bin, ['--omni-utf8', '--omni-protocol']).status, 2);
console.log('[omni text] UTF-8 guard synthesis and all four telemetry layouts passed');
