#!/usr/bin/env node
/**
 * ViNext v9.0 — Tier-1 OMNI-LEXICON Quarantine (ingest-omni-lexicon.yml)
 *
 * Validates an incoming lexicon batch BEFORE any T2 build/test work runs:
 *   1. size        — batch JSON <= 65,536 B (repository_dispatch payload cap)
 *   2. structure   — version/spdx/base/mints/pk/sig shape + mint field ranges
 *   3. secrets/PII — AWS/GitHub/Slack tokens, private keys, JWTs, e-mail addresses
 *   4. SPDX        — firewall imported from scripts/open_harvester.mjs
 *   5. Verhoeff    — every NUM-3 wire in the batch must pass the chained
 *                    Verhoeff checksum (fail-closed; same tables as core/omni_num.c)
 *   6. SLH-DSA     — build/omni_lex verify --file --pk --sig (FIPS 205
 *                    SLH-DSA-SHAKE-128f over the exact base lexicon bytes)
 *
 * Exit 0 = T1 pass (JSON report to --out and stdout), 1 = rejected.
 * Zero npm dependencies; never prints secret material.
 */
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { checkSpdxFirewall } from './open_harvester.mjs';
import { num3Decode } from '../mcp/server.mjs';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const MAX_BATCH_BYTES = 65536;
const SLH_SIG_BYTES = 17088;
const SLH_PK_HEX = 64;

const SECRET_PATTERNS = [
  ['aws-access-key', /\bAKIA[0-9A-Z]{16}\b/],
  ['github-token', /\b(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9]{20,}\b|github_pat_[A-Za-z0-9_]{20,}/],
  ['slack-token', /\bxox[baprs]-[A-Za-z0-9-]{10,}\b/],
  ['private-key', /-----BEGIN (?:RSA |EC |OPENSSH |PGP )?PRIVATE KEY-----/],
  ['jwt', /\beyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\b/],
  ['e-mail', /\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b/],
  ['api-key-assign', /\b(?:api[_-]?key|secret|password)\s*[:=]\s*["']?[A-Za-z0-9/+_-]{16,}/i],
];

const fail = (report, check, detail) => {
  report.status = 'reject';
  report.failed_check = check;
  report.detail = detail;
  console.error(`[quarantine-T1] REJECT (${check}): ${detail}`);
  console.log(JSON.stringify(report));
  process.exit(1);
};

function main() {
  const args = process.argv.slice(2);
  let batchPath = null, omniLex = path.join(ROOT, 'build', 'omni_lex'), outPath = null;
  for (let i = 0; i < args.length; i++) {
    if (args[i] === '--batch' && args[i + 1]) batchPath = args[++i];
    else if (args[i] === '--omni-lex' && args[i + 1]) omniLex = args[++i];
    else if (args[i] === '--out' && args[i + 1]) outPath = args[++i];
  }
  if (!batchPath) {
    console.error('usage: quarantine_lexicon.mjs --batch <json> [--omni-lex build/omni_lex] [--out report.json]');
    process.exit(1);
  }

  const report = {
    version: '9.0.0-omni',
    tier: 'T1-quarantine',
    status: 'reject',
    checks: {},
    batch_bytes: 0,
    wires_checked: 0,
    mints: 0,
  };

  /* 1. size — hard cap, checked before any parsing */
  const raw = fs.readFileSync(batchPath);
  report.batch_bytes = raw.length;
  if (raw.length > MAX_BATCH_BYTES) fail(report, 'size', `${raw.length} > ${MAX_BATCH_BYTES}`);
  report.checks.size = 'pass';

  /* 2. structure */
  let batch;
  try { batch = JSON.parse(raw.toString('utf8')); }
  catch (e) { fail(report, 'structure', `json: ${e.message}`); }
  if (batch.version !== '9.0.0-omni') fail(report, 'structure', `version=${batch.version}`);
  if (typeof batch.spdx !== 'string' || !batch.spdx) fail(report, 'structure', 'spdx missing');
  if (typeof batch.source !== 'string' || !batch.source || batch.source.length > 128)
    fail(report, 'structure', 'source missing/too long');
  if (typeof batch.base !== 'string') fail(report, 'structure', 'base missing');
  if (!Array.isArray(batch.mints)) fail(report, 'structure', 'mints missing');
  if (typeof batch.pk !== 'string' || !new RegExp(`^[0-9a-f]{${SLH_PK_HEX}}$`).test(batch.pk))
    fail(report, 'structure', 'pk must be 64 lowercase hex');
  let sigBytes = null;
  try { sigBytes = Buffer.from(batch.sig || '', 'base64'); }
  catch { fail(report, 'structure', 'sig not base64'); }
  if (!sigBytes || sigBytes.length !== SLH_SIG_BYTES)
    fail(report, 'structure', `sig must decode to ${SLH_SIG_BYTES} B, got ${sigBytes ? sigBytes.length : 0}`);
  for (const [i, m] of batch.mints.entries()) {
    if (!m || typeof m !== 'object') fail(report, 'structure', `mints[${i}] not an object`);
    const dom = Number(m.domain), con = Number(m.concept), lay = Number(m.layer);
    if (!(Number.isInteger(dom) && dom >= 0 && dom <= 15)) fail(report, 'structure', `mints[${i}].domain range`);
    if (!(Number.isInteger(con) && con >= 0 && con <= 999)) fail(report, 'structure', `mints[${i}].concept range`);
    if (!(Number.isInteger(lay) && lay >= 1 && lay <= 5)) fail(report, 'structure', `mints[${i}].layer range`);
    if (typeof m.term !== 'string' || !m.term || m.term.length > 95) fail(report, 'structure', `mints[${i}].term`);
    if (typeof m.gloss !== 'string' || !m.gloss || m.gloss.length > 511) fail(report, 'structure', `mints[${i}].gloss`);
    if (m.formula !== undefined && typeof m.formula !== 'string') fail(report, 'structure', `mints[${i}].formula`);
  }
  report.mints = batch.mints.length;
  report.checks.structure = 'pass';

  /* 3. secrets / PII scan over every free-text field */
  const haystack = [batch.base, batch.source, ...batch.mints.flatMap((m) => [m.term, m.gloss, m.formula || ''])].join('\n');
  for (const [name, re] of SECRET_PATTERNS) {
    const m = haystack.match(re);
    if (m) fail(report, 'secrets-pii', `${name} match at offset ${m.index}`);
  }
  report.checks['secrets-pii'] = 'pass';

  /* 4. SPDX firewall (same allowlist as the Tier-2/3 harvester) */
  const spdxResult = checkSpdxFirewall(batch.spdx);
  if (!spdxResult || spdxResult.allowed !== true)
    fail(report, 'spdx', `${batch.spdx} rejected: ${spdxResult ? spdxResult.reason || 'firewall' : 'no result'}`);
  report.checks.spdx = 'pass';

  /* 5. Verhoeff (chained KK) over every NUM-3 wire present in the batch */
  const wireRe = /\b\d\.\d{3}\.\d{3}\.\d{3}\.\d{2}(?:~\d{3}\.\d{3})?\b/g;
  const wires = haystack.match(wireRe) || [];
  for (const w of wires) {
    const d = num3Decode(w);
    if (!d.ok) fail(report, 'verhoeff', `wire ${w}: ${d.error || 'checksum'}`);
    report.wires_checked++;
  }
  report.checks.verhoeff = 'pass';

  /* 6. SLH-DSA-SHAKE-128f over the exact base bytes via the C11 verifier */
  const tmpDir = fs.mkdtempSync(path.join(ROOT, 'build', 'quarantine-'));
  try {
    const baseFile = path.join(tmpDir, 'base.lexicon');
    const sigFile = path.join(tmpDir, 'base.slhsig');
    fs.writeFileSync(baseFile, batch.base, 'utf8');
    fs.writeFileSync(sigFile, sigBytes);
    const r = spawnSync(omniLex, ['verify', '--file', baseFile, '--pk', batch.pk, '--sig', sigFile],
      { encoding: 'utf8', cwd: ROOT, timeout: 60000 });
    if (r.status !== 0)
      fail(report, 'slh-dsa', `omni_lex verify rc=${r.status}: ${(r.stderr || '').trim().slice(0, 200)}`);
  } finally {
    try { fs.rmSync(tmpDir, { recursive: true, force: true }); } catch { /* best effort */ }
  }
  report.checks['slh-dsa'] = 'pass';

  report.status = 'pass';
  console.log(`[quarantine-T1] PASS bytes=${report.batch_bytes} mints=${report.mints} wires=${report.wires_checked}`);
  console.log(JSON.stringify(report));
  if (outPath) fs.writeFileSync(outPath, JSON.stringify(report, null, 2) + '\n');
}

main();
