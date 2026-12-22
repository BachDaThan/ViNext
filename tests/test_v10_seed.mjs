#!/usr/bin/env node
/**
 * ViNext v10.0 — Pillar 6 test: GENESIS-IMMUNE-HARVEST (GWP-SEED)
 * 3 harvest paths, 2-tier permissions, Local DP, ZK-SMT witness, no-egress.
 */
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  parseSeedJson, alphaRename, affineOfRpn, evalRpn, verifySeed,
  localDpObs, zkWitness, signWitness, elitistDecide, peerTier,
  autoHarvest, webmcpHarvest, issueTemplate, parseIssue, PR_LABEL,
  TRUST_FILE,
} from '../scripts/gwp_seed.mjs';

let npass = 0, nfail = 0;
const ok = (m) => { npass++; console.log(`  [PASS ${String(npass).padStart(2, '0')}] ${m}`); };
const bad = (m) => { nfail++; console.log(`  [FAIL] ${m}`); };

const VALID = {
  domain: 0, concept: 5, structure: 1, param: 605, term: 'schedule',
  formula: 'v0 9 * 0 +', oracle: [[1, 9], [0, 0], [2, 18], [10, 90]],
  obs: { a: 12, b: 4, c: 1, d: 0 }, rationale: 'minutes = 9 * until',
};

console.log('=== ViNext v10.0 — Pillar 6: GWP-SEED / IMMUNE-HARVEST ===');

/* ---- parse + bounds ---- */
try { parseSeedJson(JSON.stringify({ ...VALID, domain: 300 })); bad('domain bound'); }
catch { ok('domain out of 0..255 rejected'); }
try { parseSeedJson(JSON.stringify({ ...VALID, oracle: [] })); bad('empty oracle'); }
catch { ok('empty oracle rejected (fail-closed)'); }

/* ---- affine proof + oracle ---- */
const v = verifySeed(parseSeedJson(JSON.stringify(VALID)));
if (v.ok && v.affine.a === 9 && v.affine.b === 0 && v.oracle_points === 4)
  ok('affine proof (a=9,b=0) + 4 exact oracle points');
else { console.log(JSON.stringify(v)); bad('valid seed verify'); }

const badAff = verifySeed(parseSeedJson(JSON.stringify(
  { ...VALID, formula: 'v0 v0 *', oracle: [[3, 9]] })));
if (!badAff.ok && badAff.reason === 'not_affine')
  ok('non-affine seed rejected (not_affine)');
else bad('non-affine accepted');

const badOra = verifySeed(parseSeedJson(JSON.stringify(
  { ...VALID, oracle: [[1, 10]] })));
if (!badOra.ok && badOra.reason === 'oracle_mismatch')
  ok('oracle divergence rejected (oracle_mismatch, CRC must be 0)');
else bad('diverging oracle accepted');

const multi = verifySeed(parseSeedJson(JSON.stringify(
  { ...VALID, formula: 'v0 v1 +', oracle: [[1, 2, 3]] })));
if (!multi.ok && multi.reason === 'not_affine')
  ok('multi-var seed rejected in harvest path (single-var contract)');
else bad('multi-var accepted');

/* ---- E-Graph alpha-renaming ---- */
const a1 = alphaRename('v3 v0 v3 + +');
const a2 = alphaRename('v0 v1 v0 + +');
if (a1.canon === a2.canon)
  ok(`alpha-renaming: '${a1.canon}' == '${a2.canon}' (dedup key)`);
else bad('alpha renaming');

/* ---- Local DP ---- */
let min = 1e9, max = -1e9;
for (let i = 0; i < 300; i++) {
  const o = localDpObs({ a: 12, b: 4, c: 1, d: 0 }, 2.0);
  for (const k of ['a', 'b', 'c', 'd']) {
    if (o[k] < 0 || o[k] > 20) { bad('dp out of clip range'); break; }
    min = Math.min(min, o[k]); max = Math.max(max, o[k]);
  }
}
if (min >= 0 && max <= 20)
  ok(`Local DP: 300 draws within clip [0,20], observed spread ${min}..${max}`);
const det = localDpObs({ a: 12, b: 4, c: 1, d: 0 }, 5.0, () => 0.5);
if (det.a === 12 && det.b === 4) ok('Local DP deterministic edge (u=0 -> zero noise)');
else bad('dp deterministic edge');

/* ---- ZK-SMT witness + SLH signing ---- */
const wit = zkWitness(parseSeedJson(JSON.stringify(VALID)), v);
if (wit.checks.affine && wit.checks.oracle_exact &&
    /^[0-9a-f]{64}$/.test(wit.oracle_sha3))
  ok('ZK-SMT witness: affine + oracle digest (sha3-256) recorded');
else bad('witness content');
const tmpOut = fs.mkdtempSync(path.join(os.tmpdir(), 'gwp-wit-'));
const signed = signWitness(wit, tmpOut);
if (signed.signed && fs.existsSync(signed.witness) &&
    fs.existsSync(`${signed.witness}.slhsig`))
  ok('witness SLH-DSA signed via local zkslith (build/offline_delta)');
else bad('witness signing');

/* ---- elitist replace ---- */
if (elitistDecide(null, { oracle_points: 1 }) === 'replace' &&
    elitistDecide({ oracle_points: 4 }, { oracle_points: 4 }) === 'keep' &&
    elitistDecide({ oracle_points: 4 }, { oracle_points: 6 }) === 'replace')
  ok('elitist: incumbent kept on tie, replaced only when strictly better');
else bad('elitist rule');

/* ---- 2-tier permissions ---- */
if (peerTier('BachDaThan') === 'trusted' && peerTier('someone-else') === 'stranger')
  ok(`2-tier: BachDaThan trusted, stranger -> label '${PR_LABEL}'`);
else bad('peer tiers');
assert.ok(fs.existsSync(TRUST_FILE), 'TRUSTED_PEERS.txt must exist');

/* ---- path 1: zero-prompt auto-harvest (opt-in inbox) ---- */
const inbox = fs.mkdtempSync(path.join(os.tmpdir(), 'gwp-inbox-'));
const outAuto = fs.mkdtempSync(path.join(os.tmpdir(), 'gwp-auto-'));
fs.writeFileSync(path.join(inbox, 'sched.json'), JSON.stringify(VALID));
fs.writeFileSync(path.join(inbox, 'sched_alpha.json'),
  JSON.stringify({ ...VALID, formula: 'v0 6 * v0 3 * +',
                   oracle: [[1, 9], [0, 0]] })); /* E-Graph-eq: 6x+3x == 9x */
fs.writeFileSync(path.join(inbox, 'junk.json'), JSON.stringify({ ...VALID, formula: 'v0 v0 *' }));
const autoRes = autoHarvest(inbox, { outDir: outAuto, dp: true, rng: () => 0.5 });
const acc = autoRes.filter((r) => r.accepted);
const rej = autoRes.filter((r) => !r.accepted);
if (acc.length === 2 && rej.length === 1 && rej[0].reason === 'not_affine')
  ok('auto path: valid accepted, non-affine dropped fail-closed');
else { console.log(JSON.stringify(autoRes)); bad('auto accept/reject'); }

const mergedDir = path.join(outAuto, 'auto_merged');
const files = fs.existsSync(mergedDir) ? fs.readdirSync(mergedDir) : [];
if (files.length === 1)
  ok('trusted tier auto-merges ONE record (6x+3x deduped, elitist keep)');
else { console.log(files); bad('elitist merge'); }

/* stranger tier -> pending + PR label */
const outStr = fs.mkdtempSync(path.join(os.tmpdir(), 'gwp-str-'));
fs.writeFileSync(path.join(inbox, 'sched2.json'),
  JSON.stringify({ ...VALID, concept: 7, param: 687 }));
const strRes = autoHarvest(inbox, { outDir: outStr, dp: false, login: 'random-guy' });
const pend = path.join(outStr, 'pending');
const pfiles = fs.existsSync(pend) ? fs.readdirSync(pend) : [];
const rec = pfiles.length
  ? JSON.parse(fs.readFileSync(path.join(pend, pfiles[0]), 'utf8')) : null;
if (pfiles.length >= 1 && rec && rec.pr_label === PR_LABEL && rec.pr_body)
  ok('stranger tier: pending record + PR body pre-labelled verified-community-seed');
else bad('stranger PR payload');

/* ---- path 2: WebMCP 0-touch ---- */
const outMcp = fs.mkdtempSync(path.join(os.tmpdir(), 'gwp-mcp-'));
const mcpOk = webmcpHarvest(JSON.stringify({ ...VALID, concept: 6, param: 611 }),
  { outDir: outMcp });
const mcpBad = webmcpHarvest(JSON.stringify({ domain: 999 }), { outDir: outMcp });
if (mcpOk[0].accepted && mcpOk[0].tier === 'trusted' &&
    !mcpBad[0].accepted)
  ok('WebMCP path: valid payload minted 0-touch, malformed rejected');
else { console.log(mcpOk, mcpBad); bad('webmcp path'); }

/* ---- path 3: pre-filled GitHub Issue 1-touch ---- */
const tpl = issueTemplate(VALID);
if (tpl.includes('- domain: 0') && tpl.includes('- formula: v0 9 * 0 +') &&
    tpl.includes('- oracle: 1 -> 9'))
  ok('Issue template pre-filled (1-touch: every field ready)');
else bad('issue template');
const back = parseIssue(tpl);
const vBack = verifySeed(back);
if (vBack.ok && back.term === VALID.term && back.oracle.length === 4)
  ok('filled Issue parses back and passes the same verification gate');
else { console.log(JSON.stringify(back)); bad('issue parse'); }

/* ---- no-egress by construction ---- */
const src = fs.readFileSync(
  fileURLToPath(new URL('../scripts/gwp_seed.mjs', import.meta.url)), 'utf8');
const egress = ['fetch(', 'node:http', 'node:net', 'node:tls', 'XMLHttpRequest',
                'https://', 'http://'];
const hit = egress.find((t) => src.includes(t));
if (!hit)
  ok('no-egress: zero network primitives in gwp_seed.mjs (local files only)');
else { console.log('found:', hit); bad('egress primitive present'); }

console.log(`=== GWP-SEED: ${npass} PASS, ${nfail} FAIL ===`);
process.exit(nfail === 0 ? 0 : 1);
