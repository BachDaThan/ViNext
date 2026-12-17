// INFINITE-GENESIS — Pillar 2: Bidirectional Live UI Lens & Server (Node 22, zero deps)
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));

const KW = {
  en: { button: 'button', card: 'card', label: 'label', mesh: 'mesh' },
  vi: { button: 'nút', card: 'thẻ', label: 'nhãn', mesh: 'khối' },
  ja: { button: 'ボタン', card: 'カード', label: 'ラベル', mesh: 'メッシュ' },
  ko: { button: '버튼', card: '카드', label: '라벨', mesh: '메시' }
};

function kindFromWord(w) {
  for (const lang of Object.values(KW)) {
    for (const [k, v] of Object.entries(lang)) {
      if (v === w) return k;
    }
  }
  return null;
}

// Forward lens: source text -> UI AST
export function getAst(code) {
  const nodes = [];
  const lines = code.split(/\r?\n/);
  for (let i = 0; i < lines.length; i++) {
    const raw = lines[i].trim();
    if (!raw || raw.startsWith('//')) continue;
    const m = raw.match(/^(\S+)\s+([A-Za-z0-9_]+)\s+"([^"]*)"\s+(-?\d+)\s+(-?\d+)\s+(\d+)\s+(\d+)\s+"([^"]*)"$/);
    if (!m) continue;
    const kind = kindFromWord(m[1]);
    if (!kind) continue;
    nodes.push({
      id: m[2], kind, label: m[3],
      x: Number(m[4]), y: Number(m[5]), w: Number(m[6]), h: Number(m[7]),
      color: m[8]
    });
  }
  return { nodes };
}

// Backward lens (putback): AST + target language -> canonical source code
export function putAst(ast, lang = 'vi') {
  const dict = KW[lang] || KW.en;
  return ast.nodes
    .map(n => `${dict[n.kind] || n.kind} ${n.id} "${String(n.label).replace(/"/g, '')}" ${Math.round(n.x)} ${Math.round(n.y)} ${Math.round(n.w)} ${Math.round(n.h)} "${String(n.color).replace(/"/g, '')}"`)
    .join('\n') + '\n';
}

// Lossless patch putback preserving unrelated nodes
export function patchNode(ast, id, patch) {
  return {
    nodes: ast.nodes.map(n => {
      if (n.id !== id) return n;
      return {
        ...n,
        label: patch.label !== undefined ? String(patch.label) : n.label,
        x: patch.x !== undefined ? Number(patch.x) : n.x,
        y: patch.y !== undefined ? Number(patch.y) : n.y,
        w: patch.w !== undefined ? Math.max(24, Number(patch.w)) : n.w,
        h: patch.h !== undefined ? Math.max(20, Number(patch.h)) : n.h,
        color: patch.color !== undefined ? String(patch.color) : n.color
      };
    })
  };
}

export function startServer(port = 4173, host = '0.0.0.0') {
  let lang = 'vi';
  let ast = {
    nodes: [
      { id: 'hero', kind: 'card', label: 'ViNext v2.0 Live Studio', x: 24, y: 20, w: 300, h: 96, color: '#0f172a' },
      { id: 'orb_sat', kind: 'mesh', label: 'Vệ tinh SDF', x: 110, y: 35, w: 60, h: 45, color: '#38bdf8' },
      { id: 'btn_run', kind: 'button', label: 'Biên dịch ngay', x: 40, y: 136, w: 170, h: 42, color: '#2563eb' },
      { id: 'lbl_info', kind: 'label', label: 'Kéo thả 2D hoặc xoay 3D SDF 60 FPS', x: 40, y: 196, w: 280, h: 28, color: '#0ea5e9' }
    ]
  };
  const html = fs.readFileSync(path.join(__dirname, 'ui_studio.html'), 'utf8');
  const wasmFile = path.resolve(__dirname, '../build/sdf_engine.wasm');

  const srv = http.createServer((req, res) => {
    const send = (code, type, body) => {
      res.writeHead(code, { 'Content-Type': type, 'Cache-Control': 'no-store' });
      res.end(body);
    };
    if (req.method === 'GET' && req.url === '/') return send(200, 'text/html; charset=utf-8', html);
    if (req.method === 'GET' && req.url === '/sdf_engine.wasm') {
      if (fs.existsSync(wasmFile)) return send(200, 'application/wasm', fs.readFileSync(wasmFile));
      return send(404, 'text/plain', 'sdf_engine.wasm not built');
    }
    if (req.method === 'GET' && req.url === '/api/state') {
      return send(200, 'application/json', JSON.stringify({ lang, ast, code: putAst(ast, lang) }));
    }
    if ((req.method === 'POST' || req.method === 'PATCH') && req.url.startsWith('/api/')) {
      let body = '';
      req.on('data', c => { body += c; if (body.length > 65536) req.destroy(); });
      req.on('end', () => {
        try {
          const data = JSON.parse(body || '{}');
          if (req.url === '/api/code') {
            if (data.lang && KW[data.lang]) lang = data.lang;
            if (typeof data.code === 'string') ast = getAst(data.code);
          } else if (req.url === '/api/patch') {
            ast = patchNode(ast, data.id, data.patch || {});
          } else if (req.url === '/api/lang' && KW[data.lang]) {
            lang = data.lang;
          }
          send(200, 'application/json', JSON.stringify({ lang, ast, code: putAst(ast, lang) }));
        } catch (e) {
          send(400, 'application/json', JSON.stringify({ error: e.message }));
        }
      });
      return;
    }
    send(404, 'text/plain', 'Not found');
  });
  return new Promise(resolve => srv.listen(port, host, () => resolve(srv)));
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const port = Number(process.env.PORT || 4173);
  startServer(port, '0.0.0.0').then(() => {
    console.log(`Bidirectional Live UI listening on http://0.0.0.0:${port}`);
  });
}
