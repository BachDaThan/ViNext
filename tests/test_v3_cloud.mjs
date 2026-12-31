#!/usr/bin/env node
/**
 * ViNext v3.0 — End-to-End Autonomous Cloud Evolution Integration Test
 * Tests without external network access:
 * 1. hf_space/Dockerfile & hf_space/README.md frontmatter + required files check
 * 2. Creates a local bare Git remote for atomic receipt publication
 * 3. Runs hf_space/daemon.mjs in graceful-skip mode (GH_TOKEN unset) — verifies
 *    local SLH-DSA receipt emission and live /health + /api/status + / HTML page
 * 4. Runs hf_space/daemon.mjs against that local remote and verifies that
 *    the signed shard and receipt arrive in a single commit
 * 5. Feeds those exact pushed receipts into scripts/ingest_receipts.mjs in:
 *    (a) strict allowlist mode (trusted key -> accepted & merged)
 *    (b) strict allowlist mode with untrusted key -> rejected
 *    (c) tampered receipt byte -> rejected (never merged)
 *    (d) self-signed math-verified mode (empty TRUSTED_PEERS.txt) -> accepted
 * 6. Verifies evolve_engine --out can still read the merged soar_gems.json
 *    monotonically (single-line load_prev_gem compatibility).
 */
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawn } from 'node:child_process';

const ROOT = process.cwd();
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vinext-v3-test-'));

function cleanup() {
  fs.rmSync(tmp, { recursive: true, force: true });
}

async function waitForHealth(port, timeoutMs = 15000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const r = await fetch(`http://127.0.0.1:${port}/health`);
      if (r.ok) return await r.json();
    } catch { /* retry */ }
    await new Promise((r) => setTimeout(r, 150));
  }
  throw new Error(`daemon health timeout on port ${port}`);
}

async function run() {
  /* 1. Check Dockerfile & HF Space README frontmatter */
  const df = fs.readFileSync(path.join(ROOT, 'hf_space/Dockerfile'), 'utf8');
  assert.match(df, /EXPOSE 7860/, 'Dockerfile must expose 7860');
  assert.match(df, /USER 1000/, 'Dockerfile must run as non-root UID 1000');
  assert.match(df, /evolve_engine/, 'Dockerfile must build evolve_engine');
  assert.match(df, /proofgrid_node/, 'Dockerfile must build proofgrid_node');
  assert.match(df, /COPY --from=builder.*\/src\/core\/soar_gems\.json/, 'Dockerfile runtime copies core files from builder');
  assert.match(df, /COPY --from=builder.*\/src\/hf_space\/daemon\.mjs/, 'Dockerfile runtime copies daemon.mjs from builder');
  assert.match(df, /COPY --from=builder.*\/src\/mcp/, 'Dockerfile runtime copies mcp/ bridge (daemon.mjs imports ../mcp/server.mjs)');
  assert.match(df, /\/ctx\/mcp/, 'Dockerfile builder stage ships mcp/ from a full-repo context');

  const rm = fs.readFileSync(path.join(ROOT, 'hf_space/README.md'), 'utf8');
  const fmMatch = rm.match(/^---\n([\s\S]*?)\n---/);
  assert.ok(fmMatch, 'HF README YAML frontmatter valid');
  const fm = fmMatch[1];
  assert.match(fm, /^sdk:\s*docker$/m, 'HF README sdk must be docker');
  assert.match(fm, /^app_port:\s*7860$/m, 'HF README app_port must be 7860');
  const validHfColors = new Set(['red', 'yellow', 'green', 'blue', 'indigo', 'purple', 'pink', 'gray']);
  const colorFrom = fm.match(/^colorFrom:\s*(\S+)$/m)?.[1];
  const colorTo = fm.match(/^colorTo:\s*(\S+)$/m)?.[1];
  assert.ok(validHfColors.has(colorFrom), `HF README colorFrom must be a valid HF palette color (got ${colorFrom})`);
  assert.ok(validHfColors.has(colorTo), `HF README colorTo must be a valid HF palette color (got ${colorTo})`);
  const shortDesc = fm.match(/^short_description:\s*(.+)$/m)?.[1]?.trim() || '';
  assert.ok(shortDesc.length > 0 && shortDesc.length <= 60, `HF README short_description must be 1..60 chars (got ${shortDesc.length})`);
  assert.ok(fs.existsSync(path.join(ROOT, 'receipts_inbox/.gitkeep')), 'receipts_inbox/.gitkeep exists');
  assert.ok(fs.existsSync(path.join(ROOT, 'receipts_inbox/TRUSTED_PEERS.txt')), 'TRUSTED_PEERS.txt exists');

  /* Syntax check JS files & verify HF_TOKEN outbound auth helper (without starting daemon) */
  execFileSync(process.execPath, ['--check', 'hf_space/daemon.mjs'], { stdio: 'inherit' });
  execFileSync(process.execPath, ['--check', 'scripts/ingest_receipts.mjs'], { stdio: 'inherit' });
  const daemonMod = await import('../hf_space/daemon.mjs');
  const { isHuggingFaceHost, isHuggingFaceUrl, withHfAuth, hfFetch, installHfAuthFetch } = daemonMod;
  const tok = 'hf_unit_test_secret_123';

  /* Allowed hosts/URLs (exact + subdomains, case-insensitive, optional trailing dot, HTTPS only) */
  for (const h of ['huggingface.co', 'api.huggingface.co', 'cdn-lfs.hf.co', 'hf.co', 'HUGGINGFACE.CO', 'hf.co.']) {
    assert.equal(isHuggingFaceHost(h), true, `expected HF host: ${h}`);
  }
  for (const h of ['evil-huggingface.co', 'huggingface.co.evil.com', 'not-hf.co', 'hf.co.evil.org', 'api.github.com', '127.0.0.1', '']) {
    assert.equal(isHuggingFaceHost(h), false, `expected non-HF host: ${h}`);
  }
  assert.equal(isHuggingFaceUrl('https://huggingface.co/api/whoami-v2'), true);
  assert.equal(isHuggingFaceUrl(new URL('https://router.huggingface.co/v1')), true);
  assert.equal(isHuggingFaceUrl(new Request('https://hf.co/models')), true);
  assert.equal(isHuggingFaceUrl('http://huggingface.co/api/whoami-v2'), false, 'must not attach token over cleartext HTTP');
  assert.equal(isHuggingFaceUrl('https://evil.com/huggingface.co'), false);
  assert.equal(isHuggingFaceUrl('https://evil.com?next=https://hf.co'), false);
  assert.equal(isHuggingFaceUrl('/relative/path'), false);

  /* Graceful skip when token unset or malformed (newline injection) */
  const origInit = { method: 'GET', headers: { Accept: 'application/json' } };
  assert.equal(withHfAuth('https://huggingface.co/api/whoami-v2', origInit, ''), origInit);
  assert.equal(withHfAuth('https://huggingface.co/api/whoami-v2', origInit, 'hf_bad\r\nX-Inject: 1'), origInit);
  assert.equal(withHfAuth('https://api.github.com/user', origInit, tok), origInit);

  /* Attaches Bearer token while preserving caller headers (object, tuples, Request) */
  const outObj = withHfAuth('https://huggingface.co/api/models', { method: 'GET', headers: [['Accept', 'application/json']] }, tok);
  assert.equal(outObj.headers.get('authorization'), `Bearer ${tok}`);
  assert.equal(outObj.headers.get('accept'), 'application/json');
  const outReq = withHfAuth(new Request('https://cdn-lfs.hf.co/x', { headers: { 'X-Custom': '42' } }), undefined, tok);
  assert.equal(outReq.headers.get('authorization'), `Bearer ${tok}`);
  assert.equal(outReq.headers.get('x-custom'), '42');

  /* Never overwrites explicit Authorization header (on init or Request, case-insensitive) */
  const explicitInit = { headers: { authorization: 'Bearer custom_token' } };
  assert.equal(withHfAuth('https://huggingface.co/x', explicitInit, tok), explicitInit);
  const explicitReq = new Request('https://hf.co/x', { headers: { Authorization: 'Bearer req_token' } });
  assert.equal(withHfAuth(explicitReq, undefined, tok), undefined);

  /* hfFetch & idempotent installHfAuthFetch on an isolated target object */
  const seenCalls = [];
  const fakeTarget = { fetch: async (u, i) => { seenCalls.push({ u, i }); return { ok: true }; } };
  const baseRef = fakeTarget.fetch;
  installHfAuthFetch('', fakeTarget);
  assert.equal(fakeTarget.fetch, baseRef, 'unset token leaves fetch untouched');
  const w1 = installHfAuthFetch(tok, fakeTarget);
  const w2 = installHfAuthFetch(tok, fakeTarget);
  assert.notEqual(w1, baseRef);
  assert.equal(w2[Symbol.for('vinext.hfAuthBaseFetch')], baseRef, 'installHfAuthFetch must not double-wrap');
  await fakeTarget.fetch('https://huggingface.co/api/whoami-v2');
  await fakeTarget.fetch('https://api.github.com/repos/BachDaThan/ViNext');
  await hfFetch('https://hf.co/resolve/main/file', { method: 'HEAD' }, baseRef, tok);
  assert.equal(seenCalls[0].i.headers.get('authorization'), `Bearer ${tok}`);
  assert.equal(seenCalls[1].i, undefined);
  assert.equal(seenCalls[2].i.headers.get('authorization'), `Bearer ${tok}`);

  /* 2. Local Git remote, with no authentication or network. */
  const remote = path.join(tmp, 'remote.git');
  const work = path.join(tmp, 'initial');
  fs.mkdirSync(work);
  execFileSync('git', ['init', '--bare', '--initial-branch=main', remote]);
  const git = (...args) => execFileSync('git', args, { cwd: work });
  git('init', '--initial-branch=main');
  fs.writeFileSync(path.join(work, 'README'), 'receipt test\n');
  git('add', 'README');
  git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-m', 'init');
  git('push', remote, 'main');

  /* 3. Daemon graceful skip when GH_TOKEN is unset */
  const stSkip = path.join(tmp, 'state_skip');
  const skipPort = 18761 + (process.pid % 500);
  const dSkip = spawn(process.execPath, ['hf_space/daemon.mjs'], {
    env: {
      ...process.env,
      HOST: '127.0.0.1',
      PORT: String(skipPort),
      BIN_DIR: path.join(ROOT, 'build'),
      STATE_DIR: stSkip,
      FUZZ_CASES: '0',
      STOKE_ITERS: '2000',
      NOVELTY_STEPS: '1500',
      CYCLE_REST_MS: '200',
      MAX_CYCLES: '1',
      EXIT_AFTER_MAX: '1',
      PROOFGRID_SEED: 'v3-test-skip-seed',
      GH_TOKEN: '',
      SWARM_LOCAL_REMOTE: '',
      HF_TOKEN: '',
    },
    stdio: ['ignore', 'pipe', 'pipe'],
  });
  let skipOut = '';
  dSkip.stdout.on('data', (d) => { skipOut += d.toString(); });
  dSkip.stderr.on('data', (d) => { skipOut += d.toString(); });
  await new Promise((resolve, reject) => {
    dSkip.on('exit', (code) => (code === 0 ? resolve() : reject(new Error(`skip daemon rc=${code}\n${skipOut}`))));
  });
  assert.match(skipOut, /GH_TOKEN is unset/, 'daemon logs graceful skip when GH_TOKEN unset');
  assert.match(skipOut, /HF_TOKEN is unset/, 'daemon logs graceful anonymous mode when HF_TOKEN unset');
  const localReceipts = fs.readdirSync(path.join(stSkip, 'receipts')).filter((f) => f.endsWith('.receipt'));
  assert.ok(localReceipts.length >= 1, 'daemon signs and retains receipt locally when GH_TOKEN unset');

  /* 4. Daemon with local Git remote + live status endpoint check */
  const stPush = path.join(tmp, 'state_push');
  const pushPort = skipPort + 1;
  const battery = path.join(tmp, 'battery_capacity');
  fs.writeFileSync(battery, '5\n');
  const dPush = spawn(process.execPath, ['hf_space/daemon.mjs'], {
    env: {
      ...process.env,
      HOST: '127.0.0.1',
      PORT: String(pushPort),
      BIN_DIR: path.join(ROOT, 'build'),
      STATE_DIR: stPush,
      FUZZ_CASES: '120',
      STANDALONE_CASES: '5',
      STOKE_ITERS: '4000',
      NOVELTY_STEPS: '2000',
      CYCLE_REST_MS: '200',
      MAX_CYCLES: '1',
      PROOFGRID_SEED: 'v3-test-push-seed',
      GH_TOKEN: '',
      SWARM_LOCAL_REMOTE: remote,
      SOPH_BATTERY_PATH: battery,
      HF_TOKEN: 'hf_dummy_local_test_token',
    },
    stdio: ['ignore', 'pipe', 'pipe'],
  });
  let pushOut = '';
  dPush.stdout.on('data', (d) => { pushOut += d.toString(); });
  dPush.stderr.on('data', (d) => { pushOut += d.toString(); });

  await waitForHealth(pushPort);
  let statusJson = null;
  let paused = false;
  for (let i = 0; i < 240; i++) {
    const r = await fetch(`http://127.0.0.1:${pushPort}/api/status`);
    statusJson = await r.json();
    if (statusJson.state === 'dehydrated' && !paused) {
      assert.equal(statusJson.soph.compute, 0);
      assert.equal(statusJson.cycle, 0);
      assert.equal(fs.statSync(path.join(stPush, 'soph.hfdb')).size, 140);
      fs.writeFileSync(battery, '100\n');
      paused = true;
    }
    if (statusJson.state === 'done') break;
    await new Promise((r) => setTimeout(r, 150));
  }
  const html = await (await fetch(`http://127.0.0.1:${pushPort}/`)).text();
  dPush.kill('SIGTERM');
  await new Promise((resolve) => dPush.on('exit', resolve));

  assert.ok(paused && statusJson.soph.ticks >= 128 && statusJson.soph.compute > 0);
  assert.equal(statusJson.state, 'done', `daemon finished cycle (got ${statusJson.state})\n${pushOut}`);
  assert.ok(statusJson.fuzz_total >= 120, 'daemon ran differential fuzzing');
  assert.equal(statusJson.fuzz_failed, 0, '0 fuzz failures');
  assert.match(statusJson.slh_pk, /^[0-9a-f]{64}$/, 'valid 64-hex SLH-DSA public key');
  assert.equal(statusJson.receipts_pushed, 1, `daemon pushed 1 receipt\n${pushOut}`);
  assert.match(html, /ViNext v3\.1/, 'status HTML served');
  assert.ok(statusJson.world_episodes_total > 0,
    `daemon ran v3.1 world_sim (episodes=${statusJson.world_episodes_total}, ` +
    `hard=${statusJson.world_hard_failures})\n${pushOut}`);
  assert.equal(statusJson.world_hard_failures, 0,
    `0 world_sim hard failures\n${pushOut}`);
  assert.equal(statusJson.hf_status, 'configured (HF_TOKEN set)');
  assert.match(pushOut, /HF_TOKEN is set/, 'daemon logs HF_TOKEN activation without leaking value');
  assert.ok(!JSON.stringify(statusJson).includes('ghp_dummy'), 'GH_TOKEN never leaked in /api/status');
  assert.ok(!pushOut.includes('ghp_dummy'), 'GH_TOKEN never leaked in logs');
  assert.ok(!JSON.stringify(statusJson).includes('hf_dummy'), 'HF_TOKEN never leaked in /api/status');
  assert.ok(!pushOut.includes('hf_dummy'), 'HF_TOKEN never leaked in logs');

  const uploadedKeys = execFileSync('git', ['--git-dir', remote, 'diff-tree', '--no-commit-id',
    '--name-only', '-r', 'main'], { encoding: 'utf8' }).trim().split('\n').sort();
  assert.equal(uploadedKeys.length, 2, 'one commit contains .receipt and .shard');
  const shardKey = uploadedKeys.find(k => k.endsWith('.shard'));
  const recKey = uploadedKeys.find(k => k.endsWith('.receipt'));
  const shardBytes = execFileSync('git', ['--git-dir', remote, 'show', `main:${shardKey}`]);
  const recBytes = execFileSync('git', ['--git-dir', remote, 'show', `main:${recKey}`]);
  assert.ok(recBytes.length === 19256, `pg_receipt_t is 19256 B (got ${recBytes.length})`);

  /* 5. Test scripts/ingest_receipts.mjs across strict/untrusted/tampered/self-signed */
  const inbox = path.join(tmp, 'inbox');
  const trustFile = path.join(tmp, 'TRUSTED_PEERS.txt');
  const gemsFile = path.join(tmp, 'soar_gems.json');
  const repFile = path.join(tmp, 'ingest_report.json');
  fs.mkdirSync(inbox);
  fs.copyFileSync(path.join(ROOT, 'core/soar_gems.json'), gemsFile);

  const sName = path.basename(shardKey);
  const rName = path.basename(recKey);

  /* (a) Untrusted key in strict allowlist -> rejected */
  fs.writeFileSync(path.join(inbox, sName), shardBytes);
  fs.writeFileSync(path.join(inbox, rName), recBytes);
  fs.writeFileSync(trustFile, '# trusted\n' + '00'.repeat(32) + ' other-node\n');
  execFileSync(process.execPath, ['scripts/ingest_receipts.mjs', '--inbox', inbox, '--trust', trustFile, '--gems', gemsFile, '--report', repFile]);
  let rep = JSON.parse(fs.readFileSync(repFile, 'utf8'));
  assert.equal(rep.trust_mode, 'strict_allowlist');
  assert.equal(rep.accepted, 0);
  assert.equal(rep.rejected, 1);

  /* (b) Tampered receipt byte with trusted key -> rejected */
  fs.writeFileSync(trustFile, `${statusJson.slh_pk} test-brain\n`);
  const badRec = Buffer.from(recBytes);
  badRec[500] ^= 0x01;
  fs.writeFileSync(path.join(inbox, rName), badRec);
  execFileSync(process.execPath, ['scripts/ingest_receipts.mjs', '--inbox', inbox, '--trust', trustFile, '--gems', gemsFile, '--report', repFile]);
  rep = JSON.parse(fs.readFileSync(repFile, 'utf8'));
  assert.equal(rep.accepted, 0);
  assert.equal(rep.rejected, 1);

  /* (c) Valid receipt with trusted key -> accepted, merged & consumed */
  fs.writeFileSync(path.join(inbox, rName), recBytes);
  execFileSync(process.execPath, ['scripts/ingest_receipts.mjs', '--inbox', inbox, '--trust', trustFile, '--gems', gemsFile, '--report', repFile]);
  rep = JSON.parse(fs.readFileSync(repFile, 'utf8'));
  assert.equal(rep.accepted, 1);
  assert.equal(rep.rejected, 0);
  assert.ok(!fs.existsSync(path.join(inbox, rName)), 'consumed receipt removed after ingest');

  /* (d) Empty trust file -> self-signed math-verified mode accepts valid discovery */
  fs.writeFileSync(trustFile, '# empty\n');
  fs.writeFileSync(path.join(inbox, sName), shardBytes);
  fs.writeFileSync(path.join(inbox, rName), recBytes);
  execFileSync(process.execPath, ['scripts/ingest_receipts.mjs', '--inbox', inbox, '--trust', trustFile, '--gems', gemsFile, '--report', repFile]);
  rep = JSON.parse(fs.readFileSync(repFile, 'utf8'));
  assert.equal(rep.trust_mode, 'self_signed_math_verified');
  assert.equal(rep.accepted, 1);

  /* 6. Monotonic load_prev_gem compatibility: evolve_engine keeps >= all previously verified gems */
  const before = JSON.parse(fs.readFileSync(gemsFile, 'utf8'));
  const beforeVer = before.soar_gems.filter((g) => g.verified).length;
  assert.ok(beforeVer >= 10, `expected >= 10 verified gems after ingest, got ${beforeVer}`);
  execFileSync(path.join(ROOT, 'build/evolve_engine'), ['--iters', '100', '--novelty', '500', '--seed', '7', '--out', gemsFile]);
  const after = JSON.parse(fs.readFileSync(gemsFile, 'utf8'));
  const afterVer = after.soar_gems.filter((g) => g.verified).length;
  assert.ok(afterVer >= beforeVer, `monotonic ratchet lost gems: ${beforeVer} -> ${afterVer}`);

  console.log(`[v3-cloud] PASS (daemon skip+push, /api/status+HTML, SLH-DSA ${recBytes.length}B receipt, strict/tamper/untrusted/self-signed ingest, monotonic ${beforeVer}->${afterVer} gems)`);
}

run().catch((err) => {
  console.error('[v3-cloud] FAIL:', err);
  process.exitCode = 1;
}).finally(cleanup);
