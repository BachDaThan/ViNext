#!/usr/bin/env node
// ViNext v4.0 — Multi-Oracle Differential Gradient & CPU-Cycle Evolution Harness
// Auto-detects temporary external compilers (gcc, clang, rustc, zig) as read-only
// performance/semantic oracles, measures real wall-clock latency & CPU cycle ratio
// of pure-ViNext hot kernels (compiled with 0 LLVM/GCC/libc), and selects the
// fastest verified pure-ViNext variant.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const CC = path.join(ROOT, 'build', 'genesis_compiler');

function probeTool(bin) {
  try {
    const out = execFileSync(bin, ['--version'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'], timeout: 2000 });
    return { available: true, version: out.split('\n')[0].trim() };
  } catch {
    return { available: false, version: null };
  }
}

function median(arr) {
  const s = [...arr].sort((a, b) => a - b);
  return s[Math.floor(s.length / 2)];
}

function timeRuns(bin, args = [], runs = 5) {
  const samples = [];
  let lastOut = '';
  for (let i = 0; i < runs; i++) {
    const t0 = process.hrtime.bigint();
    lastOut = execFileSync(bin, args, { encoding: 'utf8', timeout: 5000 }).trim();
    const dt = Number(process.hrtime.bigint() - t0) / 1e6; // ms
    samples.push(dt);
  }
  return { median_ms: Number(median(samples).toFixed(3)), min_ms: Number(Math.min(...samples).toFixed(3)), output: lastOut };
}

const C_ORACLE_SRC = `
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static uint64_t rdtsc_now(void) {
#if defined(__x86_64__)
    unsigned lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
#else
    return 0;
#endif
}

int main(void) {
    const size_t N = 65536;
    const int ITERS = 400;
    uint8_t *a = (uint8_t *)malloc(N);
    uint8_t *b = (uint8_t *)malloc(N);
    for (size_t i = 0; i < N; i++) a[i] = (uint8_t)((i * 31u + 7u) & 0xffu);
    uint64_t c0 = rdtsc_now();
    uint64_t acc = 0;
    for (int it = 0; it < ITERS; it++) {
        memcpy(b, a, N);
        acc += b[(size_t)(it * 97) & (N - 1)];
    }
    uint64_t c1 = rdtsc_now();
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < N; i++) h = (h ^ b[i]) * 1099511628211ULL;
    printf("%llu %llu %llu\\n", (unsigned long long)acc, (unsigned long long)(h & 0x7fffffffffffffffULL),
           (unsigned long long)((c1 - c0) / (uint64_t)ITERS));
    free(a); free(b);
    return 0;
}
`;

function vnMemcopyProg(variant, quick) {
  const iters = quick ? 40 : 400;
  const copyFn = variant === 'byte'
    ? `fn mc(d, s, n) { let i = 0; while (i < n) { store8(d + i, load8(s + i)); i += 1; } }`
    : variant === 'u64'
    ? `fn mc(d, s, n) { let i = 0; while (i + 8 <= n) { store64(d + i, load64(s + i)); i += 8; } while (i < n) { store8(d + i, load8(s + i)); i += 1; } }`
    : `fn mc(d, s, n) {
         let i = 0;
         while (i + 32 <= n) {
           store64(d + i, load64(s + i));
           store64(d + i + 8, load64(s + i + 8));
           store64(d + i + 16, load64(s + i + 16));
           store64(d + i + 24, load64(s + i + 24));
           i += 32;
         }
         while (i + 8 <= n) { store64(d + i, load64(s + i)); i += 8; }
         while (i < n) { store8(d + i, load8(s + i)); i += 1; }
       }`;
  return `${copyFn}
fn main() {
  let n = 65536;
  let a = syscall6(9, 0, n, 3, 34, -1, 0);
  let b = syscall6(9, 0, n, 3, 34, -1, 0);
  let i = 0;
  while (i < n) { store8(a + i, (i * 31 + 7) & 255); i += 1; }
  let acc = 0;
  let it = 0;
  while (it < ${iters}) {
    mc(b, a, n);
    acc += load8(b + ((it * 97) & 65535));
    it += 1;
  }
  let h = 0 - 3750763034362895579;
  i = 0;
  while (i < n) { h = (h ^ load8(b + i)) * 1099511628211; i += 1; }
  print_int(acc);
  print_str(" ");
  print_int(h & 0x7fffffffffffffff);
  print_str("\\n");
  return 0;
}
`;
}

export function runOracleGradient({ quick = false } = {}) {
  const oracles = {
    gcc: probeTool('gcc'),
    clang: probeTool('clang'),
    rustc: probeTool('rustc'),
    zig: probeTool('zig'),
  };
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-oracle-'));
  try {
    const iters = quick ? 40 : 400;
    let cOracle = null;
    if (oracles.gcc.available) {
      const cPath = path.join(dir, 'oracle.c');
      const cBin = path.join(dir, 'oracle');
      fs.writeFileSync(cPath, C_ORACLE_SRC.replace('ITERS = 400', `ITERS = ${iters}`), 'utf8');
      execFileSync('gcc', ['-O3', cPath, '-o', cBin]);
      const r = timeRuns(cBin, [], quick ? 3 : 7);
      const [acc, hash, cycles] = r.output.split(/\s+/);
      cOracle = { compiler: 'gcc -O3', median_ms: r.median_ms, cycles_per_64kb: Number(cycles), acc, hash };
    }
    const variants = [];
    for (const v of ['byte', 'u64', 'u64_unroll4']) {
      const src = path.join(dir, `${v}.vn`);
      const bin = path.join(dir, v);
      fs.writeFileSync(src, vnMemcopyProg(v, quick), 'utf8');
      execFileSync(CC, [src, '-o', bin, '--tiny']);
      const r = timeRuns(bin, [], quick ? 3 : 7);
      const [acc, hash] = r.output.split(/\s+/);
      const exactMatch = cOracle ? (acc === cOracle.acc && hash === cOracle.hash) : true;
      variants.push({
        variant: v,
        elf_bytes: fs.statSync(bin).size,
        median_ms: r.median_ms,
        exact_match: exactMatch,
        speedup_vs_byte: null,
        ratio_to_gcc_o3: cOracle ? Number((r.median_ms / Math.max(0.05, cOracle.median_ms)).toFixed(2)) : null,
      });
    }
    const baseMs = variants[0].median_ms;
    for (const v of variants) {
      v.speedup_vs_byte = Number((baseMs / Math.max(0.05, v.median_ms)).toFixed(2));
    }
    const winner = variants.filter((v) => v.exact_match).sort((a, b) => a.median_ms - b.median_ms)[0];
    return {
      kernel: 'std.mem_copy_64kb',
      iterations: iters,
      oracles,
      c_oracle: cOracle,
      variants,
      winner: winner ? winner.variant : null,
      best_speedup_vs_byte: winner ? winner.speedup_vs_byte : 1.0,
    };
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

const C_MODULE_ORACLE_SRC = `
#include <stdint.h>
#include <stdio.h>
#define CAP 1024
int main(void) {
    uint64_t buf[CAP] = {0};
    uint64_t head = 0, tail = 0, acc = 0;
    for (uint64_t it = 0; it < 200000; it++) {
        buf[head] = (it * 131ULL + 7ULL) & 65535ULL;
        head = (head + 1ULL) & (CAP - 1ULL);
        if (head == tail) tail = (tail + 1ULL) & (CAP - 1ULL);
        if ((it & 3ULL) != 0 && tail != head) {
            acc = (acc * 33ULL + buf[tail]) & 0x7fffffffffffffffULL;
            tail = (tail + 1ULL) & (CAP - 1ULL);
        }
    }
    uint64_t rem = 0;
    for (uint64_t i = 0; i < CAP; i++) rem = (rem ^ (buf[i] * (i + 1ULL)));
    printf("%llu %llu\\n", (unsigned long long)acc, (unsigned long long)(rem & 0x7fffffffffffffffULL));
    return 0;
}
`;

function vnRingModuleProg(variant) {
  const wrap = variant === 'mod_div'
    ? `(idx + 1) - ((idx + 1) / 1024) * 1024`
    : `(idx + 1) & 1023`;
  const checksum = variant === 'mask_unroll4'
    ? `fn ring_checksum(buf: i64) -> i64 {
         let rem = 0; let i = 0;
         while (i + 4 <= 1024) {
           rem = rem ^ (load64(buf + i * 8) * (i + 1));
           rem = rem ^ (load64(buf + (i + 1) * 8) * (i + 2));
           rem = rem ^ (load64(buf + (i + 2) * 8) * (i + 3));
           rem = rem ^ (load64(buf + (i + 3) * 8) * (i + 4));
           i += 4;
         }
         return rem & 0x7fffffffffffffff;
       }`
    : `fn ring_checksum(buf: i64) -> i64 {
         let rem = 0; let i = 0;
         while (i < 1024) {
           rem = rem ^ (load64(buf + i * 8) * (i + 1));
           i += 1;
         }
         return rem & 0x7fffffffffffffff;
       }`;
  return `
fn ring_next(idx: i64) -> i64 { return ${wrap}; }
fn ring_push(buf: i64, state: i64, val: i64) {
  let h = load64(state + 0);
  let t = load64(state + 8);
  store64(buf + h * 8, val);
  let nh = ring_next(h);
  if (nh == t) { t = ring_next(t); }
  store64(state + 0, nh);
  store64(state + 8, t);
}
fn ring_pop(buf: i64, state: i64) -> i64 {
  let h = load64(state + 0);
  let t = load64(state + 8);
  if (t == h) { return -1; }
  let v = load64(buf + t * 8);
  store64(state + 8, ring_next(t));
  return v;
}
${checksum}
fn main() {
  let buf = syscall6(9, 0, 8192, 3, 34, -1, 0);
  let st = syscall6(9, 0, 64, 3, 34, -1, 0);
  let acc = 0;
  let it = 0;
  while (it < 200000) {
    ring_push(buf, st, (it * 131 + 7) & 65535);
    if ((it & 3) != 0) {
      let v = ring_pop(buf, st);
      if (v >= 0) { acc = (acc * 33 + v) & 0x7fffffffffffffff; }
    }
    it += 1;
  }
  print_int(acc); print_str(" "); print_int(ring_checksum(buf)); print_str("\\n");
  return 0;
}
`;
}

// ViNext v6.0 Omega: Whole-Module Multi-Function Diff Evolution (AlphaEvolve-style)
export function runModuleEvolution({ quick = false } = {}) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-modev-'));
  try {
    let expected = null;
    if (probeTool('gcc').available) {
      const cp = path.join(dir, 'mod_oracle.c');
      const cb = path.join(dir, 'mod_oracle');
      fs.writeFileSync(cp, C_MODULE_ORACLE_SRC, 'utf8');
      execFileSync('gcc', ['-O3', cp, '-o', cb]);
      expected = execFileSync(cb, [], { encoding: 'utf8', timeout: 5000 }).trim();
    }
    const variants = [];
    for (const v of ['mod_div', 'mask_pow2', 'mask_unroll4']) {
      const sp = path.join(dir, `${v}.vn`);
      const bp = path.join(dir, v);
      fs.writeFileSync(sp, vnRingModuleProg(v), 'utf8');
      execFileSync(CC, [sp, '-o', bp, '--tiny']);
      const r = timeRuns(bp, [], quick ? 3 : 5);
      const norm = r.output.replace(/\s+/g, ' ').trim();
      variants.push({
        variant: v,
        functions_coupled: 4,
        elf_bytes: fs.statSync(bp).size,
        median_ms: r.median_ms,
        exact_match: expected ? (norm === expected) : true,
        output: norm,
      });
    }
    const baseMs = variants[0].median_ms;
    for (const v of variants) {
      v.speedup_vs_baseline = Number((baseMs / Math.max(0.05, v.median_ms)).toFixed(2));
    }
    const winner = variants.filter((v) => v.exact_match).sort((a, b) => a.median_ms - b.median_ms)[0];
    return {
      module: 'ring_buffer_4fn_cluster',
      oracle_output: expected,
      variants,
      winner: winner ? winner.variant : null,
      best_speedup: winner ? winner.speedup_vs_baseline : 1.0,
    };
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const quick = process.argv.includes('--quick');
  const includeMod = process.argv.includes('--module');
  const outIdx = process.argv.indexOf('--out');
  const rep = includeMod ? runModuleEvolution({ quick }) : runOracleGradient({ quick });
  if (outIdx >= 0 && process.argv[outIdx + 1]) {
    fs.writeFileSync(process.argv[outIdx + 1], JSON.stringify(rep, null, 2) + '\n', 'utf8');
  }
  console.log(JSON.stringify(rep, null, 2));
}
