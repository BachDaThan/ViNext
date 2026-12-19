import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';

const bin = process.argv[2] ?? 'build/evolve_engine';
const sizes = new Set(), budgets = new Set();
function reachable(edges, n, root, hops, order) {
  let mask = 1 << root;
  for (let d = 0; d < hops; ++d) {
    const old = mask;
    for (let k = 0; k < n; ++k) {
      const v = (k + order) % n;
      if ((old >>> v) & 1) mask |= (edges >>> (v * n)) & ((1 << n) - 1);
    }
  }
  return mask;
}
function queueOracle(edges, n, root, hops) {
  const depth = new Int8Array(n).fill(-1);
  depth[root] = 0;
  const queue = [root];
  for (let i = 0; i < queue.length; ++i) {
    const v = queue[i];
    if (depth[v] === hops) continue;
    for (let w = 0; w < n; ++w) {
      if (depth[w] !== -1 || !((edges >>> (v * n + w)) & 1)) continue;
      depth[w] = depth[v] + 1;
      queue.push(w);
    }
  }
  return queue.reduce((mask, v) => mask | (1 << v), 0);
}
for (let seed = 0; seed < 16; ++seed) {
  const { format, version, vertices: n, root, hops, rounds, rotation, graphs_checked: count } =
    JSON.parse(execFileSync(bin, ['--omni-graph', '--seed', String(seed)], { encoding: 'utf8' }));
  assert.equal(format, 'ViNext-Omni-Graph');
  assert.equal(version, 1);
  assert.ok(n >= 2 && n <= 4 && root >= 0 && root < n && rotation >= 0 && rotation < n);
  assert.ok(rounds > 0 && rounds <= n);
  assert.equal(count, 2 ** (n * n));
  sizes.add(n);
  budgets.add(hops);
  let smallerFails = false;
  for (let edges = 0; edges < count; ++edges) {
    const expected = queueOracle(edges, n, root, hops);
    assert.equal(reachable(edges, n, root, rounds, rotation), expected);
    if (reachable(edges, n, root, rounds - 1, rotation) !== expected) smallerFails = true;
  }
  assert.ok(smallerFails, 'expected an exhaustive witness that fewer rounds cannot suffice');
}
assert.deepEqual([...sizes].sort(), [2, 3, 4]);
assert.ok(budgets.size >= 2);
console.log('[omni graph] 16 seeded tasks passed independent exhaustive BFS and minimal-round checks');
