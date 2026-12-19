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
