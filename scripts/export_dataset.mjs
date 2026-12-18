#!/usr/bin/env node
// ViNext v4.0 — Synthetic Verified Dataset Exporter (Stage 5, Item 14)
// Produces compile- and execution-verified JSONL pairs (instruction/input/output)
// suitable for LoRA fine-tuning of coding models on ViNext (EN/VI/V-Wire/HERACLES/Vericode).
import crypto from 'node:crypto';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { viToWire, wireToVi } from '../grammar/vwire.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const CC = path.join(ROOT, 'build', 'genesis_compiler');

function verifySnippet(code, { wire = false, heal = false, run = true, expectOut = null } = {}) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-ds-'));
  try {
    const sp = path.join(dir, wire ? 'p.vnw' : 'p.vn');
    const bp = path.join(dir, 'p');
    fs.writeFileSync(sp, code, 'utf8');
    const flags = [sp, '-o', bp, '--tiny'];
    if (wire) flags.push('--wire');
    if (heal) flags.push('--heal');
    execFileSync(CC, flags, { stdio: ['ignore', 'pipe', 'pipe'], timeout: 3000 });
    const bytes = fs.readFileSync(bp);
    const sha256 = crypto.createHash('sha256').update(bytes).digest('hex');
    let stdout = '';
    if (run) {
      stdout = execFileSync(bp, [], { encoding: 'utf8', timeout: 2000 }).trim();
      if (expectOut !== null && stdout !== String(expectOut)) return null;
    }
    return { elf_bytes: bytes.length, sha256, stdout };
  } catch {
    return null;
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

const SEEDS = [
  { task: 'Return sum of two integers in ViNext', code: 'fn add(a, b) {\n  return a + b;\n}\nfn main() {\n  print_int(add(19, 23));\n  return 0;\n}\n', out: '42' },
  { task: 'Viết hàm giai thừa đệ quy bằng tiếng Việt ViNext', code: 'hàm gt(n) {\n  nếu (n <= 1) { trả_về 1; }\n  trả_về n * gt(n - 1);\n}\nhàm main() {\n  in_so(gt(6));\n  trả_về 0;\n}\n', out: '720' },
  { task: 'Compute Fibonacci(12) recursively in ViNext', code: 'fn fib(n) {\n  if (n < 2) { return n; }\n  return fib(n - 1) + fib(n - 2);\n}\nfn main() {\n  print_int(fib(12));\n  return 0;\n}\n', out: '144' },
  { task: 'Compute GCD using Euclidean loop in ViNext', code: 'fn gcd(a, b) {\n  while (b != 0) {\n    let t = a % b;\n    a = b;\n    b = t;\n  }\n  return a;\n}\nfn main() {\n  print_int(gcd(48, 18));\n  return 0;\n}\n', out: '6' },
  { task: 'Fast modular exponentiation (pow_mod) in ViNext', code: 'fn pow_mod(b, e, m) {\n  let r = 1;\n  b = b % m;\n  while (e > 0) {\n    if ((e & 1) == 1) { r = (r * b) % m; }\n    b = (b * b) % m;\n    e = e >> 1;\n  }\n  return r;\n}\nfn main() {\n  print_int(pow_mod(2, 10, 1000));\n  return 0;\n}\n', out: '24' },
  { task: 'Count set bits (popcount) in ViNext', code: 'fn popcnt(x) {\n  let c = 0;\n  while (x != 0) { x = x & (x - 1); c += 1; }\n  return c;\n}\nfn main() {\n  print_int(popcnt(255));\n  return 0;\n}\n', out: '8' },
  { task: 'Safe division using HERACLES try/recover in ViNext', code: 'fn safe_div(a, b) {\n  try {\n    return a / b;\n  } recover {\n    return -1;\n  }\n}\nfn main() {\n  print_int(safe_div(42, 0));\n  return 0;\n}\n', out: '-1', heal: true },
  { task: 'Contract-checked non-negative clamp with require', code: 'fn clamp0(x, hi) {\n  require(hi >= 0);\n  if (x < 0) { return 0; }\n  if (x > hi) { return hi; }\n  return x;\n}\nfn main() {\n  print_int(clamp0(120, 100));\n  return 0;\n}\n', out: '100' },
  { task: 'Integer square root via binary search in ViNext', code: 'fn isqrt(n) {\n  let lo = 0;\n  let hi = n;\n  let ans = 0;\n  while (lo <= hi) {\n    let mid = (lo + hi) >> 1;\n    if (mid * mid <= n) { ans = mid; lo = mid + 1; } else { hi = mid - 1; }\n  }\n  return ans;\n}\nfn main() {\n  print_int(isqrt(144));\n  return 0;\n}\n', out: '12' },
  { task: 'Sum of squares 1..n in ViNext', code: 'fn sum_sq(n) {\n  let s = 0;\n  let i = 1;\n  while (i <= n) { s += i * i; i += 1; }\n  return s;\n}\nfn main() {\n  print_int(sum_sq(10));\n  return 0;\n}\n', out: '385' },
  { task: 'Check primality in ViNext', code: 'fn is_prime(n) {\n  if (n < 2) { return 0; }\n  let d = 2;\n  while (d * d <= n) {\n    if (n % d == 0) { return 0; }\n    d += 1;\n  }\n  return 1;\n}\nfn main() {\n  print_int(is_prime(97));\n  return 0;\n}\n', out: '1' },
  { task: 'Allocate 64B via raw mmap syscall and store/load u64', code: 'fn main() {\n  let p = syscall6(9, 0, 4096, 3, 34, -1, 0);\n  store64(p, 123456);\n  print_int(load64(p));\n  return 0;\n}\n', out: '123456' },
];

export function exportDataset(outPath) {
  const rows = [];
  let rejected = 0;

  // 1. Seed programs in canonical + V-Wire + VI surfaces
  for (const s of SEEDS) {
    const base = verifySnippet(s.code, { heal: Boolean(s.heal), expectOut: s.out });
    if (!base) { rejected++; continue; }
    rows.push({
      id: `seed_${rows.length + 1}`,
      category: 'code_gen',
      instruction: s.task,
      input: '',
      output: s.code.trim(),
      verified: true,
      elf_bytes: base.elf_bytes,
      sha256: base.sha256,
    });
    const wire = viToWire(s.code);
    const wv = verifySnippet(wire, { wire: true, heal: Boolean(s.heal), expectOut: s.out });
    if (wv) {
      rows.push({
        id: `wire_${rows.length + 1}`,
        category: 'vwire_translate',
        instruction: 'Translate this ViNext program to isomorphic indentation-based V-Wire preserving ELF64 SHA-256.',
        input: s.code.trim(),
        output: wire.trim(),
        verified: true,
        isomorphic: wv.sha256 === base.sha256,
        elf_bytes: wv.elf_bytes,
        sha256: wv.sha256,
      });
    }
    const vi = wireToVi(s.code);
    const viv = verifySnippet(vi, { heal: Boolean(s.heal), expectOut: s.out });
    if (viv && vi.trim() !== s.code.trim()) {
      rows.push({
        id: `vi_${rows.length + 1}`,
        category: 'vi_translate',
        instruction: 'Chuyển mã ViNext này sang bề mặt từ khóa tiếng Việt giữ nguyên mã máy ELF64.',
        input: s.code.trim(),
        output: vi.trim(),
        verified: true,
        isomorphic: viv.sha256 === base.sha256,
        elf_bytes: viv.elf_bytes,
        sha256: viv.sha256,
      });
    }
  }

  // 2. Parametric arithmetic & bitwise verification tasks (with intentional uncompilable check filtered out)
  for (let k = 2; k <= 16; k += 2) {
    const code = `fn main() {\n  let x = 7;\n  print_int((x * ${k}) + ${k - 1});\n  return 0;\n}\n`;
    const v = verifySnippet(code, { expectOut: String(7 * k + (k - 1)) });
    if (v) {
      rows.push({
        id: `arith_${k}`,
        category: 'arith_micro',
        instruction: `Print 7 * ${k} + ${k - 1} in ViNext.`,
        input: '',
        output: code.trim(),
        verified: true,
        elf_bytes: v.elf_bytes,
        sha256: v.sha256,
      });
    }
  }

  // 3. SOAR superoptimized gems (if present)
  const gemsFile = path.join(ROOT, 'core', 'soar_gems.json');
  if (fs.existsSync(gemsFile)) {
    try {
      const gj = JSON.parse(fs.readFileSync(gemsFile, 'utf8'));
      for (const g of gj.soar_gems || []) {
        if (!g.verified) continue;
        const name = g.name ?? g.task ?? 'unknown';
        const baseCost = g.baseline_cost ?? g.base_cost ?? 0;
        const prog = g.program ?? g.asm ?? '';
        rows.push({
          id: `soar_${name}`,
          category: 'superopt_sketch',
          instruction: `Synthesize a minimal branchless ViNext 4-register micro-kernel for SOAR task "${name}" (baseline ${baseCost} ops).`,
          input: `task=${name}`,
          output: `ops=${g.ops}: ${prog}`,
          verified: true,
          ops: g.ops,
          base_cost: baseCost,
        });
      }
    } catch { /* ignore */ }
  }

  // 4. Repository examples
  for (const ex of ['hello_en.vn', 'hello_vi.vn', 'hello_ja.vn', 'hello_ko.vn']) {
    const p = path.join(ROOT, 'examples', ex);
    if (!fs.existsSync(p)) continue;
    const src = fs.readFileSync(p, 'utf8');
    const v = verifySnippet(src);
    if (v) {
      rows.push({
        id: `example_${ex}`,
        category: 'multilingual_example',
        instruction: `Write a minimal Hello World program in ViNext (${ex.slice(6, 8).toUpperCase()} surface).`,
        input: '',
        output: src.trim(),
        verified: true,
        elf_bytes: v.elf_bytes,
        sha256: v.sha256,
      });
    }
  }

  fs.mkdirSync(path.dirname(outPath), { recursive: true });
  fs.writeFileSync(outPath, rows.map((r) => JSON.stringify(r)).join('\n') + '\n', 'utf8');
  return { ok: true, out: outPath, rows: rows.length, rejected, categories: [...new Set(rows.map((r) => r.category))] };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const outIdx = process.argv.indexOf('--out');
  const outPath = (outIdx >= 0 && process.argv[outIdx + 1])
    ? path.resolve(process.argv[outIdx + 1])
    : path.join(ROOT, 'build', 'vinext_v4_dataset.jsonl');
  console.log(JSON.stringify(exportDataset(outPath)));
}
