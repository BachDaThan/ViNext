import assert from 'node:assert/strict';
import https from 'node:https';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawn } from 'node:child_process';

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vinext-r1-'));
const keyPath = path.join(tmp, 'srv.key');
const certPath = path.join(tmp, 'srv.crt');
const cfgPath = path.join(tmp, 'config.env');
const wpaPath = path.join(tmp, 'wpa.conf');
const dbPath = path.join(tmp, 'mem.fdb');
const wavPath = path.join(tmp, 'out.wav');

let daemon = null;
let geminiSrv = null;

try {
  execFileSync('openssl', [
    'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-sha256', '-days', '1',
    '-keyout', keyPath, '-out', certPath,
    '-subj', '/CN=localhost',
    '-addext', 'subjectAltName=DNS:localhost,IP:127.0.0.1'
  ], { stdio: 'ignore' });

  let seenKey = '', seenPrompt = '';
  geminiSrv = https.createServer({
    key: fs.readFileSync(keyPath),
    cert: fs.readFileSync(certPath)
  }, (req, res) => {
    seenKey = String(req.headers['x-goog-api-key'] || '');
    let b = '';
    req.on('data', c => { b += c; });
    req.on('end', () => {
      seenPrompt = b;
      res.writeHead(200, { 'Content-Type': 'text/event-stream', 'Connection': 'close' });
      res.end('data: {"candidates":[{"content":{"parts":[{"text":"Loa R1 san sang!"}]}}]}\n\ndata: [DONE]\n\n');
    });
  });
  await new Promise(r => geminiSrv.listen(0, '127.0.0.1', r));
  const gPort = geminiSrv.address().port;

  // Pick a free ephemeral port for vinext-r1
  const r1Port = 18080 + Math.floor(Math.random() * 10000);
  daemon = spawn(path.resolve('build/vinext-r1'), [
    '--bind', '127.0.0.1', '--port', String(r1Port),
    '--config', cfgPath, '--wpa', wpaPath, '--db', dbPath,
    '--audio-out', wavPath, '--ca', certPath
  ], { stdio: ['ignore', 'pipe', 'pipe'] });

  await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error('vinext-r1 start timeout')), 5000);
    daemon.stdout.on('data', d => {
      if (String(d).includes('listening on')) { clearTimeout(timer); resolve(); }
    });
    daemon.on('exit', c => { clearTimeout(timer); reject(new Error(`vinext-r1 exited ${c}`)); });
  });

  const base = `http://127.0.0.1:${r1Port}`;
  // 1. Portal HTML
  const html = await (await fetch(`${base}/`)).text();
  assert.ok(html.includes('ViNext v2.0 Device Portal'));

  // 2. Save Wi-Fi + API key config -> check 0600 permissions & secret masking
  const save = await (await fetch(`${base}/api/config`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({
      ssid: 'MyHomeWiFi', wifi_pass: 'super-pass-123',
      api_key: 'AIza-secret-xyz', model: 'gemini-2.5-flash',
      base_url: `https://127.0.0.1:${gPort}`, tts_f0: 150, tts_speed: 1.1
    })
  })).json();
  assert.equal(save.ok, true);
  assert.equal(fs.statSync(cfgPath).mode & 0o777, 0o600);
  assert.ok(fs.readFileSync(wpaPath, 'utf8').includes('ssid="MyHomeWiFi"'));

  const stText = await (await fetch(`${base}/api/status`)).text();
  assert.ok(!stText.includes('super-pass-123') && !stText.includes('AIza-secret-xyz'), 'secrets must never be leaked');
  const st = JSON.parse(stText);
  assert.equal(st.has_api_key, true);
  assert.equal(st.has_wifi_pass, true);
  assert.equal(st.ssid, 'MyHomeWiFi');

  // 3. Offline TTS endpoint writes real WAV
  const tts = await (await fetch(`${base}/api/tts`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ text: 'Xin chào R1' })
  })).json();
  assert.equal(tts.ok, true);
  assert.ok(tts.samples > 4000);
  assert.equal(fs.readFileSync(wavPath).subarray(0, 4).toString('ascii'), 'RIFF');

  // 4. Memory + Ask Gemini HTTPS SSE end-to-end
  const mem = await (await fetch(`${base}/api/memory`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ text: 'Phong khach co den mau xanh duong' })
  })).json();
  assert.equal(mem.ok, true);

  const ask = await (await fetch(`${base}/api/ask`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ prompt: 'Den phong khach mau gi?' })
  })).json();
  assert.equal(ask.ok, true);
  assert.equal(ask.reply, 'Loa R1 san sang!');
  assert.ok(ask.tts_samples > 4000);
  assert.equal(seenKey, 'AIza-secret-xyz');
  assert.ok(seenPrompt.includes('xanh duong'));

  console.log('[v2] Phicomm R1 daemon portal (0600 cfg, wpa, masking, TTS, HDC, HTTPS Gemini) PASS');
} finally {
  if (daemon) { daemon.kill('SIGTERM'); await new Promise(r => daemon.once('exit', r)); }
  if (geminiSrv) await new Promise(r => geminiSrv.close(r));
  fs.rmSync(tmp, { recursive: true, force: true });
}
