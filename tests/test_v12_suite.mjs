// ViNext v12.0 OMEGA MULTIVERSE suite: drives the real CLI tool
// (build/vinext_v12_tool), validates the 0-import qdice wasm capsule
// (dist/vinext_qdice.wasm), checks the integer-only discipline of the
// new cores, and verifies the six new MCP tools are registered.
// Usage: node tests/test_v12_suite.mjs <tool> <wasm>
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const tool = process.argv[2] || path.join(ROOT, 'build/vinext_v12_tool');
const wasmPath = process.argv[3] || path.join(ROOT, 'dist/vinext_qdice.wasm');

function run(args, timeout = 60000) {
  const r = spawnSync(tool, args, { encoding: 'utf8', timeout });
  return { status: r.status, out: `${r.stdout ?? ''}${r.stderr ?? ''}` };
}
function kv(out, key) {
  /* keys may sit mid-line after spaces ('updated=4 root_intact=1 ...') */
  const m = out.match(new RegExp(`(^|[\\s])${key}=([^\\s]+)`));
  return m ? m[2] : null;
}

// ---- selftest -------------------------------------------------------------
{
  const { status, out } = run(['selftest']);
  assert.equal(status, 0, `selftest exit 0: ${out}`);
  assert.match(out, /V12-SELFTEST failures=0/);
  console.log('[v12] tool selftest PASS');
}

// ---- vacuum-sea -----------------------------------------------------------
{
  const { status, out } = run(['vacuum-sea']);
  assert.equal(status, 0, out);
  assert.equal(kv(out, 'bell_zz_q15'), '32767');
  assert.equal(kv(out, 'ghz8_zz07_q15'), '32767');
  assert.equal(kv(out, 'ghz8_z0_q15'), '0');
  assert.equal(kv(out, 'swapcnot_z3_q15'), '-32767');
  const ry = Number(kv(out, 'ry60_p1_q15'));
  assert.ok(ry > 7800 && ry < 8600, `ry60 p1 ~8192 got ${ry}`);
  /* 'zx_nodes_after=4' sits mid-line; kv() only matches line starts. */
  const zxB = Number(out.match(/zx_nodes_before=(\d+)/)[1]);
  const zxA = Number(out.match(/zx_nodes_after=(\d+)/)[1]);
  assert.ok(zxA < zxB, 'zx simplification reduces nodes');
  console.log('[v12] vacuum-sea PASS');
}

// ---- hyper-space ----------------------------------------------------------
{
  const { status, out } = run(['hyper-space']);
  assert.equal(status, 0, out);
  assert.match(out, /oct_e1=131072 oct_e2=-65536/);
  assert.match(out, /cga_point_inner_self=0/);
  assert.match(out, /cga_meet_nonzero=1/);
  assert.match(out, /cga_meet_incidence_max=0/);
  assert.match(out, /hdc_ham_0_255=2040 decode200=200/);
  assert.match(out, /hdc_unbind_ham=0/);
  console.log('[v12] hyper-space PASS');
}

// ---- world-tree -----------------------------------------------------------
{
  const { status, out } = run(['world-tree']);
  assert.equal(status, 0, out);
  assert.equal(kv(out, 'verify_bad'), '0');
  assert.equal(kv(out, 'lens_laws_mask'), '7');
  assert.equal(kv(out, 'nearest_hamming'), '0');
  assert.equal(kv(out, 'propagate_rc'), '0');
  console.log('[v12] world-tree PASS');
}

// ---- causal-weaver --------------------------------------------------------
{
  const { status, out } = run(['causal-weaver']);
  assert.equal(status, 0, out);
  assert.match(out, /now_y=13 now_z=39 now_v=46/);
  assert.match(out, /valid100_y=0/);
  assert.match(out, /whatif_rc=0 recomp=3 y=23 z=69 v=76/);
  assert.match(out, /do_rc=0 recomp=3 y=15 z=75/);
  console.log('[v12] causal-weaver PASS');
}

// ---- multiverse-law -------------------------------------------------------
{
  const { status, out } = run(['multiverse-law']);
  assert.equal(status, 0, out);
  assert.equal(kv(out, 'require_sat'), '1');
  assert.equal(kv(out, 'ensure_ok'), '1');
  assert.equal(kv(out, 'gate_good'), '0');
  assert.equal(kv(out, 'gate_bad'), '2');
  assert.equal(kv(out, 'trace_ok'), '1');
  assert.match(out, /verify_rc=1/);
  assert.match(out, /gwp_tamper_verify_rc=0/);
  console.log('[v12] multiverse-law PASS');
}

// ---- qdice (live physical entropy; fail-closed accepted) ------------------
{
  const seed = '01'.repeat(48);
  const { status, out } = run(['qdice', '--sides', '20', '--count', '3', '--seed48', seed], 90000);
  if (kv(out, 'status') === 'FAIL_CLOSED') {
    console.log('[v12] qdice NOTE: sandbox clock fail-closed (health gate held)');
  } else {
    assert.equal(status, 0, out);
    assert.equal(kv(out, 'verify'), 'OK');
    assert.equal(kv(out, 'sides'), '20');
    for (let i = 0; i < 3; i++) {
      const f = Number(kv(out, `face\\[${i}\\]`));
      assert.ok(f >= 1 && f <= 20, `face ${i} in range: ${f}`);
    }
    assert.match(kv(out, 'tip'), /^[0-9a-f]{64}$/);
    assert.match(kv(out, 'pk'), /^[0-9a-f]{64}$/);
    console.log('[v12] qdice live roll + SLH-DSA receipt PASS');
  }
  // bad sides rejected
  const bad = run(['qdice', '--sides', '1']);
  assert.equal(bad.status, 2, 'sides=1 rejected');
}

// ---- wasm capsule ---------------------------------------------------------
{
  const bytes = fs.readFileSync(wasmPath);
  assert.ok(bytes.length < 30720, `qdice wasm < 30 KiB (${bytes.length} B)`);
  assert.equal(WebAssembly.validate(bytes), true, 'qdice wasm validates');
  // section walk: no import section (id 2)
  let off = 8;
  const sections = [];
  while (off < bytes.length) {
    const id = bytes[off++];
    let size = 0, shift = 0;
    for (;;) { const c = bytes[off++]; size |= (c & 0x7f) << shift; shift += 7; if (!(c & 0x80)) break; }
    sections.push(id);
    off += size;
  }
  assert.ok(!sections.includes(2), `0 imports (sections ${sections.join(',')})`);
  // instantiate with an empty import object: throws if anything is imported
  const { instance } = await WebAssembly.instantiate(bytes, {});
  const e = instance.exports;
  assert.ok(e.memory instanceof WebAssembly.Memory);
  for (const fn of ['qdice_mix64', 'qdice_lemire32', 'qdice_roll_stream', 'qdice_health_stuck']) {
    assert.equal(typeof e[fn], 'function', `export ${fn}`);
  }
  // Lemire cross-check against a BigInt reference
  const ref = (r, b) => {
    const m = BigInt(r >>> 0) * BigInt(b);
    const l = Number(BigInt.asUintN(32, m));
    if (l < b) {
      const t = Number((1n << 32n) % BigInt(b));
      if (l < t) return -1;
    }
    return Number(m >> 32n);
  };
  for (const [r, b] of [[0, 6], [0xffffffff, 6], [0x80000000, 1000], [1, 1000], [305419896, 7], [4294967295, 3]]) {
    assert.equal(e.qdice_lemire32(r | 0, b), ref(r, b), `lemire(${r},${b})`);
  }
  // mix64 must match the splitmix64 finalizer
  const mixRef = (x) => {
    let z = BigInt.asUintN(64, x);
    z = BigInt.asUintN(64, (z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n);
    z = BigInt.asUintN(64, (z ^ (z >> 27n)) * 0x94d049bb133111ebn);
    return BigInt.asUintN(64, z ^ (z >> 31n));
  };
  for (const x of [0n, 1n, 0x1234n, 0xffffffffffffffffn]) {
    assert.equal(BigInt.asUintN(64, e.qdice_mix64(x)), mixRef(x), `mix64(${x})`);
  }
  // roll stream: faces in range, deterministic per seed
  const mem = new DataView(e.memory.buffer);
  const roll = (seed) => {
    const rc = e.qdice_roll_stream(seed, 6, 1024, 16, 2048);
    assert.equal(rc, 1);
    const faces = [];
    for (let i = 0; i < 16; i++) faces.push(mem.getInt32(1024 + 4 * i, true));
    return { faces, consumed: mem.getInt32(2048, true) };
  };
  const r1 = roll(0x1234n);
  const r2 = roll(0x1234n);
  assert.deepEqual(r1.faces, r2.faces, 'roll_stream deterministic');
  assert.ok(r1.consumed >= 16, 'consumed >= faces');
  for (const f of r1.faces) assert.ok(f >= 1 && f <= 6, `face in range ${f}`);
  // health: constant stream frozen, LCG stream healthy
  const p = 4096;
  for (let i = 0; i < 64; i++) mem.setBigInt64(p + 8 * i, 12345n, true);
  assert.equal(e.qdice_health_stuck(p, 64), 0, 'health detects frozen clock');
  let st = 1234567n;
  for (let i = 0; i < 64; i++) {
    st = (st * 11400714819323198485n + 12345n) % (1n << 64n);
    mem.setBigInt64(p + 8 * i, st, true);
  }
  assert.equal(e.qdice_health_stuck(p, 64), 1, 'health accepts jitter');
  console.log(`[v12] vinext_qdice.wasm (${bytes.length} B, 0 imports) PASS`);
}

// ---- single header --------------------------------------------------------
{
  const hdr = fs.readFileSync(path.join(ROOT, 'dist/vinext_qdice.h'), 'utf8');
  assert.match(hdr, /vinext_qdice_wasm\[\]/);
  assert.match(hdr, /qdice_lemire32/);
  assert.match(hdr, /qdice_health_stuck/);
  console.log('[v12] dist/vinext_qdice.h PASS');
}

// ---- integer-only / zero-allocation discipline ----------------------------
{
  const coreFiles = [
    'core/hyper_space.c', 'core/hyper_space.h',
    'core/vacuum_sea.c', 'core/world_tree.c',
    'core/causal_weaver.c', 'core/multiverse_law.c',
    'security/q_entropy.c',
  ];
  for (const rel of coreFiles) {
    const src = fs.readFileSync(path.join(ROOT, rel), 'utf8');
    assert.ok(!/\bmalloc\s*\(/.test(src), `${rel}: 0 malloc calls`);
    assert.ok(!/\bfree\s*\(/.test(src), `${rel}: 0 free calls`);
  }
  const hyper = fs.readFileSync(path.join(ROOT, 'core/hyper_space.c'), 'utf8')
    + fs.readFileSync(path.join(ROOT, 'core/hyper_space.h'), 'utf8');
  assert.ok(!/\bfloat\b/.test(hyper) && !/\bdouble\b/.test(hyper),
    'hyper_space: 0 floating-point types');
  console.log('[v12] discipline greps PASS (0 malloc, 0 float)');
}

// ---- MCP registration -----------------------------------------------------
{
  const mcp = await import(path.join(ROOT, 'mcp/server.mjs'));
  const names = (mcp.mcpToolsList?.() ?? mcp.TOOLS ?? []).map((t) => t.name);
  for (const name of ['vinext_qdice', 'vinext_vacuum_sea', 'vinext_hyper_space',
                      'vinext_world_tree', 'vinext_causal_weaver', 'vinext_multiverse_law']) {
    assert.ok(names.includes(name), `MCP tool registered: ${name}`);
  }
  const vac = mcp.callTool('vinext_vacuum_sea', {});
  assert.match(vac, /bell_zz_q15=32767/);
  const hyp = mcp.callTool('vinext_hyper_space', {});
  assert.match(hyp, /cga_meet_nonzero=1/);
  const wt = mcp.callTool('vinext_world_tree', {});
  assert.match(wt, /verify_bad=0/);
  const cw = mcp.callTool('vinext_causal_weaver', {});
  assert.match(cw, /whatif_rc=0/);
  const ml = mcp.callTool('vinext_multiverse_law', {});
  assert.match(ml, /gate_good=0/);
  console.log('[v12] MCP tools PASS');
}

console.log('[v12] OMEGA MULTIVERSE SUITE: ALL PASS');
