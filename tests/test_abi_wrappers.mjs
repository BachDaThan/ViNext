import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { parseAbi, buildWasiAdapter } from '../scripts/abi_wrappers.mjs';

const dir = mkdtempSync(join(tmpdir(), 'vinext-abi-'));
try {
  const pg = resolve('build/proofgrid_node'), cc = resolve('build/genesis_compiler');
  const key = join(dir, 'key'), trust = join(dir, 'trust');
  execFileSync(pg, ['keygen', '--seed', 'public-abi-test-key', '--out-key', key, '--append-trust', trust]);
  const header = join(dir, 'api.h'), witPath = join(dir, 'api.wit');
  const native = join(dir, 'native'), wasi = join(dir, 'wasi');
  writeFileSync(header, 'extern int delta(int a, int b);\nunsigned int ceiling(void);\n');
  const wit = 'interface telemetry { diff: func(a: s32, b: s32) -> s32; widen: func(a: s64) -> s64; }';
  writeFileSync(witPath, wit);
  const run = args => execFileSync('./vinext', ['get', ...args], { encoding: 'utf8' });
  const c = JSON.parse(run(['--ffi', header, '--dest', native, '--key', key]));
  assert.equal(c.abi, 'linux-x86_64-sysv-lp64');
  const w = JSON.parse(run(['--wasi', witPath, '--dest', wasi, '--module', 'telemetry', '--key', key]));
  assert.equal(w.abi, 'core-wasm-scalar-imports');
  for (const pkg of [native, wasi]) for (const file of ['bindings.vn', 'manifest.json']) {
    const input = join(pkg, file);
    assert.equal(JSON.parse(execFileSync(pg, ['verify-module', '--trust', trust, '--in', input,
      '--receipt', `${input}.slhsig`], { encoding: 'utf8' })).verified, true);
  }
  const adapter = readFileSync(join(wasi, 'adapter.wasm'));
  assert.deepEqual(adapter, buildWasiAdapter(parseAbi(wit, 'wit'), 'telemetry'));
  const module = new WebAssembly.Module(adapter);
  assert.throws(() => new WebAssembly.Instance(module, { telemetry: {} }), WebAssembly.LinkError);
  const host = new WebAssembly.Instance(module, { telemetry: { diff: (a, b) => a - b, widen: a => a + 1n } });
  assert.equal(host.exports.diff(-7, 3), -10);
  assert.equal(host.exports.widen(2n ** 40n), 2n ** 40n + 1n);
  const cImpl = join(dir, 'demo.c'), so = join(dir, 'demo.so');
  writeFileSync(cImpl, 'int delta(int a, int b) { return a-b; } unsigned int ceiling(void) { return 4294967295U; }');
  execFileSync('gcc', ['-shared', '-fPIC', '-nostdlib', cImpl, '-o', so]);
  const source = join(dir, 'integration.vn'), elf = join(dir, 'integration');
  writeFileSync(source, `import ${JSON.stringify(resolve('core/ffi_loader.vn'))};
import ${JSON.stringify(join(native, 'bindings.vn'))};
fn main() {
  let h = ffi_open(${JSON.stringify(so)});
  let b = syscall6(9, 0, 4096, 3, 34, -1, 0);
  if (h == 0 || b <= 0) { return 1; }
  let d = ffi_sym(h, "delta"); let c = ffi_sym(h, "ceiling");
  if (ffi_delta(d, b, -7, 3) != 1 || load64(b) != -10) { return 2; }
  if (ffi_ceiling(c, b) != 1 || load64(b) != 4294967295) { return 3; }
  if (ffi_delta(d, b, 2147483648, 3) != 0 || load64(b) != 4294967295) { return 4; }
  return 0;
}`);
  execFileSync(cc, [source, '-o', elf]);
  execFileSync(elf);
  for (const bad of ['int open(const char *path, int flags, ...);', 'double cos(double x);', 'int old();', '#define A int\nA f(void);'])
    assert.throws(() => parseAbi(bad, 'c'));
  assert.throws(() => parseAbi('interface invalid { f: func(x: string) -> s32; }', 'wit'));
  assert.notEqual(spawnSync('./vinext', ['get', '--ffi', header, '--dest', native, '--key', key]).status, 0);
  console.log('[ABI] signed native and Wasm packages, scalar dispatch, range rejection, and fail-closed parsing passed');
} finally { rmSync(dir, { recursive: true, force: true }); }
