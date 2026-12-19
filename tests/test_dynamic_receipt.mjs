import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { encodeDynamicReport } from '../hf_space/dynamic_receipt.mjs';

const [evolve = 'build/evolve_engine', pg = 'build/proofgrid_node'] = process.argv.slice(2);
const dir = mkdtempSync(join(tmpdir(), 'vinext-dyn2-'));
try {
  const [key, trust, input, shard, receipt] = ['key', 'trust', 'input', 'shard', 'receipt'].map(f => join(dir, f));
  const cli = args => execFileSync(pg, args, { encoding: 'utf8' });
  cli(['keygen', '--seed', 'public-test-key-dyn2', '--out-key', key, '--append-trust', trust]);
  const raw = execFileSync(evolve, ['--dynamic-curriculum', '--seed', '42'], { encoding: 'utf8' });
  const bytes = encodeDynamicReport(raw);
  const pack = ['pack-dynamic', '--opt-in', '--key', key, '--in', input, '--out-shard', shard, '--out-receipt', receipt];
  const verify = ['verify', '--trust', trust, '--shard', shard, '--receipt', receipt];
  writeFileSync(input, bytes);
  cli(pack);
  const report = join(dir, 'report.json');
  writeFileSync(report, raw);
  const result = JSON.parse(cli([...verify, '--in', report]));
  writeFileSync(report, `${raw} `);
  assert.equal(spawnSync(pg, [...verify, '--in', report]).status, 1);
  assert.equal(result.verified, true);
  assert.equal(result.trusted_peer, true);
  assert.equal(result.kind, 'dynamic_discovery');
  assert.equal(result.report_sha3_256, bytes.subarray(8, 40).toString('hex'));
  for (const [offset, value] of [[3, 51], [48, 99], [50, 5], [53, 255]]) {
    const invalid = Buffer.from(bytes);
    invalid[offset] = value;
    writeFileSync(input, invalid);
    assert.equal(spawnSync(pg, pack).status, 1);
  }
  const bad = Buffer.from(bytes);
  bad[52] ^= 1;
  writeFileSync(input, bad);
  assert.equal(spawnSync(pg, pack).status, 1);
  const sig = readFileSync(receipt);
  sig[120] ^= 1;
  writeFileSync(receipt, sig);
  assert.equal(spawnSync(pg, verify).status, 1);
  console.log('[dynamic receipt] verified signed DYN2 and rejected malformed records and tampered signature');
} finally {
  rmSync(dir, { recursive: true, force: true });
}
