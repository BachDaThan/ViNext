import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import readline from 'node:readline';

const proc = spawn(process.execPath, ['mcp/server.mjs'], { stdio: ['pipe', 'pipe', 'inherit'] });
const rl = readline.createInterface({ input: proc.stdout });
const pending = new Map();
let nextId = 1;

rl.on('line', line => {
  const msg = JSON.parse(line);
  const fn = pending.get(msg.id);
  if (fn) { pending.delete(msg.id); fn(msg); }
});

function rpc(method, params = {}) {
  const id = nextId++;
  return new Promise(resolve => {
    pending.set(id, resolve);
    proc.stdin.write(JSON.stringify({ jsonrpc: '2.0', id, method, params }) + '\n');
  });
}

try {
  const init = await rpc('initialize', { protocolVersion: '2024-11-05', capabilities: {}, clientInfo: { name: 'test', version: '1' } });
  assert.equal(init.result.serverInfo.name, 'infinite-genesis-mcp');

  const list = await rpc('tools/list');
  assert.ok(list.result.tools.length >= 6);

  const h = await rpc('tools/call', { name: 'hash_blake3', arguments: { text: 'abc' } });
  const hj = JSON.parse(h.result.content[0].text);
  assert.equal(hj.hex, '6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85');

  const p = await rpc('tools/call', { name: 'parse_multilingual', arguments: { text: 'tạo hàm cong a và b trả_về a cộng b' } });
  const pj = JSON.parse(p.result.content[0].text);
  assert.equal(pj.ok, true);
  assert.equal(pj.anchor_verified, true);
  assert.equal(pj.vinext, 'fn cong(a: i64, b: i64) -> i64 { return a + b; }');

  const v = await rpc('tools/call', { name: 'verify_diff_bound', arguments: { lo: 0, hi: 9, bound: 10 } });
  assert.equal(JSON.parse(v.result.content[0].text).proved, true);

  const r = await rpc('tools/call', { name: 'run_vinext', arguments: { source: 'hàm main() { in_so(20 + 22); trả_về 0; }' } });
  const rj = JSON.parse(r.result.content[0].text);
  assert.equal(rj.stdout.trim(), '42');

  const res = await rpc('resources/read', { uri: 'genesis://agent-card.json' });
  assert.equal(JSON.parse(res.result.contents[0].text).name, 'INFINITE-GENESIS');

  console.log(`[mcp] JSON-RPC 2.0 server PASS (${list.result.tools.length} tools, run_vinext -> ${rj.stdout.trim()} in ${rj.compile_ms} ms, ${rj.bytes} B)`);
} finally {
  proc.kill();
}
