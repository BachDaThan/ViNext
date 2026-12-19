import { createHash } from 'node:crypto';

// Canonical DYN2 ProofGrid payload. The receipt binds the exact report bytes;
// the C verifier independently executes the records, not the JSON metadata.
export function encodeDynamicReport(raw) {
  const report = JSON.parse(raw);
  const { discoveries } = report;
  if (report.format !== 'ViNext-Dynamic-Curriculum' || report.version !== 2 ||
      report.trials !== 5 || report.budget !== 256 || !Array.isArray(discoveries) ||
      discoveries.length < 1 || discoveries.length > 64) throw new Error('invalid DYN2 report header');
  const bytes = Buffer.alloc(40 + 14 * discoveries.length);
  bytes.write('DYN2');
  bytes.writeUInt32LE(discoveries.length, 4);
  createHash('sha3-256').update(raw).digest().copy(bytes, 8);
  const seen = new Set();
  for (const [i, record] of discoveries.entries()) {
    const { id, family, niche, solved, ops } = record;
    if (typeof id !== 'string' || !/^[0-9a-f]{16}$/.test(id) || seen.has(id) ||
        !Number.isInteger(family) || family < 0 || family > 2 ||
        !Number.isInteger(niche) || niche < 0 || niche >= 16 ||
        !Number.isInteger(solved) || solved < 1 || solved > 4 ||
        typeof ops !== 'string' || !/^[0-3]{3,7}$/.test(ops)) throw new Error('invalid DYN2 discovery');
    seen.add(id);
    const key = BigInt(`0x${id}`);
    if (ops.length !== 3 + Number(key % 5n)) throw new Error('invalid DYN2 program length');
    const offset = 40 + i * 14;
    bytes.writeBigUInt64LE(key, offset);
    bytes.set([family, niche, solved, ops.length], offset + 8);
    const packed = Array.from(ops).reduce((word, op, j) => word | (Number(op) << (2 * j)), 0);
    bytes.writeUInt16LE(packed, offset + 12);
  }
  return bytes;
}
