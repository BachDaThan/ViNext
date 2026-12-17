#!/usr/bin/env node
/**
 * ViNext v3.0 — End-to-End Autonomous Cloud Evolution Integration Test
 * Tests without external network access:
 * 1. hf_space/Dockerfile & hf_space/README.md frontmatter + required files check
 * 2. Spawns a local mock GitHub Contents API server (127.0.0.1 ephemeral port)
 * 3. Runs hf_space/daemon.mjs in graceful-skip mode (GH_TOKEN unset) — verifies
 *    local SLH-DSA receipt emission and live /health + /api/status + / HTML page
 * 4. Runs hf_space/daemon.mjs with GH_TOKEN pointing at local mock API — verifies
 *    end-to-end signed receipt PUT to receipts_inbox/ (both .shard and .receipt)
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
import http from 'node:http';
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

  const rm = fs.readFileSync(path.join(ROOT, 'hf_space/README.md'), 'utf8');
  assert.match(rm, /^---\n[\s\S]*sdk:\s*docker[\s\S]*app_port:\s*7860[\s\S]*\n---/, 'HF README YAML frontmatter valid');
  assert.ok(fs.existsSync(path.join(ROOT, 'receipts_inbox/.gitkeep')), 'receipts_inbox/.gitkeep exists');
  assert.ok(fs.existsSync(path.join(ROOT, 'receipts_inbox/TRUSTED_PEERS.txt')), 'TRUSTED_PEERS.txt exists');

  /* Syntax check JS files */
  execFileSync(process.execPath, ['--check', 'hf_space/daemon.mjs'], { stdio: 'inherit' });
  execFileSync(process.execPath, ['--check', 'scripts/ingest_receipts.mjs'], { stdio: 'inherit' });

  /* 2. Local mock GitHub Contents API */
  const uploaded = new Map();
  let lastAuth = '';
  const apiSrv = http.createServer((req, res) => {
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => {
      if (req.method === 'PUT' && req.url && req.url.startsWith('/repos/BachDaThan/ViNext/contents/')) {
        lastAuth = req.headers.authorization || '';
        const rel = req.url.slice('/repos/BachDaThan/ViNext/contents/'.length);
        const body = JSON.parse(Buffer.concat(chunks).toString('utf8'));
        assert.equal(body.branch, 'main');
        uploaded.set(rel, Buffer.from(body.content, 'base64'));
        res.writeHead(201, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify({ content: { path: rel } }));
      } else {
        res.writeHead(404);
        res.end('not found');
      }
    });
  });
  await new Promise((r) => apiSrv.listen(0, '127.0.0.1', r));
  const apiPort = apiSrv.address().port;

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
  const localReceipts = fs.readdirSync(path.join(stSkip, 'receipts')).filter((f) => f.endsWith('.receipt'));
  assert.ok(localReceipts.length >= 1, 'daemon signs and retains receipt locally when GH_TOKEN unset');

  /* 4. Daemon with GH_TOKEN -> mock GitHub API + live status endpoint check */
  const stPush = path.join(tmp, 'state_push');
  const pushPort = skipPort + 1;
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
      GH_TOKEN: 'ghp_dummy_local_test_token',
      GH_API_BASE: `http://127.0.0.1:${apiPort}`,
    },
    stdio: ['ignore', 'pipe', 'pipe'],
  });
  let pushOut = '';
  dPush.stdout.on('data', (d) => { pushOut += d.toString(); });
  dPush.stderr.on('data', (d) => { pushOut += d.toString(); });

  await waitForHealth(pushPort);
  let statusJson = null;
  for (let i = 0; i < 120; i++) {
    const r = await fetch(`http://127.0.0.1:${pushPort}/api/status`);
    statusJson = await r.json();
    if (statusJson.state === 'done') break;
    await new Promise((r) => setTimeout(r, 150));
  }
  const html = await (await fetch(`http://127.0.0.1:${pushPort}/`)).text();
  dPush.kill('SIGTERM');
  await new Promise((resolve) => dPush.on('exit', resolve));
  apiSrv.close();

  assert.equal(statusJson.state, 'done', `daemon finished cycle (got ${statusJson.state})\n${pushOut}`);
  assert.ok(statusJson.fuzz_total >= 120, 'daemon ran differential fuzzing');
  assert.equal(statusJson.fuzz_failed, 0, '0 fuzz failures');
  assert.match(statusJson.slh_pk, /^[0-9a-f]{64}$/, 'valid 64-hex SLH-DSA public key');
  assert.equal(statusJson.receipts_pushed, 1, `daemon pushed 1 receipt\n${pushOut}`);
  assert.match(html, /ViNext v3\.1/, 'status HTML served');
  assert.ok(statusJson.world_episodes_total > 0, 'daemon ran v3.1 world_sim');
  assert.equal(statusJson.world_hard_failures, 0, '0 world_sim hard failures');
  assert.equal(lastAuth, 'Bearer ghp_dummy_local_test_token');
  assert.ok(!JSON.stringify(statusJson).includes('ghp_dummy'), 'GH_TOKEN never leaked in /api/status');
  assert.ok(!pushOut.includes('ghp_dummy'), 'GH_TOKEN never leaked in logs');

  const uploadedKeys = Array.from(uploaded.keys()).sort();
  assert.equal(uploadedKeys.length, 2, 'uploaded .receipt and .shard');
  const shardKey = uploadedKeys.find((k) => k.endsWith('.shard'));
  const recKey = uploadedKeys.find((k) => k.endsWith('.receipt'));
  const shardBytes = uploaded.get(shardKey);
  const recBytes = uploaded.get(recKey);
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
