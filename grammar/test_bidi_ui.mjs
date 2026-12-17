import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { getAst, putAst, patchNode, startServer } from './bidi_ui_server.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const sample =
  'nút btn1 "Chạy" 10 20 120 40 "#2563eb"\n' +
  'thẻ card1 "Tổng quan" 0 80 300 100 "#0f172a"\n' +
  'khối orb1 "Vệ tinh" 140 60 64 48 "#38bdf8"\n';

const ast = getAst(sample);
assert.equal(ast.nodes.length, 3);
assert.equal(ast.nodes[2].kind, 'mesh');

// GetPut lens law across all 4 languages (including 3D mesh node)
for (const lang of ['vi', 'en', 'ja', 'ko']) {
  const printed = putAst(ast, lang);
  assert.deepEqual(getAst(printed), ast, `round-trip failed for ${lang}`);
}

// Putback patch preserves untouched nodes
const moved = patchNode(ast, 'btn1', { x: 99, y: 150 });
assert.equal(moved.nodes[0].x, 99);
assert.deepEqual(moved.nodes[1], ast.nodes[1]);
assert.deepEqual(moved.nodes[2], ast.nodes[2]);
const back = putAst(moved, 'en');
assert.ok(back.includes('button btn1 "Chạy" 99 150 120 40 "#2563eb"'));
assert.ok(back.includes('mesh orb1 "Vệ tinh" 140 60 64 48 "#38bdf8"'));

// Verify live HTTP server endpoints (/, /api/state, /api/patch, /sdf_engine.wasm)
const srv = await startServer(0, '127.0.0.1');
try {
  const { port } = srv.address();
  const base = `http://127.0.0.1:${port}`;
  const html = await (await fetch(`${base}/`)).text();
  assert.ok(html.includes('ViNext v2.0') && html.includes('sdf_engine.wasm'));
  const st = await (await fetch(`${base}/api/state`)).json();
  assert.ok(st.ast.nodes.some(n => n.kind === 'mesh'));
  const p = await (await fetch(`${base}/api/patch`, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ id: 'orb_sat', patch: { x: 222, y: 77 } })
  })).json();
  assert.ok(p.code.includes('khối orb_sat "Vệ tinh SDF" 222 77'));
  const wasmPath = path.resolve(__dirname, '../build/sdf_engine.wasm');
  if (fs.existsSync(wasmPath)) {
    const wr = await fetch(`${base}/sdf_engine.wasm`);
    assert.equal(wr.status, 200);
    assert.equal(wr.headers.get('content-type'), 'application/wasm');
    const wb = new Uint8Array(await wr.arrayBuffer());
    assert.equal(wb[0], 0x00); assert.equal(wb[1], 0x61);
  }
} finally {
  await new Promise(r => srv.close(r));
}
console.log('[grammar] Bidirectional UI + 3D SDF mesh lens laws & HTTP/Wasm server PASS');
