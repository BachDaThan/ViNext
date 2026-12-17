import assert from 'node:assert/strict';
import fs from 'node:fs';

const bytes = fs.readFileSync('build/emitted_kernel.wasm');
const { instance } = await WebAssembly.instantiate(bytes);
const { add, fib } = instance.exports;
assert.equal(add(19, 23), 42);
assert.equal(fib(0), 0);
assert.equal(fib(1), 1);
assert.equal(fib(10), 55);
assert.equal(fib(20), 6765);
console.log(`[targets] Node WebAssembly execution PASS (${bytes.length} bytes, add(19,23)=${add(19,23)}, fib(20)=${fib(20)})`);
