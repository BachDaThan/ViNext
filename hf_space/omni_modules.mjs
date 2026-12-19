import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { writeFile, mkdtemp, rename, rm } from 'node:fs/promises';
import path from 'node:path';

const exec = promisify(execFile);
const integer = (x, min, max) => Number.isInteger(x) && x >= min && x <= max;

export function renderOmniModule(domain, report) {
  if (report.version !== 1) throw new Error('unsupported OMNI report');
  if (domain === 'graph' && report.format === 'ViNext-Omni-Graph') {
    const { vertices: n, root, hops, rounds, rotation } = report;
    if (!integer(n, 2, 4) || !integer(root, 0, n - 1) || !integer(rotation, 0, n - 1) ||
        !integer(hops, 1, n - 1) || rounds !== hops || report.graphs_checked !== 2 ** (n * n))
      throw new Error('invalid graph discovery');
    return { source: `// Row-major directed adjacency bitmap; result is a vertex bitmap.
fn omni_reachable(edges) {
    let seen = ${1 << root};
    let wave = seen;
    let i = 0;
    while (i < ${rounds} && wave != 0) {
        let next = 0;
        let k = 0;
        while (k < ${n}) {
            let v = (k + ${rotation}) % ${n};
            if ((wave & (1 << v)) != 0) { next = next | ((edges >> (v * ${n})) & ${(1 << n) - 1}); }
            k += 1;
        }
        wave = next & (seen ^ ${(1 << n) - 1});
        seen = seen | wave;
        i += 1;
    }
    return seen;
}
`, check: `fn main() { if (omni_reachable(0) != ${1 << root}) { return 1; } if (omni_reachable(${2 ** (n * n) - 1}) != ${(1 << n) - 1}) { return 2; } return 0; }` };
  }
  if (domain === 'utf8' && report.format === 'ViNext-Omni-UTF8' && report.guards === 7 && report.prefixes_checked === 2164936) {
    return { source: `// Decode one RFC 3629 scalar. On success store i64 at out and return consumed bytes.
// On failure return 0 without writing out. The caller owns both buffers.
fn omni_utf8_decode(src, len, out) {
    if (len <= 0) { return 0; }
    let b = load8(src);
    let n = 1;
    let value = b;
    let minimum = 0;
    if (b >= 128) {
        if (b < 192 || b >= 248) { return 0; }
        if (b < 224) { n = 2; value = b & 31; minimum = 128; }
        else { if (b < 240) { n = 3; value = b & 15; minimum = 2048; }
            else { n = 4; value = b & 7; minimum = 65536; } }
    }
    if (len < n) { return 0; }
    let i = 1;
    while (i < n) {
        let c = load8(src + i);
        if ((c & 192) != 128) { return 0; }
        value = (value << 6) | (c & 63);
        i += 1;
    }
    if (value < minimum || value > 1114111 || (value >= 55296 && value <= 57343)) { return 0; }
    store64(out, value);
    return n;
}
`, check: `fn main() { let b = syscall6(9, 0, 4096, 3, 34, -1, 0); store8(b, 194); store8(b+1, 162); if (omni_utf8_decode(b, 2, b+8) != 2 || load64(b+8) != 162) { return 1; } if (omni_utf8_decode(b, 1, b+8) != 0) { return 2; } return 0; }` };
  }
  if (domain === 'protocol' && report.format === 'ViNext-Omni-Protocol' && integer(report.variant, 0, 3) &&
      integer(report.tag, 0, 255) && report.records_checked === 65536) {
    const little = report.variant & 1;
    const [first, second] = report.variant & 2 ? ['value', 'id'] : ['id', 'value'];
    const stores = (text, offset) => [...text].map((c, i) => `    store8(dst + ${offset} + ${i}, ${c.charCodeAt(0)});`).join('\n');
    const prefix = `{"${first}":`, mid = `,"${second}":`;
    return { source: `// Canonical two-field telemetry encoders. Return bytes written or -1 without writing.
fn omni_record_binary(id, value, dst, cap) {
    if (id < 0 || id > 255 || value < 0 || value > 255 || cap < 4) { return -1; }
    store8(dst, ${report.tag});
    store8(dst + 1, ${little ? 'id' : '0'});
    store8(dst + 2, ${little ? '0' : 'id'});
    store8(dst + 3, value);
    return 4;
}
fn omni_decimal_size(n) { if (n >= 100) { return 3; } if (n >= 10) { return 2; } return 1; }
fn omni_decimal_emit(dst, n, digits) {
    let i = digits;
    while (i > 0) { i -= 1; store8(dst + i, 48 + n % 10); n = n / 10; }
    return digits;
}
fn omni_record_json(id, value, dst, cap) {
    if (id < 0 || id > 255 || value < 0 || value > 255) { return -1; }
    let a = omni_decimal_size(${first});
    let b = omni_decimal_size(${second});
    let len = ${prefix.length + mid.length + 1} + a + b;
    if (cap < len) { return -1; }
${stores(prefix, '0')}
    omni_decimal_emit(dst + ${prefix.length}, ${first}, a);
${stores(mid, `${prefix.length} + a`)}
    omni_decimal_emit(dst + ${prefix.length + mid.length} + a, ${second}, b);
    store8(dst + len - 1, 125);
    return len;
}
`, check: `fn main() { let b = syscall6(9, 0, 4096, 3, 34, -1, 0); if (omni_record_binary(19, 253, b, 4) != 4 || load8(b) != ${report.tag} || load8(b+${little ? 1 : 2}) != 19 || load8(b+3) != 253) { return 1; } if (omni_record_json(19, 253, b, 64) != ${prefix.length + mid.length + 6}) { return 2; } if (load8(b) != 123) { return 3; } return 0; }` };
  }
  throw new Error('invalid OMNI discovery');
}

export async function distillOmniModule({ domain, report, compiler, pg, key, expectedKey, outDir, name }) {
  const { source, check } = renderOmniModule(domain, report);
  const temp = await mkdtemp(path.join(outDir, '.omni-'));
  try {
    const module = path.join(temp, `${domain}.vn`);
    const harness = path.join(temp, 'check.vn');
    const binary = path.join(temp, 'check');
    await writeFile(module, source);
    await writeFile(harness, `${source}\n${check}\n`);
    await exec(compiler, [harness, '-o', binary], { timeout: 15000 });
    await exec(binary, [], { timeout: 10000 });
    const { stdout } = await exec(pg, ['sign-module', '--opt-in', '--key', key, '--in', module,
      '--receipt', `${module}.slhsig`], { timeout: 30000 });
    const signed = JSON.parse(stdout);
    if (!signed.verified || signed.pk !== expectedKey) throw new Error('OMNI module signer mismatch');
    await rm(harness);
    await rm(binary);
    await writeFile(path.join(temp, 'discovery.json'), JSON.stringify(report) + '\n');
    await rename(temp, path.join(outDir, name));
  } finally {
    await rm(temp, { recursive: true, force: true });
  }
}
