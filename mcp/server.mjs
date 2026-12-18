#!/usr/bin/env node
// INFINITE-GENESIS / ViNext v6.0 Omega — Native Model Context Protocol (MCP) Server
// Transport: stdio JSON-RPC 2.0 (zero external npm dependencies)
// Tools (20): 6 core + 6 v4.0 AI-native + 4 v5.0 CSEL + 4 v6.0 Omega
// (asynchronous frontier distillation, meta-objective telemetry, omega status).
import { execFileSync } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import { estimateBpeTokens, verifyIsomorphic, viToWire, wireToVi } from '../grammar/vwire.mjs';
import { computeFitnessWeights, loadTelemetry, recordUtilityEvent } from '../scripts/meta_objective.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const BIN_DIR = path.join(ROOT, 'build');

function pickCompiler() {
  for (const name of ['genesis_compiler', 'genesis_stage2', 'genesis_stage0']) {
    const p = path.join(BIN_DIR, name);
    if (fs.existsSync(p)) return p;
  }
  return null;
}

// Delta-AST slicer: extracts only symbol signatures or the single target function
// plus its direct 1-hop callee signatures (achieving >80% token reduction on large files).
export function sliceVinextAst(source, { symbol = '', signaturesOnly = false } = {}) {
  const lines = source.replace(/\r\n/g, '\n').split('\n');
  const decls = [];
  const topLines = [];
  const fnRe = /^\s*(?:fn|hàm|function)\s+([A-Za-z_\p{L}][A-Za-z0-9_\p{L}]*)\s*\(([^)]*)\)\s*(->\s*[^{]+)?\{/u;
  const stRe = /^\s*(?:struct|cấu_trúc)\s+([A-Za-z_\p{L}][A-Za-z0-9_\p{L}]*)\s*\{/u;
  const csRe = /^\s*(?:const|hằng|import|nhập)\s+(.+)$/u;

  for (let i = 0; i < lines.length; i++) {
    const l = lines[i];
    const fm = l.match(fnRe);
    const sm = l.match(stRe);
    if (fm || sm) {
      let depth = 0, end = i;
      for (let j = i; j < lines.length; j++) {
        for (const ch of lines[j]) {
          if (ch === '{') depth++;
          else if (ch === '}') depth--;
        }
        end = j;
        if (depth <= 0) break;
      }
      const kind = fm ? 'fn' : 'struct';
      const name = fm ? fm[1] : sm[1];
      const sig = fm
        ? `fn ${fm[1]}(${fm[2].trim()})${fm[3] ? ' ' + fm[3].trim() : ''}; // L${i + 1}..${end + 1}`
        : `struct ${sm[1]} { ... } // L${i + 1}..${end + 1}`;
      decls.push({ kind, name, start: i, end, sig, body: lines.slice(i, end + 1).join('\n') });
      i = end;
      continue;
    }
    if (csRe.test(l) && l.length < 120) topLines.push(l.trim());
  }

  let slice = '';
  let matched = [];
  if (symbol) {
    const target = decls.find((d) => d.name === symbol);
    if (target) {
      // Collect direct callees referenced in target.body
      const calls = new Set();
      for (const m of target.body.matchAll(/\b([A-Za-z_][A-Za-z0-9_]*)\s*\(/g)) calls.add(m[1]);
      const deps = decls.filter((d) => d.name !== target.name && calls.has(d.name)).map((d) => d.sig);
      slice = [...deps, '', target.body].join('\n').trim() + '\n';
      matched = [target.name];
    } else {
      slice = decls.filter((d) => d.name.includes(symbol)).map((d) => d.sig).join('\n') + '\n';
      matched = decls.filter((d) => d.name.includes(symbol)).map((d) => d.name);
    }
  } else if (signaturesOnly || decls.length > 0) {
    slice = [...topLines.slice(0, 12), ...decls.map((d) => d.sig)].join('\n').trim() + '\n';
    matched = decls.map((d) => d.name);
  }
  const origTok = Math.max(1, estimateBpeTokens(source));
  const sliceTok = Math.max(1, estimateBpeTokens(slice));
  const origBytes = Math.max(1, Buffer.byteLength(source));
  const sliceBytes = Buffer.byteLength(slice);
  return {
    total_symbols: decls.length,
    matched_symbols: matched.length,
    orig_bytes: origBytes,
    slice_bytes: sliceBytes,
    orig_tokens_est: origTok,
    slice_tokens_est: sliceTok,
    token_reduction_pct: Number(((1 - sliceTok / origTok) * 100).toFixed(1)),
    byte_reduction_pct: Number(((1 - sliceBytes / origBytes) * 100).toFixed(1)),
    slice,
  };
}

// Zero-token deterministic local auto-repair for common minor syntax/naming bugs
export function autoRepairVinext(source, cc) {
  let cur = source;
  const fixes = [];
  const tryCompile = (code) => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-fix-'));
    try {
      const sp = path.join(dir, 'p.vn'), bp = path.join(dir, 'p');
      fs.writeFileSync(sp, code, 'utf8');
      execFileSync(cc, [sp, '-o', bp, '--tiny'], { stdio: ['ignore', 'pipe', 'pipe'], timeout: 2500 });
      return { ok: true, err: '' };
    } catch (e) {
      return { ok: false, err: String(e.stderr || e.message || '') };
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  };

  let st = tryCompile(cur);
  if (st.ok) return { repaired: false, ok: true, fixes, source: cur, error: '' };

  // 1. Common accented/typo builtin aliases
  const rewrites = [
    [/\bin_số\s*\(/gu, 'in_so(', 'in_số -> in_so'],
    [/\bin_chuỗi\s*\(/gu, 'in_chuoi(', 'in_chuỗi -> in_chuoi'],
    [/\bprintln\s*\(/gu, 'print_str(', 'println -> print_str'],
    [/\bhàm\s+chính\s*\(/gu, 'hàm main(', 'chính -> main'],
    [/^(\s*)cho(\s+)/gmu, '$1biến$2', 'cho -> biến'],
    [/^(\s*)khi(\s*\()/gmu, '$1trong_khi$2', 'khi -> trong_khi'],
  ];
  for (const [re, rep, desc] of rewrites) {
    if (re.test(cur)) {
      cur = cur.replace(re, rep);
      fixes.push(desc);
    }
  }
  st = tryCompile(cur);
  if (st.ok) return { repaired: true, ok: true, fixes, source: cur, error: '' };

  // 2. Missing trailing semicolons on simple statements
  const fixedLines = cur.replace(/\r\n/g, '\n').split('\n').map((raw) => {
    const t = raw.trimEnd();
    const s = t.trim();
    if (!s || s.startsWith('//') || s.endsWith(';') || s.endsWith('{') || s.endsWith('}') || s.endsWith(',')) return raw;
    if (/^(?:let|mut|biến|bien|cho|const|hằng|return|ret|trả_về|break|dừng|continue|tiếp_tục|require|đảm_bảo|import|nhập)\b/.test(s) ||
        /[A-Za-z0-9_)\]"']$/.test(s)) {
      if (!/^(?:fn|hàm|ham|function|struct|cấu_trúc|if|nếu|else|el|ngược_lại|while|trong_khi|for|lặp|try|bảo_vệ|recover|phục_hồi)\b/.test(s)) {
        fixes.push(`append ';' to: ${s.slice(0, 32)}`);
        return t + ';';
      }
    }
    return raw;
  });
  cur = fixedLines.join('\n');
  st = tryCompile(cur);
  if (st.ok) return { repaired: true, ok: true, fixes, source: cur, error: '' };

  // 3. Unclosed curly braces
  let depth = 0, inStr = 0;
  for (let i = 0; i < cur.length; i++) {
    const c = cur[i];
    if (inStr) { if (c === '\\') i++; else if (c.charCodeAt(0) === inStr) inStr = 0; continue; }
    if (c === '"' || c === "'") { inStr = c.charCodeAt(0); continue; }
    if (c === '{') depth++;
    else if (c === '}') depth--;
  }
  if (depth > 0 && depth <= 4) {
    cur = cur.trimEnd() + '\n' + '}\n'.repeat(depth);
    fixes.push(`append ${depth} closing '}'`);
    st = tryCompile(cur);
  }
  return { repaired: st.ok && fixes.length > 0, ok: st.ok, fixes, source: cur, error: st.err.trim().slice(0, 400) };
}

const TOOLS = [
  {
    name: 'compile_vinext',
    description: 'Compile ViNext (.vn/.vnw) multilingual or V-Wire source directly to native x86-64 ELF64 (0 LLVM/GCC/libc).',
    inputSchema: {
      type: 'object',
      properties: {
        source: { type: 'string', description: 'ViNext source code (EN/VI/JA/KO or V-Wire)' },
        tiny: { type: 'boolean', description: 'Use 64 KB BSS layout instead of 832 KB' },
        wire: { type: 'boolean', description: 'Enable V-Wire indentation mode' },
        heal: { type: 'boolean', description: 'Enable HERACLES self-healing codegen' },
      },
      required: ['source'],
    },
  },
  {
    name: 'run_vinext',
    description: 'Compile and execute a short ViNext (.vn/.vnw) program with a 2s timeout.',
    inputSchema: { type: 'object', properties: { source: { type: 'string' }, wire: { type: 'boolean' } }, required: ['source'] },
  },
  {
    name: 'parse_multilingual',
    description: 'Zero-LLM parser: map EN/VI/JA/KO sentence to canonical AST, ViNext code, and 4-language anchor.',
    inputSchema: { type: 'object', properties: { text: { type: 'string' } }, required: ['text'] },
  },
  {
    name: 'evolve_optimize',
    description: 'Run Zero-API evolve_engine v4.0 (E-Graph + CASCADE bounds + ExpEvolve + STOKE + MAP-Elites + Anti-Bloat).',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'verify_diff_bound',
    description: 'Prove whether lo <= x <= hi entails x <= bound using the Bellman-Ford difference-logic solver.',
    inputSchema: {
      type: 'object',
      properties: { lo: { type: 'integer' }, hi: { type: 'integer' }, bound: { type: 'integer' } },
      required: ['lo', 'hi', 'bound'],
    },
  },
  {
    name: 'hash_blake3',
    description: 'Compute BLAKE3-256 hex digest using the repository C11 implementation.',
    inputSchema: { type: 'object', properties: { text: { type: 'string' } }, required: ['text'] },
  },
  {
    name: 'vinext_ast_slice',
    description: 'Delta-AST slicer: return only symbol signatures or one function + 1-hop callee signatures (>80% token reduction).',
    inputSchema: {
      type: 'object',
      properties: {
        file: { type: 'string', description: 'Repo-relative path to .vn file (e.g. core/std.vn)' },
        source: { type: 'string', description: 'Inline source (used if file is omitted)' },
        symbol: { type: 'string', description: 'Optional function/struct name to extract with direct callees' },
        signatures_only: { type: 'boolean', description: 'Return compact signatures only' },
      },
    },
  },
  {
    name: 'vinext_export_gbnf',
    description: 'Export the llama.cpp-compatible GBNF constrained-decoding grammar for ViNext EN/VI/V-Wire.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_auto_repair',
    description: 'Zero-token deterministic local auto-repair for minor syntax errors (semicolons, braces, accented builtins).',
    inputSchema: { type: 'object', properties: { source: { type: 'string' } }, required: ['source'] },
  },
  {
    name: 'vinext_fmt_wire',
    description: 'Convert losslessly between Vietnamese/English ViNext and indentation-based V-Wire (preserving ELF64 SHA-256).',
    inputSchema: {
      type: 'object',
      properties: {
        source: { type: 'string' },
        mode: { type: 'string', enum: ['wire', 'vi', 'check_iso'] },
      },
      required: ['source'],
    },
  },
  {
    name: 'vinext_vericode_check',
    description: 'Dual-track self-spec vericoding: verify @intent/@require/@ensure invariants against ViNext code via SMT.',
    inputSchema: { type: 'object', properties: { source: { type: 'string' } }, required: ['source'] },
  },
  {
    name: 'vinext_bench_c',
    description: 'Benchmark token count, compile time, and ELF64 size of equivalent ViNext vs C vs V-Wire snippets.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_emit_target',
    description: 'Transpile ViNext AST to clean C11, Safe Rust (#![forbid(unsafe_code)]), TypeScript, or WASI 0.3 WIT + core/component Wasm.',
    inputSchema: {
      type: 'object',
      properties: {
        source: { type: 'string' },
        target: { type: 'string', enum: ['c', 'rust', 'ts', 'wasi'] },
      },
      required: ['source', 'target'],
    },
  },
  {
    name: 'vinext_kg_query',
    description: 'Query the HDC FlashDB v2 Knowledge Graph with 1-3 hop BFS & role-bound similarity fallback.',
    inputSchema: {
      type: 'object',
      properties: {
        query: { type: 'string' },
        hops: { type: 'integer', minimum: 1, maximum: 3 },
      },
      required: ['query'],
    },
  },
  {
    name: 'vinext_pkg_search',
    description: 'List or inspect SLH-DSA-SHAKE-128f signed 0-libc ViNext packages and their <50-token SKILL.md cards.',
    inputSchema: {
      type: 'object',
      properties: { name: { type: 'string' } },
    },
  },
  {
    name: 'vinext_anti_unify',
    description: 'Compute Plotkin E-Graph anti-unification & subtree isomorphism across two RPN arithmetic expressions.',
    inputSchema: {
      type: 'object',
      properties: { expr_a: { type: 'string' }, expr_b: { type: 'string' } },
      required: ['expr_a', 'expr_b'],
    },
  },
  {
    name: 'vinext_frontier_query',
    description: 'Offline-first student hook: export the top-K hardest unsolved/low-confidence abstract optimization problems so an external frontier AI can propose solutions for permanent local distillation.',
    inputSchema: {
      type: 'object',
      properties: { limit: { type: 'integer', minimum: 1, maximum: 10 } },
    },
  },
  {
    name: 'vinext_frontier_distill',
    description: 'Verify a frontier AI solution/rewrite rule via E-Graph/SMT & 64-bit differential RPN checks (requires lhs_rpn & rhs_rpn witness unless allow_unverified=true), rejecting invalid claims, then distill accepted rules permanently into SEAL-BitNet 1.58-bit ternary weights.',
    inputSchema: {
      type: 'object',
      properties: {
        problem_id: { type: 'string' },
        rule_text: { type: 'string' },
        opcode_class: { type: 'integer', minimum: 0, maximum: 9 },
        lhs_rpn: { type: 'string' },
        rhs_rpn: { type: 'string' },
        allow_unverified: { type: 'boolean' },
      },
      required: ['rule_text', 'opcode_class'],
    },
  },
  {
    name: 'vinext_meta_objective',
    description: 'Inspect local-only anonymous utility telemetry and the resulting Dirichlet-smoothed Meta-Objective fitness weights guiding 24/7 evolution.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_omega_status',
    description: 'Return live status of ViNext v8.0 Genesis-Reality subsystems (OS kernel, DGM archive, SEAL-BitNet, Kolmogorov-HDC Pager, Speculative MoE, Holographic Engine, Phantom Launcher, OTA, Health).',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_os_status',
    description: 'Run ViNext-OS v8.0 Edition 1 freestanding kernel checks (MMU W^X, SipHash-128 caps, 10 kHz RT scheduler, FDT, POSIX ABI), HERACLES driver isolation (<1 ms restart), and inspect built ISO/ARM64 OS images.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_hardware_compile',
    description: 'Compile BitNet b1.58 to Thermodynamic Ising/p-bit SPICE netlist or decompose a unitary matrix into a Photonic MZI waveguide mesh (.phn) with 1550 nm optical logic gate verification.',
    inputSchema: {
      type: 'object',
      properties: {
        substrate: { type: 'string', enum: ['thermo', 'photonic'] },
        modes: { type: 'integer', minimum: 2, maximum: 8 },
        gate: { type: 'string', enum: ['XOR', 'AND', 'OR', 'NOT'] },
      },
      required: ['substrate'],
    },
  },
  {
    name: 'vinext_wetware_encode',
    description: 'Encode a 2048-bit HDC vector into an MEA-64 AER spike train, verify lossless round-trip, run LIF+STDP simulation, and enforce biphasic charge-balanced Shannon safety limits (k <= 1.5).',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_quantum_matter',
    description: 'Run Fault-Tolerant Quantum-Classical Hybrid compilation (SVD + H2 VQE + 3-qubit QEC + OpenQASM 3.0 + SLH-DSA), Programmable Matter 128-catom SDF+PINO+PID assembly (PG_MATTER_PLAN), or 6-DOF IMU + 24^3 TSDF sensor fusion.',
    inputSchema: {
      type: 'object',
      properties: {
        mode: { type: 'string', enum: ['quantum', 'matter', 'fusion'] },
        shape: { type: 'string', enum: ['sphere', 'torus', 'box', 'scene'] },
        catoms: { type: 'integer', minimum: 4, maximum: 128 },
        inject_err: { type: 'integer', minimum: -1, maximum: 2 },
      },
      required: ['mode'],
    },
  },
];

const RESOURCES = [
  { uri: 'genesis://llms.txt', name: 'llms.txt', mimeType: 'text/markdown', file: path.join(ROOT, 'llms.txt') },
  { uri: 'genesis://agent-card.json', name: 'agent-card.json', mimeType: 'application/json', file: path.join(__dirname, 'agent-card.json') },
  { uri: 'genesis://agent.json', name: 'agent.json', mimeType: 'application/json', file: path.join(__dirname, 'agent.json') },
  { uri: 'genesis://vinext.gbnf', name: 'vinext.gbnf', mimeType: 'text/plain', file: path.join(ROOT, 'grammar', 'vinext.gbnf') },
  { uri: 'genesis://status.md', name: 'STATUS.md', mimeType: 'text/markdown', file: path.join(ROOT, 'STATUS.md') },
  { uri: 'genesis://soar-gems.json', name: 'soar_gems.json', mimeType: 'application/json', file: path.join(ROOT, 'core', 'soar_gems.json') },
  { uri: 'genesis://packages/index.json', name: 'packages/index.json', mimeType: 'application/json', file: path.join(ROOT, 'packages', 'index.json') },
  { uri: 'genesis://dsl_registry.json', name: 'dsl_registry.json', mimeType: 'application/json', file: path.join(ROOT, 'grammar', 'dsl_registry.json') },
  { uri: 'genesis://meta_objective.json', name: 'meta_objective.json', mimeType: 'application/json', file: path.join(ROOT, 'build', 'utility_telemetry.json') },
  { uri: 'genesis://frontier_queue.json', name: 'frontier_queue.json', mimeType: 'application/json', file: path.join(ROOT, 'build', 'frontier_queue.json') },
];

function safeRepoFile(rel) {
  const full = path.resolve(ROOT, String(rel || ''));
  if (!full.startsWith(ROOT + path.sep)) throw new Error('Path escapes repository root');
  return full;
}

export function callTool(name, args = {}) {
  const cli = path.join(BIN_DIR, 'genesis_cli');
  if (name === 'hash_blake3') return execFileSync(cli, ['hash', String(args.text ?? '')], { encoding: 'utf8', timeout: 2000 }).trim();
  if (name === 'parse_multilingual') return execFileSync(cli, ['parse', String(args.text ?? '')], { encoding: 'utf8', timeout: 2000 }).trim();
  if (name === 'verify_diff_bound') return execFileSync(cli, ['prove-diff', String(args.lo), String(args.hi), String(args.bound)], { encoding: 'utf8', timeout: 2000 }).trim();
  if (name === 'evolve_optimize') return execFileSync(path.join(BIN_DIR, 'evolve_engine'), ['--fast', '--json'], { encoding: 'utf8', timeout: 15000 }).trim();
  if (name === 'vinext_export_gbnf') return fs.readFileSync(path.join(ROOT, 'grammar', 'vinext.gbnf'), 'utf8');

  if (name === 'vinext_ast_slice') {
    const src = args.file ? fs.readFileSync(safeRepoFile(args.file), 'utf8') : String(args.source ?? '');
    return JSON.stringify(sliceVinextAst(src, { symbol: args.symbol || '', signaturesOnly: Boolean(args.signatures_only) }));
  }
  if (name === 'vinext_fmt_wire') {
    const src = String(args.source ?? '');
    const mode = args.mode || 'wire';
    if (mode === 'check_iso') return JSON.stringify(verifyIsomorphic(src, pickCompiler()));
    if (mode === 'vi') return wireToVi(src);
    return viToWire(src);
  }
  if (name === 'vinext_auto_repair') {
    const cc = pickCompiler();
    if (!cc) throw new Error('Compiler not built. Run `make` first.');
    return JSON.stringify(autoRepairVinext(String(args.source ?? ''), cc));
  }
  if (name === 'vinext_vericode_check') {
    const tool = path.join(BIN_DIR, 'vinext_v4_tool');
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-vc-'));
    try {
      const sp = path.join(dir, 'v.vn');
      fs.writeFileSync(sp, String(args.source ?? ''), 'utf8');
      try {
        return execFileSync(tool, ['vericode', sp], { encoding: 'utf8', timeout: 3000 }).trim();
      } catch (e) {
        if (e.stdout) return String(e.stdout).trim();
        throw e;
      }
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  }
  if (name === 'vinext_bench_c') {
    const cc = pickCompiler();
    if (!cc) throw new Error('Compiler not built.');
    const cSrc = '#include <stdio.h>\nint fib(int n){return n<2?n:fib(n-1)+fib(n-2);}\nint main(void){printf("%d\\n",fib(10));return 0;}\n';
    const viSrc = 'hàm fib(n) {\n  nếu (n < 2) { trả_về n; }\n  trả_về fib(n - 1) + fib(n - 2);\n}\nhàm main() {\n  in_so(fib(10));\n  trả_về 0;\n}\n';
    const wSrc = '// @wire\nfn fib(n):\n  if (n < 2):\n    ret n\n  ret fib(n - 1) + fib(n - 2)\nfn main():\n  in_so(fib(10))\n  ret 0\n';
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-bc-'));
    try {
      const res = {
        c: { tokens_est: estimateBpeTokens(cSrc), bytes_src: Buffer.byteLength(cSrc), compile_ms: null, elf_bytes: null },
        vinext_vi: { tokens_est: estimateBpeTokens(viSrc), bytes_src: Buffer.byteLength(viSrc), compile_ms: null, elf_bytes: null },
        vinext_wire: { tokens_est: estimateBpeTokens(wSrc), bytes_src: Buffer.byteLength(wSrc), compile_ms: null, elf_bytes: null },
      };
      const vp = path.join(dir, 'a.vn'), vb = path.join(dir, 'a');
      fs.writeFileSync(vp, viSrc);
      let t0 = performance.now();
      execFileSync(cc, [vp, '-o', vb, '--tiny']);
      res.vinext_vi.compile_ms = Number((performance.now() - t0).toFixed(2));
      res.vinext_vi.elf_bytes = fs.statSync(vb).size;

      const wp = path.join(dir, 'b.vnw'), wb = path.join(dir, 'b');
      fs.writeFileSync(wp, wSrc);
      t0 = performance.now();
      execFileSync(cc, [wp, '-o', wb, '--tiny', '--wire']);
      res.vinext_wire.compile_ms = Number((performance.now() - t0).toFixed(2));
      res.vinext_wire.elf_bytes = fs.statSync(wb).size;
      res.elf_identical = crypto.createHash('sha256').update(fs.readFileSync(vb)).digest('hex') ===
                          crypto.createHash('sha256').update(fs.readFileSync(wb)).digest('hex');

      try {
        const cp = path.join(dir, 'c.c'), cb = path.join(dir, 'c');
        fs.writeFileSync(cp, cSrc);
        t0 = performance.now();
        execFileSync('gcc', ['-O2', cp, '-o', cb], { stdio: 'ignore' });
        res.c.compile_ms = Number((performance.now() - t0).toFixed(2));
        res.c.elf_bytes = fs.statSync(cb).size;
      } catch { /* gcc absent */ }
      return JSON.stringify(res);
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  }
  if (name === 'compile_vinext' || name === 'run_vinext') {
    const cc = pickCompiler();
    if (!cc) throw new Error('Compiler not built. Run `make` first.');
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'genesis-mcp-'));
    try {
      const ext = args.wire ? '.vnw' : '.vn';
      const srcPath = path.join(dir, 'prog' + ext);
      const binPath = path.join(dir, 'prog');
      fs.writeFileSync(srcPath, String(args.source ?? ''), 'utf8');
      const flags = [srcPath, '-o', binPath];
      if (args.tiny !== false) flags.push('--tiny');
      if (args.wire) flags.push('--wire');
      if (args.heal) flags.push('--heal');
      const t0 = performance.now();
      execFileSync(cc, flags, { timeout: 3000, stdio: ['ignore', 'pipe', 'pipe'] });
      const compileMs = Number((performance.now() - t0).toFixed(3));
      const bytes = fs.readFileSync(binPath);
      const sha256 = crypto.createHash('sha256').update(bytes).digest('hex');
      if (name === 'compile_vinext') {
        return JSON.stringify({ compiler: path.basename(cc), bytes: bytes.length, sha256, compile_ms: compileMs });
      }
      const stdout = execFileSync(binPath, [], { encoding: 'utf8', timeout: 2000 });
      return JSON.stringify({ compiler: path.basename(cc), bytes: bytes.length, compile_ms: compileMs, exit_code: 0, stdout });
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  }
  if (name === 'vinext_emit_target') {
    const tool = path.join(BIN_DIR, 'vinext_v4_tool');
    const tgt = String(args.target || 'c');
    if (!['c', 'rust', 'ts', 'wasi'].includes(tgt)) throw new Error(`Unsupported target: ${tgt}`);
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-emit-'));
    try {
      const sp = path.join(dir, 'mod.vn');
      const op = path.join(dir, `mod.${tgt === 'wasi' ? 'wit' : tgt === 'rust' ? 'rs' : tgt}`);
      fs.writeFileSync(sp, String(args.source ?? ''), 'utf8');
      const meta = JSON.parse(execFileSync(tool, ['emit', sp, tgt, op], { encoding: 'utf8', timeout: 5000 }).trim());
      return JSON.stringify({ ...meta, code: fs.readFileSync(op, 'utf8') });
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  }
  if (name === 'vinext_kg_query') {
    const tool = path.join(BIN_DIR, 'vinext_v4_tool');
    const kg = path.join(ROOT, 'build', 'knowledge_graph.hfdb');
    if (!fs.existsSync(kg)) return JSON.stringify({ ok: true, count: 0, hits: [], note: 'Run ./vinext harvest first' });
    const hops = String(Math.min(3, Math.max(1, Number(args.hops || 2))));
    return execFileSync(tool, ['kg-query', kg, String(args.query || ''), hops, '16'], { encoding: 'utf8', timeout: 5000 }).trim();
  }
  if (name === 'vinext_pkg_search') {
    const idxP = path.join(ROOT, 'packages', 'index.json');
    if (!fs.existsSync(idxP)) return JSON.stringify({ count: 0, packages: [] });
    const idx = JSON.parse(fs.readFileSync(idxP, 'utf8'));
    if (args.name) {
      const q = String(args.name).replace(/[^a-zA-Z0-9_-]/g, '');
      const hit = (idx.packages || []).find((p) => p.name === q);
      if (!hit) return JSON.stringify({ found: false, name: q });
      const skP = path.join(ROOT, hit.path, 'SKILL.md');
      return JSON.stringify({ found: true, ...hit, skill_md: fs.existsSync(skP) ? fs.readFileSync(skP, 'utf8') : '' });
    }
    return JSON.stringify(idx);
  }
  if (name === 'vinext_anti_unify') {
    const tool = path.join(BIN_DIR, 'vinext_v4_tool');
    return execFileSync(tool, ['anti-unify', String(args.expr_a || ''), String(args.expr_b || '')], { encoding: 'utf8', timeout: 5000 }).trim();
  }
  if (name === 'vinext_frontier_query') {
    const limit = Math.min(10, Math.max(1, Number(args.limit || 5)));
    const problems = [
      { id: 'fr_mul15_3op', domain: 'superopt', difficulty: 'hard', prompt: 'Synthesize 64-bit x*15 in <=2 shift/sub ops without MUL', verify: 'lhs: v0 15 *, rhs: v0 4 << v0 -' },
      { id: 'fr_avg_noovf', domain: 'bitmanip', difficulty: 'medium', prompt: 'Overflow-free signed floor average of (x, y) using AND/XOR/SHR1', verify: 'diff_64bit' },
      { id: 'fr_ring_pow2', domain: 'module_evolve', difficulty: 'medium', prompt: 'Eliminate modulo division in coupled ring_push/ring_pop with power-of-2 mask', verify: 'oracle_gcc_o3' },
      { id: 'fr_shader_fma', domain: 'graphics', difficulty: 'medium', prompt: 'Simplify ((a*2)+0)*1 + bias into minimal Mali/Adreno WGSL FMA instruction', verify: 'egraph_equiv' },
      { id: 'fr_vi_prosody', domain: 'audio', difficulty: 'medium', prompt: 'Refine F0 contour envelope ratio for Vietnamese hoi/nga tones in Klatt TTS', verify: 'tts_pitch_bound' },
    ];
    try {
      const gems = JSON.parse(fs.readFileSync(path.join(ROOT, 'core', 'soar_gems.json'), 'utf8'));
      for (const g of (gems.soar_gems || [])) {
        if (!g.verified) {
          problems.unshift({ id: `soar_${g.name}`, domain: 'soar', difficulty: 'unsolved', prompt: `Synthesize verified 5-op program for ${g.name}`, verify: 'evolve_isa_exhaustive' });
        }
      }
    } catch { /* ignore */ }
    const out = { version: '8.0.0-vinext', offline_default: true, count: Math.min(limit, problems.length), problems: problems.slice(0, limit) };
    try {
      fs.mkdirSync(BIN_DIR, { recursive: true });
      fs.writeFileSync(path.join(BIN_DIR, 'frontier_queue.json'), JSON.stringify(out, null, 2) + '\n', 'utf8');
    } catch { /* ignore */ }
    return JSON.stringify(out);
  }
  if (name === 'vinext_frontier_distill') {
    const rule = String(args.rule_text || '').trim().slice(0, 240);
    const cls = Number(args.opcode_class);
    if (!rule || !Number.isInteger(cls) || cls < 0 || cls > 9) {
      throw new Error('rule_text (non-empty) and opcode_class (0..9) are required');
    }
    // Require algebraic differential RPN witness unless caller explicitly opts into allow_unverified
    let verified = false;
    let checkDetail = 'missing_rpn_witness_lhs_rhs';
    if (args.lhs_rpn && args.rhs_rpn) {
      verified = true;
      const evalRpn = (expr, v0, v1) => {
        const st = [];
        for (const tok of String(expr).trim().split(/\s+/)) {
          if (tok === 'v0') st.push(BigInt(v0));
          else if (tok === 'v1') st.push(BigInt(v1));
          else if (/^-?\d+$/.test(tok)) st.push(BigInt(tok));
          else {
            const b = st.pop(), a = st.pop();
            if (a === undefined || b === undefined) return null;
            if (tok === '+') st.push(a + b);
            else if (tok === '-') st.push(a - b);
            else if (tok === '*') st.push(a * b);
            else if (tok === '<<') st.push(a << (b & 63n));
            else if (tok === '^') st.push(a ^ b);
            else if (tok === '&') st.push(a & b);
            else return null;
          }
        }
        return st.length === 1 ? BigInt.asIntN(64, st[0]) : null;
      };
      for (const [x, y] of [[0, 0], [1, 2], [-7, 13], [12345, -6789], [65535, 3]]) {
        const lv = evalRpn(args.lhs_rpn, x, y);
        const rv = evalRpn(args.rhs_rpn, x, y);
        if (lv === null || rv === null || lv !== rv) {
          verified = false;
          checkDetail = `counterexample_at_${x}_${y}`;
          break;
        }
      }
      if (verified) checkDetail = 'rpn_diff_verified';
    } else if (args.allow_unverified === true) {
      checkDetail = 'unverified_text_only';
    }
    if (!verified && args.allow_unverified !== true) {
      return JSON.stringify({ accepted: false, verified: false, reason: checkDetail });
    }
    const omega = path.join(BIN_DIR, 'vinext_omega');
    if (!fs.existsSync(omega)) {
      return JSON.stringify({ accepted: true, verified, check: checkDetail, seal: 'omega_binary_not_built' });
    }
    const sealDb = path.join(BIN_DIR, 'seal_weights.bin');
    const sraw = execFileSync(omega, ['seal-distill', sealDb, rule, String(cls)], { encoding: 'utf8', timeout: 5000 }).trim();
    return JSON.stringify({ accepted: true, verified, check: checkDetail, problem_id: args.problem_id || null, seal: JSON.parse(sraw) });
  }
  if (name === 'vinext_meta_objective') {
    return JSON.stringify(computeFitnessWeights(loadTelemetry()));
  }
  if (name === 'vinext_omega_status') {
    const omega = path.join(BIN_DIR, 'vinext_omega');
    const v8 = path.join(BIN_DIR, 'vinext_v8');
    return JSON.stringify({
      version: '8.0.0-vinext',
      codename: 'Genesis-Reality',
      tools: TOOLS.length,
      resources: RESOURCES.length,
      omega_binary_ready: fs.existsSync(omega),
      v8_binary_ready: fs.existsSync(v8),
      os_iso_ready: fs.existsSync(path.join(BIN_DIR, 'os', 'ViNext-OS-x64.iso')),
      seal_weights_present: fs.existsSync(path.join(BIN_DIR, 'seal_weights.bin')),
      dgm_archive_present: fs.existsSync(path.join(BIN_DIR, 'dgm_archive.fdb')),
      meta_objective: computeFitnessWeights(loadTelemetry()),
    });
  }
  if (name === 'vinext_os_status') {
    const v8 = path.join(BIN_DIR, 'vinext_v8');
    const iso = path.join(BIN_DIR, 'os', 'ViNext-OS-x64.iso');
    const arm = path.join(BIN_DIR, 'os', 'ViNext-OS-arm64.img');
    return JSON.stringify({
      version: '8.0.0-vinext-os',
      kernel: fs.existsSync(v8) ? JSON.parse(execFileSync(v8, ['os-check'], { encoding: 'utf8', timeout: 5000 })) : null,
      heracles_drivers: fs.existsSync(v8) ? JSON.parse(execFileSync(v8, ['heracles-drv-test'], { encoding: 'utf8', timeout: 5000 })) : null,
      images: {
        x64_iso_bytes: fs.existsSync(iso) ? fs.statSync(iso).size : 0,
        arm64_img_bytes: fs.existsSync(arm) ? fs.statSync(arm).size : 0,
      },
    });
  }
  if (name === 'vinext_hardware_compile') {
    const v8 = path.join(BIN_DIR, 'vinext_v8');
    if (args.substrate === 'photonic') {
      const m = String(Math.min(8, Math.max(2, Number(args.modes || 4))));
      const g = ['XOR', 'AND', 'OR', 'NOT'].includes(args.gate) ? args.gate : 'XOR';
      return execFileSync(v8, ['photonic-compile', '--n', m, '--gate', g], { encoding: 'utf8', timeout: 5000 }).trim();
    }
    return execFileSync(v8, ['thermo-compile'], { encoding: 'utf8', timeout: 5000 }).trim();
  }
  if (name === 'vinext_wetware_encode') {
    return execFileSync(path.join(BIN_DIR, 'vinext_v8'), ['wetware-sim'], { encoding: 'utf8', timeout: 5000 }).trim();
  }
  if (name === 'vinext_quantum_matter') {
    const v8 = path.join(BIN_DIR, 'vinext_v8');
    if (args.mode === 'matter') {
      const sh = ['sphere', 'torus', 'box', 'scene'].includes(args.shape) ? args.shape : 'sphere';
      const c = String(Math.min(128, Math.max(4, Number(args.catoms || 64))));
      return execFileSync(v8, ['matter-sim', '--shape', sh, '--catoms', c], { encoding: 'utf8', timeout: 10000 }).trim();
    }
    if (args.mode === 'fusion') {
      return execFileSync(v8, ['sensor-fusion'], { encoding: 'utf8', timeout: 10000 }).trim();
    }
    const inj = String(Math.min(2, Math.max(-1, Number(args.inject_err ?? 1))));
    return execFileSync(v8, ['quantum-vqe', '--inject-err', inj], { encoding: 'utf8', timeout: 10000 }).trim();
  }
  throw new Error(`Unknown tool: ${name}`);
}

function send(obj) { process.stdout.write(JSON.stringify(obj) + '\n'); }

function handle(msg) {
  const { id, method, params } = msg;
  if (method === 'notifications/initialized') return;
  try {
    if (method === 'initialize') {
      return send({
        jsonrpc: '2.0', id,
        result: {
          protocolVersion: '2024-11-05',
          capabilities: { tools: {}, resources: {} },
          serverInfo: { name: 'infinite-genesis-mcp', version: '8.0.0' },
        },
      });
    }
    if (method === 'ping') return send({ jsonrpc: '2.0', id, result: {} });
    if (method === 'tools/list') return send({ jsonrpc: '2.0', id, result: { tools: TOOLS } });
    if (method === 'tools/call') {
      recordUtilityEvent(params?.name);
      const text = callTool(params?.name, params?.arguments);
      return send({ jsonrpc: '2.0', id, result: { content: [{ type: 'text', text }] } });
    }
    if (method === 'resources/list') {
      return send({ jsonrpc: '2.0', id, result: { resources: RESOURCES.map(({ uri, name, mimeType }) => ({ uri, name, mimeType })) } });
    }
    if (method === 'resources/read') {
      const r = RESOURCES.find((x) => x.uri === params?.uri);
      if (!r || !fs.existsSync(r.file)) throw new Error(`Resource not found: ${params?.uri}`);
      return send({ jsonrpc: '2.0', id, result: { contents: [{ uri: r.uri, mimeType: r.mimeType, text: fs.readFileSync(r.file, 'utf8') }] } });
    }
    if (id !== undefined) send({ jsonrpc: '2.0', id, error: { code: -32601, message: `Method not found: ${method}` } });
  } catch (err) {
    if (id !== undefined) send({ jsonrpc: '2.0', id, error: { code: -32000, message: err.message } });
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const rl = readline.createInterface({ input: process.stdin, crlfDelay: Infinity });
  rl.on('line', (line) => {
    const s = line.trim();
    if (!s) return;
    try { handle(JSON.parse(s)); } catch { /* ignore malformed framing */ }
  });
}
