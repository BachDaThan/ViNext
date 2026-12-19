import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { mkdtempSync, rmSync, appendFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { tmpdir } from 'node:os';
import { distillOmniModule, renderOmniModule } from '../hf_space/omni_modules.mjs';

const [evolve, pg, compiler] = [
  process.argv[2] ?? 'build/evolve_engine', process.argv[3] ?? 'build/proofgrid_node',
  process.argv[4] ?? 'build/genesis_compiler',
].map(p => resolve(p));
const dir = mkdtempSync(join(tmpdir(), 'vinext-omni-modules-'));
try {
  const key = join(dir, 'key'), trust = join(dir, 'trust');
  const { pk } = JSON.parse(execFileSync(pg, ['keygen', '--seed', 'test-only-omni-module',
    '--out-key', key, '--append-trust', trust], { encoding: 'utf8' }));
  for (const domain of ['graph', 'utf8', 'protocol']) {
    const report = JSON.parse(execFileSync(evolve, [`--omni-${domain}`, '--seed', '42'], { encoding: 'utf8' }));
    assert.throws(() => renderOmniModule(domain, { ...report, version: 0 }));
    await distillOmniModule({ domain, report, compiler, pg, key, expectedKey: pk, outDir: dir, name: domain });
    const module = join(dir, domain, `${domain}.vn`);
    const verify = ['verify-module', '--trust', trust, '--in', module, '--receipt', `${module}.slhsig`];
    assert.equal(JSON.parse(execFileSync(pg, verify, { encoding: 'utf8' })).pk, pk);
    appendFileSync(module, '// byte change\n');
    assert.equal(spawnSync(pg, verify).status, 1);
  }
  console.log('[omni modules] compiled, executed and verified 3 signed modules; byte tampering rejected');
} finally {
  rmSync(dir, { recursive: true, force: true });
}
