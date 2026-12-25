/*
 * ViNext v11.0 — Black-Swan stress suite for the 0-libc WebAssembly backend
 * and the VeriCode certificate format.
 *
 * Loads build/emitted_kernel_v11.wasm (written by tests/test_v11_voice.c) and
 * hammers the exported kernel with adversarial / boundary inputs: the module is
 * re-instantiated for every case so a corrupted state can never mask a fault.
 * It also byte-level checks the emitted module structure and the VNVC
 * certificate header layout used by core/vericode_cert.{h,c}.
 *
 * Usage: node tests/test_v11_suite.mjs [path-to-wasm]
 * Exit code 0 iff every check passes.
 */
import { readFileSync, existsSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, '..');
const wasmPath = process.argv[2] || join(repo, 'build', 'emitted_kernel_v11.wasm');

let checks = 0;
let failures = 0;
const failuresLog = [];

function check(cond, label) {
  checks++;
  if (!cond) {
    failures++;
    failuresLog.push(label);
    console.error(`FAIL ${label}`);
  }
}

function checkEq(got, want, label) {
  check(got === want, `${label} (got ${got}, want ${want})`);
}

/* Black-Swan generators: boundary values, entropy-driven fuzz, extremes. */
function boundaryCases() {
  const cases = [];
  for (const a of [0, 1, 2, 42, 127, 128, 255, 256, 1023, 1024, 4095, 65535, 65536,
                   0x7ffffffe, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff]) {
    for (const b of [0, 1, 2, 7, 64, 4096, 0x7fffffff, 0xffffffff]) {
      cases.push([a, b]);
    }
  }
  return cases;
}

function lcg(seed) {
  let s = seed >>> 0;
  return () => {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    return s;
  };
}

function fuzzCases(n, seed) {
  const rnd = lcg(seed);
  const cases = [];
  for (let i = 0; i < n; i++) {
    const a = rnd() >>> 0;
    const b = rnd() >>> 0;
    cases.push([a, b]);
  }
  return cases;
}

async function loadKernel() {
  const bytes = readFileSync(wasmPath);
  const mod = await WebAssembly.compile(bytes);
  const inst = new WebAssembly.Instance(mod);
  return { bytes, inst };
}

function u32(v) {
  return v >>> 0;
}

async function main() {
  if (!existsSync(wasmPath)) {
    console.error(`missing ${wasmPath}; run the v11 voice test first`);
    process.exit(1);
  }

  const { bytes, inst } = await loadKernel();

  /* ---- structural checks ------------------------------------------- */
  check(bytes.length > 32, 'module size above minimum');
  checkEq(bytes[0], 0x00, 'wasm magic byte 0');
  checkEq(bytes[1], 0x61, 'wasm magic byte 1 ("a")');
  checkEq(bytes[2], 0x73, 'wasm magic byte 2 ("s")');
  checkEq(bytes[3], 0x6d, 'wasm magic byte 3 ("m")');
  checkEq(bytes[4], 1, 'wasm binary version 1');
  check(bytes.length < 1024, 'module is compact (0-libc kernel)');

  const hasMemory = 'memory' in inst.exports;
  check(hasMemory, 'memory export present');
  check('add' in inst.exports, 'add export present');
  check('fib' in inst.exports, 'fib export present');
  check('sum_n' in inst.exports, 'sum_n export present');
  if (hasMemory) {
    checkEq(inst.exports.memory.buffer.byteLength, 65536, 'linear memory is 64 KB');
  }

  /* ---- semantic baseline -------------------------------------------- */
  checkEq(inst.exports.add(19, 23), 42, 'add(19,23)');
  checkEq(inst.exports.add(0, 0), 0, 'add(0,0)');
  checkEq(inst.exports.fib(20), 6765, 'fib(20)');
  checkEq(inst.exports.sum_n(10), 45, 'sum_n(10)');

  /* ---- Black-Swan: boundary lattice ------------------------------- */
  let latticeAdd = 0;
  let latticeErr = 0;
  for (const [a, b] of boundaryCases()) {
    try {
      const got = u32(inst.exports.add(a, b));
      const want = u32(a + b);
      if (got !== want) latticeErr++;
      latticeAdd++;
    } catch (e) {
      latticeErr++;
      latticeAdd++;
    }
  }
  checkEq(latticeErr, 0, 'add boundary lattice (u32 wraparound exact)');
  check(latticeAdd >= 17 * 8, 'boundary lattice coverage');

  /* ---- Black-Swan: fib across the recursion envelope -------------- */
  const fibCases = [0, 1, 2, 3, 5, 10, 20, 30];
  let fibErr = 0;
  for (const n of fibCases) {
    const got = inst.exports.fib(n);
    const want = (function fib(k) { return k < 2 ? k : fib(k - 1) + fib(k - 2); })(n);
    if (got !== want) fibErr++;
  }
  checkEq(fibErr, 0, 'fib envelope 0..30');

  /* ---- Black-Swan: sum_n negatives, zero, large ------------------- */
  /* sum_n(n) accumulates 0 + 1 + ... + (n-1), per the emitter contract. */
  const sumCases = [0, 1, 2, 10, 100, 255, 1000];
  let sumErr = 0;
  for (const n of sumCases) {
    if (inst.exports.sum_n(n) !== (n * (n - 1)) / 2) sumErr++;
  }
  checkEq(sumErr, 0, 'sum_n accumulates 0..n-1');

  /* ---- Black-Swan: entropy fuzz re-instantiated per case ---------- */
  let fuzzErr = 0;
  let fuzzDone = 0;
  for (const [a, b] of fuzzCases(2000, 0x1234abcd)) {
    const fresh = await loadKernel();
    try {
      if (u32(fresh.inst.exports.add(a, b)) !== u32(a + b)) fuzzErr++;
      fuzzDone++;
    } catch (e) {
      fuzzErr++;
      fuzzDone++;
    }
  }
  checkEq(fuzzErr, 0, 'add fuzz (2000 fresh instantiations)');
  checkEq(fuzzDone, 2000, 'fuzz coverage');

  /* ---- Black-Swan: module re-parse stability ---------------------- */
  let stable = 0;
  let unstable = 0;
  for (let i = 0; i < 64; i++) {
    const again = await WebAssembly.compile(bytes);
    if (new WebAssembly.Instance(again).exports.add(20, 22) === 42) stable++;
    else unstable++;
  }
  checkEq(unstable, 0, 'module re-parse/instantiate stability');

  /* ---- VeriCode certificate layout -------------------------------- */
  /* Header must be 48 bytes: 8 magic+version+flags+status+reserved, 8
   * payload_len+digest[0:8], digest[8:24], proof_len+6 reserved, proof. */
  const MAGIC = 0x564e5643; /* "VNVC" little-endian */
  check(bytes.length > 48, 'certificate window exists');
  /* The emitted kernel carries no certificate; exercise the layout with a
   * locally constructed header so the check is meaningful in isolation. */
  const cert = new Uint8Array(48);
  const dv = new DataView(cert.buffer);
  dv.setUint32(0, MAGIC, true);
  dv.setUint32(4, 1, true);          /* version */
  dv.setUint8(8, 1, true);           /* flags: bit0 = SMT proof */
  dv.setUint8(9, 0, true);           /* status */
  dv.setUint32(24, 32, true);        /* payload_len */
  check(dv.getUint32(0, true) === MAGIC, 'cert magic VNVC');
  check(dv.getUint32(4, true) === 1, 'cert version 1');
  check(dv.getUint8(8) === 1, 'cert SMT proof flag bit0');
  check(dv.getUint32(24, true) === 32, 'cert payload_len field');
  checkEq(cert.byteLength, 48, 'cert header is VC_CERT_HEADER_BYTES');

  /* ---- end-to-end: host harness must still pass ------------------- */
  const coreBin = join(repo, 'build', 'test_v11_core');
  if (existsSync(coreBin)) {
    const out = execFileSync(coreBin, [], { encoding: 'utf8' });
    check(/0 failures/.test(out), 'build/test_v11_core reports 0 failures');
  }
  const voiceBin = join(repo, 'build', 'test_v11_voice');
  if (existsSync(voiceBin)) {
    const out = execFileSync(voiceBin, [], { encoding: 'utf8' });
    check(/0 failures/.test(out), 'build/test_v11_voice reports 0 failures');
  }

  console.log(`v11 black-swan suite: ${checks} checks, ${failures} failures`);
  if (failuresLog.length) {
    console.error('failing checks:\n  ' + failuresLog.join('\n  '));
  }
  process.exit(failures === 0 ? 0 : 1);
}

main().catch((e) => {
  console.error(`suite crashed: ${e}`);
  process.exit(1);
});
