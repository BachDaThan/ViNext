import assert from 'node:assert/strict';
import { parseOmniProposal, proposeOmniTask } from '../hf_space/omni_cortex.mjs';
assert.equal(await proposeOmniTask({}), null);
assert.deepEqual(parseOmniProposal('fn omni_graph_seed() { return 4294967295; }'), { domain: 'graph', seed: 4294967295 });
for (const malformed of ['', 'fn omni_graph_seed() { return 4294967296; }',
  'fn omni_other_seed() { return 7; }', 'fn omni_graph_seed() { return 1+2; }',
  'fn omni_utf8_seed() { return 2; }\nfn main() { return 0; }'])
  assert.equal(parseOmniProposal(malformed), null);
await assert.rejects(proposeOmniTask({ executable: 'relative', model: '/model.gguf', grammar: '/test.gbnf' }));
console.log('[omni cortex] unconfigured fallback and strict proposal parsing passed');
const { parseOmniPlan, summarizeArchive, planRepeats } = await import('../hf_space/omni_cortex.mjs');
const plan = parseOmniPlan('graph:42;utf8:0;protocol:4294967295');
assert.deepEqual(plan.map(x => x.domain), ['graph', 'utf8', 'protocol']);
for (const invalid of ['graph:42;graph:43', 'graph:4294967296', 'graph:7;other:8', 'graph:42;', 'graph:1+2'])
  assert.equal(parseOmniPlan(invalid), null);
assert.ok(planRepeats(plan, [{ domain: 'utf8', seed: 0 }]));
assert.ok(!planRepeats(plan, [{ domain: 'utf8', seed: 1 }]));
const holes = summarizeArchive([{ family: 1, niche: 3 }, { family: -1, niche: 2 }, { family: 2, niche: 16 }]);
assert.deepEqual(holes.map(c => c.length), [16, 15, 16]);
assert.ok(!holes[1].includes(3));
console.log('[omni cortex] bounded suite plans, coverage summary and repeat rejection passed');

const { loadOracleCatalog, summarizeOracleOutcomes } = await import('../hf_space/omni_context.mjs');
assert.deepEqual((await loadOracleCatalog()).map(row => row.domain), ['graph', 'utf8', 'protocol']);
const outcomes = [{ domain: 'graph', verified: true }, { domain: 'graph', verified: false },
  ...Array.from({ length: 23 }, () => ({ domain: 'utf8', verified: true }))];
assert.deepEqual(summarizeOracleOutcomes(outcomes), [
  { domain: 'graph', tested: 1, verified: 0, failed: 1 },
  { domain: 'utf8', tested: 23, verified: 23, failed: 0 },
  { domain: 'protocol', tested: 0, verified: 0, failed: 0 },
]);
console.log('[omni cortex] checked catalog and bounded verifier feedback passed');

// Exercise the subprocess contract without spending provider quota.
const { mkdtempSync, writeFileSync, rmSync } = await import('node:fs');
const { tmpdir } = await import('node:os');
const { join } = await import('node:path');
const dir = mkdtempSync(join(tmpdir(), 'vinext-omni-bridge-'));
const previous = process.env.GH_TOKEN;
try {
  const bridge = join(dir, 'provider');
  writeFileSync(bridge, `#!/usr/bin/env node
if (process.env.GH_TOKEN || !process.argv[2].includes('Read-only oracle catalog') ||
    !process.argv[2].includes('Recent model-selected oracle outcomes')) process.exit(3);
console.log('graph:42;utf8:43');
`, { mode: 0o700 });
  process.env.GH_TOKEN = 'test-only-not-for-provider';
  assert.deepEqual(await proposeOmniTask({ bridge, outcomes }), [
    { domain: 'graph', seed: 42 }, { domain: 'utf8', seed: 43 },
  ]);
  writeFileSync(bridge, '#!/usr/bin/env node\nconsole.log("graph:42;graph:43");\n');
  assert.equal(await proposeOmniTask({ bridge }), null);
} finally {
  if (previous === undefined) delete process.env.GH_TOKEN;
  else process.env.GH_TOKEN = previous;
  rmSync(dir, { recursive: true, force: true });
}
console.log('[omni cortex] isolated bridge prompt, credential filtering and output validation passed');

const { parseResearchProposal } = await import('../hf_space/omni_cortex.mjs');
const research = { version: 1, stages: 'utf8:44', hypothesis: 'Shaped inputs may expose a missing case.',
  evidence: 'The catalog describes invalid encodings.', refutation: 'The oracle finds no extra case.' };
assert.deepEqual(parseResearchProposal(JSON.stringify(research))?.stages, [{domain: 'utf8', seed: 44}]);
for (const invalid of [null, {...research, version: 2}, {...research, stages: 'shell:1'},
  {...research, command: 'run'}, {...research, evidence: 'https://example.com/a'}, {...research, refutation: ''}]) {
  assert.equal(parseResearchProposal(JSON.stringify(invalid)), null);
}
