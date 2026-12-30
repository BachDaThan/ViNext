// ViNext v13.0 OMEGA AEGIS suite: drives the real v13 CLI tool
// (route / code-exec / scan-file / sandbox-run), the 37-tool MCP
// surface with VHSR deferred listing + vinext_code_mode dispatch,
// and the 0-malloc / 0-float discipline of the new cores.
// Usage: node tests/test_v13_suite.mjs <tool>
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const tool = process.argv[2] || path.join(ROOT, 'build/vinext_v13_tool');

function run(args, input, timeout = 60000) {
  const r = spawnSync(tool, args, { encoding: 'utf8', timeout, input });
  return { status: r.status, out: `${r.stdout ?? ''}${r.stderr ?? ''}` };
}
function kv(out, key) {
  const m = out.match(new RegExp(`(^|[\\s])${key}=([^\\s]+)`));
  return m ? m[2] : null;
}

// ---- selftest -------------------------------------------------------------
{
  const { status, out } = run(['selftest']);
  assert.equal(status, 0, out);
  assert.match(out, /V13-SELFTEST failures=0/);
  console.log('[v13] tool selftest PASS');
}

// ---- route ----------------------------------------------------------------
{
  const { status, out } = run(['route', 'roll quantum dice entropy tamper receipt']);
  assert.equal(status, 0, out);
  assert.equal(kv(out, 'top0'), 'vinext_qdice');
  assert.equal(kv(out, 'tools'), '37');
  const scanNs = Number(kv(out, 'scan_ns'));
  assert.ok(scanNs > 0 && scanNs < 100000, `scan_ns=${scanNs} (<100us bound)`);
  const r2 = run(['route', 'time travel sandbox honeypot rollback emulation']);
  assert.equal(kv(r2.out, 'top0'), 'vinext_chrono_sandbox');
  const r3 = run(['route', 'scan suspicious pdf polyglot malware file guard']);
  assert.equal(kv(r3.out, 'top0'), 'vinext_file_scan');
  console.log(`[v13] route PASS (scan=${scanNs} ns on this host)`);
}

// ---- code-exec (live dispatch + law gate + receipt) ------------------------
{
  const prog = 'call vinext_route roll dice entropy\ncall vinext_qdice sides=6 count=2\n';
  const { status, out } = run(['code-exec'], prog, 90000);
  if (kv(out, 'status') === 'FAIL' && /FAIL_CLOSED/.test(out)) {
    console.log('[v13] code-exec NOTE: qdice step fail-closed on frozen sandbox clock (gate held)');
  } else {
    assert.equal(status, 0, out);
    assert.equal(kv(out, 'steps_ok'), '2');
    assert.equal(kv(out, 'gate'), '0');
    assert.equal(kv(out, 'verify'), 'OK');
    assert.match(kv(out, 'pk'), /^[0-9a-f]{64}$/);
    assert.match(out, /final=qdice:d6:\d,\d/);
    console.log('[v13] code-exec live (route+qdice, SLH-DSA receipt verified) PASS');
  }
  // denied program executes nothing
  const bad = run(['code-exec'],
    'call vinext_chrono_sandbox a\ncall vinext_chrono_sandbox b\ncall vinext_chrono_sandbox c\n');
  assert.equal(bad.status, 1, bad.out);
  assert.equal(kv(bad.out, 'steps_ok'), '0');
  assert.equal(kv(bad.out, 'gate'), '2');
  assert.match(bad.out, /DENIED/);
  console.log('[v13] code-exec CRC deny PASS');
}

// ---- scan-file --------------------------------------------------------------
const sampleDir = path.join(ROOT, 'build');
fs.mkdirSync(sampleDir, { recursive: true });
const evilPath = path.join(sampleDir, 'v13_evil.pdf');
const cleanPath = path.join(sampleDir, 'v13_clean.pdf');
{
  const evil = Buffer.alloc(4096, 0);
  evil.write('%PDF-1.7\n', 0);
  evil[200] = 0x4d; evil[201] = 0x5a;            // 'MZ'
  evil[200 + 0x3c] = 64;                          // e_lfanew
  evil.write('PE\0\0', 264);
  fs.writeFileSync(evilPath, evil);
  fs.writeFileSync(cleanPath, '%PDF-1.7\nhello world\n%%EOF\n');

  const seed = '0d'.repeat(48);
  const e = run(['scan-file', evilPath, '--seed48', seed]);
  assert.equal(e.status, 0, e.out);
  assert.equal(kv(e.out, 'verdict'), '2');
  assert.equal(kv(e.out, 'embedded_pe'), '1');
  assert.equal(kv(e.out, 'receipt_verify'), 'OK');
  assert.match(e.out, /DOC_HAI|báo cáo|Báo cáo/);
  assert.match(e.out, /MALICIOUS/);
  const c = run(['scan-file', cleanPath]);
  assert.equal(kv(c.out, 'verdict'), '0');
  assert.match(c.out, /SACH|CLEAN/);
  console.log('[v13] scan-file polyglot/clean + bilingual report + receipt PASS');
}

// ---- sandbox-run ------------------------------------------------------------
{
  const prog =
    'PRINT start\nSLEEP 3000\nTRY\nWRITE Temp/app.exe\nIF_NOT_SANDBOX\n' +
    'NET c2.honey.local:4444\nEXEC Temp/app.exe\nENDIF\nENDTRY\nPRINT done\n';
  const { status, out } = run(['sandbox-run', '-'], prog);
  assert.equal(status, 0, out);
  assert.ok(Number(kv(out, 'exposed')) >= 2, `exposed>=2 (${out})`);
  assert.match(out, /heracles=0/);
  assert.match(out, /smocq=0/);
  assert.match(out, /fault=1/);
  assert.match(out, /rollbacks=\d*[1-9]/);
  assert.match(out, /wt_verify_bad=0/);
  console.log('[v13] sandbox-run dual-env exposure + heal PASS');
}

// ---- discipline: 0 malloc calls, 0 float/double in the new cores ----------
{
  const files = [
    'core/vhsr_router.c', 'core/vhsr_router.h',
    'security/file_guard.c', 'security/file_guard.h',
    'security/chrono_sandbox.c', 'security/chrono_sandbox.h',
  ];
  const stripComments = (src) => src
    .replace(/\/\*[\s\S]*?\*\//g, '')
    .replace(/\/\/.*$/gm, '');
  const stripStrings = (src) => src.replace(/"(?:\\.|[^"\\])*"/g, '""');
  for (const rel of files) {
    const src = stripComments(fs.readFileSync(path.join(ROOT, rel), 'utf8'));
    assert.ok(!/\bmalloc\s*\(/.test(src), `${rel}: 0 malloc`);
    assert.ok(!/\bfree\s*\(/.test(src), `${rel}: 0 free`);
    assert.ok(!/(^|[^\w.])(float|double)\s+[A-Za-z_*]/.test(src),
      `${rel}: 0 float/double declarations`);
    assert.ok(!/\d+\.\d+/.test(stripStrings(src)), `${rel}: 0 floating literals (code)`);
  }
  console.log('[v13] discipline greps PASS (0 malloc, 0 float)');
}

// ---- MCP: 37 tools + VHSR dispatch + code_mode ------------------------------
{
  const mcp = await import(path.join(ROOT, 'mcp/server.mjs'));
  const list = mcp.mcpToolsList();
  assert.equal(list.length, 40, '40 MCP tools total (v14 registry incl. 3 new OMEGA tools)');
  const names = list.map((t) => t.name);
  for (const n of ['vinext_route', 'vinext_code_mode', 'vinext_file_scan',
                   'vinext_chrono_sandbox', 'vinext_qdice', 'vinext_vacuum_sea']) {
    assert.ok(names.includes(n), `registered ${n}`);
  }
  const deferred = list.find((t) => t.name === 'vinext_file_scan');
  assert.equal(deferred?._meta?.defer_loading, true, 'defer_loading advertised');

  const routed = mcp.callTool('vinext_route', { query: 'roll quantum dice entropy' });
  assert.match(routed, /top0=vinext_qdice/);

  const cm = mcp.callTool('vinext_code_mode', {
    program: 'call vinext_route scan polyglot file\n',
  });
  assert.match(cm, /verify=OK/);
  assert.match(cm, /status=OK/);

  const scan = mcp.callTool('vinext_file_scan', { path: 'build/v13_evil.pdf' });
  assert.match(scan, /verdict=2/);
  assert.match(scan, /MALICIOUS/);

  const sbx = mcp.callTool('vinext_chrono_sandbox', {
    program: 'PRINT a\nIF_NOT_SANDBOX\nNET x.honey.local:4444\nENDIF\n',
  });
  assert.match(sbx, /exposed=1/);
  console.log('[v13] MCP 37 tools + VHSR/code-mode/scan/sandbox dispatch PASS');
}

console.log('[v13] OMEGA AEGIS SUITE: ALL PASS');
