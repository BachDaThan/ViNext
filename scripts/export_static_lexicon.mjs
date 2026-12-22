#!/usr/bin/env node
/**
 * ViNext v10.0 — Pillar 2: static 4 KB lexicon store exporter (GWP-1.0)
 *
 * Splits the canonical OMNI-LEXICON image into fixed 4,096-byte static pages
 * that any LLM sandbox can fetch straight from the GitHub CDN (raw.githubusercontent
 * on `main`) with zero server and zero background process:
 *
 *   lexicon_pages/page_000.bin .. page_NNN.bin   (N = ceil(bytes/4096) <= 256)
 *   lexicon_pages/manifest.json                  (content-addressed, SLH-signed)
 *   lexicon_pages/manifest.json.slhsig           (FIPS 205 SLH-DSA-SHAKE-128f)
 *   lexicon_pages/manifest.gwp                   (GWP-1.0 self-certifying text frame)
 *
 * The manifest carries a SHA-256 per page + a GWP-1.0 MANI frame so a reader
 * can verify integrity from the text line alone, and authenticity from the
 * SLH signature over the exact manifest bytes.
 *
 * Three approaches compared (DGM decision):
 *   1. One big blob          — simplest, but no range/CDN caching, one big
 *      download per lookup: rejected.
 *   2.行-per-entry JSON pages — human friendly, but JSON overhead ~3x on a
 *      18.8 KB lexicon and unstable byte layout: rejected.
 *   3. Fixed 4,096 B binary pages + signed manifest (CHOSEN): O(1) page
 *      addressing (8-bit page id fits the GWP body), CDN-cache friendly,
 *      byte-stable across runs, SLH authenticity where it matters.
 *
 * Usage:
 *   node scripts/export_static_lexicon.mjs [--src FILE] [--dir DIR]
 *        [--seed SEED] [--out-report FILE]
 * Zero npm dependencies. Requires build/offline_delta (make capsule).
 */
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const PAGE_SIZE = 4096;
const MAX_PAGES = 256;

function parseArgs(argv) {
  const a = { src: path.join(ROOT, 'ai_train', 'omni_lexicon_seed_v9.txt'),
              dir: path.join(ROOT, 'lexicon_pages'),
              seed: 'gwp-static-lexicon-v10',
              out: path.join(ROOT, 'build', 'gwp_static_report.json') };
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === '--src') a.src = path.resolve(argv[++i]);
    else if (argv[i] === '--dir') a.dir = path.resolve(argv[++i]);
    else if (argv[i] === '--seed') a.seed = argv[++i];
    else if (argv[i] === '--out') a.out = path.resolve(argv[++i]);
    else { console.error(`unknown arg ${argv[i]}`); process.exit(2); }
  }
  return a;
}

/* ---- Verhoeff D5 (same tables as core/omni_num.c) for the GWP frame ---- */
const VD = [
  [0,1,2,3,4,5,6,7,8,9],[1,2,3,4,0,6,7,8,9,5],[2,3,4,0,1,7,8,9,5,6],
  [3,4,0,1,2,8,9,5,6,7],[4,0,1,2,3,9,5,6,7,8],[5,9,8,7,6,0,4,3,2,1],
  [6,5,9,8,7,1,0,4,3,2],[7,6,5,9,8,2,1,0,4,3],[8,7,6,5,9,3,2,1,0,4],
  [9,8,7,6,5,4,3,2,1,0]];
const VP = [
  [0,1,2,3,4,5,6,7,8,9],[1,5,7,6,2,8,3,0,9,4],[5,8,0,3,7,9,6,1,4,2],
  [8,9,1,6,0,4,3,5,2,7],[9,4,5,3,1,2,6,8,7,0],[4,2,8,6,5,7,3,9,0,1],
  [2,7,9,3,8,0,6,4,1,5],[7,0,4,6,9,1,3,2,5,8]];
/* VI[c] = digit d such that VD[c][d] == 0 (dihedral inverse table) */
const VI = (() => {
  const vi = new Array(10);
  for (let c = 0; c < 10; c++) for (let d = 0; d < 10; d++) if (VD[c][d] === 0) vi[c] = d;
  return vi; })();

function verhoeffCompute(digits) {
  let c = 0;
  const n = digits.length;
  for (let i = 0; i < n; i++) {
    const pidx = ((n - i) % 8 + 8) % 8;
    c = VD[c][VP[pidx][digits[i]]];
  }
  return VI[c];
}

/* ---- GWP-1.0 base frame (mirrors core/genesis_wire.c exactly) ---- */
function gwpDigestDigits(kind, seq, bodyRaw) {
  const pre = Buffer.concat([
    Buffer.from('GWP1', 'ascii'),
    Buffer.from(kind, 'ascii'),
    Buffer.from(String(seq), 'ascii'),
    Buffer.from([0]),
    Buffer.from(bodyRaw, 'utf8'),
  ]);
  const d = crypto.createHash('sha3-256').update(pre).digest();
  let out = '';
  for (let i = 0; i < 24; i++) out += String(d[i]).padStart(3, '0');
  return out;
}

function gwpEscape(raw) {
  let out = '';
  for (const ch of Buffer.from(raw, 'utf8')) {
    const c = String.fromCharCode(ch);
    if (c === '%' || c === '|' || c === '\r' || c === '\n')
      out += '%' + ch.toString(16).toUpperCase().padStart(2, '0');
    else out += c;
  }
  return out;
}

function gwpBuild(kind, seq, body) {
  if (!/^[A-Z]{4}$/.test(kind)) throw new Error(`bad kind ${kind}`);
  const seqd = String(seq);
  const dig = gwpDigestDigits(kind, seq, body);
  const chk = seqd + dig;
  const digits = chk.split('').map(Number);
  const c1 = verhoeffCompute(digits);
  const c2 = verhoeffCompute([...digits, c1]);
  return `GWP1|${kind}|${seqd}|${gwpEscape(body)}|${dig}.${c1}${c2}`;
}

function sha256hex(buf) { return crypto.createHash('sha256').update(buf).digest('hex'); }

function main() {
  const args = parseArgs(process.argv.slice(2));
  if (!fs.existsSync(args.src)) { console.error(`missing source lexicon: ${args.src}`); process.exit(1); }
  const offline = path.join(ROOT, 'build', 'offline_delta');
  if (!fs.existsSync(offline)) {
    console.error('build/offline_delta missing — run `make capsule` (or make all) first');
    process.exit(1);
  }

  const src = fs.readFileSync(args.src);
  const nPages = Math.max(1, Math.ceil(src.length / PAGE_SIZE));
  if (nPages > MAX_PAGES) { console.error(`lexicon needs ${nPages} pages > ${MAX_PAGES}`); process.exit(1); }

  fs.mkdirSync(args.dir, { recursive: true });
  /* drop stale pages from a previous export (deterministic directory) */
  for (const f of fs.readdirSync(args.dir)) {
    if (/^page_\d{3}\.bin$/.test(f)) fs.unlinkSync(path.join(args.dir, f));
  }

  const pages = [];
  for (let i = 0; i < nPages; i++) {
    const chunk = src.subarray(i * PAGE_SIZE, Math.min((i + 1) * PAGE_SIZE, src.length));
    const name = `page_${String(i).padStart(3, '0')}.bin`;
    fs.writeFileSync(path.join(args.dir, name), chunk);
    pages.push({ id: i, file: `lexicon_pages/${name}`, bytes: chunk.length, sha256: sha256hex(chunk) });
  }

  const srcSha = sha256hex(src);
  const body = `npages=${nPages}&total=${src.length}&src=${srcSha.slice(0, 32)}`;
  const frame = gwpBuild('MANI', 1, body);

  const manifest = {
    gwp: 'GWP-1.0',
    kind: 'MANI',
    seq: 1,
    frame,
    page_size: PAGE_SIZE,
    n_pages: nPages,
    total_bytes: src.length,
    source: path.relative(ROOT, args.src).replaceAll('\\', '/'),
    source_sha256: srcSha,
    pages,
    signed_by: 'SLH-DSA-SHAKE-128f (FIPS 205) via offline_delta sign-file',
    signature_seed: args.seed,
  };
  const mpath = path.join(args.dir, 'manifest.json');
  fs.writeFileSync(mpath, JSON.stringify(manifest, null, 2) + '\n');

  /* sign the exact manifest bytes */
  const sigPath = mpath + '.slhsig';
  const sign = spawnSync(offline, ['sign-file', '--file', mpath, '--seed', args.seed,
                                   '--out', sigPath], { encoding: 'utf8', cwd: ROOT });
  if (sign.status !== 0) { console.error(`sign-file failed: ${sign.stderr}`); process.exit(1); }
  let pkHex;
  try { pkHex = JSON.parse(sign.stdout).pk; } catch { pkHex = null; }
  if (!pkHex || !/^[0-9a-fA-F]{64}$/.test(pkHex)) {
    console.error(`bad pk from sign-file: ${sign.stdout}`); process.exit(1);
  }
  fs.writeFileSync(path.join(args.dir, 'root_pk.hex'), pkHex + '\n');

  /* verify our own signature chain before reporting success (fail-closed) */
  const ver = spawnSync(offline, ['verify-file', '--file', mpath, '--pk', pkHex, '--box', sigPath],
                        { encoding: 'utf8', cwd: ROOT });
  if (ver.status !== 0) { console.error(`self-verify failed: ${ver.stderr || ver.stdout}`); process.exit(1); }

  /* write the self-certifying text frame next to the manifest */
  fs.writeFileSync(path.join(args.dir, 'manifest.gwp'), frame + '\n');

  const report = { ok: true, dir: path.relative(ROOT, args.dir), n_pages: nPages,
                   total_bytes: src.length, page_size: PAGE_SIZE,
                   pk_hex: pkHex, frame, manifest_sha256: sha256hex(fs.readFileSync(mpath)) };
  fs.mkdirSync(path.dirname(args.out), { recursive: true });
  fs.writeFileSync(args.out, JSON.stringify(report, null, 2) + '\n');
  console.log(JSON.stringify(report));
}

main();
