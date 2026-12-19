import { access } from 'node:fs/promises';
import { constants } from 'node:fs';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import path from 'node:path';

const exec = promisify(execFile);

// Model output is data only. Never compile, execute, or interpolate it into a shell.
export function parseOmniProposal(source) {
  const m = /^\s*fn\s+omni_(graph|utf8|protocol)_seed\s*\(\s*\)\s*\{\s*return\s+([0-9]{1,10})\s*;\s*\}\s*$/.exec(source);
  if (!m || !Number.isSafeInteger(Number(m[2])) || Number(m[2]) > 0xffffffff) return null;
  return { domain: m[1], seed: Number(m[2]) };
}

export async function proposeOmniTask({ executable, model, grammar, seed }) {
  if (!executable || !model) return null;
  if (![executable, model, grammar].every(p => path.isAbsolute(p))) throw new Error('OMNI cortex requires absolute local paths');
  await Promise.all([access(executable, constants.X_OK), access(model, constants.R_OK), access(grammar, constants.R_OK)]);
  const prompt = 'Propose one bounded algorithmic task as a single ViNext function. ' +
    'Choose omni_graph_seed, omni_utf8_seed, or omni_protocol_seed and return a decimal unsigned 32-bit seed. ' +
    'Example: fn omni_graph_seed() { return 42; } Output only the function.';
  const { stdout } = await exec(executable, ['-m', model, '--grammar-file', grammar,
    '-p', prompt, '-n', '64', '-t', '2', '-ngl', '0', '--seed', String(seed),
    '--no-display-prompt', '--no-conversation'], { timeout: 30000, maxBuffer: 65536 });
  return parseOmniProposal(stdout);
}
