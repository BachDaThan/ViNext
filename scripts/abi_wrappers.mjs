// Deliberately small, strict integer ABI subset. No preprocessing, linkage
// discovery, canonical ABI lowering of aggregates, or implicit host access.
const C = new Map(Object.entries({
  int: 's32', 'signed int': 's32', 'unsigned int': 'u32', int32_t: 's32', uint32_t: 'u32',
  long: 's64', 'signed long': 's64', int64_t: 's64', ssize_t: 's64', off_t: 's64', pid_t: 's32',
  'long int': 's64', 'long long': 's64', void: 'void',
}));
const witTypes = new Set(['s32', 'u32', 's64']);
const ident = '[A-Za-z_][A-Za-z0-9_]*';
const witName = '[a-z][a-z0-9]*(?:-[a-z][a-z0-9]*)*';
const maxSource = 64 * 1024;
const normalize = s => s.trim().replace(/\s+/g, ' ');

function declarations(text, make) {
  const fields = text.split(';');
  if (fields.pop().trim()) throw new Error('missing declaration terminator');
  const records = fields.filter(x => x.trim()).map(x => make(x.trim()));
  if (!records.length || records.length > 64) throw new Error('expected 1–64 declarations');
  const names = new Set();
  for (const f of records) {
    if (names.has(f.name) || f.params.length > 6) throw new Error('duplicate symbol or too many ABI arguments');
    names.add(f.name);
  }
  return records;
}

export function parseAbi(text, mode) {
  if (typeof text !== 'string' || Buffer.byteLength(text) > maxSource) throw new Error('ABI input too large');
  const clean = text.replace(/\/\*[\s\S]*?\*\/|\/\/[^\n]*/g, ' ');
  if (mode === 'c') {
    return declarations(clean, line => {
      const f = new RegExp(`^(?:extern\\s+)?([a-zA-Z0-9_\\s]+?)\\s+(${ident})\\s*\\(([^()]*)\\)$`).exec(line);
      if (!f || !C.has(normalize(f[1])) || !f[3].trim()) throw new Error(`unsupported C prototype: ${line}`);
      const params = f[3].trim() === 'void' ? [] : f[3].split(',').map(p => {
        const a = new RegExp(`^([a-zA-Z0-9_\\s]+?)\\s+(${ident})$`).exec(p.trim());
        const t = a && C.get(normalize(a[1]));
        if (!t || t === 'void') throw new Error(`unsupported C parameter: ${p}`);
        return t;
      });
      return { name: f[2], params, result: C.get(normalize(f[1])) };
    });
  }
  if (mode !== 'wit') throw new Error('expected c or wit');
  const section = new RegExp(`^\\s*interface\\s+(${witName})\\s*\\{([^{}]*)\\}\\s*$`).exec(clean);
  if (!section) throw new Error('expected one scalar WIT interface block');
  return declarations(section[2], line => {
    const f = new RegExp(`^(${witName})\\s*:\\s*func\\s*\\(([^()]*)\\)\\s*(?:->\\s*(s32|u32|s64))?$`).exec(line);
    if (!f) throw new Error(`unsupported WIT declaration: ${line}`);
    const params = !f[2].trim() ? [] : f[2].split(',').map(p => {
      const a = new RegExp(`^(${witName})\\s*:\\s*(s32|u32|s64)$`).exec(p.trim());
      if (!a || !witTypes.has(a[2])) throw new Error(`unsupported WIT parameter: ${p}`);
      return a[2];
    });
    return { name: f[1], params, result: f[3] ?? 'void' };
  });
}

const range = (t, x) => t === 's32' ? `${x} < -2147483648 || ${x} > 2147483647` :
  t === 'u32' ? `${x} < 0 || ${x} > 4294967295` : null;
const normalizeResult = (t, x) => t === 's32' ? `((${x} & 4294967295) ^ 2147483648) - 2147483648` :
  t === 'u32' ? `${x} & 4294967295` : x;

export function renderAbi(records, mode) {
  return '// Generated scalar ABI wrappers; caller owns symbol lookup and host capability.\n' + records.map(f => {
    const args = f.params.map((_, i) => `a${i}`);
    const safeName = f.name.replaceAll('-', '_');
    const checks = f.params.map((type, i) => range(type, args[i])).filter(Boolean);
    if (mode === 'wit') return `fn wasi_validate_${safeName}(${args.join(', ')}) {\n` +
      (checks.length ? `    if (${checks.map(x => `(${x})`).join(' || ')}) { return 0; }\n` : '') + '    return 1;\n}\n';
    const statement = `call_abi(${['target', ...args].join(', ')})`;
    return `// ${f.name}(${f.params.join(', ')}) -> ${f.result}; return 1 on dispatch, 0 on rejected input.\n` +
      `fn ffi_${safeName}(${['target', ...(f.result === 'void' ? [] : ['out']), ...args].join(', ')}) {\n` +
      `    if (target == 0${f.result === 'void' ? '' : ' || out == 0'}${checks.length ? ' || ' + checks.map(x => `(${x})`).join(' || ') : ''}) { return 0; }\n` +
      (f.result === 'void' ? `    ${statement};\n` : `    let result = ${statement};\n    store64(out, ${normalizeResult(f.result, 'result')});\n`) +
      '    return 1;\n}\n';
  }).join('\n');
}

const uleb = n => { const out = []; do { out.push((n & 127) | (n >= 128 ? 128 : 0)); n >>>= 7; } while (n); return out; };
const bytes = s => [...Buffer.from(s, 'utf8')];
const str = s => [...uleb(Buffer.byteLength(s)), ...bytes(s)];
const vector = rows => [...uleb(rows.length), ...rows.flat()];
const section = (id, data) => [id, ...uleb(data.length), ...data];
const wasmType = t => t === 's64' ? 0x7e : 0x7f;

export function buildWasiAdapter(records, moduleName) {
  if (typeof moduleName !== 'string' || !/^[A-Za-z0-9_:@./-]{1,128}$/.test(moduleName))
    throw new Error('supply an explicit core Wasm import module');
  const types = vector(records.map(f => [0x60, ...uleb(f.params.length), ...f.params.map(wasmType),
    ...(f.result === 'void' ? [0] : [1, wasmType(f.result)])]));
  const imports = vector(records.map((f, i) => [...str(moduleName), ...str(f.name), 0, ...uleb(i)]));
  const exports = vector(records.map((f, i) => [...str(f.name), 0, ...uleb(i)]));
  const out = Buffer.from([0, 97, 115, 109, 1, 0, 0, 0, ...section(1, types),
    ...section(2, imports), ...section(7, exports)]);
  const parsed = new WebAssembly.Module(out);
  const mock = Object.fromEntries(records.map(f => [f.name, () => f.result === 's64' ? 0n : 0]));
  const instance = new WebAssembly.Instance(parsed, { [moduleName]: mock });
  for (const f of records) {
    const r = instance.exports[f.name](...f.params.map(t => t === 's64' ? 0n : 0));
    if (r !== (f.result === 'void' ? undefined : f.result === 's64' ? 0n : 0))
      throw new Error('Wasm ABI execution mismatch');
  }
  return out;
}
