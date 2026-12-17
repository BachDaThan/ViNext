import assert from 'node:assert/strict';
import { getAst, putAst, patchNode } from './bidi_ui_server.mjs';

const sample = 'nút btn1 "Chạy" 10 20 120 40 "#2563eb"\nthẻ card1 "Tổng quan" 0 80 300 100 "#0f172a"\n';
const ast = getAst(sample);
assert.equal(ast.nodes.length, 2);
// GetPut lens law across all 4 languages
for (const lang of ['vi', 'en', 'ja', 'ko']) {
  const printed = putAst(ast, lang);
  assert.deepEqual(getAst(printed), ast, `round-trip failed for ${lang}`);
}
// Putback patch preserves untouched nodes
const moved = patchNode(ast, 'btn1', { x: 99, y: 150 });
assert.equal(moved.nodes[0].x, 99);
assert.deepEqual(moved.nodes[1], ast.nodes[1]);
const back = putAst(moved, 'en');
assert.ok(back.includes('button btn1 "Chạy" 99 150 120 40 "#2563eb"'));
console.log('[grammar] Bidirectional UI lens laws (VI/EN/JA/KO) PASS');
