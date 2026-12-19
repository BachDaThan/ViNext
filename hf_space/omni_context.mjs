import { constants } from 'node:fs';
import { open } from 'node:fs/promises';

const DOMAINS = ['graph', 'utf8', 'protocol'];
const LIMIT = 4096;

/* Read only the shipped catalog. Never accept a filename, URL, or query
 * from model output. Restrict text to the catalog's plain-text schema. */
export async function loadOracleCatalog() {
  const source = new URL('../grammar/omni_oracles.json', import.meta.url);
  const file = await open(source, constants.O_RDONLY | constants.O_NOFOLLOW);
  try {
    const info = await file.stat();
    if (!info.isFile() || info.size > LIMIT) throw new Error('invalid OMNI oracle catalog size');
    const bytes = Buffer.alloc(LIMIT + 1);
    let count = 0;
    while (count < bytes.length) {
      const { bytesRead } = await file.read(bytes, count, bytes.length - count, null);
      if (!bytesRead) break;
      count += bytesRead;
    }
    if (count > LIMIT) throw new Error('OMNI oracle catalog exceeded limit');
    const catalog = JSON.parse(bytes.subarray(0, count).toString('utf8'));
    if (catalog.version !== 1 || !Array.isArray(catalog.oracles) || catalog.oracles.length !== DOMAINS.length)
      throw new Error('invalid OMNI oracle catalog');
    const plain = /^[A-Za-z0-9 .,:;()/-]{1,120}$/;
    return DOMAINS.map(domain => {
      const matches = catalog.oracles.filter(entry => entry?.domain === domain);
      if (matches.length !== 1 || typeof matches[0].checks !== 'string' || typeof matches[0].scope !== 'string' ||
          !plain.test(matches[0].checks) || !plain.test(matches[0].scope)) throw new Error('invalid OMNI oracle entry');
      return { domain, checks: matches[0].checks, scope: matches[0].scope };
    });
  } finally { await file.close(); }
}

export function summarizeOracleOutcomes(outcomes) {
  const recent = outcomes.slice(-24);
  return DOMAINS.map(domain => {
    const selected = recent.filter(row => row?.domain === domain);
    const verified = selected.filter(row => row.verified === true).length;
    return { domain, tested: selected.length, verified, failed: selected.length - verified };
  });
}
