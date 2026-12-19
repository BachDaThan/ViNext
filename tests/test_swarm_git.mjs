import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, mkdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { publishReceiptPair, swarmWorker } from '../hf_space/swarm_git.mjs';

const root = mkdtempSync(join(tmpdir(), 'vinext-swarm-test-'));
const git = (cwd, ...args) => execFileSync('git', args, { cwd, encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
try {
  const remote = join(root, 'remote.git'), work = join(root, 'initial');
  mkdirSync(work);
  git(root, 'init', '--bare', '--initial-branch=main', remote);
  git(work, 'init', '--initial-branch=main');
  writeFileSync(join(work, 'README'), 'test swarm\n');
  git(work, 'add', 'README');
  git(work, '-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-m', 'init');
  git(work, 'push', remote, 'main');
  const one = swarmWorker('17', 'fast'), two = swarmWorker('18', 'deep');
  assert.equal(one.seed(9, 1234) >>> 24, 17);
  assert.equal(two.seed(9, 1234) >>> 24, 18);
  assert.equal(swarmWorker(' 0\n', ' FAST ').role, 'fast');
  assert.equal(swarmWorker('', ' ').id, 0);
  assert.equal(swarmWorker('', ' ').role, 'balanced');
  assert.throws(() => swarmWorker('256', 'fast'), /Invalid WORKER_ID/);
  assert.throws(() => swarmWorker('WORKER_ID=0', 'fast'), /Invalid WORKER_ID/);
  assert.throws(() => swarmWorker('1', 'unknown'), /Invalid WORKER_ROLE/);
  const pair = i => ({ remote: pathToFileURL(remote).href, branch: 'main', tag: `ev_test_w${i}`,
    shard: Buffer.from(`shard-${i}`), receipt: Buffer.from(`receipt-${i}`) });
  const results = await Promise.all([17, 18, 19, 20].map(i => publishReceiptPair(pair(i))));
  assert.equal(git(remote, 'rev-list', '--count', 'main').trim(), '5');
  for (const i of [17, 18, 19, 20]) {
    assert.equal(git(remote, 'show', `main:receipts_inbox/ev_test_w${i}.shard`), `shard-${i}`);
    assert.equal(git(remote, 'show', `main:receipts_inbox/ev_test_w${i}.receipt`), `receipt-${i}`);
  }
  const history = git(remote, 'log', '--format=format:>', '--name-only', 'main~4..main').trim().split('>');
  assert.ok(history.filter(Boolean).every(entry => entry.trim().split('\n').length === 2));
  assert.equal((await publishReceiptPair(pair(17))).attempts, 0);
  await assert.rejects(publishReceiptPair({ ...pair(17), receipt: Buffer.from('different') }), /collision/);
  console.log(`[swarm] four concurrent publishers, atomic pairs, retry attempts ${results.map(r => r.attempts).join(',')}`);
} finally { rmSync(root, { recursive: true, force: true }); }
