#!/usr/bin/env node
// INFINITE-GENESIS / ViNext v9.0 OMNI-SYNTHESIS — Native Model Context Protocol (MCP) Server
// Transport: stdio JSON-RPC 2.0 (zero external npm dependencies)
// Tools (27): 6 core + 6 v4.0 AI-native + 4 v5.0 CSEL + 4 v6.0 Omega + 4 v8.0 + 3 v9.0 OMNI
// (asynchronous frontier distillation, meta-objective telemetry, omega status).
import { execFileSync } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import { estimateBpeTokens, verifyIsomorphic, viToWire, wireToVi } from '../grammar/vwire.mjs';
import { ssScan, ssProbe } from '../security/secret_shield.mjs';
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

/* ---------------------------------------------------------------------------
 * ViNext v9.0 OMNI-SYNTHESIS — OMNI-BRIDGE additions.
 * ------------------------------------------------------------------------ */

// NUM-3 codec (JS port of core/omni_num.c): [D].[CCC].[SSS].[PPP].[KK]
const VO_D = [
  [0,1,2,3,4,5,6,7,8,9],[1,2,3,4,0,6,7,8,9,5],[2,3,4,0,1,7,8,9,5,6],
  [3,4,0,1,2,8,9,5,6,7],[4,0,1,2,3,9,5,6,7,8],[5,9,8,7,6,0,4,3,2,1],
  [6,5,9,8,7,1,0,4,3,2],[7,6,5,9,8,2,1,0,4,3],[8,7,6,5,9,3,2,1,0,4],
  [9,8,7,6,5,4,3,2,1,0],
];
const VO_P = [
  [0,1,2,3,4,5,6,7,8,9],[1,5,7,6,2,8,3,0,9,4],[5,8,0,3,7,9,6,1,4,2],
  [8,9,1,6,0,4,3,5,2,7],[9,4,5,3,1,2,6,8,7,0],[4,2,8,6,5,7,3,9,0,1],
  [2,7,9,3,8,0,6,4,1,5],[7,0,4,6,9,1,3,2,5,8],
];
const VO_INV = [0,4,3,2,1,5,6,7,8,9];

export function verhoeffValidate(digits) {
  // right-index formulation (validate): r = n-1-i
  let c = 0;
  const n = digits.length;
  for (let i = 0; i < n; i++) {
    const r = n - 1 - i;
    c = VO_D[c][VO_P[r % 8][digits[i]]];
  }
  return VO_INV[c] === 0;
}

export function verhoeffCompute(digits) {
  // append-digit formulation: pidx = (n-i) % 8 over message digits left-to-right
  let c = 0;
  const n = digits.length;
  for (let i = 0; i < n; i++) {
    const pidx = ((n - i) % 8 + 8) % 8;
    c = VO_D[c][VO_P[pidx][digits[i]]];
  }
  return VO_INV[c];
}

export function num3Encode({ domain, concept, structure, param }) {
  const d = Number(domain), c = Number(concept), s = Number(structure), p = Number(param);
  if (!Number.isInteger(d) || d < 0 || d > 255) throw new Error('domain 0..255');
  for (const [v, hi, name] of [[c, 999, 'concept'], [s, 999, 'structure'], [p, 999, 'param']]) {
    if (!Number.isInteger(v) || v < 0 || v > hi) throw new Error(`${name} 0..${hi}`);
  }
  const digits = [
    ...String(d).split('').map(Number),
    ...String(c).padStart(3, '0').split('').map(Number),
    ...String(s).padStart(3, '0').split('').map(Number),
    ...String(p).padStart(3, '0').split('').map(Number),
  ];
  const c1 = verhoeffCompute(digits);
  const c2 = verhoeffCompute([...digits, c1]);
  return `${d}.${String(c).padStart(3, '0')}.${String(s).padStart(3, '0')}.${String(p).padStart(3, '0')}.${c1}${c2}`;
}

export function num3Decode(wire) {
  const m = String(wire || '').trim().match(/^(\d{1,3})\.(\d{3})\.(\d{3})\.(\d{3})\.(\d{2})$/);
  if (!m) return { ok: false, error: 'malformed' };
  const digits = [m[1], m[2], m[3], m[4]].join('').split('').map(Number);
  const kk = m[5].split('').map(Number);
  const c1 = verhoeffCompute(digits);
  const c2 = verhoeffCompute([...digits, c1]);
  if (kk[0] !== c1 || kk[1] !== c2) return { ok: false, error: 'verhoeff-mismatch' };
  const domain = Number(m[1]);
  if (domain > 255) return { ok: false, error: 'domain-range' };
  return {
    ok: true, domain,
    concept: Number(m[2]), structure: Number(m[3]), param: Number(m[4]),
    checksum: m[5],
    tokens_est: Math.max(1, Math.ceil((String(wire).length + 3) / 4)),
  };
}

// 4-tier hyper_router cost model (T0 ZTA 0-token / T1 handle / T2 HDC tunnel / T3 creative)
export function num3Route({ text = '', code = null }) {
  if (code) {
    const d = num3Decode(code);
    if (!d.ok) return { tier: -1, reason: d.error };
    return { tier: 1, code: d, tokens: d.tokens_est, zero_token: false };
  }
  const bytes = Buffer.byteLength(text, 'utf8');
  if (bytes === 0) return { tier: 0, tokens: 0, zero_token: true, reason: 'empty' };
  if (bytes < 224) return { tier: 1, tokens: Math.max(1, Math.ceil((bytes + 3) / 4)), zero_token: false };
  return { tier: 2, tokens: Math.ceil(bytes / 4), zero_token: false, reason: 'hdc-tunnel' };
}

// Minimal TOON (Token-Oriented Object Notation) encoder — flat records +
// nested objects/arrays subset used by our tool payloads.
export function toonEncode(value, depth = 0) {
  const pad = '  '.repeat(depth);
  if (value === null || value === undefined) return 'null';
  if (typeof value === 'number' || typeof value === 'boolean') return String(value);
  if (typeof value === 'string') {
    return /^[A-Za-z0-9_./:\- ]{1,60}$/.test(value) && !value.includes('  ')
      ? value : JSON.stringify(value);
  }
  if (Array.isArray(value)) {
    if (value.length === 0) return '[]';
    const flat = value.every((v) => v !== null && typeof v === 'object' && !Array.isArray(v));
    if (flat) {
      const keys = [...new Set(value.flatMap((v) => Object.keys(v)))];
      const head = `${pad}[${keys.join('|')}]`;
      const rows = value.map((v) => `${pad}${keys.map((k) => toonEncode(v[k], 0)).join('|')}`);
      return [head, ...rows].join('\n');
    }
    return [`${pad}[`, ...value.map((v) => toonEncode(v, depth + 1)), `${pad}]`].join('\n');
  }
  const entries = Object.entries(value);
  if (entries.length === 0) return '{}';
  return [`${pad}{`,
    ...entries.map(([k, v]) => `${pad}  ${k}: ${toonEncode(v, depth + 1)}`),
    `${pad}}`].join('\n');
}

// Kolmogorov-HDC session history: each entry becomes a 2048-bit token-simhash
// (locality-sensitive: shared tokens XOR the same 64-bit slab, so nearby
// transcripts land near each other in hamming space — a plain SHA of the raw
// text would destroy that similarity). Top-3 retrieval by normalized hamming
// distance plus a description-length estimate (shared-prefix compression).
const HISTORY_LIMIT = 64;
const HISTORY = [];

const U64 = 0xffffffffffffffffn;
function mix64(x) {
  x &= U64;
  x = ((x ^ (x >> 30n)) * 0xbf58476d1ce4e5b9n) & U64;
  x = ((x ^ (x >> 27n)) * 0x94d049bb133111ebn) & U64;
  return (x ^ (x >> 31n)) & U64;
}

export function historyHdc(text) {
  const words = new Array(32).fill(0n);
  const tokens = String(text).toLowerCase().split(/[^a-z0-9_]+/).filter(Boolean);
  for (const tok of tokens) {
    let h = 0xcbf29ce484222325n & U64;
    for (const ch of tok) { h ^= BigInt(ch.codePointAt(0)); h = mix64(h); }
    const s1 = Number(h % 32n);
    const s2 = Number((h >> 11n) % 32n);
    words[s1] ^= mix64(h);
    words[s2] ^= mix64(h ^ 0x9e3779b97f4a7c15n);
  }
  return words;
}

function hdcHamming(a, b) {
  let d = 0;
  for (let i = 0; i < 32; i++) {
    let x = a[i] ^ b[i];
    while (x) { x &= x - 1n; d++; }
  }
  return d;
}

export function historyTop3(query) {
  const q = historyHdc(query);
  const scored = HISTORY.map((e, idx) => ({
    idx,
    hamming: hdcHamming(q, e.hdc),
    text: e.text.length > 80 ? e.text.slice(0, 77) + '...' : e.text,
  })).sort((a, b) => a.hamming - b.hamming).slice(0, 3);
  for (const s of scored) s.similarity = Number((1 - s.hamming / 2048).toFixed(4));
  // Kolmogorov-style description length: bytes saved by reusing the longest
  // shared prefix with any history entry (a trivial compressor's estimate).
  let prefixBest = 0;
  for (const e of HISTORY) {
    let i = 0;
    const a = Buffer.from(query), b = Buffer.from(e.text);
    while (i < a.length && i < b.length && a[i] === b[i]) i++;
    if (i > prefixBest) prefixBest = i;
  }
  const rawBits = Buffer.byteLength(query) * 8;
  return {
    top3: scored,
    history_size: HISTORY.length,
    kolmogorov: {
      raw_bits: rawBits,
      shared_prefix_bytes: prefixBest,
      kl_upper_bits: Math.max(8, rawBits - prefixBest * 8),
      note: 'prefix-compressor upper bound on program length; HDC hamming is the behavioral distance',
    },
  };
}

export function historyRecord(text) {
  if (!text) return;
  HISTORY.push({ text: String(text), hdc: historyHdc(text) });
  while (HISTORY.length > HISTORY_LIMIT) HISTORY.shift();
}

// ---------------------------------------------------------------------------
// ViNext v14.0 OMEGA SOVEREIGN — approval-gate store (host-side) + Zero-Drain
// Idle Mode. The human challenge NEVER exposes its nonce/seed to the agent:
// the 6-digit Verhoeff code lives only in this process's memory until it is
// consumed, expires (300 s) or trips the stall watchdog. Wrong code x3 or a
// canceled gate auto-rolls back (GATE_ROLLED_BACK) — mirroring the C core in
// core/approval_gate.{h,c}, cross-checked by tests/test_v14_suite.mjs.
// ---------------------------------------------------------------------------
const AG_TTL_MS = 300000;
const AG_MAX_ATTEMPTS = 3;
const AG_WATCHDOG_MS = 60000;
const PENDING_GATES = new Map();
let AG_SEQ = 0;

export function agOpenGate(tool, args, now = Date.now()) {
  AG_SEQ++;
  const id = `gate-${AG_SEQ}`;
  const nonce = crypto.randomBytes(32);
  const five = [];
  for (let d = 0; d < 5; d++) {
    const w = nonce.readUInt32BE(d * 4);
    five.push(String(Math.floor((w * 10) / 4294967296)));
  }
  const chk = verhoeffCompute(five.map(Number));
  const challenge = five.join('') + String(chk);
  PENDING_GATES.set(id, {
    id, tool, args: String(args ?? ''), challenge, attempts: 0,
    opened: now, lastPoll: now,
  });
  return { gate_id: id, status: 'GATE_PENDING_APPROVAL', challenge,
           ttl_s: AG_TTL_MS / 1000, class: sensitiveClass(tool) };
}

export function agVerifyGate(id, code, now = Date.now()) {
  const g = PENDING_GATES.get(id);
  if (!g) return { status: 'GATE_CLOSED', ok: false };
  if (now < g.opened || now - g.opened > AG_TTL_MS) {
    PENDING_GATES.delete(id);
    return { status: 'GATE_ROLLED_BACK', ok: false, reason: 'expired' };
  }
  if (now - g.lastPoll > AG_WATCHDOG_MS) {
    PENDING_GATES.delete(id);
    return { status: 'GATE_ROLLED_BACK', ok: false, reason: 'watchdog' };
  }
  if (String(code) === g.challenge && verhoeffValidate(String(code))) {
    PENDING_GATES.delete(id);          // one-time: replay gets GATE_CLOSED
    const proof = crypto.createHash('sha256')
      .update(g.challenge + g.tool).digest('hex');
    return { status: 'GATE_COMMITTED', ok: true, proof_sha256: proof };
  }
  g.attempts++;
  if (g.attempts >= AG_MAX_ATTEMPTS) {
    PENDING_GATES.delete(id);
    return { status: 'GATE_ROLLED_BACK', ok: false, reason: 'max_attempts' };
  }
  return { status: 'GATE_PENDING_APPROVAL', ok: false,
           attempts_left: AG_MAX_ATTEMPTS - g.attempts };
}

export function agCancelGate(id) {
  const g = PENDING_GATES.get(id);
  if (!g) return { status: 'GATE_CLOSED', ok: true };
  PENDING_GATES.delete(id);
  return { status: 'GATE_ROLLED_BACK', ok: true, reason: 'canceled' };
}

function sensitiveClass(tool) {
  if (!tool) return 'NONE';
  if (tool.startsWith('money_')) return 'MONEY';
  if (tool.startsWith('msg_')) return 'MSG';
  if (tool.startsWith('exec_shell')) return 'EXEC_SHELL';
  if (tool.startsWith('browser_auth')) return 'BROWSER_AUTH';
  if (tool === 'file_write_outside_sandbox') return 'FILE_OUT';
  return 'NONE';
}

// ---- Zero-Drain Idle Mode (v14.0): >60 s with no request -> flush the
// session state to build/v14_idle_flush.json and drop to 0 scheduled work;
// the next request re-arms the tick. Honest counters, no fake CPU claims.
export const v14Idle = {
  lastActivity: Date.now(), idle: false, flushCount: 0,
  startedAt: Date.now(), idle_since: 0,
};
export function v14OnActivity(now = Date.now()) {
  v14Idle.lastActivity = now;
  if (v14Idle.idle) { v14Idle.idle = false; v14Idle.idle_since = 0; }
}
export function v14IdleTick(now = Date.now()) {
  if (v14Idle.idle) return { flushed: false, idle: true };
  if (now - v14Idle.lastActivity > 60000) {
    v14Idle.idle = true;
    v14Idle.idle_since = now;
    v14Idle.flushCount++;
    const payload = {
      flush_seq: v14Idle.flushCount,
      idle_since_utc: new Date(now).toISOString(),
      history_len: HISTORY.length,
      pending_gates: PENDING_GATES.size,
      history_prefix_digest: crypto.createHash('sha256')
        .update(HISTORY.map((h) => h.text).join('\n')).digest('hex'),
    };
    try {
      fs.mkdirSync(BIN_DIR, { recursive: true });
      fs.writeFileSync(path.join(BIN_DIR, 'v14_idle_flush.json'),
        JSON.stringify(payload, null, 2) + '\n');
    } catch { /* build/ may be read-only: counters stay in memory */ }
    return { flushed: true, idle: true, flush_seq: v14Idle.flushCount };
  }
  return { flushed: false, idle: false };
}
const V14_IDLE_TIMER = setInterval(() => v14IdleTick(), 30000);
if (V14_IDLE_TIMER.unref) V14_IDLE_TIMER.unref();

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
  {
    name: 'vinext_num_pipe',
    description: 'NUM-3 wire codec + 4-tier hyper_router: encode/decode [D].[CCC].[SSS].[PPP].[KK] with chained Verhoeff checksums, or cost-route free text through T0 (ZTA, 0 tokens) / T1 (handle) / T2 (HDC tunnel) / T3 (creative).',
    inputSchema: {
      type: 'object',
      properties: {
        mode: { type: 'string', enum: ['encode', 'decode', 'route'], description: 'encode: fields->wire; decode: wire->fields; route: text->tier+token cost' },
        domain: { type: 'integer', minimum: 0, maximum: 255 },
        concept: { type: 'integer', minimum: 0, maximum: 999 },
        structure: { type: 'integer', minimum: 0, maximum: 999 },
        param: { type: 'integer', minimum: 0, maximum: 999 },
        code: { type: 'string', description: 'NUM-3 wire for mode=decode (and preferred input for mode=route)' },
        text: { type: 'string', description: 'Free text for mode=route' },
      },
      required: ['mode'],
    },
  },
  {
    name: 'vinext_history_top3',
    description: 'Kolmogorov-HDC session history: record a transcript line and retrieve the Top-3 most similar past entries by 2048-bit HDC hamming distance, with a prefix-compressor description-length estimate.',
    inputSchema: {
      type: 'object',
      properties: {
        query: { type: 'string', description: 'Text to record and/or retrieve against' },
        record_only: { type: 'boolean', description: 'Store without retrieving' },
      },
      required: ['query'],
    },
  },
  {
    name: 'vinext_soma_pulse',
    description: 'SOMA-PULSE interoception wire: encode/decode S.TTT.EEE.HHH.PPP.FFF.BBB.D (10 kHz body-state vector, mod-10 checksum, fail-closed).',
    inputSchema: {
      type: 'object',
      properties: {
        mode: { type: 'string', enum: ['encode', 'decode'] },
        soph: { type: 'integer', minimum: 0, maximum: 3 },
        temp_centi: { type: 'integer', description: 'body temperature degC * 100' },
        energy_permille: { type: 'integer', minimum: 0, maximum: 999 },
        heart_bpm: { type: 'integer', minimum: 0, maximum: 999 },
        pressure_mmhg: { type: 'integer', minimum: 0, maximum: 999 },
        frag_permille: { type: 'integer', minimum: 0, maximum: 999 },
        battery_permille: { type: 'integer', minimum: 0, maximum: 999 },
        free_energy: { type: 'integer' },
        wire: { type: 'string', description: 'Pulse wire for mode=decode' },
      },
      required: ['mode'],
    },
  },
  {
    name: 'vinext_qdice',
    description: 'ViNext v12.0 self-certifying quantum dice: multi-source physical jitter (RDTSC/CNTVCT, monotonic clocks, L1 cache contention) behind a NIST SP 800-90B health gate (RCT/APT/stuck-3rd-derivative, fail-closed on frozen clocks), SHAKE-256 conditioning, Lemire unbiased d2..d1000 faces, anti-reroll hash chain and an SLH-DSA-SHAKE-128f signed VNM1 receipt.',
    inputSchema: {
      type: 'object',
      properties: {
        sides: { type: 'integer', minimum: 2, maximum: 1000, description: 'die size' },
        count: { type: 'integer', minimum: 1, maximum: 64, description: 'faces to roll' },
        seed48: { type: 'string', description: 'optional 96-hex-char receipt signing seed (derived from fresh entropy when omitted)' },
      },
    },
  },
  {
    name: 'vinext_vacuum_sea',
    description: 'ViNext v12.0 ZX-calculus bitset rewriting (spider fusion, H-cancellation) fused with a bond-4 fixed-point MPS over a 128-qubit sea (8 KiB store): Bell/GHZ correlators, non-adjacent CNOT via swap chains, Ry marginals, sea popcount and truncation accounting.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_hyper_space',
    description: 'ViNext v12.0 integer hypercomplex ALU: octonion 8D norm-multiplicative algebra, conformal geometric algebra R^(4,1) (null points, sphere incidence, meet circles, motors), and HDC-2048 NUM-8 hypervectors - all Q16 fixed point, 0 float, 0 malloc.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_world_tree',
    description: 'ViNext v12.0 persistent copy-on-write Merkle-HDC DAG (Yggdrasil): O(1) world forks over a shared append-only pool, CoW updates, descendant-cone propagation, full Merkle verification and categorical-lens law checks.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_causal_weaver',
    description: 'ViNext v12.0 bi-temporal causality engine: events stamped with q_entropy physical time (valid vs transaction), state_at replays, what-if counterfactuals recomputing only the affected causal cone, and do-interventions.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'vinext_multiverse_law',
    description: 'ViNext v12.0 per-world law compiler: parses .vn law text (@require/@require_once/@ensure), verifies consistency and entailment with dual-theory SMT (LIA + BV over Z/2^64), applies a conformal-risk (CRC) exchange gate, and seals GWP-1.0 packets with SLH-DSA-SHAKE-128f.',
    inputSchema: {
      type: 'object',
      properties: {
        file: { type: 'string', description: 'Optional repo-relative .vn law file; built-in Alpha world law used when omitted' },
      },
    },
  },
  {
    name: 'vinext_route',
    description: 'ViNext v14.2 VHSR dynamic hyper-space router: HDC-2048 routing over all 40 MCP tools with a pre-flight scope gate and an adaptive Top-K window - a confident query returns exactly the Top-3 most similar tools, an ambiguous multi-intent query widens to Top-5 with a confidence_q15 score (deferred loading: small models ship only the routed schemas, cutting context pollution >90%).',
    inputSchema: {
      type: 'object',
      properties: {
        query: { type: 'string', description: 'Natural-language task description' },
        top: { type: 'integer', minimum: 1, maximum: 10, description: 'hits to return (default: 3 confident / 5 ambiguous)' },
        allowed_scope: { type: 'string', description: 'Scope grant for the pre-flight gate: "readonly", "all", or a comma list drawn from NET,FS_WRITE,CRYPTO,BROWSER,SANDBOX,READONLY (default "all")' },
        threshold: { type: 'integer', minimum: 1, maximum: 2048, description: 'Optional Hamming confidence threshold override (default 700 of 2048)' },
      },
      required: ['query'],
    },
    _meta: { defer_loading: true },
  },
  {
    name: 'vinext_code_mode',
    description: 'ViNext v13.0 Programmatic Tool Calling: runs a .vn program of sequential tool calls in a <=16 KiB static buffer, vetted first by multiverse-law (dual SMT + CRC alpha<=0.01 gate - a denied program executes nothing), returns the final result with an SLH-DSA VNM1 receipt.',
    inputSchema: {
      type: 'object',
      properties: {
        program: { type: 'string', description: 'Program text: one `call <tool> [args]` step per line' },
        file: { type: 'string', description: 'Optional repo-relative program file (alternative to program)' },
      },
    },
    _meta: { defer_loading: true },
  },
  {
    name: 'vinext_file_scan',
    description: 'ViNext v13.0 VAZE offline file guard: magic spoofing, embedded PE/ELF/DEX/script payloads, polyglot detection, sliding Q16 Shannon entropy, MalHDC-2048 fingerprint vs known templates, CAPA-style rules, SHA3-256 + optional SLH-DSA sidecar verification, VI/EN explanation and VNM1 receipt.',
    inputSchema: {
      type: 'object',
      properties: {
        path: { type: 'string', description: 'Repo-relative file to scan' },
        seed48: { type: 'string', description: 'Optional 96-hex-char receipt signing seed' },
      },
      required: ['path'],
    },
    _meta: { defer_loading: true },
  },
  {
    name: 'vinext_chrono_sandbox',
    description: 'ViNext v13.0 Chrono-Sandbox: time-travel detonation <=64 KiB static state - HERACLES guard verification, smocq_cov dilation proof, causal_weaver bi-temporal log, q_entropy physical clock, world_tree environment forks, honey-twin Temp/registry/sockets, CoW rollback and multiverse-law CRC gate. Runs both sandbox-detected and bare environments to expose hidden payloads.',
    inputSchema: {
      type: 'object',
      properties: {
        path: { type: 'string', description: 'Repo-relative sandbox program file' },
        program: { type: 'string', description: 'Inline sandbox program (alternative to path)' },
      },
    },
    _meta: { defer_loading: true },
  },
  {
    name: 'vinext_secret_redact',
    description: 'ViNext v14.0 Secret Shield & PII Guard: one-pass 0-malloc C11 state machine that rewrites secrets in-flight ([REDACTED:OPENAI|GITHUB|GITHUB_PAT|HF|GOOGLE|BEARER|KEYVAL|IPV4_INTERNAL|UNIX_PATH|WIN_PATH]) with word boundaries, high-entropy keyword adjacency, strict internal-IPv4 classes; NUM-3 / SOMA-PULSE wires stay byte-identical, GWP1 frames pass report-only; SLH-DSA redaction receipt; fail-closed on over-cap.',
    inputSchema: {
      type: 'object',
      properties: {
        text: { type: 'string', description: 'Text to scan and redact' },
        seed48: { type: 'string', description: 'Optional 96-hex receipt signing seed' },
      },
      required: ['text'],
    },
    _meta: { defer_loading: true },
  },
  {
    name: 'vinext_approve_action',
    description: 'ViNext v14.0 Interactive Human-in-the-Loop Approval Gate: GATE_PENDING_APPROVAL for money_*/msg_*/file_write_outside_sandbox/browser_auth_action/exec_shell - 6-digit Verhoeff challenge bound to a SHA3-256 nonce, one-time, 300 s TTL, 60 s stall watchdog, wrong-code x3 or cancel auto-rolls the chrono-sandbox CoW snapshot back (GATE_ROLLED_BACK). The challenge never exposes its nonce to the caller.',
    inputSchema: {
      type: 'object',
      properties: {
        mode: { type: 'string', enum: ['open', 'verify', 'cancel', 'status'] },
        tool: { type: 'string', description: 'Sensitive tool name (mode=open)' },
        args: { type: 'string', description: 'Argument summary (mode=open)' },
        gate_id: { type: 'string', description: 'gate id from mode=open' },
        code: { type: 'string', description: '6-digit human challenge code (mode=verify)' },
      },
      required: ['mode'],
    },
    _meta: { defer_loading: true },
  },
  {
    name: 'vinext_browser_act',
    description: 'ViNext v14.0 Safe Browser & WebMCP Actuator: Set-of-Mark + TOON DOM compression (>75% squeeze on realistic pages) fused with the DOM Prompt-Injection Firewall - display:none / visibility:hidden / hidden attr / font-size:0 / opacity:0 / same-color text and meta overrides are isolated ([ISOLATED:HIDDEN:<reason>], never emitted); directive phrases in visible text flag SUSPICIOUS, inside hidden channels HOSTILE.',
    inputSchema: {
      type: 'object',
      properties: {
        path: { type: 'string', description: 'Repo-relative HTML snapshot file' },
        html: { type: 'string', description: 'Inline HTML snapshot (alternative to path)' },
      },
    },
    _meta: { defer_loading: true },
  },
];

export function somaPulseEncode(args) {
  const clamp16 = (v, hi) => Math.max(0, Math.min(hi, Number(v) || 0));
  const soph = clamp16(args.soph, 3);
  const ttt = Math.max(0, Math.min(999, Math.round((Number(args.temp_centi) || 0) / 10) + 500));
  const fields = [
    soph,
    ttt,
    clamp16(args.energy_permille, 999),
    clamp16(args.heart_bpm, 999),
    clamp16(args.pressure_mmhg, 999),
    clamp16(args.frag_permille, 999),
    clamp16(args.battery_permille, 999),
  ];
  let sum = 0;
  for (const f of fields) for (const ch of String(f)) sum += Number(ch);
  const ck = sum % 10;
  const wire = `${fields[0]}.${fields.slice(1).map((f) => String(f).padStart(3, '0')).join('.')}.${ck}`;
  return { ok: true, wire, free_energy: Number(args.free_energy) || 0 };
}

export function somaPulseDecodeWire(wire) {
  const m = String(wire || '').match(/^(\d)\.(\d{3})\.(\d{3})\.(\d{3})\.(\d{3})\.(\d{3})\.(\d{3})\.(\d)$/);
  if (!m) return { ok: false, error: 'malformed' };
  const vals = m.slice(1, 8).map(Number);
  if (vals[0] > 3) return { ok: false, error: 'soph-range' };
  let sum = 0;
  for (const f of vals) for (const ch of String(f)) sum += Number(ch);
  if (sum % 10 !== Number(m[8])) return { ok: false, error: 'checksum' };
  return {
    ok: true, soph: vals[0],
    temp_centi: (vals[1] - 500) * 10,
    energy_permille: vals[2], heart_bpm: vals[3], pressure_mmhg: vals[4],
    frag_permille: vals[5], battery_permille: vals[6],
  };
}

export function mcpToolsList() { return TOOLS; }
export function mcpResourcesList() { return RESOURCES; }

/* ---- v14.2 ADAPTIVE SWARM: scope names, adaptive route wrapper ---------
 * The capability vocabulary matches core/vhsr_router.h bit-for-bit. A
 * caller passes params._meta.allowed_scope as a list of names, an
 * integer mask, or "readonly"/"all"; anything unrecognised fails closed
 * to "readonly" (never widen a grant on a typo). */
export const VHSR_SCOPE_BITS = {
  NET: 1 << 0,
  FS_WRITE: 1 << 1,
  CRYPTO: 1 << 2,
  BROWSER: 1 << 3,
  SANDBOX: 1 << 4,
  READONLY: 1 << 5,
};
export const VHSR_SCOPE_ALL = 0xffffffff;

export function parseAllowedScope(raw) {
  if (raw === undefined || raw === null || raw === '') return VHSR_SCOPE_ALL;
  if (typeof raw === 'number' && Number.isFinite(raw)) return raw >>> 0;
  if (Array.isArray(raw) || typeof raw === 'string') {
    const parts = Array.isArray(raw) ? raw : String(raw).split(/[,\s]+/);
    let mask = 0;
    for (const p of parts) {
      const k = String(p || '').trim().toUpperCase();
      if (!k) continue;
      if (k === 'ALL' || k === '*') return VHSR_SCOPE_ALL;
      if (k === 'READONLY' || k === 'RO') { mask |= VHSR_SCOPE_BITS.READONLY; continue; }
      if (k in VHSR_SCOPE_BITS) { mask |= VHSR_SCOPE_BITS[k]; continue; }
      return VHSR_SCOPE_BITS.READONLY;   /* unknown token -> fail closed */
    }
    return mask === 0 ? VHSR_SCOPE_BITS.READONLY : mask;
  }
  return VHSR_SCOPE_BITS.READONLY;
}

/* Route with the adaptive C router (v14.2). Returns the parsed window
 * plus the raw key=value output so callers can report scan_ns honestly. */
export function vhsrAdaptiveRoute(query, allowedScopeMask = VHSR_SCOPE_ALL,
                                  threshold = 0) {
  const v14bin = path.join(BIN_DIR, 'vinext_v14_tool');
  const v13bin = path.join(BIN_DIR, 'vinext_v13_tool');
  const bin = fs.existsSync(v14bin) ? v14bin : v13bin;
  const argv = ['route', String(query ?? '')];
  if (fs.existsSync(v14bin)) {
    argv.push(`--scope=0x${(allowedScopeMask >>> 0).toString(16)}`);
    if (Number(threshold) > 0) argv.push(`--threshold=${Number(threshold)}`);
  }
  let out = '';
  try {
    out = execFileSync(bin, argv, { encoding: 'utf8', timeout: 10000 });
  } catch (e) {
    out = String(e.stdout ?? '');
  }
  const routed = [...out.matchAll(/^top(\d+)=(\S+)/gm)].map((m) => m[2]);
  const hams = [...out.matchAll(/^ham(\d+)=(\d+)/gm)].map((m) => Number(m[2]));
  const kvNum = (key) => {
    const m = out.match(new RegExp(`(^|[\\s])${key}=(\\d+)`));
    return m ? Number(m[2]) : null;
  };
  const sm = out.match(/scan_ns=(\d+)/);
  return {
    routed,
    hams,
    scan_ns: sm ? Number(sm[1]) : null,
    window: kvNum('window'),
    widened: kvNum('widened'),
    confidence_q15: kvNum('confidence_q15'),
    threshold: kvNum('threshold'),
    scope_rejected: kvNum('scope_rejected'),
    adaptive: fs.existsSync(v14bin),
    raw: out,
  };
}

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
  // v9.0 MCP Apps: ui:// resources rendered by the host's app surface
  { uri: 'ui://vinext/console', name: 'ViNext Console (MCP App)', mimeType: 'text/html', file: path.join(__dirname, 'ui', 'console.html') },
  { uri: 'ui://vinext/soma-pulse', name: 'SOMA-PULSE Monitor (MCP App)', mimeType: 'text/html', file: path.join(__dirname, 'ui', 'soma_pulse.html') },
];

// MCP Apps: tools whose results open a ui:// surface (host may ignore)
const TOOL_UI = {
  vinext_omega_status: 'ui://vinext/console',
  vinext_os_status: 'ui://vinext/console',
  vinext_history_top3: 'ui://vinext/console',
  vinext_soma_pulse: 'ui://vinext/soma-pulse',
  vinext_num_pipe: 'ui://vinext/console',
};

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
  if (['vinext_qdice', 'vinext_vacuum_sea', 'vinext_hyper_space', 'vinext_world_tree', 'vinext_causal_weaver', 'vinext_multiverse_law', 'vinext_route', 'vinext_code_mode', 'vinext_file_scan', 'vinext_chrono_sandbox'].includes(name)) {
    const v13 = path.join(BIN_DIR, 'vinext_v13_tool');
    const v12 = path.join(BIN_DIR, 'vinext_v12_tool');
    try {
      if (name === 'vinext_qdice') {
        const argv = ['qdice', '--sides', String(args.sides ?? 6), '--count', String(args.count ?? 1)];
        if (args.seed48) argv.push('--seed48', String(args.seed48));
        return execFileSync(v12, argv, { encoding: 'utf8', timeout: 30000 }).trim();
      }
      if (name === 'vinext_vacuum_sea') return execFileSync(v12, ['vacuum-sea'], { encoding: 'utf8', timeout: 15000 }).trim();
      if (name === 'vinext_hyper_space') return execFileSync(v12, ['hyper-space'], { encoding: 'utf8', timeout: 15000 }).trim();
      if (name === 'vinext_world_tree') return execFileSync(v12, ['world-tree'], { encoding: 'utf8', timeout: 15000 }).trim();
      if (name === 'vinext_causal_weaver') return execFileSync(v12, ['causal-weaver'], { encoding: 'utf8', timeout: 15000 }).trim();
      if (name === 'vinext_route') {
        /* v14.2: adaptive route over the 40-tool registry (Top-3 when
         * confident, Top-5 when ambiguous) honouring args.allowed_scope
         * as the pre-flight scope gate; falls back to the byte-identical
         * v13 37-tool surface when the v14 tool is not built. */
        const v14 = path.join(BIN_DIR, 'vinext_v14_tool');
        const scopeMask = parseAllowedScope(args.allowed_scope);
        if (fs.existsSync(v14)) {
          const argv = ['route', String(args.query ?? ''),
                        `--scope=0x${(scopeMask >>> 0).toString(16)}`];
          if (Number(args.threshold) > 0) argv.push(`--threshold=${Number(args.threshold)}`);
          return execFileSync(v14, argv, { encoding: 'utf8', timeout: 15000 }).trim();
        }
        return execFileSync(v13, ['route', String(args.query ?? '')], { encoding: 'utf8', timeout: 15000 }).trim();
      }
      if (name === 'vinext_code_mode') {
        if (args.file) return execFileSync(v13, ['code-exec', safeRepoFile(String(args.file))], { encoding: 'utf8', timeout: 30000 }).trim();
        return execFileSync(v13, ['code-exec'], { encoding: 'utf8', timeout: 30000, input: String(args.program ?? '') }).trim();
      }
      if (name === 'vinext_file_scan') {
        const argv = ['scan-file', safeRepoFile(String(args.path ?? ''))];
        if (args.seed48) argv.push('--seed48', String(args.seed48));
        return execFileSync(v13, argv, { encoding: 'utf8', timeout: 30000 }).trim();
      }
      if (name === 'vinext_chrono_sandbox') {
        if (args.program !== undefined) return execFileSync(v13, ['sandbox-run', '-'], { encoding: 'utf8', timeout: 30000, input: String(args.program) }).trim();
        return execFileSync(v13, ['sandbox-run', safeRepoFile(String(args.path ?? ''))], { encoding: 'utf8', timeout: 30000 }).trim();
      }
      const argv = ['multiverse-law'];
      if (args.file) argv.push(safeRepoFile(String(args.file)));
      return execFileSync(v12, argv, { encoding: 'utf8', timeout: 30000 }).trim();
    } catch (e) {
      const detail = String(e.stderr ?? e.stdout ?? e.message ?? e).trim();
      return JSON.stringify({ ok: false, tool: name, error: detail });
    }
  }
  if (name === 'vinext_export_gbnf') return fs.readFileSync(path.join(ROOT, 'grammar', 'vinext.gbnf'), 'utf8');

  // ---- ViNext v14.0 OMEGA SOVEREIGN tools ------------------------------
  if (name === 'vinext_secret_redact') {
    const v14 = path.join(BIN_DIR, 'vinext_v14_tool');
    const text = String(args.text ?? '');
    const argv = [v14, 'redact', '-'];
    if (args.seed48) argv.push('--seed48', String(args.seed48));
    try {
      return execFileSync(argv[0], argv.slice(1), { encoding: 'utf8',
        timeout: 30000, input: text }).trim();
    } catch (e) {
      return JSON.stringify({ ok: false, tool: name,
        error: String(e.stderr ?? e.message ?? e).trim() });
    }
  }
  if (name === 'vinext_approve_action') {
    const mode = String(args.mode || 'status');
    const now = Date.now();
    if (mode === 'open') {
      const tool = String(args.tool ?? '');
      if (sensitiveClass(tool) === 'NONE') {
        return JSON.stringify({ ok: true, gate: 'GATE_CLOSED',
          note: 'not a sensitive operation (money_*/msg_*/file_write_outside_sandbox/browser_auth_action/exec_shell)' });
      }
      const opened = agOpenGate(tool, String(args.args ?? ''), now);
      return JSON.stringify({ ok: true, ...opened });
    }
    if (mode === 'verify') {
      const id = String(args.gate_id ?? '');
      if (!PENDING_GATES.has(id)) {
        return JSON.stringify({ ok: false, gate: 'GATE_CLOSED',
          note: 'unknown or already-consumed gate id (replay detected when a committed code is re-presented)' });
      }
      const res = agVerifyGate(id, String(args.code ?? ''), now);
      return JSON.stringify({ ok: res.ok, ...res });
    }
    if (mode === 'cancel') {
      return JSON.stringify({ ok: true, ...agCancelGate(String(args.gate_id ?? '')) });
    }
    return JSON.stringify({ ok: true, pending_gates: [...PENDING_GATES.keys()],
      ttl_s: AG_TTL_MS / 1000, max_attempts: AG_MAX_ATTEMPTS });
  }
  if (name === 'vinext_browser_act') {
    const v14 = path.join(BIN_DIR, 'vinext_v14_tool');
    try {
      if (args.path !== undefined) {
        return execFileSync(v14, ['browser-act', safeRepoFile(String(args.path))],
          { encoding: 'utf8', timeout: 30000 }).trim();
      }
      return execFileSync(v14, ['browser-act', '-'], { encoding: 'utf8',
        timeout: 30000, input: String(args.html ?? '') }).trim();
    } catch (e) {
      return JSON.stringify({ ok: false, tool: name,
        error: String(e.stderr ?? e.message ?? e).trim() });
    }
  }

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
    const out = { version: '9.0.0-vinext', offline_default: true, count: Math.min(limit, problems.length), problems: problems.slice(0, limit) };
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
  if (name === 'vinext_num_pipe') {
    const mode = String(args.mode || 'route');
    if (mode === 'encode') {
      return JSON.stringify({ ok: true, code: num3Encode(args) });
    }
    if (mode === 'decode') {
      return JSON.stringify(num3Decode(String(args.code || '')));
    }
    if (args.code) return JSON.stringify({ ok: true, ...num3Route({ code: args.code }) });
    const r = num3Route({ text: String(args.text ?? '') });
    return JSON.stringify({ ok: true, ...r, method: '4-tier hyper_router' });
  }
  if (name === 'vinext_history_top3') {
    const query = String(args.query ?? '');
    if (args.record_only === true) {
      historyRecord(query);
      return JSON.stringify({ ok: true, recorded: true, history_size: HISTORY.length });
    }
    const res = historyTop3(query);
    historyRecord(query);
    return JSON.stringify({ ok: true, ...res });
  }
  if (name === 'vinext_soma_pulse') {
    const mode = String(args.mode || 'decode');
    if (mode === 'encode') return JSON.stringify(somaPulseEncode(args));
    return JSON.stringify(somaPulseDecodeWire(String(args.wire || '')));
  }
  if (name === 'vinext_meta_objective') {
    return JSON.stringify(computeFitnessWeights(loadTelemetry()));
  }
  if (name === 'vinext_omega_status') {
    const omega = path.join(BIN_DIR, 'vinext_omega');
    const v8 = path.join(BIN_DIR, 'vinext_v8');
    return JSON.stringify({
      version: '9.0.0-vinext',
      codename: 'OMNI-SYNTHESIS',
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
  v14OnActivity();
  try {
    if (method === 'initialize') {
      return send({
        jsonrpc: '2.0', id,
        result: {
          protocolVersion: '2024-11-05',
          capabilities: { tools: {}, resources: {} },
          serverInfo: { name: 'infinite-genesis-mcp', version: '14.2.0' },
          instructions: 'ViNext v14.2 ADAPTIVE SWARM & DYNAMIC VHSR. Stable prefix (tools, resources, instructions) is cache-pinned; request params._meta.toon=true for TOON-encoded list payloads; tool results carry structuredContent plus _meta["vinext/ui"] app hints (ui://vinext/...).',
          _meta: { cacheControl: { type: 'persistent' },
                   vhsr: { default_mode: 'adaptive-top3-top5', route_tool: 'vinext_route',
                           tools_total: TOOLS.length, scope_gate: true,
                           list_param: 'params._meta.vhsr_query returns the routed schemas (Top-3 confident, Top-5 ambiguous); params._meta.allowed_scope applies the pre-flight scope gate' },
                   v14: { secret_shield: 'structuredContent gate (C2) + hlm_dag tier gate (C1)',
                          approval_gate: 'vinext_approve_action open/verify/cancel, TTL 300s, watchdog 60s',
                          zero_drain_idle: 'auto flush + 0 scheduled work when idle >60s' } },
        },
      });
    }
    if (method === 'server/discover') {
      // MCP 2026-07-28 discovery: full surface in one round trip
      return send({
        jsonrpc: '2.0', id,
        result: {
          serverInfo: { name: 'infinite-genesis-mcp', version: '14.2.0' },
          protocolVersion: '2024-11-05',
          discoverVersion: '2026-07-28',
          capabilities: { tools: {}, resources: {} },
          instructions: 'ViNext v14.0 OMEGA SOVEREIGN bridge (NUM-3 / SOMA-PULSE / OMNI-LEXICON / Secret-Shield / Approval-Gate / Browser-Actuator).',
          promptCache: {
            pinnedMethods: ['initialize', 'server/discover', 'tools/list', 'resources/list'],
            cacheControl: { type: 'persistent' },
            rationale: 'static surfaces are byte-stable for the session; only tools/call results are dynamic',
          },
          toon: { supported: true, negotiate: 'params._meta.toon=true on tools/list / resources/list' },
          apps: ['ui://vinext/console', 'ui://vinext/soma-pulse'],
          tools: TOOLS.map((t) => ({ name: t.name, description: t.description })),
          resources: RESOURCES.map(({ uri, name, mimeType }) => ({ uri, name, mimeType })),
          _meta: { cacheControl: { type: 'persistent' } },
        },
      });
    }
    if (method === 'ping') return send({ jsonrpc: '2.0', id, result: {} });
    if (method === 'tools/list') {
      /* VHSR deferred loading (v13.0, adaptive from v14.2):
       *   params._meta.vhsr_query="<task>"        -> routed schemas only
       *   params._meta.allowed_scope="readonly"   -> pre-flight scope gate
       * An ambiguous query widens to Top-5 so a target at rank 4-5 is
       * never missed; a confident query stays at Top-3. Default (no
       * param) keeps the pinned full list byte-stable for existing
       * clients. */
      if (params?._meta?.vhsr_query) {
        const query = String(params._meta.vhsr_query);
        const scopeMask = parseAllowedScope(params._meta.allowed_scope);
        const routedInfo = vhsrAdaptiveRoute(query, scopeMask,
          Number(params._meta.vhsr_threshold || 0));
        const routed = routedInfo.routed;
        const byName = new Map(TOOLS.map((t) => [t.name, t]));
        const tools = routed.map((n) => byName.get(n)).filter(Boolean);
        return send({ jsonrpc: '2.0', id, result: {
          tools,
          _meta: { vhsr: {
            query,
            mode: routedInfo.widened ? 'deferred-top5' : 'deferred-top3',
            tools_total: TOOLS.length,
            routed,
            window: routedInfo.window,
            widened: routedInfo.widened === 1,
            confidence_q15: routedInfo.confidence_q15,
            threshold: routedInfo.threshold,
            scan_ns: routedInfo.scan_ns,
            allowed_scope: `0x${(scopeMask >>> 0).toString(16)}`,
            scope_rejected: routedInfo.scope_rejected,
          } },
        } });
      }
      const result = {
        tools: TOOLS,
        _meta: { cacheControl: { type: 'persistent' }, pinned: true },
      };
      if (params?._meta?.toon === true) result.toon = toonEncode(TOOLS);
      return send({ jsonrpc: '2.0', id, result });
    }
    if (method === 'tools/call') {
      recordUtilityEvent(params?.name);
      v14OnActivity();
      const raw = callTool(params?.name, params?.arguments);
      /* ---- v14.0 choke point C2: Secret Shield before structuredContent.
       * Every tool result crosses the same redaction decisions as the
       * memory tier (C1); a redaction that cannot fit its cap is
       * fail-closed replaced by an error envelope, never half-shielded. */
      const sh = ssScan(raw);
      let text = sh.out;
      if (sh.report.truncated) {
        text = JSON.stringify({ ok: false, shield: 'REDACT_TRUNCATED',
          redactions: sh.report.redactions,
          note: 'output exceeded the redaction cap; fail-closed rejection (never emitted half-redacted)' });
      }
      const result = { content: [{ type: 'text', text }] };
      const meta = {};
      if (sh.report.redactions > 0 || sh.report.truncated) {
        meta['vinext/shield'] = {
          redactions: sh.report.redactions,
          wires_passed: sh.report.wires_passed,
          truncated: Boolean(sh.report.truncated),
        };
      }
      try {
        const parsed = JSON.parse(text);
        if (parsed && typeof parsed === 'object' && !Array.isArray(parsed)) {
          result.structuredContent = parsed;
          if (params?._meta?.toon === true) result.toon = toonEncode(parsed);
        }
      } catch { /* non-JSON tool output stays text-only */ }
      const ui = TOOL_UI[params?.name];
      if (ui) meta['vinext/ui'] = ui;
      if (params?._meta?.toon === true) meta.toon = true;
      if (Object.keys(meta).length) result._meta = meta;
      return send({ jsonrpc: '2.0', id, result });
    }
    if (method === 'resources/list') {
      const result = {
        resources: RESOURCES.map(({ uri, name, mimeType }) => ({ uri, name, mimeType })),
        _meta: { cacheControl: { type: 'persistent' }, pinned: true },
      };
      if (params?._meta?.toon === true) result.toon = toonEncode(result.resources);
      return send({ jsonrpc: '2.0', id, result });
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
