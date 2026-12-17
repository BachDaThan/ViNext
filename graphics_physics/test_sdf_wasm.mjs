import assert from 'node:assert/strict';
import fs from 'node:fs';
import { performance } from 'node:perf_hooks';

const wasmPath = process.argv[2] || 'build/sdf_engine.wasm';
const bytes = fs.readFileSync(wasmPath);
assert.equal(WebAssembly.validate(bytes), true, 'sdf_engine.wasm must pass WebAssembly.validate');

const { instance } = await WebAssembly.instantiate(bytes, {});
const { memory, sdf_eval, render } = instance.exports;
assert.ok(memory instanceof WebAssembly.Memory);
assert.equal(typeof sdf_eval, 'function');
assert.equal(typeof render, 'function');

// Origin is inside the central r=0.85 sphere -> negative SDF
const d0 = sdf_eval(0, 0, 0, 0.2, 1.4, 0.0);
assert.ok(d0 < -0.5, `expected negative SDF at origin, got ${d0}`);
// Far away -> positive SDF
const dFar = sdf_eval(5, 5, 5, 0.2, 1.4, 0.0);
assert.ok(dFar > 4.0, `expected positive SDF far away, got ${dFar}`);

// Render 128x96 frame and check pixels + orbit sensitivity + speed
const W = 128, H = 96;
const t0 = performance.now();
render(W, H, Math.sin(0.3), Math.cos(0.3), Math.sin(0.25), Math.cos(0.25), 3.6, 0.5, 1.1, 0.2);
const ms = performance.now() - t0;

const fb1 = new Uint8Array(memory.buffer, 0, W * H * 4);
const snap1 = new Uint8Array(fb1);
let minR = 255, maxR = 0, minB = 255, maxB = 0;
for (let i = 0; i < snap1.length; i += 4) {
  assert.equal(snap1[i + 3], 255);
  if (snap1[i] < minR) minR = snap1[i];
  if (snap1[i] > maxR) maxR = snap1[i];
  if (snap1[i + 2] < minB) minB = snap1[i + 2];
  if (snap1[i + 2] > maxB) maxB = snap1[i + 2];
}
assert.ok(maxB - minB > 60 && maxR - minR > 30, `expected shaded image, got R=${minR}..${maxR} B=${minB}..${maxB}`);

// Rotate camera & move satellite -> output pixels must change
render(W, H, Math.sin(1.4), Math.cos(1.4), Math.sin(0.5), Math.cos(0.5), 3.2, 0.8, -0.9, 0.8);
let diff = 0;
for (let i = 0; i < snap1.length; i += 4) {
  if (Math.abs(fb1[i] - snap1[i]) + Math.abs(fb1[i + 1] - snap1[i + 1]) + Math.abs(fb1[i + 2] - snap1[i + 2]) > 8) diff++;
}
assert.ok(diff > 500, `expected camera orbit to change pixels, diff=${diff}`);
console.log(`[graphics_physics] sdf_engine.wasm (${bytes.length} B) PASS: ${W}x${H} in ${ms.toFixed(2)} ms, R=${minR}..${maxR} B=${minB}..${maxB}, orbit_diff=${diff}`);
