#!/usr/bin/env node
/**
 * ViNext v9.1 — WebAssembly capsule runner (silent fallback path of run.sh).
 * Runs `vinext_omni.component.wasm` where ELF/PE execution is blocked
 * (ChatGPT / Claude / E2B / Node / Wasmtime sandboxes). Zero dependencies.
 *
 * Usage:
 *   node capsule_wasm.mjs selftest
 *   node capsule_wasm.mjs verify
 *   node capsule_wasm.mjs decode num3 <wire>
 *   node capsule_wasm.mjs decode soma <wire>
 *   node capsule_wasm.mjs lex <term>
 *   node capsule_wasm.mjs version
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const DIR = path.dirname(fileURLToPath(import.meta.url));
const WASM = [
  path.join(DIR, 'vinext_omni.component.wasm'),
  path.join(DIR, 'bundle', 'vinext_omni.component.wasm'),
  path.join(DIR, '..', '..', '..', 'build', 'vinext_omni.component.wasm'),
].find((p) => fs.existsSync(p));
if (!WASM) {
  console.error('capsule_wasm: vinext_omni.component.wasm not found');
  process.exit(1);
}
const buf = fs.readFileSync(WASM);
if (!WebAssembly.validate(buf)) {
  console.error('capsule_wasm: WebAssembly.validate failed');
  process.exit(1);
}
const e = (await WebAssembly.instantiate(await WebAssembly.compile(buf), {})).exports;
const enc = new TextEncoder();
const dec = new TextDecoder();
const out = (n) => dec.decode(new Uint8Array(e.memory.buffer, e.omni_out_base(), n));
const inb = () => new Uint8Array(e.memory.buffer, e.omni_in_base());
const put = (s) => { inb().set(enc.encode(s)); };

const [cmd, ...args] = process.argv.slice(2);
switch (cmd) {
  case 'selftest': {
    e.omni_init();
    const sc = e.omni_lexicon_selfcheck();
    put('1.778.000.012.83');
    const num3 = JSON.parse(out(e.omni_num3_decode(16)));
    put('2.865.800.072.118.042.910.4');
    const soma = JSON.parse(out(e.omni_soma_decode(27)));
    put('code_ast');
    const lex = JSON.parse(out(e.omni_lexicon_lookup(8)));
    let tail = null;
    const v9l = [path.join(DIR, 'vinext_omni_seed.v9l'), path.join(DIR, 'bundle', 'vinext_omni_seed.v9l')]
      .find((p) => fs.existsSync(p));
    const pkP = [path.join(DIR, 'root_pk.hex'), path.join(DIR, 'bundle', 'root_pk.hex')]
      .find((p) => fs.existsSync(p));
    const sigP = [path.join(DIR, 'root_sig.slhsig'), path.join(DIR, 'bundle', 'root_sig.slhsig')]
      .find((p) => fs.existsSync(p));
    if (v9l && pkP && sigP) {
      const pk = Buffer.from(fs.readFileSync(pkP, 'utf8').trim(), 'hex');
      const sig = fs.readFileSync(sigP);
      const lexBytes = fs.readFileSync(v9l);
      const mem = new Uint8Array(e.memory.buffer);
      mem.set(pk, e.omni_pk_base());
      mem.set(sig.subarray(0, 17088), e.omni_sig_base());
      mem.set(lexBytes, e.omni_msg_base());
      const t0 = performance.now();
      const rc = e.omni_lex_load_verify(lexBytes.length);
      tail = { rc, ms: +(performance.now() - t0).toFixed(2), ok: rc > 0 };
    }
    const ok = sc === 1794 && num3.ok === 1 && soma.ok === 1 && lex.ok === 1 &&
      (!tail || tail.ok);
    console.log(JSON.stringify({
      ok, runner: 'wasm', module: 'vinext_omni.component.wasm', imports: 0,
      selfcheck_index_bytes: sc, num3: !!num3.ok, soma: !!soma.ok,
      lexicon: lex.term, tail_verify: tail,
    }));
    process.exit(ok ? 0 : 1);
  }
  case 'verify': {
    e.omni_init();
    const v9l = [path.join(DIR, 'vinext_omni_seed.v9l'), path.join(DIR, 'bundle', 'vinext_omni_seed.v9l')]
      .find((p) => fs.existsSync(p));
    const pkP = [path.join(DIR, 'root_pk.hex'), path.join(DIR, 'bundle', 'root_pk.hex')]
      .find((p) => fs.existsSync(p));
    const sigP = [path.join(DIR, 'root_sig.slhsig'), path.join(DIR, 'bundle', 'root_sig.slhsig')]
      .find((p) => fs.existsSync(p));
    if (!v9l || !pkP || !sigP) {
      console.log(JSON.stringify({ ok: 0, error: 'tail lexicon artifacts missing' }));
      process.exit(1);
    }
    const pk = Buffer.from(fs.readFileSync(pkP, 'utf8').trim(), 'hex');
    const sig = fs.readFileSync(sigP);
    const lexBytes = fs.readFileSync(v9l);
    const mem = new Uint8Array(e.memory.buffer);
    mem.set(pk, e.omni_pk_base());
    mem.set(sig.subarray(0, 17088), e.omni_sig_base());
    mem.set(lexBytes, e.omni_msg_base());
    const t0 = performance.now();
    const rc = e.omni_lex_load_verify(lexBytes.length);
    const ms = +(performance.now() - t0).toFixed(2);
    console.log(JSON.stringify({ ok: rc > 0, rc, verify_ms: ms, scheme: 'SLH-DSA-SHAKE-128f' }));
    process.exit(rc > 0 ? 0 : 1);
  }
  case 'decode': {
    const [kind, wire] = args;
    if (!kind || !wire) { console.error('decode num3|soma <wire>'); process.exit(2); }
    e.omni_init();
    put(wire);
    const n = kind === 'num3' ? e.omni_num3_decode(wire.length)
      : kind === 'soma' ? e.omni_soma_decode(wire.length) : -99;
    if (n < 0) { console.log(JSON.stringify({ ok: 0, codec: kind, rc: n })); process.exit(1); }
    console.log(out(n));
    break;
  }
  case 'lex': {
    const [term] = args;
    if (!term) { console.error('lex <term>'); process.exit(2); }
    e.omni_init();
    put(term);
    const n = e.omni_lexicon_lookup(term.length);
    if (n < 0) { console.log(JSON.stringify({ ok: 0, term, rc: n })); process.exit(1); }
    console.log(out(n));
    break;
  }
  case 'version':
    e.omni_init();
    console.log(out(e.omni_version(0, 512)));
    break;
  default:
    console.error(`capsule_wasm: unknown command: ${cmd || '(none)'}`);
    process.exit(2);
}
