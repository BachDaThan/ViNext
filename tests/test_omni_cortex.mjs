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
