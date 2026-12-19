import { access } from 'node:fs/promises';
import { constants } from 'node:fs';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import path from 'node:path';
import { loadOracleCatalog, summarizeOracleOutcomes } from './omni_context.mjs';

const exec = promisify(execFile);

// Model output is data only. Never compile, execute, or interpolate it into a shell.
export function parseOmniProposal(source) {
  const m = /^\s*fn\s+omni_(graph|utf8|protocol)_seed\s*\(\s*\)\s*\{\s*return\s+([0-9]{1,10})\s*;\s*\}\s*$/.exec(source);
  if (!m || !Number.isSafeInteger(Number(m[2])) || Number(m[2]) > 0xffffffff) return null;
  return { domain: m[1], seed: Number(m[2]) };
}

export function parseOmniPlan(text) {
  if (typeof text !== 'string' || text.length > 128) return null;
  const stages = text.trim().split(';');
  if (stages.length < 1 || stages.length > 3) return null;
  const used = new Set(), plan = [];
  for (const stage of stages) {
    const match = /^(graph|utf8|protocol):([0-9]{1,10})$/.exec(stage);
    if (!match || used.has(match[1]) || Number(match[2]) > 0xffffffff) return null;
    used.add(match[1]);
    plan.push({ domain: match[1], seed: Number(match[2]) });
  }
  return plan;
}

export function summarizeArchive(discoveries) {
  const occupied = [new Set(), new Set(), new Set()];
  if (Array.isArray(discoveries)) for (const d of discoveries.slice(0, 64)) {
    if (Number.isInteger(d?.family) && d.family >= 0 && d.family < 3 &&
        Number.isInteger(d.niche) && d.niche >= 0 && d.niche < 16) occupied[d.family].add(d.niche);
  }
  return occupied.map(cells => Array.from({ length: 16 }, (_, i) => i).filter(i => !cells.has(i)));
}

export function planRepeats(plan, history) {
  return plan.some(stage => history.some(previous => previous.domain === stage.domain && previous.seed === stage.seed));
}

export function parseResearchProposal(source) {
  if (typeof source !== 'string' || Buffer.byteLength(source) > 2048) return null;
  let value;
  try { value = JSON.parse(source); } catch { return null; }
  if (!value || Object.keys(value).sort().join(',') !== 'evidence,hypothesis,refutation,stages,version' || value.version !== 1) return null;
  const text = /^[\p{L}\p{M}\p{N} .,;:?!()'–-]{12,240}$/u;
  if (![value.hypothesis, value.evidence, value.refutation].every(field => typeof field === 'string' && text.test(field))) return null;
  if (typeof value.stages !== 'string') return null;
  const stages = parseOmniPlan(value.stages);
  return stages ? { ...value, stages } : null;
}

export async function proposeOmniTask({ executable, model, grammar, seed, coverage = [], history = [], bridge, feedback, outcomes = [], onResearch }) {
  if (!bridge && (!executable || !model)) return null;
  const prompt = 'Propose a suite of one to three distinct oracle tasks. Output only domain:seed separated by semicolons, ' +
    'for example graph:42;utf8:43. Domains: graph, utf8, protocol. Seeds are unsigned 32-bit integers. ' +
    'Avoid recently attempted tasks. AEON archive context is separate from these task domains; empty niches ' +
    'are hints, not seed targets. Empty niches by codec/stream/hash family: ' + JSON.stringify(coverage) +
    '. Recently attempted tasks: ' + history.slice(-12).map(x => `${x.domain}:${x.seed}`).join(';');
  if (bridge) {
    if (!path.isAbsolute(bridge)) throw new Error('OMNI bridge requires an absolute local path');
    await access(bridge, constants.X_OK);
    const env = Object.fromEntries(Object.entries(process.env).filter(([name]) =>
      ['PATH', 'HOME', 'LANG', 'LC_ALL', 'SSL_CERT_FILE', 'VINEXT_URAL_GEMINI_KEY', 'VINEXT_URAL_SHARED_AI'].includes(name) ||
      (process.env.VINEXT_URAL_SHARED_AI === '1' && !process.env.VINEXT_URAL_GEMINI_KEY?.trim() &&
        /^(?:GEMINI_API_KEY|GROQ_KEY|MISTRAL_KEY|CEREBRAS_KEY)[0-9]*$/.test(name))));
    const catalog = await loadOracleCatalog();
    const guidance = '\nRead-only oracle catalog: ' + JSON.stringify(catalog) +
      '\nRecent model-selected oracle outcomes: ' + JSON.stringify(summarizeOracleOutcomes(outcomes)) +
      '\nWorker counters (not novelty claims): ' + JSON.stringify(feedback ?? {});
    const request = onResearch ? 'VINEXT_RESEARCH_V1\nReturn only JSON with keys version (1), stages (domain:seed plan), hypothesis, evidence, refutation. The last three are plain text, each 12 to 240 characters. Use only the supplied catalog and counters as evidence. Describe what independent observation would disprove the hypothesis. No links, commands or code.\n' + prompt.replace('Output only domain:seed separated by semicolons,', 'Encode stages as domain:seed separated by semicolons,') : prompt;
    const { stdout } = await exec(bridge, [request + guidance], { env, timeout: 30000, maxBuffer: 4096 });
    if (!onResearch) return parseOmniPlan(stdout);
    const research = parseResearchProposal(stdout);
    if (!research) return null;
    onResearch(research);
    return research.stages;
  }
  if (![executable, model, grammar].every(p => path.isAbsolute(p))) throw new Error('OMNI cortex requires absolute local paths');
  await Promise.all([access(executable, constants.X_OK), access(model, constants.R_OK), access(grammar, constants.R_OK)]);
  const { stdout } = await exec(executable, ['-m', model, '--grammar-file', grammar,
    '-p', prompt, '-n', '64', '-t', '2', '-ngl', '0', '--seed', String(seed),
    '--no-display-prompt', '--no-conversation'], { timeout: 30000, maxBuffer: 65536 });
  return parseOmniPlan(stdout);
}
