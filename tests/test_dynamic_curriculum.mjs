import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const bin = process.argv[2] ?? 'build/evolve_engine';
const run = () => execFileSync(bin, ['--dynamic-curriculum', '--seed', '42'], { encoding: 'utf8' });
const raw = run();
assert.equal(run(), raw);
const report = JSON.parse(raw);
assert.equal(report.format, 'ViNext-Dynamic-Curriculum');
assert.equal(report.version, 2);
assert.equal(report.trials, 5);
assert.equal(report.budget, 256);
assert.ok(report.discoveries.length > 0 && report.discoveries.length <= 64);
assert.ok(report.macro_count > 0 && report.macro_count <= 32);
const seen = new Set();
function apply(ops, x, key, inverse = false) {
  for (const op of ops) {
    if (op === 0) x ^= key;
    else if (op === 1) x = (x + (inverse ? -key : key)) & 255;
    else if (op === 2) x = (x + (inverse ? -1 : 1)) & 255;
    else x = inverse ? (x >>> 1) | ((x & 1) << 7) : ((x << 1) & 255) | (x >>> 7);
  }
  return x;
}
function evaluate(family, ops, x, y) {
  if (family === 2) {
    const a = x & 15, b = x >>> 4;
    return ops.reduce((acc, op, i) => apply([op], acc, i & 1 ? a ^ b ^ y : y), a + b);
  }
  const out = apply(ops, x, y);
  return family === 1 ? (((x + out) >>> 1) << 8) | out : out;
}
const families = new Set();
for (const { id, family, niche, solved, ops } of report.discoveries) {
  assert.match(id, /^[a-f0-9]{16}$/);
  assert.ok(!seen.has(id));
  seen.add(id);
  families.add(family);
  assert.ok(Number.isInteger(niche) && niche >= 0 && niche < 16);
  assert.ok(Number.isInteger(solved) && solved >= 1 && solved <= 4);
  const task = BigInt(`0x${id}`);
  const length = 3 + Number(task % 5n);
  assert.match(ops, /^[0-3]{3,7}$/);
  assert.equal(ops.length, length);
  const candidate = Array.from(ops, Number);
  const inverse = [...candidate].reverse();
  const spec = Array.from({ length }, (_, i) => Number((task >> BigInt(8 + 2 * i)) & 3n));
  for (let k = 0; k < (family === 2 ? 16 : 256); ++k) for (let x = 0; x < 256; ++x) {
    const out = evaluate(family, candidate, x, k);
    assert.equal(out, evaluate(family, spec, x, k));
    if (family === 0) assert.equal(apply(inverse, out, k, true), x);
    if (family === 2) assert.equal(out, evaluate(family, candidate, ((x << 4) | (x >>> 4)) & 255, k));
  }
}
assert.deepEqual([...families].sort(), [0, 1, 2]);
console.log(`[dynamic] verified ${seen.size} discoveries against an independent exhaustive oracle`);

assert.match(report.macro_encoding, /^(?:[0-9a-z]{2}){1,32}$/);
assert.equal(report.macro_encoding.length, report.macro_count * 2);
assert.ok(/[4-9a-z]/.test(report.macro_encoding), 'expected a macro that references an existing macro');
const persisted = JSON.parse(execFileSync(bin, ['--dynamic-curriculum', '--seed', '43',
  '--dynamic-library', report.macro_encoding], { encoding: 'utf8' }));
assert.ok(persisted.macro_encoding.startsWith(report.macro_encoding));
assert.throws(() => execFileSync(bin, ['--dynamic-curriculum', '--dynamic-library', '40']));

const dir = mkdtempSync(join(tmpdir(), 'vinext-macro-paging-'));
try {
  const db = join(dir, 'macros.hfdb');
  let last;
  for (let seed = 42; seed <= 47; ++seed) {
    const next = JSON.parse(execFileSync(bin, ['--dynamic-curriculum', '--seed', String(seed),
      '--macro-db', db], { encoding: 'utf8' }));
    assert.ok(next.paged_proposals > 0);
    assert.ok(next.macro_pages >= (last?.macro_pages ?? 0));
    last = next;
  }
  assert.ok(last.macro_pages > 32);
  assert.ok(last.highest_macro_page > 32, 'expected the solver to execute an expansion above page 32');
  console.log(`[dynamic] paged macros across cycles: ${last.macro_pages} stored, page ${last.highest_macro_page} executed`);
} finally {
  rmSync(dir, { recursive: true, force: true });
}
