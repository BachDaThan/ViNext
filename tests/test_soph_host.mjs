import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
const dir = mkdtempSync(join(tmpdir(), 'vinext-soph-'));
const file = join(dir, 'soph.hfdb');
const step = (energy, integrity = 4096) => spawnSync(process.argv[2] ?? 'build/soph_host',
  [file, energy, integrity, 4000, 3000, 2000, 1000, 500, 0, -500, -1000].map(String), { encoding: 'utf8' });
try {
  let r = step(0);
  assert.equal(r.status, 0, r.stderr);
  assert.deepEqual([JSON.parse(r.stdout).ticks, JSON.parse(r.stdout).compute], [64, 0]);
  assert.equal(readFileSync(file).length, 140);
  r = step(4096);
  assert.equal(r.status, 0, r.stderr);
  assert.equal(JSON.parse(r.stdout).ticks, 128);
  assert.ok(JSON.parse(r.stdout).compute > 3000);
  const bytes = readFileSync(file);
  bytes[16] ^= 1;
  writeFileSync(file, bytes);
  assert.equal(step(4096).status, 3);
  assert.deepEqual(readFileSync(file), bytes);
  console.log('[soph host] low energy, restart continuation and fail-closed checkpoint PASS');
} finally { rmSync(dir, { recursive: true, force: true }); }
