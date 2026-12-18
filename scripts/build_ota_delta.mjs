#!/usr/bin/env node
// ViNext v6.0 Omega — Co-Evolutionary Living App Binary Delta OTA Builder
// Generates & cryptographically verifies compact SLH-DSA-SHAKE-128f signed
// binary differential delta patches between a base core binary and a target.
import { execFileSync } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');
const OMEGA = path.join(ROOT, 'build', 'vinext_omega');

function sha256(p) {
  return crypto.createHash('sha256').update(fs.readFileSync(p)).digest('hex');
}

function main() {
  const args = process.argv.slice(2);
  const get = (flag, def = null) => {
    const i = args.indexOf(flag);
    return (i >= 0 && args[i + 1]) ? args[i + 1] : def;
  };
  const base = get('--base');
  const target = get('--target');
  const out = get('--out', path.join(ROOT, 'build', 'ota', 'core.vndelta'));
  const seed = get('--seed', process.env.VINEXT_OTA_SEED || 'vinext-omega-ota-v6-2026');
  const manifestOut = get('--manifest', null);

  if (!base || !target) {
    console.error('Usage: build_ota_delta.mjs --base <old> --target <new> [--out file.vndelta] [--seed s] [--manifest m.json]');
    process.exit(2);
  }
  if (!fs.existsSync(OMEGA)) {
    console.error(`Missing ${OMEGA} — run 'make build/vinext_omega' first.`);
    process.exit(1);
  }
  fs.mkdirSync(path.dirname(path.resolve(out)), { recursive: true });
  const encRaw = execFileSync(OMEGA, ['delta-encode', seed, base, target, out], { encoding: 'utf8' });
  const enc = JSON.parse(encRaw);

  // Immediately verify round-trip apply before emitting manifest
  const verifyOut = out + '.verify.tmp';
  try {
    const appRaw = execFileSync(OMEGA, ['delta-apply', enc.pk, base, out, verifyOut], { encoding: 'utf8' });
    const app = JSON.parse(appRaw);
    if (!app.applied || sha256(verifyOut) !== sha256(target)) {
      throw new Error('OTA delta round-trip SHA-256 mismatch!');
    }
  } finally {
    try { fs.rmSync(verifyOut, { force: true }); } catch { /* ignore */ }
  }

  const manifest = {
    version: '8.0.0-vinext',
    algorithm: 'vcdiff-copy-add+lz77-rans+slh-dsa-shake-128f',
    base_bytes: enc.base_bytes,
    target_bytes: enc.target_bytes,
    ops_comp_bytes: enc.ops_comp_bytes,
    total_delta_bytes: enc.total_delta_bytes,
    delta_file: path.basename(out),
    base_sha256: sha256(base),
    target_sha256: sha256(target),
    delta_sha256: sha256(out),
    slh_dsa_pk: enc.pk,
    verified_roundtrip: true,
    created_at: new Date().toISOString(),
  };
  if (manifestOut) {
    fs.mkdirSync(path.dirname(path.resolve(manifestOut)), { recursive: true });
    fs.writeFileSync(manifestOut, JSON.stringify(manifest, null, 2) + '\n', 'utf8');
  }
  console.log(JSON.stringify(manifest, null, 2));
}

main();
