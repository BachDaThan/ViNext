#!/usr/bin/env node
// ViNext v4.0 — Dual-Surface Isomorphic V-Wire <-> Vietnamese/English Formatter
// Preserves exact Omni-LIR AST & compiled ELF64 SHA-256 identity.
// Note: string literals, char literals, and // comments are preserved verbatim.
import crypto from 'node:crypto';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');

const TO_WIRE = new Map([
  ['hàm', 'fn'], ['ham', 'fn'], ['function', 'fn'],
  ['biến', 'let'], ['bien', 'let'], ['cho', 'let'],
  ['toàn_cục', 'global'], ['toancuc', 'global'],
  ['hằng', 'const'], ['hang', 'const'],
  ['cấu_trúc', 'struct'], ['cautruc', 'struct'],
  ['nhập', 'import'], ['nhap', 'import'],
  ['nếu', 'if'], ['neu', 'if'],
  ['ngược_lại', 'el'], ['nguoclai', 'el'], ['else', 'el'],
  ['trong_khi', 'while'], ['trongkhi', 'while'], ['khi', 'while'],
  ['lặp', 'for'], ['lap', 'for'],
  ['trả_về', 'ret'], ['trave', 'ret'], ['return', 'ret'],
  ['dừng', 'break'], ['dung', 'break'],
  ['tiếp_tục', 'continue'], ['tieptuc', 'continue'],
  ['đảm_bảo', 'require'], ['dambao', 'require'],
  ['bảo_vệ', 'try'], ['bao_ve', 'try'],
  ['phục_hồi', 'recover'], ['phuc_hoi', 'recover'],
  ['đúng', 'true'],
  ['sai', 'false'],
  ['rỗng', 'null'], ['rong', 'null'],
  ['mảng', 'array'],
]);

const TO_VI = new Map([
  ['fn', 'hàm'],
  ['let', 'biến'],
  ['mut', 'biến'],
  ['global', 'toàn_cục'],
  ['const', 'hằng'],
  ['struct', 'cấu_trúc'],
  ['import', 'nhập'],
  ['if', 'nếu'],
  ['el', 'ngược_lại'], ['else', 'ngược_lại'],
  ['while', 'trong_khi'],
  ['for', 'lặp'],
  ['ret', 'trả_về'], ['return', 'trả_về'],
  ['break', 'dừng'],
  ['continue', 'tiếp_tục'],
  ['require', 'đảm_bảo'],
  ['try', 'bảo_vệ'],
  ['recover', 'phục_hồi'],
  ['true', 'đúng'],
  ['false', 'sai'],
  ['null', 'rỗng'],
  ['array', 'mảng'],
]);

function isIdentChar(ch) {
  if (!ch) return false;
  const cp = ch.codePointAt(0);
  return cp >= 128 || (cp >= 48 && cp <= 57) || (cp >= 65 && cp <= 90) || (cp >= 97 && cp <= 122) || cp === 95;
}

function rewriteTokens(line, map, mode) {
  // Strip comments while preserving them verbatim
  let code = line;
  let comment = '';
  let inStr = 0;
  for (let i = 0; i < line.length; i++) {
    const c = line[i];
    if (inStr) {
      if (c === '\\') { i++; continue; }
      if (c.charCodeAt(0) === inStr) inStr = 0;
      continue;
    }
    if (c === '"' || c === "'") { inStr = c.charCodeAt(0); continue; }
    if (c === '/' && line[i + 1] === '/') {
      code = line.slice(0, i);
      comment = line.slice(i);
      break;
    }
  }
  let out = '';
  inStr = 0;
  let i = 0;
  while (i < code.length) {
    const c = code[i];
    if (inStr) {
      out += c;
      if (c === '\\' && i + 1 < code.length) { out += code[++i]; }
      else if (c.charCodeAt(0) === inStr) inStr = 0;
      i++;
      continue;
    }
    if (c === '"' || c === "'") { inStr = c.charCodeAt(0); out += c; i++; continue; }
    if (mode === 'wire' && c === '&' && code[i + 1] === '&') { out += ' and '; i += 2; continue; }
    if (mode === 'wire' && c === '|' && code[i + 1] === '|') { out += ' or '; i += 2; continue; }
    if (isIdentChar(c) && !(c >= '0' && c <= '9')) {
      let j = i;
      while (j < code.length && isIdentChar(code[j])) j++;
      const tok = code.slice(i, j);
      if (mode === 'vi' && tok === 'and') out += '&&';
      else if (mode === 'vi' && tok === 'or') out += '||';
      else out += map.get(tok) ?? tok;
      i = j;
      continue;
    }
    out += c;
    i++;
  }
  // Collapse double spaces inserted around `and`/`or` outside strings
  out = out.replace(/  +/g, ' ');
  return { code: out, comment };
}

function isWireSource(src) {
  const first = src.replace(/^\uFEFF/, '').trimStart();
  if (first.startsWith('// @wire')) return true;
  // Heuristic: uses colon-terminated block header and no curly braces outside strings
  return /^(?:fn|if|el|while|for|struct)\b[^"]*:\s*$/m.test(src) && !/[{}]/.test(src.replace(/"(?:\\.|[^"])*"/g, ''));
}

// Convert indented V-Wire source into canonical brace-delimited source (matching genesis0.c)
export function desugarWireToBraces(src) {
  const lines = src.replace(/\r\n/g, '\n').split('\n');
  const stack = [0];
  const out = [];
  for (const raw of lines) {
    let ind = 0;
    while (ind < raw.length && (raw[ind] === ' ' || raw[ind] === '\t')) {
      ind += raw[ind] === '\t' ? 4 : 1;
    }
    const trimmed = raw.trim();
    if (!trimmed || trimmed === '// @wire' || trimmed.startsWith('//')) {
      if (trimmed && trimmed !== '// @wire') out.push(raw);
      continue;
    }
    while (stack.length > 1 && ind < stack[stack.length - 1]) {
      stack.pop();
      out.push(' '.repeat(stack[stack.length - 1]) + '}');
    }
    const opens = trimmed.endsWith(':');
    const body = opens ? trimmed.slice(0, -1).trimEnd() : trimmed;
    if (opens) {
      out.push(' '.repeat(ind) + body + ' {');
      stack.push(ind + 2);
    } else if (/^[a-zA-Z_][a-zA-Z0-9_]*$/.test(body.split(/\s+/)[0]) &&
               !body.endsWith(';') && !body.endsWith('{') && !body.endsWith('}')) {
      out.push(' '.repeat(ind) + body + ';');
    } else {
      out.push(' '.repeat(ind) + body + (body.endsWith(';') || body.endsWith('{') || body.endsWith('}') ? '' : ';'));
    }
  }
  while (stack.length > 1) {
    stack.pop();
    out.push(' '.repeat(stack[stack.length - 1]) + '}');
  }
  return out.join('\n') + '\n';
}

// Split inline `{ stmt; stmt; }` into multi-line brace form for clean indentation conversion
function expandInlineBraces(src) {
  let out = '';
  let inStr = 0;
  for (let i = 0; i < src.length; i++) {
    const c = src[i];
    if (inStr) {
      out += c;
      if (c === '\\' && i + 1 < src.length) out += src[++i];
      else if (c.charCodeAt(0) === inStr) inStr = 0;
      continue;
    }
    if (c === '"' || c === "'") { inStr = c.charCodeAt(0); out += c; continue; }
    if (c === '/' && src[i + 1] === '/') {
      const nl = src.indexOf('\n', i);
      if (nl < 0) { out += src.slice(i); break; }
      out += src.slice(i, nl + 1);
      i = nl;
      continue;
    }
    if (c === '{') { out += '{\n'; continue; }
    if (c === '}') { out += '\n}\n'; continue; }
    out += c;
  }
  // Also merge `} else` / `} el` / `} ngược_lại` / `} recover`
  return out.replace(/}\s*\n\s*(else|el|ngược_lại|recover|phục_hồi)\b/g, '}\n$1');
}

export function viToWire(src) {
  const braced = isWireSource(src) ? desugarWireToBraces(src) : src;
  const lines = expandInlineBraces(braced.replace(/\r\n/g, '\n')).split('\n');
  const out = ['// @wire'];
  let depth = 0;
  for (const raw of lines) {
    const t = raw.trim();
    if (!t || t === '// @wire') continue;
    if (t === '}') { depth = Math.max(0, depth - 1); continue; }
    if (t.startsWith('//')) { out.push('  '.repeat(depth) + t); continue; }
    let { code, comment } = rewriteTokens(t, TO_WIRE, 'wire');
    code = code.trim();
    if (!code) { if (comment) out.push('  '.repeat(depth) + comment); continue; }
    if (code.endsWith('{')) {
      const head = code.slice(0, -1).trimEnd();
      out.push('  '.repeat(depth) + head + ':' + (comment ? ' ' + comment : ''));
      depth++;
    } else {
      if (code.endsWith(';')) code = code.slice(0, -1).trimEnd();
      // Preserve struct fields & statements cleanly
      out.push('  '.repeat(depth) + code + (comment ? ' ' + comment : ''));
    }
  }
  return out.join('\n') + '\n';
}

export function wireToVi(src) {
  const braced = isWireSource(src) ? desugarWireToBraces(src) : src;
  const lines = braced.replace(/\r\n/g, '\n').split('\n');
  const out = [];
  for (const raw of lines) {
    const lead = raw.match(/^\s*/)[0];
    const t = raw.trim();
    if (!t) { out.push(''); continue; }
    if (t === '// @wire') continue;
    const { code, comment } = rewriteTokens(t, TO_VI, 'vi');
    out.push(lead + code.trim() + (comment ? (code.trim() ? ' ' : '') + comment : ''));
  }
  return out.join('\n').replace(/\n{3,}/g, '\n\n').trim() + '\n';
}

export function estimateBpeTokens(text) {
  // Approximate cl100k_base/o200k_base token count (ASCII ~4 chars/tok, UTF-8 multi-byte ~1.5 tok/char)
  let toks = 0;
  const parts = text.match(/[\p{L}_]+|\d+|[^\s\p{L}\d_]/gu) || [];
  for (const p of parts) {
    const nonAscii = [...p].filter((ch) => ch.codePointAt(0) >= 128).length;
    if (nonAscii > 0) toks += Math.max(1, Math.ceil(p.length * 1.15 + nonAscii * 0.7));
    else toks += Math.max(1, Math.ceil(p.length / 4));
  }
  return toks;
}

export function verifyIsomorphic(src, compilerPath) {
  const cc = compilerPath || path.join(ROOT, 'build', 'genesis_compiler');
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vn-iso-'));
  try {
    const vi = wireToVi(src);
    const wire = viToWire(vi);
    const viP = path.join(dir, 'a.vn');
    const wP = path.join(dir, 'b.vnw');
    const viB = path.join(dir, 'a.bin');
    const wB = path.join(dir, 'b.bin');
    fs.writeFileSync(viP, vi, 'utf8');
    fs.writeFileSync(wP, wire, 'utf8');
    execFileSync(cc, [viP, '-o', viB, '--tiny'], { stdio: ['ignore', 'pipe', 'pipe'] });
    execFileSync(cc, [wP, '-o', wB, '--tiny', '--wire'], { stdio: ['ignore', 'pipe', 'pipe'] });
    const ha = crypto.createHash('sha256').update(fs.readFileSync(viB)).digest('hex');
    const hb = crypto.createHash('sha256').update(fs.readFileSync(wB)).digest('hex');
    const viTok = estimateBpeTokens(vi);
    const wTok = estimateBpeTokens(wire);
    return {
      isomorphic: ha === hb,
      sha256_vi: ha,
      sha256_wire: hb,
      bytes_vi_src: Buffer.byteLength(vi),
      bytes_wire_src: Buffer.byteLength(wire),
      tokens_vi_est: viTok,
      tokens_wire_est: wTok,
      token_savings_pct: Number(((1 - wTok / Math.max(1, viTok)) * 100).toFixed(1)),
      wire,
      vi,
    };
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

export function loadDslRegistry() {
  const p = path.join(__dirname, 'dsl_registry.json');
  if (!fs.existsSync(p)) return [];
  try { return JSON.parse(fs.readFileSync(p, 'utf8')).keywords || []; } catch { return []; }
}

function mapOutsideStrings(line, fn) {
  let out = '', buf = '', inStr = 0, comment = '';
  for (let i = 0; i < line.length; i++) {
    const c = line[i];
    if (inStr) {
      out += c;
      if (c === '\\' && i + 1 < line.length) out += line[++i];
      else if (c.charCodeAt(0) === inStr) inStr = 0;
    } else if (c === '"' || c === "'") {
      out += fn(buf); buf = '';
      inStr = c.charCodeAt(0); out += c;
    } else if (c === '/' && line[i + 1] === '/') {
      comment = line.slice(i); break;
    } else {
      buf += c;
    }
  }
  return out + fn(buf) + comment;
}

// 1-to-1 reversible evolved DSL keyword expansion/contraction (canonical <-> wire/vi)
export function contractDsl(src, surface = 'wire') {
  const kws = loadDslRegistry();
  return src.split('\n').map((line) => mapOutsideStrings(line, (seg) => {
    let s = seg;
    for (const k of kws) {
      const repl = surface === 'vi' ? k.vi : k.wire;
      const esc = k.canonical.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
      const re = new RegExp(`(?<![A-Za-z0-9_\\u0080-\\uffff])${esc}`, 'g');
      s = s.replace(re, repl);
    }
    return s;
  })).join('\n');
}

export function expandDsl(src, surface = 'wire') {
  const kws = loadDslRegistry();
  return src.split('\n').map((line) => mapOutsideStrings(line, (seg) => {
    let s = seg;
    for (const k of kws) {
      const tok = surface === 'vi' ? k.vi : k.wire;
      const esc = tok.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
      const re = new RegExp(`(?<![A-Za-z0-9_\\u0080-\\uffff])${esc}(?![A-Za-z0-9_\\u0080-\\uffff])`, 'g');
      s = s.replace(re, k.canonical);
    }
    return s;
  })).join('\n');
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const args = process.argv.slice(2);
  let mode = 'wire', inPath = null, outPath = null, check = false;
  for (let i = 0; i < args.length; i++) {
    if (args[i] === '--wire') mode = 'wire';
    else if (args[i] === '--vi') mode = 'vi';
    else if (args[i] === '--check-iso') check = true;
    else if (args[i] === '-o' && i + 1 < args.length) outPath = args[++i];
    else if (!inPath) inPath = args[i];
  }
  if (!inPath) {
    console.error('Usage: vwire.mjs <--wire|--vi|--check-iso> <file.vn|file.vnw> [-o out]');
    process.exit(2);
  }
  const src = fs.readFileSync(inPath, 'utf8');
  if (check) {
    const r = verifyIsomorphic(src);
    console.log(JSON.stringify({ isomorphic: r.isomorphic, sha256_vi: r.sha256_vi, sha256_wire: r.sha256_wire, token_savings_pct: r.token_savings_pct }));
    process.exit(r.isomorphic ? 0 : 1);
  }
  const res = mode === 'wire' ? viToWire(src) : wireToVi(src);
  if (outPath) fs.writeFileSync(outPath, res, 'utf8');
  else process.stdout.write(res);
}
