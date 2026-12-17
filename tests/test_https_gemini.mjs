import assert from 'node:assert/strict';
import https from 'node:https';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, execFile } from 'node:child_process';
import { promisify } from 'node:util';
const execFileAsync = promisify(execFile);

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vinext-tls-'));
const keyPath = path.join(tmp, 'srv.key');
const certPath = path.join(tmp, 'srv.crt');
const wavPath = path.join(tmp, 'reply.wav');
const dbPath = path.join(tmp, 'mem.fdb');

try {
  // Generate self-signed cert with SAN for localhost + 127.0.0.1
  execFileSync('openssl', [
    'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-sha256', '-days', '1',
    '-keyout', keyPath, '-out', certPath,
    '-subj', '/CN=localhost',
    '-addext', 'subjectAltName=DNS:localhost,IP:127.0.0.1'
  ], { stdio: 'ignore' });

  let gotKey = '', gotBody = '', reqCount = 0;
  const srv = https.createServer({
    key: fs.readFileSync(keyPath),
    cert: fs.readFileSync(certPath)
  }, (req, res) => {
    reqCount++;
    gotKey = String(req.headers['x-goog-api-key'] || '');
    let body = '';
    req.on('data', c => { body += c; });
    req.on('end', () => {
      gotBody = body;
      res.writeHead(200, {
        'Content-Type': 'text/event-stream; charset=utf-8',
        'Transfer-Encoding': 'chunked',
        'Connection': 'close'
      });
      res.write('data: {"candidates":[{"content":{"parts":[{"text":"Xin chào "}]}}]}\r\n\r\n');
      setTimeout(() => {
        res.write('data: {"candidates":[{"content":{"parts":[{"text":"từ ViNext v2.0!"}]}}]}\r\n\r\n');
        res.write('data: [DONE]\r\n\r\n');
        res.end();
      }, 20);
    });
  });

  await new Promise(r => srv.listen(0, '127.0.0.1', r));
  const { port } = srv.address();
  const baseUrl = `https://127.0.0.1:${port}`;
  const bin = path.resolve('build/vinext_assistant');

  // Seed a memory so chat must inject it as system_instruction
  execFileSync(bin, ['memory', '--db', dbPath, 'add', 'Nguoi dung ten la Minh o Ho Chi Minh']);

  // 1. Valid CA: TLS must succeed, verify x-goog-api-key, stream SSE chunks, synthesize WAV, save memory
  const { stdout: out } = await execFileAsync(bin, [
    'chat',
    '--prompt', 'Minh dang o dau?',
    '--api-key', 'test-secret-key-999',
    '--base-url', baseUrl,
    '--ca', certPath,
    '--db', dbPath,
    '--wav', wavPath
  ], { encoding: 'utf8' });

  assert.equal(out.trim(), 'Xin chào từ ViNext v2.0!');
  assert.equal(gotKey, 'test-secret-key-999');
  assert.ok(gotBody.includes('Ho Chi Minh'), 'expected recalled HDC memory in system_instruction');
  assert.ok(reqCount === 1);
  const wav = fs.readFileSync(wavPath);
  assert.equal(wav.subarray(0, 4).toString('ascii'), 'RIFF');
  assert.ok(wav.length > 8000);

  // 2. Without --ca: self-signed certificate MUST be rejected (strict TLS peer verification)
  let rejected = false;
  try {
    await execFileAsync(bin, [
      'chat', '--prompt', 'hello', '--api-key', 'k', '--base-url', baseUrl
    ]);
  } catch {
    rejected = true;
  }
  assert.equal(rejected, true, 'expected self-signed cert to fail verification without --ca');

  await new Promise(r => srv.close(r));
  console.log('[v2] HTTPS/TLS Gemini SSE + x-goog-api-key + strict CA verify + HDC + TTS PASS');
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
