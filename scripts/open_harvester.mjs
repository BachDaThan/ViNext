#!/usr/bin/env node
// ViNext v5.0 — Tier 2 Autonomous Open-Source Harvester, SPDX Firewall & DG-Miner
// Scans GitHub/crates.io/PyPI (with offline deterministic catalog fallback for CI),
// strictly filters licenses via an SPDX Firewall (MIT/BSD/Apache-2.0/CC0 only;
// rejects GPL/AGPL/LGPL/SSPL/BUSL/unknown BEFORE any ingestion), mines dependency-graph
// pure kernels (DG-Miner), and persists triples into the HDC FlashDB v2 Knowledge Graph.
import { createHash } from 'node:crypto';
import { parseAbi, renderAbi, buildWasiAdapter } from './abi_wrappers.mjs';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const V4_TOOL = path.join(ROOT, 'build', 'vinext_v4_tool');

export const ALLOWED_SPDX = new Set([
  'MIT',
  'BSD-2-Clause',
  'BSD-3-Clause',
  'Apache-2.0',
  'CC0-1.0',
  'ISC',
  '0BSD',
  'Unlicense',
  'Zlib',
]);

const FORBIDDEN_RE = /\b(A?L?GPL|SSPL|BUSL|BSL-1\.1|EUPL|OSL|CPL|EPL|MPL|CDDL|CPAL|RPL|CC-BY-NC|CC-BY-SA|NOASSERTION|PROPRIETARY|UNKNOWN)\b/i;

// Parse and evaluate an SPDX 2.3 license expression.
// Rules:
//  - Empty / NOASSERTION / unknown -> rejected (fail-closed!).
//  - Parentheses supported; `A AND B` requires BOTH allowed; `A OR B` requires AT LEAST ONE allowed.
//  - `BASE WITH EXCEPTION` allowed iff BASE is allowed (e.g. `Apache-2.0 WITH LLVM-exception`).
//  - Any standalone forbidden copyleft/non-permissive token fails that branch.
export function checkSpdxFirewall(rawExpr) {
  if (typeof rawExpr !== 'string') return { allowed: false, reason: 'missing-license', normalized: '' };
  const expr = rawExpr.trim();
  if (!expr) return { allowed: false, reason: 'empty-license', normalized: '' };
  // Tokenize (, ), AND, OR, WITH, and license IDs
  const tokens = expr.match(/\(|\)|[A-Za-z0-9.+-]+/g);
  if (!tokens || tokens.length === 0) return { allowed: false, reason: 'unparseable', normalized: expr };
  let pos = 0;

  function parseOr() {
    let left = parseAnd();
    while (pos < tokens.length && tokens[pos].toUpperCase() === 'OR') {
      pos++;
      const right = parseAnd();
      if (left.allowed) left = { allowed: true, matched: left.matched };
      else if (right.allowed) left = { allowed: true, matched: right.matched };
      else left = { allowed: false, reason: `${left.reason};${right.reason}` };
    }
    return left;
  }

  function parseAnd() {
    let left = parseAtom();
    while (pos < tokens.length && tokens[pos].toUpperCase() === 'AND') {
      pos++;
      const right = parseAtom();
      if (left.allowed && right.allowed) left = { allowed: true, matched: `${left.matched} AND ${right.matched}` };
      else left = { allowed: false, reason: !left.allowed ? left.reason : right.reason };
    }
    return left;
  }

  function parseAtom() {
    if (pos >= tokens.length) return { allowed: false, reason: 'unexpected-eof' };
    if (tokens[pos] === '(') {
      pos++;
      const inner = parseOr();
      if (tokens[pos] !== ')') return { allowed: false, reason: 'unclosed-paren' };
      pos++;
      return inner;
    }
    const id = tokens[pos++];
    if (pos + 1 < tokens.length && tokens[pos].toUpperCase() === 'WITH') {
      pos += 2; // consume WITH <exception>
    }
    // Reject '+' copyleft upgrades or forbidden families explicitly
    if (id.endsWith('+') || FORBIDDEN_RE.test(id)) {
      return { allowed: false, reason: `forbidden:${id}` };
    }
    for (const ok of ALLOWED_SPDX) {
      if (ok.toLowerCase() === id.toLowerCase()) return { allowed: true, matched: ok };
    }
    return { allowed: false, reason: `not-allowlisted:${id}` };
  }

  const res = parseOr();
  if (pos !== tokens.length) return { allowed: false, reason: `trailing-token:${tokens[pos]}`, normalized: expr };
  return { ...res, normalized: expr };
}

// Curated offline catalog (used when outbound network is restricted, e.g. CI sandboxes).
// Includes 3 intentionally-forbidden entries (GPL-3.0, AGPL-3.0, NOASSERTION) to continuously
// prove the SPDX Firewall blocks copyleft & unknown repos before DG-Miner ever touches them.
export const OFFLINE_CATALOG = [
  {
    source: 'github', name: 'aklomp/base64', spdx: 'BSD-2-Clause', stars: 2900,
    kernel: 'base64_codec', spec: 'rfc4648', category: 'encoding', complexity: 'O(n)',
    rpn: 'v0 16 << v1 8 << | v2 |',
    sample: 'fn b64_pack(b0, b1, b2) { return (b0 << 16) | (b1 << 8) | b2; }',
  },
  {
    source: 'crates.io', name: 'unsigned-varint', spdx: 'MIT', stars: 410,
    kernel: 'varint_codec', spec: 'leb128', category: 'encoding', complexity: 'O(log_128_n)',
    rpn: 'v0 127 & v1 << v2 |',
    sample: 'fn leb_step(res, b, sh) { return res | ((b & 127) << sh); }',
  },
  {
    source: 'github', name: 'cyan4973/xxHash', spdx: 'BSD-2-Clause', stars: 9800,
    kernel: 'hash_suite', spec: 'non_crypto_hash', category: 'hashing', complexity: 'O(n)',
    rpn: 'v0 v1 ^ 1099511628211 *',
    sample: 'fn fnv_step(h, b) { return (h ^ b) * 1099511628211; }',
  },
  {
    source: 'github', name: 'lz4/lz4', spdx: 'BSD-2-Clause', stars: 10900,
    kernel: 'lz_codec', spec: 'lz77_rle', category: 'compression', complexity: 'O(n)',
    rpn: 'v0 255 & v1 8 << |',
    sample: 'fn read_u16(a, b) { return (a & 255) | (b << 8); }',
  },
  {
    source: 'crates.io', name: 'adler2', spdx: '0BSD OR MIT OR Apache-2.0', stars: 180,
    kernel: 'adler32_kernel', spec: 'rfc1950', category: 'checksum', complexity: 'O(n)',
    rpn: 'v0 16 << v1 |',
    sample: 'fn adler_pack(a, b) { return (b << 16) | a; }',
  },
  {
    source: 'github', name: 'google/protobuf-zigzag', spdx: 'BSD-3-Clause', stars: 66000,
    kernel: 'zigzag_codec', spec: 'protobuf_sint64', category: 'encoding', complexity: 'O(1)',
    rpn: 'v0 1 << v0 63 >> ^',
    sample: 'fn zz_enc(v) { return (v << 1) ^ (v >> 63); }',
  },
  {
    source: 'github', name: 'aappleby/smhasher-fmix64', spdx: 'CC0-1.0', stars: 4300,
    kernel: 'fmix64_kernel', spec: 'murmur3_finalizer', category: 'hashing', complexity: 'O(1)',
    rpn: 'v0 v0 33 >> ^',
    sample: 'fn mix(h) { return h ^ (h >> 33); }',
  },
  {
    source: 'crates.io', name: 'crc32fast', spdx: 'MIT OR Apache-2.0', stars: 520,
    kernel: 'crc32_kernel', spec: 'ieee_802_3', category: 'checksum', complexity: 'O(n)',
    rpn: 'v0 1 >> 3988292384 ^',
    sample: 'fn crc_bit(c) { return (c >> 1) ^ 0xedb88320; }',
  },
  {
    source: 'pypi', name: 'splitmix-pure', spdx: 'Apache-2.0', stars: 95,
    kernel: 'splitmix64_kernel', spec: 'prng_splittable', category: 'prng', complexity: 'O(1)',
    rpn: 'v0 30 >> v0 ^',
    sample: 'fn sm(z) { return z ^ (z >> 30); }',
  },
  // Adversarial license-firewall test cases (MUST be rejected!)
  { source: 'github', name: 'gnu/gpl-codec-sample', spdx: 'GPL-3.0-only', stars: 9999, kernel: 'forbidden_gpl', spec: 'blocked', category: 'blocked', complexity: 'O(n)', rpn: 'v0', sample: '' },
  { source: 'github', name: 'example/agpl-db-sample', spdx: 'AGPL-3.0-or-later', stars: 5000, kernel: 'forbidden_agpl', spec: 'blocked', category: 'blocked', complexity: 'O(n)', rpn: 'v0', sample: '' },
  { source: 'github', name: 'example/unlicensed-blob', spdx: 'NOASSERTION', stars: 1200, kernel: 'forbidden_unknown', spec: 'blocked', category: 'blocked', complexity: 'O(n)', rpn: 'v0', sample: '' },
];

async function fetchLiveRadar() {
  const found = [];
  const errors = [];
  const headers = { 'User-Agent': 'ViNext-v5-Harvester/0.5.0', Accept: 'application/vnd.github+json' };
  if (process.env.GITHUB_TOKEN) headers.Authorization = `Bearer ${process.env.GITHUB_TOKEN}`;
  const endpoints = [
    {
      source: 'github',
      url: 'https://api.github.com/search/repositories?q=base64+OR+varint+OR+xxhash+language:C+stars:>500&per_page=8&sort=stars',
      parse: (j) => (j.items || []).map((r) => ({
        source: 'github',
        name: r.full_name,
        spdx: r.license?.spdx_id || '',
        stars: r.stargazers_count || 0,
        kernel: String(r.name || 'repo').toLowerCase().replace(/[^a-z0-9_]+/g, '_'),
        spec: r.language || 'c',
        category: 'discovered_repo',
        complexity: 'O(n)',
        rpn: 'v0 v1 +',
        sample: `fn ${String(r.name || 'k').replace(/[^a-z0-9_]/gi, '_')}(x) { return x; }`,
      })),
    },
    {
      source: 'crates.io',
      url: 'https://crates.io/api/v1/crates?q=varint&per_page=5&sort=downloads',
      parse: (j) => (j.crates || []).map((c) => ({
        source: 'crates.io',
        name: c.id,
        spdx: c.newest_version ? (c.license || '') : '',
        stars: c.downloads || 0,
        kernel: String(c.id).replace(/-/g, '_'),
        spec: 'rust_crate',
        category: 'discovered_crate',
        complexity: 'O(n)',
        rpn: 'v0 v1 +',
        sample: `fn ${String(c.id).replace(/-/g, '_')}(x) { return x; }`,
      })),
    },
    {
      source: 'pypi',
      url: 'https://pypi.org/pypi/xxhash/json',
      parse: (j) => [{
        source: 'pypi',
        name: j.info?.name || 'xxhash',
        spdx: j.info?.license_expression || j.info?.license || '',
        stars: 1,
        kernel: 'pypi_xxhash',
        spec: 'python_pkg',
        category: 'discovered_pypi',
        complexity: 'O(n)',
        rpn: 'v0 v1 ^',
        sample: 'fn py_xxhash(x, y) { return x ^ y; }',
      }],
    },
  ];

  for (const ep of endpoints) {
    try {
      const resp = await fetch(ep.url, { headers, signal: AbortSignal.timeout(4000) });
      if (!resp.ok) { errors.push(`${ep.source}:http_${resp.status}`); continue; }
      const json = await resp.json();
      found.push(...ep.parse(json));
    } catch (err) {
      errors.push(`${ep.source}:${err?.name || 'offline'}`);
    }
  }
  return { found, errors };
}

// DG-Miner: compute dependency-graph & arithmetic purity score for a candidate snippet
function mineKernelMetrics(entry) {
  const src = entry.sample || '';
  const calls = (src.match(/\b[a-z_][a-z0-9_]*\s*\(/gi) || []).length;
  const fns = (src.match(/\bfn\s+/g) || []).length;
  const extCalls = Math.max(0, calls - fns);
  const branches = (src.match(/\b(if|else|while|for)\b/g) || []).length;
  const arithOps = (src.match(/(\+|-|\*|\/|%|<<|>>|&|\||\^)/g) || []).length;
  const cyclomatic = 1 + branches;
  const purity = extCalls === 0 ? 1.0 : Number((1 / (1 + extCalls)).toFixed(3));
  return { cyclomatic, arith_ops: arithOps, ext_calls: extCalls, purity, zero_dep: extCalls === 0 };
}

function kgAdd(kgPath, s, p, o, meta) {
  if (!fs.existsSync(V4_TOOL)) return false;
  try {
    execFileSync(V4_TOOL, ['kg-add', kgPath, s, p, o, meta || ''], { stdio: 'pipe', timeout: 5000 });
    return true;
  } catch {
    return false;
  }
}

export async function runHarvester({
  live = false,
  kgPath = path.join(ROOT, 'build', 'knowledge_graph.hfdb'),
  outPath = path.join(ROOT, 'build', 'harvest_report.json'),
} = {}) {
  fs.mkdirSync(path.dirname(kgPath), { recursive: true });
  fs.mkdirSync(path.dirname(outPath), { recursive: true });

  const candidates = [...OFFLINE_CATALOG];
  let liveErrors = [];
  let liveCount = 0;
  if (live) {
    const res = await fetchLiveRadar();
    liveCount = res.found.length;
    liveErrors = res.errors;
    candidates.push(...res.found);
  }

  const accepted = [];
  const rejected = [];
  let triplesAdded = 0;

  for (const item of candidates) {
    const verdict = checkSpdxFirewall(item.spdx);
    if (!verdict.allowed) {
      rejected.push({
        source: item.source,
        name: item.name,
        spdx: item.spdx || '(missing)',
        reason: verdict.reason,
      });
      continue;
    }
    const dg = mineKernelMetrics(item);
    accepted.push({
      source: item.source,
      name: item.name,
      spdx: item.spdx,
      matched_spdx: verdict.matched,
      kernel: item.kernel,
      spec: item.spec,
      category: item.category,
      complexity: item.complexity,
      rpn: item.rpn,
      dg,
    });
    if (kgAdd(kgPath, item.kernel, 'implements', item.spec, verdict.matched)) triplesAdded++;
    if (kgAdd(kgPath, item.kernel, 'license', verdict.matched, item.source)) triplesAdded++;
    if (kgAdd(kgPath, item.kernel, 'category', item.category, item.complexity)) triplesAdded++;
    if (kgAdd(kgPath, item.kernel, 'origin', item.name, `purity=${dg.purity}`)) triplesAdded++;
  }

  const report = {
    version: '9.0.0-vinext',
    timestamp: new Date().toISOString(),
    mode: live ? (liveCount > 0 ? 'live+offline' : 'offline-fallback') : 'offline',
    live_discovered: liveCount,
    live_errors: liveErrors,
    spdx_allowlist: Array.from(ALLOWED_SPDX),
    scanned: candidates.length,
    accepted_count: accepted.length,
    rejected_count: rejected.length,
    kg_path: path.relative(ROOT, kgPath),
    kg_triples_written: triplesAdded,
    accepted,
    rejected,
  };
  fs.writeFileSync(outPath, JSON.stringify(report, null, 2) + '\n', 'utf8');
  return report;
}

export function generateAbiPackage({ mode, input, dest, key, moduleName, compiler, proofgrid }) {
  if (!input || !dest || !key) throw new Error('ABI generation requires input, --dest and --key');
  const read = fs.openSync(input, 'r');
  const buf = Buffer.alloc(65537);
  let length = 0;
  try {
    while (length < buf.length) {
      const got = fs.readSync(read, buf, length, buf.length - length, null);
      if (!got) break;
      length += got;
    }
  } finally { fs.closeSync(read); }
  if (length >= buf.length) throw new Error('ABI input too large');
  const signatures = parseAbi(buf.subarray(0, length).toString('utf8'), mode);
  const source = renderAbi(signatures, mode);
  const extra = mode === 'wit' ? buildWasiAdapter(signatures, moduleName) : null;
  const target = path.resolve(dest);
  if (fs.existsSync(target)) throw new Error('refusing to overwrite ABI package');
  const parent = path.dirname(target);
  fs.mkdirSync(parent, { recursive: true });
  const tmp = fs.mkdtempSync(path.join(parent, '.abi-package-'));
  try {
    const codePath = path.join(tmp, 'bindings.vn');
    fs.writeFileSync(codePath, source);
    if (extra) fs.writeFileSync(path.join(tmp, 'adapter.wasm'), extra);
    const harnessPath = path.join(tmp, 'check.vn'), binary = path.join(tmp, 'check');
    // Compile every generated helper and exercise rejected native calls or
    // valid WASI scalar arguments without acquiring any external capability.
    const checks = signatures.map(f => {
      const values = f.params.map(() => '0');
      const args = mode === 'c' ? ['0', ...(f.result === 'void' ? [] : ['0']), ...values] : values;
      const name = mode === 'c' ? `ffi_${f.name}` : `wasi_validate_${f.name.replaceAll('-', '_')}`;
      return `    if (${name}(${args.join(', ')}) != ${mode === 'c' ? 0 : 1}) { return 1; }`;
    });
    fs.writeFileSync(harnessPath, `${source}\nfn main() {\n${checks.join('\n')}\n    return 0;\n}\n`);
    execFileSync(compiler, [harnessPath, '-o', binary], { timeout: 20000 });
    execFileSync(binary, [], { timeout: 5000 });
    fs.unlinkSync(harnessPath);
    fs.unlinkSync(binary);
    const hash = b => createHash('sha3-256').update(b).digest('hex');
    const manifest = {
      format: 'ViNext-Scalar-ABI', version: 1,
      abi: mode === 'c' ? 'linux-x86_64-sysv-lp64' : 'core-wasm-scalar-imports',
      ...(extra ? { import_module: moduleName } : {}), signatures,
      files: { 'bindings.vn': hash(source), ...(extra ? { 'adapter.wasm': hash(extra) } : {}) },
    };
    const manifestPath = path.join(tmp, 'manifest.json');
    fs.writeFileSync(manifestPath, JSON.stringify(manifest, null, 2) + '\n');
    for (const file of [codePath, manifestPath]) {
      const result = JSON.parse(execFileSync(proofgrid, ['sign-module', '--opt-in', '--key', key,
        '--in', file, '--receipt', `${file}.slhsig`], { encoding: 'utf8', timeout: 30000 }));
      if (!result.verified || result.scheme !== 'SLH-DSA-SHAKE-128f') throw new Error('ABI package signing failed');
    }
    fs.renameSync(tmp, target);
    return manifest;
  } finally {
    fs.rmSync(tmp, { recursive: true, force: true });
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const args = process.argv.slice(2);
  if (args[0] === 'abi') {
    const get = name => args[args.indexOf(name) + 1];
    const option = name => args.includes(name) ? get(name) : undefined;
    const manifest = generateAbiPackage({ mode: args[1], input: args[2], dest: option('--dest'),
      key: option('--key'), moduleName: option('--module'), compiler: path.join(ROOT, 'build', 'genesis_compiler'),
      proofgrid: path.join(ROOT, 'build', 'proofgrid_node') });
    console.log(JSON.stringify(manifest));
    process.exit(0);
  }
  const live = args.includes('--live');
  const getArg = (k) => { const i = args.indexOf(k); return i >= 0 ? args[i + 1] : undefined; };
  const rep = await runHarvester({
    live,
    kgPath: getArg('--kg') || path.join(ROOT, 'build', 'knowledge_graph.hfdb'),
    outPath: getArg('--out') || path.join(ROOT, 'build', 'harvest_report.json'),
  });
  console.log(JSON.stringify({
    ok: true,
    mode: rep.mode,
    scanned: rep.scanned,
    accepted: rep.accepted_count,
    rejected: rep.rejected_count,
    kg_triples_written: rep.kg_triples_written,
    out: getArg('--out') || 'build/harvest_report.json',
  }));
}
