#!/usr/bin/env node
/**
 * ViNext v10.0 — Pillar 6: GENESIS-IMMUNE-HARVEST / GWP-SEED
 *
 * THREE zero/low-touch harvest paths (all fail-closed, all `no-egress`:
 * this file opens NO sockets, imports NO network module — local files and
 * the local `build/offline_delta` signer only):
 *
 *   1. `auto`   — zero-prompt auto-harvest (OPT-IN inbox directory):
 *                 alpha-renaming dedup -> Local DP on observed counts ->
 *                 E-Graph-style affine proof + bounded oracle ->
 *                 SLH-signed ZK-SMT witness -> elitist replace.
 *   2. `webmcp` — 0-touch: consume a WebMCP/CLI seed payload (same JSON
 *                 envelope `mcp/server.mjs` train route accepts).
 *   3. `issue`  — 1-touch: emit a PRE-FILLED GitHub Issue template, or
 *                 parse a filled one back (`--from`).
 *
 * TWO-TIER permissions (GitHub Actions discipline):
 *   - login in `BachDaThan/TRUSTED_PEERS.txt`  -> tier `trusted`
 *     (elitist auto-merge: record lands in `auto_merged/`),
 *   - anyone else                            -> tier `stranger`
 *     (record lands in `pending/` + PR body pre-labelled
 *      `verified-community-seed` for maintainer review).
 *
 * Verification contract (mirrors core/genesis_hermes.c, proven in JS so the
 * harvest path needs no compiler): a seed is accepted ONLY if
 *   (a) its RPN is affine (a,b derived symbolically), AND
 *   (b) every bounded oracle point matches the RPN exactly, AND
 *   (c) the affine form (a,b) reproduces every oracle point.
 * Non-affine / diverging seeds are dropped with a reason — fail-closed.
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
export const TRUST_FILE = path.join(ROOT, 'BachDaThan', 'TRUSTED_PEERS.txt');
const OFFLINE_DELTA = path.join(ROOT, 'build', 'offline_delta');

/* ------------------------------------------------------------ parsing -- */
export function parseSeedJson(text) {
  let o;
  try { o = JSON.parse(text); } catch { throw new Error('seed: not JSON'); }
  const need = ['domain', 'concept', 'structure', 'param', 'term', 'formula',
                'oracle'];
  for (const k of need)
    if (!(k in o)) throw new Error(`seed: missing field '${k}'`);
  if (!Number.isInteger(o.domain) || o.domain < 0 || o.domain > 255)
    throw new Error('seed: domain out of 0..255');
  if (!Number.isInteger(o.concept) || o.concept < 0 || o.concept > 999)
    throw new Error('seed: concept out of 0..999');
  if (!Number.isInteger(o.structure) || o.structure < 0 || o.structure > 999)
    throw new Error('seed: structure out of 0..999');
  if (!Number.isInteger(o.param) || o.param < 0 || o.param > 999)
    throw new Error('seed: param out of 0..999');
  if (typeof o.term !== 'string' || !o.term || o.term.length > 24 ||
      o.term.includes('|'))
    throw new Error('seed: bad term');
  if (typeof o.formula !== 'string' || !o.formula)
    throw new Error('seed: bad formula');
  if (!Array.isArray(o.oracle) || o.oracle.length === 0)
    throw new Error('seed: oracle must be non-empty');
  for (const pt of o.oracle) {
    if (!Array.isArray(pt) || pt.length < 2 ||
        !pt.every(Number.isInteger))
      throw new Error('seed: oracle point must be [inputs..., expected]');
  }
  o.rationale = typeof o.rationale === 'string' ? o.rationale : '';
  o.obs = o.obs && typeof o.obs === 'object'
    ? { a: o.obs.a | 0, b: o.obs.b | 0, c: o.obs.c | 0, d: o.obs.d | 0 }
    : { a: 0, b: 0, c: 0, d: 0 };
  return o;
}

/* ------------------------------------- E-Graph alpha-renaming (dedup) -- */
/** Canonicalize variable names by first occurrence: v3,v0,v3 -> c0,c1,c0.
 *  Two seeds differing only in variable NAMES hash to the same key. */
export function alphaRename(formula) {
  const toks = String(formula).trim().split(/\s+/);
  const map = new Map();
  const out = toks.map((t) => {
    if (/^v\d+$/.test(t)) {
      if (!map.has(t)) map.set(t, `c${map.size}`);
      return map.get(t);
    }
    return t;
  });
  return { canon: out.join(' '), nvars: map.size };
}

/* --------------------------------------------------- RPN affine proof -- */
/** Symbolic affine evaluation: returns {a,b} with f(x)=a*x+b (integer
 *  ops +,-,*,<<,>>,/ by constants) or null when NOT provably affine. */
export function affineOfRpn(rpn) {
  const toks = String(rpn).trim().split(/\s+/);
  /* single-variable contract: f(x)=a*x+b (multi-var seeds are rejected
   * here — the C-side DL box in genesis_hermes handles those separately) */
  const vars = new Set(toks.filter((t) => /^v\d+$/.test(t)));
  if (vars.size > 1) return null;
  const st = [];
  const push = (v) => st.push(v);
  for (const t of toks) {
    if (/^-?\d+$/.test(t)) { push({ a: 0, b: Number(t) }); continue; }
    if (/^v\d+$/.test(t)) { push({ a: 1, b: 0, v: t }); continue; }
    if (t === '+' || t === '-' || t === '*' || t === '/' ||
        t === '<<' || t === '>>') {
      if (st.length < 2) return null;
      const r = st.pop(), l = st.pop();
      let res = null;
      const lC = l.a === 0, rC = r.a === 0;
      if (t === '+') res = { a: l.a + r.a, b: l.b + r.b };
      else if (t === '-') res = { a: l.a - r.a, b: l.b - r.b };
      else if (t === '*' && (lC || rC)) {
        const k = lC ? l.b : r.b;
        const o = lC ? r : l;
        res = { a: o.a * k, b: o.b * k };
      } else if ((t === '<<' || t === '>>') && rC && r.b >= 0 && r.b < 31) {
        if (lC && t === '<<') res = { a: 0, b: (l.b << r.b) | 0 };
        else if (lC && t === '>>') res = { a: 0, b: l.b >> r.b };
        else return null;                 /* var shift: not affine-safe */
      } else if (t === '/' && rC && r.b !== 0) {
        if (lC) res = { a: 0, b: Math.trunc(l.b / r.b) };
        else if (l.a % r.b === 0) res = { a: l.a / r.b, b: Math.trunc(l.b / r.b) };
        else return null;
      }
      if (!res) return null;
      /* a marker for var-origin kept implicitly (a!=0 means var involved) */
      push(res);
      continue;
    }
    return null;                          /* unknown token: fail-closed */
  }
  if (st.length !== 1) return null;
  return { a: st[0].a, b: st[0].b };
}

/** Exact integer RPN evaluation over inputs[] (v0 = inputs[0], ...). */
export function evalRpn(rpn, inputs) {
  const toks = String(rpn).trim().split(/\s+/);
  const st = [];
  for (const t of toks) {
    if (/^-?\d+$/.test(t)) { st.push(Number(t)); continue; }
    if (/^v\d+$/.test(t)) {
      const i = Number(t.slice(1));
      if (i >= inputs.length) return null;
      st.push(inputs[i]);
      continue;
    }
    if (['+', '-', '*', '/', '<<', '>>'].includes(t)) {
      if (st.length < 2) return null;
      const r = st.pop(), l = st.pop();
      let v = null;
      if (t === '+') v = (l + r) | 0;
      else if (t === '-') v = (l - r) | 0;
      else if (t === '*') v = Math.imul(l, r);
      else if (t === '/') { if (r === 0) return null; v = Math.trunc(l / r); }
      else if (t === '<<') v = (l << (r & 31)) | 0;
      else if (t === '>>') v = l >> (r & 31);
      st.push(v);
      continue;
    }
    return null;
  }
  return st.length === 1 ? st[0] : null;
}

/** Full acceptance gate: affine proof + every oracle point + consistency. */
export function verifySeed(seed) {
  const aff = affineOfRpn(seed.formula);
  if (!aff) return { ok: false, reason: 'not_affine' };
  let crcMax = 0;
  for (const pt of seed.oracle) {
    const inputs = pt.slice(0, -1), expect = pt[pt.length - 1];
    const got = evalRpn(seed.formula, inputs);
    if (got === null) return { ok: false, reason: 'oracle_eval' };
    if (got !== expect) return { ok: false, reason: 'oracle_mismatch' };
    crcMax = Math.max(crcMax, Math.abs(got - expect));
    /* the symbolic affine form must reproduce every point too */
    if (inputs.length === 1 && aff.a * inputs[0] + aff.b !== expect)
      return { ok: false, reason: 'affine_divergence' };
  }
  const { canon } = alphaRename(seed.formula);
  return {
    ok: true,
    affine: aff,
    canon,
    key: `${seed.domain}.${seed.concept}.${seed.structure}.${seed.param}` +
         `|${aff.a},${aff.b}`,
    oracle_points: seed.oracle.length,
    crc_max: crcMax,
  };
}

/* ------------------------------------------------------ Local DP ------- */
/** Local DP (Laplace, scale = clip/eps) over the four observed counts.
 *  Released statistics only — the skill formula itself is never noised. */
export function localDpObs(obs, eps = 1.0, rng = Math.random) {
  if (!(eps > 0)) throw new Error('dp: eps must be > 0');
  const CLIP = 20;              /* per-seed usage counts clipped to 20  */
  const scale = CLIP / eps;      /* sensitivity = CLIP (post-clip)       */
  const lap = () => {
    const u = rng() - 0.5;
    return -scale * Math.sign(u) * Math.log(1 - 2 * Math.abs(u));
  };
  const n = (v) => Math.max(0, Math.min(CLIP, Math.round(v + lap())));
  const out = { a: n(obs.a), b: n(obs.b), c: n(obs.c), d: n(obs.d) };
  for (const k of ['a', 'b', 'c', 'd'])
    if (!Number.isFinite(out[k])) out[k] = 0;   /* laplace tail guard */
  return out;
}

/* ------------------------------------------------ ZK-SMT witness ------- */
/** Proof-carrying record of the verification: affine certificate + oracle
 *  digest + check results, SLH-DSA signed via the local zkslith signer
 *  (build/offline_delta). Honest scope: signed SMT witness, not a SNARK. */
export function zkWitness(seed, verif) {
  const oracleDigest = createHash('sha3-256')
    .update(JSON.stringify(seed.oracle)).digest('hex');
  return {
    v: 1,
    kind: 'gwp-seed-zk-smt-witness',
    key: verif.key,
    alpha_canon: verif.canon,
    affine: verif.affine,
    oracle_points: verif.oracle_points,
    oracle_sha3: oracleDigest,
    crc_max: verif.crc_max,
    checks: { affine: true, oracle_exact: true, affine_consistent: true },
  };
}

export function signWitness(witness, outDir) {
  fs.mkdirSync(outDir, { recursive: true });
  const wPath = path.join(outDir, `witness_${witness.key.replace(/[|,]/g, '_')}.json`);
  fs.writeFileSync(wPath, JSON.stringify(witness, null, 2));
  const sigPath = `${wPath}.slhsig`;
  try {
    const out = execFileSync(OFFLINE_DELTA,
      ['sign-file', '--file', wPath, '--seed',
       `gwp-seed-witness-${witness.v}`, '--out', sigPath],
      { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
    const r = JSON.parse(out);
    return { signed: true, witness: wPath, pk: r.pk };
  } catch {
    return { signed: false, witness: wPath, pk: null }; /* caller decides */
  }
}

/* ------------------------------------------- elitist replace (path 1) -- */
/** Keep the incumbent unless the challenger is STRICTLY better
 *  (more oracle points; tie -> incumbent). */
export function elitistDecide(incumbent, challenger) {
  if (!incumbent) return 'replace';
  if (challenger.oracle_points > incumbent.oracle_points) return 'replace';
  return 'keep';
}

/* --------------------------------------------------- 2-tier perms ------ */
export function peerTier(login, trustFile = TRUST_FILE) {
  if (typeof login !== 'string' || !login) return 'stranger';
  try {
    const txt = fs.readFileSync(trustFile, 'utf8');
    const peers = txt.split('\n')
      .map((l) => l.trim())
      .filter((l) => l && !l.startsWith('#'));
    return peers.includes(login) ? 'trusted' : 'stranger';
  } catch {
    return 'stranger';                    /* no list -> nobody auto-merges */
  }
}

export const PR_LABEL = 'verified-community-seed';

/* ------------------------------------------------ path 1: auto --------- */
/** Zero-prompt auto-harvest over an OPT-IN inbox. Returns per-seed results;
 *  accepted records go to outDir/auto_merged (trusted) or pending (stranger)
 *  — the tier is decided by opts.login (default: the local operator). */
export function autoHarvest(inboxDir, opts = {}) {
  const outDir = opts.outDir || path.join(ROOT, 'build', 'gwp_seed_out');
  const eps = opts.eps ?? 1.0;
  const tier = peerTier(opts.login || 'BachDaThan', opts.trustFile);
  const results = [];
  if (!fs.existsSync(inboxDir)) return results;
  for (const name of fs.readdirSync(inboxDir).sort()) {
    if (!name.endsWith('.json')) continue;
    const full = path.join(inboxDir, name);
    let seed;
    try {
      seed = parseSeedJson(fs.readFileSync(full, 'utf8'));
    } catch (e) {
      results.push({ file: name, accepted: false, reason: e.message });
      continue;
    }
    const verif = verifySeed(seed);
    if (!verif.ok) {
      results.push({ file: name, accepted: false, reason: verif.reason });
      continue;
    }
    /* Local DP on observed counts (privacy of the harvester's source) */
    if (opts.dp !== false) seed.obs = localDpObs(seed.obs, eps, opts.rng);

    const witness = zkWitness(seed, verif);
    const signed = signWitness(witness, path.join(outDir, 'witnesses'));

    /* elitist replace against the incumbent of the same key */
    const storeDir = path.join(outDir, tier === 'trusted' ? 'auto_merged'
                                                           : 'pending');
    fs.mkdirSync(storeDir, { recursive: true });
    const recPath = path.join(storeDir, `${verif.key.replace(/[|,]/g, '_')}.json`);
    let incumbent = null;
    if (fs.existsSync(recPath)) {
      try { incumbent = JSON.parse(fs.readFileSync(recPath, 'utf8')); }
      catch { incumbent = null; }
    }
    const decision = elitistDecide(incumbent, verif);
    const record = {
      tier, decision, seed, verification: verif, witness_signed: signed.signed,
      witness_pk: signed.pk, witness: signed.witness,
      pr_body: tier === 'stranger' ? prBody(seed, verif) : null,
      pr_label: tier === 'stranger' ? PR_LABEL : null,
    };
    if (decision === 'replace') fs.writeFileSync(recPath, JSON.stringify(record, null, 2));
    results.push({
      file: name, accepted: true, tier, decision, key: verif.key,
      witness_signed: signed.signed,
    });
  }
  return results;
}

/* ------------------------------------------------ path 2: webmcp ------- */
/** 0-touch: same envelope delivered over WebMCP/CLI. Returns records; the
 *  caller (mcp/server.mjs train route) forwards the payload verbatim. */
export function webmcpHarvest(payload, opts = {}) {
  const outDir = opts.outDir || path.join(ROOT, 'build', 'gwp_seed_out');
  const tier = peerTier(opts.login || 'BachDaThan', opts.trustFile);
  let seed;
  try { seed = parseSeedJson(typeof payload === 'string' ? payload
                                                         : JSON.stringify(payload)); }
  catch (e) { return [{ accepted: false, reason: e.message }]; }
  const verif = verifySeed(seed);
  if (!verif.ok) return [{ accepted: false, reason: verif.reason }];
  const witness = zkWitness(seed, verif);
  const signed = signWitness(witness, path.join(outDir, 'witnesses'));
  const storeDir = path.join(outDir, tier === 'trusted' ? 'auto_merged' : 'pending');
  fs.mkdirSync(storeDir, { recursive: true });
  const recPath = path.join(storeDir, `${verif.key.replace(/[|,]/g, '_')}.json`);
  const record = { tier, seed, verification: verif, witness_signed: signed.signed,
                   witness: signed.witness,
                   pr_label: tier === 'stranger' ? PR_LABEL : null };
  fs.writeFileSync(recPath, JSON.stringify(record, null, 2));
  return [{ accepted: true, tier, key: verif.key, record: recPath }];
}

/* ------------------------------------------------ path 3: issue -------- */
export function issueTemplate(seed) {
  return `## GWP-SEED submission (1-touch)
<!-- ViNext v10.0 GENESIS-IMMUNE-HARVEST — fill every field, then open the issue -->
- domain: ${seed.domain ?? 0}
- concept: ${seed.concept ?? 0}
- structure: ${seed.structure ?? 1}
- param: ${seed.param ?? 0}
- term: ${seed.term ?? 'my_skill'}
- formula: ${seed.formula ?? 'v0'}
${(seed.oracle ?? [[0, 0]]).map((p) => `- oracle: ${p.slice(0, -1).join(',')} -> ${p[p.length - 1]}`).join('\n')}
- rationale: ${seed.rationale ?? ''}
`;
}

export function parseIssue(text) {
  const grab = (re) => {
    const m = String(text).match(re);
    return m ? m[1].trim() : null;
  };
  const seed = {
    domain: Number(grab(/^- domain:\s*(\d+)/m)),
    concept: Number(grab(/^- concept:\s*(\d+)/m)),
    structure: Number(grab(/^- structure:\s*(\d+)/m)),
    param: Number(grab(/- param:\s*(\d+)/m)),
    term: grab(/- term:\s*(.+)/m),
    formula: grab(/- formula:\s*(.+)/m),
    rationale: grab(/- rationale:\s*(.*)/m) || '',
    oracle: [...String(text).matchAll(/- oracle:\s*(.+?)\s*->\s*(-?\d+)/g)]
      .map((m) => [...m[1].split(',').map((s) => Number(s.trim())),
                   Number(m[2])]),
  };
  if (seed.oracle.length === 0) seed.oracle = [[0, 0]];
  return parseSeedJson(JSON.stringify(seed));
}

function prBody(seed, verif) {
  return `## GWP-SEED: ${seed.term} (${verif.key})
Label: \`${PR_LABEL}\` (stranger tier — maintainer review required)

\`\`\`json
${JSON.stringify({ ...seed, verification: verif }, null, 2)}
\`\`\`
`;
}

/* ------------------------------------------------------------ CLI ------- */
function main(argv) {
  const a = argv.slice(2);
  const flag = (n, d) => {
    const i = a.indexOf(`--${n}`);
    return i >= 0 ? a[i + 1] : d;
  };
  const mode = a[0];
  const outDir = flag('out', path.join(ROOT, 'build', 'gwp_seed_out'));
  const opts = { outDir, login: flag('peer', 'BachDaThan') };
  if (mode === 'auto') {
    const inbox = flag('inbox', path.join(ROOT, 'seeds_inbox'));
    const res = autoHarvest(inbox, opts);
    console.log(JSON.stringify({ mode: 'auto', egress: 'none', results: res },
      null, 2));
    return 0;
  }
  if (mode === 'webmcp') {
    const payloadFile = flag('payload', null);
    if (!payloadFile) { console.error('webmcp needs --payload FILE'); return 2; }
    const res = webmcpHarvest(fs.readFileSync(payloadFile, 'utf8'), opts);
    console.log(JSON.stringify({ mode: 'webmcp', egress: 'none', results: res },
      null, 2));
    return res.every((r) => r.accepted) ? 0 : 1;
  }
  if (mode === 'issue') {
    const from = flag('from', null);
    if (from) {
      const seed = parseIssue(fs.readFileSync(from, 'utf8'));
      const verif = verifySeed(seed);
      console.log(JSON.stringify({ mode: 'issue-parse', verification: verif },
        null, 2));
      return verif.ok ? 0 : 1;
    }
    process.stdout.write(issueTemplate({}));
    return 0;
  }
  console.error('usage: gwp_seed.mjs auto|webmcp|issue [--inbox DIR] ' +
                '[--payload FILE] [--from FILE] [--peer LOGIN] [--out DIR]');
  return 2;
}

const invokedDirectly = process.argv[1] &&
  path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (invokedDirectly) process.exit(main(process.argv));
