import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
const bin = process.argv[2] ?? 'build/evolve_engine';
const dir = mkdtempSync(join(tmpdir(), 'vinext-civitas-'));
function crc32(bytes) {
  let crc = 0xffffffff;
  for (const b of bytes) {
    crc ^= b;
    for (let i = 0; i < 8; ++i) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
  }
  return (~crc) >>> 0;
}
try {
  const board = join(dir, 'epoch.hfdb');
  const args = ['--dynamic-curriculum', '--seed', '42', '--civitas-board', board];
  const result = JSON.parse(execFileSync(bin, args, { encoding: 'utf8' }));
  const { civitas: c } = result;
  assert.equal(c.version, 1);
  assert.equal(c.credits, 65536);
  assert.equal(c.bounties, 64);
  assert.equal(c.accepted, result.discoveries.length);
  assert.equal(c.reallocations, 4);
  assert.ok(c.royalties > 0);
  assert.equal(c.penalties, 0);
  const data = readFileSync(board);
  let pos = 0, transfers = 0, royalty = 0;
  const balance = [0, 0, 0, 0, 0, 65536, 0], kinds = new Map(), escrow = new Set();
  while (pos < data.length) {
    const n = data.readUInt16LE(pos + 18), end = pos + 276 + n;
    assert.equal(data.subarray(pos, pos + 4).toString(), 'HFDB');
    assert.equal(data[pos + 16], 12);
    assert.equal(data.readUInt32LE(pos + 4), transfers + 1);
    assert.equal(crc32(data.subarray(pos, end)), data.readUInt32LE(end));
    assert.ok(data.subarray(pos + 20, pos + 276).some(x => x !== 0));
    const match = /^CIVITAS1 epoch [0-9a-f]{16} task ([0-9a-f]{16}) transfer (\d+) ([a-z-]+) from ([0-6]) to ([0-6]) credits (\d+)$/.exec(data.subarray(pos + 276, end).toString());
    assert.ok(match);
    const [, id, serial, kind, from, to, amount] = match;
    assert.equal(Number(serial), ++transfers);
    assert.ok(Number(amount) > 0 && balance[from] >= Number(amount) && from !== to);
    balance[from] -= Number(amount);
    balance[to] += Number(amount);
    kinds.set(kind, (kinds.get(kind) ?? 0) + 1);
    if (kind === 'macro-royalty') royalty += Number(amount);
    if (kind === 'post-bounty') { assert.ok(!escrow.has(id)); escrow.add(id); }
    if (kind === 'award-bounty' || kind === 'refund-bounty') assert.ok(escrow.delete(id));
    pos = end + 4;
  }
  assert.equal(transfers, c.transfers);
  assert.deepEqual(balance, c.balances);
  assert.equal(balance.reduce((a, b) => a + b), c.credits);
  assert.equal(balance[6], 0);
  assert.equal(escrow.size, 0);
  assert.equal(royalty, c.royalties);
  assert.equal(kinds.get('award-bounty'), c.accepted);
  assert.equal(spawnSync(bin, args).status, 2);
  assert.deepEqual(readFileSync(board), data);
  console.log(`[civitas] independently replayed ${transfers} CRC-checked HDC transfers; all ${c.credits} credits conserved`);
} finally { rmSync(dir, { recursive: true, force: true }); }
