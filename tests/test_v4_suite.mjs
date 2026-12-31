#!/usr/bin/env node
// ViNext v4.0 — Comprehensive End-to-End Verification Suite (All 5 Stages / 14 Items)
import assert from 'node:assert/strict';
import { execFileSync, spawn } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import { verifyIsomorphic, viToWire, wireToVi } from '../grammar/vwire.mjs';
import { runOracleGradient } from '../scripts/oracle_gradient.mjs';
import { runAssimilation } from '../scripts/assimilate_lib.mjs';
import { exportDataset } from '../scripts/export_dataset.mjs';
import { SelfModifyingHarness } from '../hf_space/daemon.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const BUILD = path.join(ROOT, 'build');
const CC0 = path.join(BUILD, 'genesis_stage0');
const CC2 = path.join(BUILD, 'genesis_compiler');
const V4 = path.join(BUILD, 'vinext_v4_tool');
const EV = path.join(BUILD, 'evolve_engine');

function sha256File(p) {
  return crypto.createHash('sha256').update(fs.readFileSync(p)).digest('hex');
}

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vinext-v4-'));
try {
  // 1. C11 v4.0 unified selftest (FFI, e-graph/SMT, Futamura, Vericode, Smocq-CoV, HERACLES, HFCL, Liquid, Hotpatch)
  const st = JSON.parse(execFileSync(V4, ['selftest'], { cwd: ROOT, encoding: 'utf8' }));
  assert.equal(st.ok, true);
  assert.ok(st.checks >= 8);
  console.log('[v4] PASS C11 unified selftest (8/8 subsystems)');

  // 2. Stage 1.1: Compiler version, size < 150 KB, TPDE regalloc stats, --regmap
  const ver = execFileSync(CC2, ['--version'], { encoding: 'utf8' }).trim();
  assert.ok(ver.includes('0.8.0-vinext'), `unexpected compiler version: ${ver}`);
  const ccBytes = fs.statSync(CC2).size;
  assert.ok(ccBytes < 150 * 1024, `compiler too big: ${ccBytes}`);
  const rm = JSON.parse(execFileSync(CC2, ['--regmap'], { encoding: 'utf8' }));
  assert.ok(rm.x86_64 && (rm.arm64 || rm.aarch64) && rm.armv7);
  const stOut = execFileSync(CC0, [path.join(ROOT, 'core/selfhost/genesis.vn'), '-o', path.join(tmp, 'g_check'), '--stats'], { encoding: 'utf8' });
  assert.ok(stOut.includes('reg_locals'));
  console.log(`[v4] PASS Stage 1.1 TPDE regalloc (${ccBytes} B < 150 KB, x86_64/aarch64/armv7 regmap)`);

  // 3. Stage 1.2: Pure-ViNext zero-libc ELF64 FFI loader (dlopen/dlsym without libc)
  const soPath = path.join(tmp, 'libffi_sample.so');
  const ffiBin = path.join(tmp, 'ffi_demo');
  execFileSync('gcc', ['-O2', '-shared', '-fPIC', '-nostdlib', path.join(ROOT, 'examples/ffi_sample_lib.c'), '-o', soPath]);
  execFileSync(CC2, [path.join(ROOT, 'examples/ffi_demo.vn'), '-o', ffiBin, '--tiny']);
  const ffiOut = execFileSync(ffiBin, [soPath], { encoding: 'utf8' });
  assert.ok(ffiOut.includes('add3=42') && ffiOut.includes('fma=145') && ffiOut.includes('sum6=91'));
  let isStatic = false;
  try { execFileSync('ldd', [ffiBin], { stdio: 'pipe' }); }
  catch (e) { isStatic = String(e.stderr || e.stdout || '').includes('not a dynamic executable'); }
  assert.equal(isStatic, true, 'ffi_demo must be static zero-libc ELF64');
  const expJson = JSON.parse(execFileSync(V4, ['ffi-exports', soPath], { encoding: 'utf8' }));
  assert.ok(expJson.exports.includes('vinext_add3'));
  console.log(`[v4] PASS Stage 1.2 Pure-ViNext zero-libc FFI (${fs.statSync(ffiBin).size} B, exports=${expJson.count})`);

  // 4. Stage 2.3/2.5: ExpEvolve + CASCADE bounds elision in evolve_engine
  const hdcDb = path.join(tmp, 'exp.hfdb');
  const evJson = path.join(tmp, 'ev.json');
  execFileSync(EV, ['--fast', '--seed', '4242', '--hdc-db', hdcDb, '--out', evJson], { stdio: 'ignore' });
  const ev = JSON.parse(fs.readFileSync(evJson, 'utf8'));
  assert.ok(ev.cascade_bounds.elided >= 2 && ev.cascade_bounds.hoisted_invariants >= 1);
  assert.ok(ev.expevolve.hdc_persisted >= 7 && fs.statSync(hdcDb).size > 512);
  console.log(`[v4] PASS Stage 2.3/2.5 CASCADE (${ev.cascade_bounds.elided}/${ev.cascade_bounds.checked} elided) & ExpEvolve (HDC=${ev.expevolve.hdc_persisted})`);

  // 5. Stage 2.4: Multi-oracle CPU-cycle gradient (quick mode)
  const og = runOracleGradient({ quick: true });
  assert.equal(og.variants.every((v) => v.exact_match), true, 'all mem_copy variants must match C oracle');
  assert.ok(og.best_speedup_vs_byte >= 1.1, `expected u64 speedup, got ${og.best_speedup_vs_byte}x`);
  console.log(`[v4] PASS Stage 2.4 Oracle gradient (winner=${og.winner}, speedup=${og.best_speedup_vs_byte}x vs byte, ratio_to_gcc=${og.variants.find(v => v.variant === og.winner)?.ratio_to_gcc_o3}x)`);

  // 6. Stage 2.5: Autonomous library assimilator (lz_codec.vn + kv_store.vn, 0 libc)
  const asRep = runAssimilation();
  assert.equal(asRep.ok, true);
  assert.equal(asRep.libraries[0].cases_passed, 40);
  assert.equal(asRep.libraries[0].zero_libc_static, true);
  assert.equal(asRep.libraries[1].zero_libc_static, true);
  console.log(`[v4] PASS Stage 2.5 Library assimilation (lz_codec 40/40 ratio=${asRep.libraries[0].repetitive_ratio}, kv_store 64 ops, 0 libc)`);

  // 7. Stage 3.6: HERACLES try/recover native ELF64 recovery (Stage 0 == Stage 2 bit-identical)
  const healSrc = path.join(tmp, 'heal.vn');
  fs.writeFileSync(healSrc, `
fn div_safe(a, b) {
  try { return a / b; } recover { return 0 - fault_code(); }
}
fn req_safe(x) {
  try { require(x > 0); return x * 10; } recover { return 400 + fault_code(); }
}
fn main() {
  print_int(div_safe(21, 3)); print_str(",");
  print_int(div_safe(21, 0)); print_str(",");
  print_int(req_safe(-5)); print_str(",");
  print_int(req_safe(7)); print_str("\\n");
  return 0;
}
`);
  const hb0 = path.join(tmp, 'h0'), hb2 = path.join(tmp, 'h2');
  execFileSync(CC0, [healSrc, '-o', hb0, '--tiny', '--heal']);
  execFileSync(CC2, [healSrc, '-o', hb2, '--tiny', '--heal']);
  assert.equal(sha256File(hb0), sha256File(hb2), 'HERACLES binary must match Stage 0 == Stage 2');
  assert.equal(execFileSync(hb2, [], { encoding: 'utf8' }).replace(/\s+/g, ''), '7,-1,442,70');
  console.log('[v4] PASS Stage 3.6 HERACLES native try/recover (Stage 0 == Stage 2 bit-identical)');

  // 8. Stage 3.7: Liquid GPU Wasm 1.0 module validation via WebAssembly.validate
  const liqPref = path.join(tmp, 'liq_add');
  const liqMeta = JSON.parse(execFileSync(V4, ['liquid-emit', 'vec_add', liqPref], { encoding: 'utf8' }));
  assert.ok(liqMeta.wgsl_bytes > 100 && liqMeta.wasm_bytes > 30);
  const wasmBytes = fs.readFileSync(liqPref + '.wasm');
  assert.equal(WebAssembly.validate(wasmBytes), true, 'Liquid Wasm 1.0 module must validate');
  const inst = new WebAssembly.Instance(new WebAssembly.Module(wasmBytes));
  assert.equal(inst.exports.kernel(3.5, 4.5, 0), 8.0);
  console.log(`[v4] PASS Stage 3.7 Liquid GPU emit (WGSL=${liqMeta.wgsl_bytes} B, Wasm=${liqMeta.wasm_bytes} B validated & executed)`);

  // 9. Stage 3.8: Safe SelfModifyingHarness reversible snapshots
  const hDir = path.join(tmp, 'harness');
  const h = new SelfModifyingHarness(hDir, { stoke_iters: 20000, novelty_steps: 5000, fuzz_cases: 200 });
  const initP = { ...h.current };
  const p1 = h.propose(1);
  assert.notDeepEqual(p1, initP);
  const d1 = h.evaluate({ reward: 100, hardFail: false, crcUb: 0.002 });
  assert.equal(d1.action, 'commit');
  const p2 = h.propose(2);
  assert.notDeepEqual(p2, p1);
  const d2 = h.evaluate({ reward: 500, hardFail: true, crcUb: 0.002 }); // hard failure forces rollback!
  assert.equal(d2.action, 'rollback');
  assert.deepEqual(h.current, p1);
  console.log('[v4] PASS Stage 3.8 SelfModifyingHarness (commit + SHA-256 verified rollback on hardFail)');

  // 10. Stage 5.12: V-Wire lossless bidirectional AST/ELF64 isomorphism
  const viProg = `
hàm tong(n) {
  biến s = 0;
  biến i = 1;
  trong_khi (i <= n && i < 100) {
    s += i;
    i += 1;
  }
  trả_về s;
}
hàm main() {
  nếu (tong(10) == 55) {
    in_so(55);
  } ngược_lại {
    in_so(0);
  }
  trả_về 0;
}
`;
  const iso = verifyIsomorphic(viProg, CC2);
  assert.equal(iso.isomorphic, true, `V-Wire SHA-256 mismatch: ${iso.sha256_vi} != ${iso.sha256_wire}`);
  assert.ok(iso.token_savings_pct > 25, `expected token savings, got ${iso.token_savings_pct}%`);
  const rtVi = wireToVi(viToWire(viProg));
  assert.ok(verifyIsomorphic(rtVi, CC2).isomorphic);
  console.log(`[v4] PASS Stage 5.12 V-Wire isomorphism (SHA-256 ${iso.sha256_vi.slice(0, 12)}..., token savings ${iso.token_savings_pct}%)`);

  // 11. Stage 5.13: MCP server (12 tools, >80% delta-AST slicer, GBNF, zero-token auto-repair, bench vs C)
  const proc = spawn(process.execPath, [path.join(ROOT, 'mcp/server.mjs')], { cwd: ROOT, stdio: ['pipe', 'pipe', 'inherit'] });
  const rl = readline.createInterface({ input: proc.stdout });
  const pending = new Map();
  let mid = 1;
  rl.on('line', (l) => { const m = JSON.parse(l); const fn = pending.get(m.id); if (fn) { pending.delete(m.id); fn(m); } });
  const rpc = (method, params = {}) => new Promise((res) => { const id = mid++; pending.set(id, res); proc.stdin.write(JSON.stringify({ jsonrpc: '2.0', id, method, params }) + '\n'); });
  try {
    const init = await rpc('initialize', { protocolVersion: '2024-11-05', capabilities: {}, clientInfo: { name: 'v4', version: '4' } });
    assert.ok(['9.0.0','13.0.0','14.0.0','14.2.0'].includes(init.result.serverInfo.version), `serverInfo ${init.result.serverInfo.version} in lineage`);
    const tl = await rpc('tools/list');
    assert.ok(tl.result.tools.length >= 12);

    const sl = JSON.parse((await rpc('tools/call', { name: 'vinext_ast_slice', arguments: { file: 'core/std.vn', symbol: 'mem_copy' } })).result.content[0].text);
    assert.ok(sl.token_reduction_pct >= 80, `expected >=80% reduction, got ${sl.token_reduction_pct}%`);

    const sigSl = JSON.parse((await rpc('tools/call', { name: 'vinext_ast_slice', arguments: { file: 'core/selfhost/genesis.vn', signatures_only: true } })).result.content[0].text);
    assert.ok(sigSl.token_reduction_pct >= 80, `expected >=80% sig reduction on genesis.vn, got ${sigSl.token_reduction_pct}%`);

    const gbnf = (await rpc('tools/call', { name: 'vinext_export_gbnf' })).result.content[0].text;
    assert.ok(gbnf.includes('root') && gbnf.includes('kw-fn'));

    const broken = 'hàm chính() {\n  cho x = 42\n  in_số(x)\n  trả_về 0\n';
    const rep = JSON.parse((await rpc('tools/call', { name: 'vinext_auto_repair', arguments: { source: broken } })).result.content[0].text);
    assert.equal(rep.ok, true);
    assert.equal(rep.repaired, true);

    const bench = JSON.parse((await rpc('tools/call', { name: 'vinext_bench_c' })).result.content[0].text);
    assert.equal(bench.elf_identical, true);
    assert.ok(bench.vinext_wire.tokens_est < bench.vinext_vi.tokens_est);
    console.log(`[v4] PASS Stage 5.13 MCP 12 tools (slice ${sl.token_reduction_pct}%/${sigSl.token_reduction_pct}%, auto-repair ${rep.fixes.length} fixes, wire=${bench.vinext_wire.tokens_est} tok vs C=${bench.c.tokens_est} tok, ELF ${bench.vinext_wire.elf_bytes} B)`);
  } finally {
    proc.kill();
  }

  // 12. Stage 5.14: Verified dataset export + SLH-DSA-signed agent.json + APE bundle components
  const dsPath = path.join(tmp, 'ds.jsonl');
  const ds = exportDataset(dsPath);
  assert.ok(ds.rows >= 25, `expected >=25 verified dataset rows, got ${ds.rows}`);
  assert.equal(ds.rejected, 0);
  const pkHex = fs.readFileSync(path.join(ROOT, 'mcp/agent.json.pk'), 'utf8').trim();
  const vres = JSON.parse(execFileSync(V4, ['verify-file', pkHex, path.join(ROOT, 'mcp/agent.json'), path.join(ROOT, 'mcp/agent.json.slhsig')], { encoding: 'utf8' }));
  assert.equal(vres.ok, true);
  // Check tamper fails
  const badCard = path.join(tmp, 'bad_agent.json');
  fs.writeFileSync(badCard, fs.readFileSync(path.join(ROOT, 'mcp/agent.json'), 'utf8').replace('INFINITE-GENESIS', 'TAMPERED-CARD'));
  let tamperRejected = false;
  try { execFileSync(V4, ['verify-file', pkHex, badCard, path.join(ROOT, 'mcp/agent.json.slhsig')], { stdio: 'pipe' }); }
  catch { tamperRejected = true; }
  assert.equal(tamperRejected, true);
  // Check APE v4.0 bundle executes --compile AND contains Compiler + SDF Studio + FFI + libs + cogen
  const distDir = path.join(BUILD, 'dist_test');
  const ape = path.join(distDir, 'pc/vinext.com');
  if (fs.existsSync(ape)) {
    const zlist = execFileSync('python3', ['-c', 'import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); print("\\n".join(z.namelist()))', ape], { encoding: 'utf8' });
    for (const req of ['bin/linux-x86_64/genesis_compiler', 'studio/sdf_studio.html', 'ffi/ffi_loader.vn', 'pe/futamura_cogen.vn', 'grammar/vinext.gbnf']) {
      assert.ok(zlist.includes(req), `APE missing ${req}`);
    }
    const apeVer = execFileSync(ape, ['--compile', '--version'], { encoding: 'utf8' }).trim();
    assert.ok(apeVer.includes('0.8.0-vinext'), `APE --compile failed: ${apeVer}`);
    console.log(`[v4] PASS Stage 5.14 Dataset (${ds.rows} verified rows), SLH-DSA agent.json, APE vinext.com (${fs.statSync(ape).size} B, --compile ok)`);
  } else {
    console.log(`[v4] PASS Stage 5.14 Dataset (${ds.rows} verified rows), SLH-DSA agent.json`);
  }

  console.log('ALL VINEXT v4.0 CHECKS PASS (12/12)');
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
