#!/usr/bin/env node
/**
 * ViNext v9.0 — OMNI token-cost benchmark (default vs v9.0 OMNI-SYNTHESIS)
 *
 * Measures representative agent workloads under four tokenizer families:
 *   o200k           — REAL o200k_base BPE (gpt-tokenizer, when installed)
 *   claude          — REAL cl100k_base BPE as the public proxy for Anthropic's
 *                     unpublished tokenizer (documented proxy, not the real one)
 *   gemini          — structural heuristic (Google does not publish its vocab)
 *   qwen-deepseek   — structural heuristic (Qwen/DeepSeek vocabs not published)
 *
 * Workloads (content is REAL — pulled from this repo at runtime):
 *   system-prompt      slice of AGENTS.md
 *   tool-schema        mcp/server.mjs TOOLS JSON (27 tools), default full resend
 *                      vs v9.0 cache-pinned send-once + discover header
 *   intent-routing     50 verbose intent JSONs vs 50 NUM-3 wires
 *   soma-telemetry     20 verbose vitals JSONs vs 20 SOMA-PULSE wires
 *   conversation       8 mixed EN/VI turns
 *
 * Heuristics are labelled `estimated:true` in the JSON output — never presented
 * as measured BPE counts. Zero npm deps required: without gpt-tokenizer the
 * script falls back to documented heuristics for ALL families and says so.
 *
 * Usage: node scripts/bench_omni_tokens.mjs [--out build/omni_token_bench.json]
 *          [--bin build/bench_omni_tokens] [--min-saving N]
 * v10.0 adds the directive scenario families (App-control / Game-control /
 * Long-fiction) measured from the REAL C encoders (build/bench_omni_tokens,
 * token model on_est_tokens = ceil(bytes/4)); --min-saving N fails the run
 * when any v10 scenario saves < N percent (0 = report only).
 */
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL, fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');

/* ------------------------------------------------------------------ loaders */
async function loadRealTokenizers() {
  const cand = path.join(ROOT, 'node_modules', 'gpt-tokenizer');
  if (!fs.existsSync(cand)) return null;
  try {
    const o200 = await import(pathToFileURL(path.join(cand, 'esm', 'GptEncoding.js')).href);
    // Default gpt-tokenizer entry uses o200k_base; encoding/cl100k_base is explicit.
    const o200kMod = await import(pathToFileURL(path.join(cand, 'esm', 'encoding', 'o200k_base.js')).href)
      .catch(() => null);
    const cl100kMod = await import(pathToFileURL(path.join(cand, 'esm', 'encoding', 'cl100k_base.js')).href);
    const mk = (mod, name) => {
      const enc = mod.createEncoding ? mod.createEncoding() : (mod.encoding || mod.default);
      if (!enc || typeof enc.encode !== 'function') return null;
      return { name, encode: (t) => enc.encode(t).length, estimated: false };
    };
    // gpt-tokenizer esm/encoding exports `createEncoding()`-style factories in v4
    const tryFactory = (mod) => {
      if (mod && typeof mod.encode === 'function') return { encode: (t) => mod.encode(t).length };
      if (mod && typeof mod.createEncoding === 'function') {
        const e = mod.createEncoding();
        if (e && typeof e.encode === 'function') return { encode: (t) => e.encode(t).length };
      }
      if (mod && mod.default && typeof mod.default.encode === 'function')
        return { encode: (t) => mod.default.encode(t).length };
      return null;
    };
    const o = tryFactory(o200kMod) || tryFactory(o200);
    const c = tryFactory(cl100kMod);
    if (!o || !c) return null;
    return {
      o200k: { name: 'o200k_base (real BPE)', encode: o.encode, estimated: false },
      claude: { name: 'cl100k_base (real BPE, public proxy for Anthropic)', encode: c.encode, estimated: false },
    };
  } catch {
    return null;
  }
}

/* Documented structural heuristics — used when the real BPE vocab is absent. */
const heuristics = {
  o200k: {
    name: 'o200k structural heuristic (~3.9 chars/token EN, CJK /1.5)',
    estimated: true,
    encode: (t) => {
      let n = 0, ascii = 0, cjk = 0, other = 0;
      for (const ch of t) {
        const c = ch.codePointAt(0);
        if (c < 128) ascii++;
        else if ((c >= 0x4e00 && c <= 0x9fff) || (c >= 0x3040 && c <= 0x30ff)) cjk++;
        else other++;
      }
      n += Math.ceil(ascii / 3.9);
      n += Math.ceil(cjk / 1.5);
      n += Math.ceil(other / 2.5);
      return Math.max(1, n);
    },
  },
  claude: {
    name: 'claude structural heuristic (~3.6 chars/token EN)',
    estimated: true,
    encode: (t) => {
      let ascii = 0, cjk = 0, other = 0;
      for (const ch of t) {
        const c = ch.codePointAt(0);
        if (c < 128) ascii++;
        else if ((c >= 0x4e00 && c <= 0x9fff) || (c >= 0x3040 && c <= 0x30ff)) cjk++;
        else other++;
      }
      return Math.max(1, Math.ceil(ascii / 3.6) + Math.ceil(cjk / 1.6) + Math.ceil(other / 2.4));
    },
  },
  gemini: {
    name: 'gemini structural heuristic (word/punct split, ~4.2 chars/token EN)',
    estimated: true,
    encode: (t) => {
      const words = (t.match(/[A-Za-z0-9_]+/g) || []).length;
      const punct = (t.match(/[^\w\s]/g) || []).length;
      const cjk = (t.match(/[一-鿿一-鿿぀-ヿ]/g) || []).length;
      const rest = t.length - (t.match(/[\w\s]/g) || []).join('').length - cjk;
      return Math.max(1, Math.ceil(words / 1.15) + Math.ceil(punct / 2) + Math.ceil(cjk / 1.2) + Math.ceil(Math.max(0, rest) / 3));
    },
  },
  'qwen-deepseek': {
    name: 'qwen/deepseek structural heuristic (byte-fallback ~3.2 B/token EN, CJK /1.6)',
    estimated: true,
    encode: (t) => {
      const bytes = Buffer.byteLength(t, 'utf8');
      let cjkChars = 0;
      for (const ch of t) {
        const c = ch.codePointAt(0);
        if ((c >= 0x4e00 && c <= 0x9fff) || (c >= 0x3040 && c <= 0x30ff)) cjkChars++;
      }
      const cjkBytes = cjkChars * 3;
      const rest = bytes - cjkBytes;
      return Math.max(1, Math.ceil(Math.max(0, rest) / 3.2) + Math.ceil(cjkBytes / 1.6));
    },
  },
};

/* ---------------------------------------------------------------- workloads */
async function buildWorkloads() {
  /* 1. real system prompt slice */
  let sys = '';
  try { sys = fs.readFileSync(path.join(ROOT, 'AGENTS.md'), 'utf8').slice(0, 4000); }
  catch { sys = '# ViNext agent instructions\n'.repeat(40); }

  /* 2. real tool schema JSON from mcp/server.mjs (27 tools) */
  let toolsJson = '[]';
  let slimHeader = '';
  try {
    const m = await import(pathToFileURL(path.join(ROOT, 'mcp', 'server.mjs')).href);
    const tools = m.mcpToolsList();
    toolsJson = JSON.stringify(tools);
    /* v9.0: stable surfaces are prompt-cache pinned — the wire cost per turn is
     * the discover header, not a full tools/list resend. */
    slimHeader = JSON.stringify({
      jsonrpc: '2.0', id: 1, method: 'server/discover',
      result: { discoverVersion: '2026-07-28', promptCache: { pinnedMethods: ['initialize', 'tools/list', 'resources/list'] } },
      _meta: { cacheControl: { type: 'persistent' } },
    });
  } catch { /* keep defaults */ }

  /* 3. intent routing: verbose JSON intents vs NUM-3 wires */
  const intents = [];
  const wires = [];
  let num3 = null;
  try {
    const m = await import(pathToFileURL(path.join(ROOT, 'mcp', 'server.mjs')).href);
    num3 = m.num3Encode;
  } catch { /* fallback below */ }
  const families = [
    ['compile', 'run', 'emit'], ['harvest', 'forge', 'autophagy'], ['dgm', 'evolve', 'seal'],
    ['pager', 'moe', 'holo'], ['ota', 'health', 'module'], ['os-build', 'os-check', 'heracles'],
  ];
  for (let i = 0; i < 50; i++) {
    const [a, b, c] = families[i % families.length];
    const intent = {
      intent: 'vinext.route', domain: a, action: b, sub: c, params: { seed: 42 + i, depth: 3, mode: 'strict', retries: 1, format: 'json' },
      context: { session: `s${i}`, turn: i, locale: i % 2 ? 'vi-VN' : 'en-US', priority: 'normal' },
    };
    intents.push(JSON.stringify(intent));
    if (num3) wires.push(num3({ domain: (i % 15) + 1, concept: 100 + (i % 800), structure: (i % 900) + 1, param: i }));
    else wires.push(`1.${String(100 + (i % 800)).padStart(3, '0')}.001.${String(i).padStart(3, '0')}.00`);
  }

  /* 4. soma telemetry: verbose vitals JSON vs SOMA-PULSE wire */
  const vitals = [];
  const pulses = [];
  for (let i = 0; i < 20; i++) {
    vitals.push(JSON.stringify({
      soph: i % 4, temp_centi: 3600 + i, energy_permille: 700 + i, heart_bpm: 60 + (i % 30),
      pressure_mmhg: 110 + (i % 20), frag_permille: 30 + i, battery_permille: 850 - i * 3, free_energy: 0.001 * i,
      ts: 1766000000 + i, unit: 'SI',
    }));
    const t = 3600 + i;
    const fields = [i % 4, Math.round(t / 10) + 500, 700 + i, 60 + (i % 30), 110 + (i % 20), 30 + i, 850 - i * 3];
    let sum = 0;
    for (const f of fields) for (const ch of String(f)) sum += Number(ch);
    pulses.push(`${fields[0]}.${fields.slice(1).map((f) => String(f).padStart(3, '0')).join('.')}.${sum % 10}`);
  }

  /* 5. conversation (mixed EN/VI) */
  const convo = [
    'Human: Build a zero-server skill bundle for the ViNext repo.',
    'Assistant: I will create .agents/skills/vinext-omni/SKILL.md with progressive disclosure and link the Claude, Gemini and GitHub entry points.',
    'Human: Giữ nguyên số đo đã công bố trong STATUS.md nhé.',
    'Assistant: Đúng rồi — mọi con số phải là số đo thật, phần bỏ qua sẽ được ghi rõ là skipped thay vì pass.',
    'Human: Decode this wire: 1.200.003.042.43',
    'Assistant: domain=1 concept=200 structure=3 param=42 checksum=43 (Verhoeff ok).',
    'Human: What about SOMA-PULSE?',
    'Assistant: S.TTT.EEE.HHH.PPP.FFF.BBB.D — 7 fields plus a mod-10 checksum, about 8 tokens on the wire.',
  ].join('\n');

  return [
    { id: 'system-prompt', def: sys, v9: sys, note: 'identical (cache-pinned, not re-sent)' },
    { id: 'tool-schema', def: toolsJson, v9: slimHeader, note: 'full 27-tool schema resend vs pinned server/discover header' },
    { id: 'intent-routing', def: intents.join('\n'), v9: wires.join('\n'), note: '50 intents: verbose JSON vs NUM-3 wires' },
    { id: 'soma-telemetry', def: vitals.join('\n'), v9: pulses.join('\n'), note: '20 samples: verbose JSON vs SOMA-PULSE' },
    { id: 'conversation', def: convo, v9: convo, note: 'identical content (codec changes payloads, not dialogue)' },
  ];
}

/* -------------------------------------------------------------------- main */
async function main() {
  const args = process.argv.slice(2);
  let outPath = path.join(ROOT, 'build', 'omni_token_bench.json');
  for (let i = 0; i < args.length; i++) if (args[i] === '--out' && args[i + 1]) outPath = args[++i];
  let minSaving = 0, binPath = path.join(ROOT, 'build', 'bench_omni_tokens');
  for (let i = 0; i < args.length; i++) {
    if (args[i] === '--min-saving' && args[i + 1]) minSaving = Number(args[++i]);
    if (args[i] === '--bin' && args[i + 1]) binPath = args[++i];
  }

  const real = await loadRealTokenizers();
  const tokenizers = {
    o200k: real?.o200k || heuristics.o200k,
    claude: real?.claude || heuristics.claude,
    gemini: heuristics.gemini,
    'qwen-deepseek': heuristics['qwen-deepseek'],
  };

  const workloads = await buildWorkloads();
  const rows = [];
  const totals = {};
  for (const [tkName, tk] of Object.entries(tokenizers)) {
    totals[tkName] = { def: 0, v9: 0 };
    for (const w of workloads) {
      const d = tk.encode(w.def);
      const v = tk.encode(w.v9);
      totals[tkName].def += d;
      totals[tkName].v9 += v;
      rows.push({
        tokenizer: tkName, tokenizer_model: tk.name, estimated: tk.estimated === true,
        workload: w.id, default_tokens: d, v9_tokens: v,
        saved: d - v, saved_pct: d === 0 ? 0 : Number((((d - v) / d) * 100).toFixed(1)),
        note: w.note,
      });
    }
  }

  const report = {
    version: '9.0.0-omni',
    generated_at: new Date().toISOString(),
    methodology: {
      real_bpe: ['o200k', 'claude(cl100k proxy)'],
      estimated: Object.entries(tokenizers).filter(([, t]) => t.estimated).map(([k]) => k),
      notes: [
        'o200k = o200k_base BPE measured with gpt-tokenizer when installed (else heuristic).',
        'claude = cl100k_base BPE as the PUBLIC PROXY — Anthropic does not publish its tokenizer.',
        'gemini and qwen-deepseek use documented structural heuristics (vocab unpublished) and are marked estimated:true.',
        'Workload content is pulled from this repo at runtime (AGENTS.md, mcp/server.mjs TOOLS).',
      ],
    },
    rows,
    totals: Object.fromEntries(Object.entries(totals).map(([k, t]) => [k, {
      default_tokens: t.def, v9_tokens: t.v9, saved: t.def - t.v9,
      saved_pct: t.def === 0 ? 0 : Number((((t.def - t.v9) / t.def) * 100).toFixed(1)),
    }])),
  };

  /* ---- v10.0 scenario families (real C encoders) ------------------ */
  report.v10_token_model = 'on_est_tokens = ceil(bytes/4) (core/omni_num.c)';
  report.v10_scenarios = [];
  if (fs.existsSync(binPath)) {
    const run = spawnSync(binPath, [], { encoding: 'utf8', maxBuffer: 1 << 20 });
    if (run.status === 0) {
      const est = (b) => Math.ceil(b / 4);
      report.v10_scenarios = JSON.parse(run.stdout).scenarios.map((sc) => {
        const bt = est(sc.baseline_bytes), pt = est(sc.packed_bytes);
        return { ...sc, baseline_tokens: bt, packed_tokens: pt,
          saving_pct: bt === 0 ? 0
            : Number((((bt - pt) / bt) * 100).toFixed(1)) };
      });
    }
  }
  report.v10_min_saving_pct = report.v10_scenarios.length
    ? Math.min(...report.v10_scenarios.map((r) => r.saving_pct)) : 0;

  fs.mkdirSync(path.dirname(outPath), { recursive: true });
  fs.writeFileSync(outPath, JSON.stringify(report, null, 2) + '\n');

  /* human table */
  console.log('ViNext v9.0 OMNI token benchmark (default vs v9.0)');
  console.log('tokenizer        | est? | workload       | default |   v9.0 | saved');
  console.log('-----------------|------|----------------|---------|--------|------');
  for (const r of rows) {
    console.log(
      `${r.tokenizer.padEnd(16)}| ${(r.estimated ? 'heur' : 'real').padEnd(4)} | ${r.workload.padEnd(14)} | ${String(r.default_tokens).padStart(7)} | ${String(r.v9_tokens).padStart(6)} | ${r.saved_pct}%`);
  }
  console.log('\nTotals:');
  for (const [k, t] of Object.entries(report.totals)) {
    console.log(`  ${k.padEnd(16)} default=${t.default_tokens}  v9=${t.v9_tokens}  saved=${t.saved} (${t.saved_pct}%)`);
  }
  if (report.v10_scenarios.length) {
    console.log('\nViNext v10.0 scenario families (real C encoders):');
    console.log('scenario               | base B | pack B | base tok | pack tok | saved');
    console.log('-----------------------|--------|--------|----------|----------|------');
    for (const r of report.v10_scenarios)
      console.log(`${r.name.padEnd(23)}| ${String(r.baseline_bytes).padStart(6)} | ${String(r.packed_bytes).padStart(6)} | ${String(r.baseline_tokens).padStart(8)} | ${String(r.packed_tokens).padStart(8)} | ${r.saving_pct}%`);
  }
  console.log(`\nJSON report: ${path.relative(ROOT, outPath)}`);
  if (report.v10_min_saving_pct < minSaving) {
    console.error(`FAIL: v10 min saving ${report.v10_min_saving_pct}% < ${minSaving}%`);
    process.exitCode = 1;
  }
}

main().catch((e) => { console.error(e); process.exit(1); });
