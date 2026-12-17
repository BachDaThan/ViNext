#!/usr/bin/env node
// INFINITE-GENESIS — Model Context Protocol (MCP) Server over stdio (JSON-RPC 2.0, zero deps)
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import readline from 'node:readline';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';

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

const TOOLS = [
  {
    name: 'compile_vinext',
    description: 'Compile ViNext (.vn) multilingual source directly to a native x86-64 ELF64 binary (no LLVM/GCC).',
    inputSchema: {
      type: 'object',
      properties: {
        source: { type: 'string', description: 'ViNext source code (EN/VI/JA/KO keywords supported)' },
        tiny: { type: 'boolean', description: 'Use 64 KB BSS layout instead of 832 KB' }
      },
      required: ['source']
    }
  },
  {
    name: 'run_vinext',
    description: 'Compile and execute a short ViNext (.vn) program with a 2s timeout.',
    inputSchema: {
      type: 'object',
      properties: { source: { type: 'string' } },
      required: ['source']
    }
  },
  {
    name: 'parse_multilingual',
    description: 'Zero-LLM parser: map EN/VI/JA/KO sentence to canonical AST, ViNext code, and 4-language anchor.',
    inputSchema: {
      type: 'object',
      properties: { text: { type: 'string' } },
      required: ['text']
    }
  },
  {
    name: 'evolve_optimize',
    description: 'Run Zero-API evolve_engine (E-Graph + STOKE + Anti-Bloat + MAP-Elites) and return JSON.',
    inputSchema: { type: 'object', properties: {} }
  },
  {
    name: 'verify_diff_bound',
    description: 'Prove whether lo <= x <= hi entails x <= bound using the Bellman-Ford difference-logic solver.',
    inputSchema: {
      type: 'object',
      properties: { lo: { type: 'integer' }, hi: { type: 'integer' }, bound: { type: 'integer' } },
      required: ['lo', 'hi', 'bound']
    }
  },
  {
    name: 'hash_blake3',
    description: 'Compute BLAKE3-256 hex digest using the repository C11 implementation.',
    inputSchema: {
      type: 'object',
      properties: { text: { type: 'string' } },
      required: ['text']
    }
  }
];

const RESOURCES = [
  { uri: 'genesis://llms.txt', name: 'llms.txt', mimeType: 'text/markdown', file: path.join(ROOT, 'llms.txt') },
  { uri: 'genesis://agent-card.json', name: 'agent-card.json', mimeType: 'application/json', file: path.join(__dirname, 'agent-card.json') },
  { uri: 'genesis://status.md', name: 'STATUS.md', mimeType: 'text/markdown', file: path.join(ROOT, 'STATUS.md') },
  { uri: 'genesis://soar-gems.json', name: 'soar_gems.json', mimeType: 'application/json', file: path.join(ROOT, 'core', 'soar_gems.json') }
];

function callTool(name, args = {}) {
  const cli = path.join(BIN_DIR, 'genesis_cli');
  if (name === 'hash_blake3') {
    const out = execFileSync(cli, ['hash', String(args.text ?? '')], { encoding: 'utf8', timeout: 2000 });
    return out.trim();
  }
  if (name === 'parse_multilingual') {
    const out = execFileSync(cli, ['parse', String(args.text ?? '')], { encoding: 'utf8', timeout: 2000 });
    return out.trim();
  }
  if (name === 'verify_diff_bound') {
    const out = execFileSync(cli, ['prove-diff', String(args.lo), String(args.hi), String(args.bound)], { encoding: 'utf8', timeout: 2000 });
    return out.trim();
  }
  if (name === 'evolve_optimize') {
    const ev = path.join(BIN_DIR, 'evolve_engine');
    return execFileSync(ev, ['--fast', '--json'], { encoding: 'utf8', timeout: 10000 }).trim();
  }
  if (name === 'compile_vinext' || name === 'run_vinext') {
    const cc = pickCompiler();
    if (!cc) throw new Error('Compiler not built. Run `make` first.');
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'genesis-mcp-'));
    try {
      const srcPath = path.join(dir, 'prog.vn');
      const binPath = path.join(dir, 'prog');
      fs.writeFileSync(srcPath, String(args.source ?? ''), 'utf8');
      const flags = [srcPath, '-o', binPath];
      if (args.tiny !== false) flags.push('--tiny');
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
  throw new Error(`Unknown tool: ${name}`);
}

function send(obj) {
  process.stdout.write(JSON.stringify(obj) + '\n');
}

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
          serverInfo: { name: 'infinite-genesis-mcp', version: '0.1.0' }
        }
      });
    }
    if (method === 'ping') return send({ jsonrpc: '2.0', id, result: {} });
    if (method === 'tools/list') return send({ jsonrpc: '2.0', id, result: { tools: TOOLS } });
    if (method === 'tools/call') {
      const text = callTool(params?.name, params?.arguments);
      return send({ jsonrpc: '2.0', id, result: { content: [{ type: 'text', text }] } });
    }
    if (method === 'resources/list') {
      return send({ jsonrpc: '2.0', id, result: { resources: RESOURCES.map(({ uri, name, mimeType }) => ({ uri, name, mimeType })) } });
    }
    if (method === 'resources/read') {
      const r = RESOURCES.find(x => x.uri === params?.uri);
      if (!r || !fs.existsSync(r.file)) throw new Error(`Resource not found: ${params?.uri}`);
      const text = fs.readFileSync(r.file, 'utf8');
      return send({ jsonrpc: '2.0', id, result: { contents: [{ uri: r.uri, mimeType: r.mimeType, text }] } });
    }
    if (id !== undefined) send({ jsonrpc: '2.0', id, error: { code: -32601, message: `Method not found: ${method}` } });
  } catch (err) {
    if (id !== undefined) send({ jsonrpc: '2.0', id, error: { code: -32000, message: err.message } });
  }
}

const rl = readline.createInterface({ input: process.stdin, crlfDelay: Infinity });
rl.on('line', line => {
  const s = line.trim();
  if (!s) return;
  try { handle(JSON.parse(s)); } catch { /* ignore malformed framing */ }
});
