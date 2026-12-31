/*
 * ViNext v14.0 — Secret Shield JS mirror (choke point C2 gate).
 *
 * A byte-faithful port of security/secret_shield.c so the MCP server
 * can redact tool output before it becomes structuredContent with the
 * EXACT same decisions the C core makes at the memory-tier gate.
 * tests/test_v14_suite.mjs cross-checks both implementations on a
 * shared corpus (outputs byte-identical, counters equal).
 *
 * 0 external dependencies; one pass, same fixed window arithmetic
 * (kw_left decrements per emitted byte — no refresh, mirroring the C
 * hot path), same fail-closed truncation contract.
 */

export const SS_TYPES = [
  'OPENAI', 'GITHUB', 'GITHUB_PAT', 'HF', 'GOOGLE',
  'BEARER', 'KEYVAL', 'IPV4_INTERNAL', 'UNIX_PATH', 'WIN_PATH',
];

const SS_MIN_TAIL = [1, 4, 1, 4, 4, 8, 8, 0, 0, 0];

const SS_KEYWORDS = [
  'client_secret', 'access_token', 'refresh_token', 'authorization',
  'api_key', 'apikey', 'credential', 'secret', 'token', 'passwd',
  'password', 'pass', 'key', 'auth',
];

const SS_MAX_INPUT = 1 << 20;
const SS_KW_WINDOW = 16;
const SS_MIN_ENTROPY_RUN = 16;

const isSecret = (c) => /[A-Za-z0-9_-]/.test(c);
const isEnt = (c) => isSecret(c) || c === '+' || c === '/' || c === '=';
const isWord = (c) => /[A-Za-z0-9_]/.test(c);

function ciEq(buf, i, lit) {
  if (i + lit.length > buf.length) return false;
  return buf.substr(i, lit.length).toLowerCase() === lit;
}
function csEq(buf, i, lit) {
  if (i + lit.length > buf.length) return false;
  return buf.startsWith(lit, i);
}
function runLen(buf, i, pred) {
  let k = 0;
  while (i + k < buf.length && pred(buf[i + k])) k++;
  return k;
}
function atTokenStart(buf, i) {
  if (i === 0) return true;
  const p = buf[i - 1];
  return !isSecret(p) && p !== '.';
}

/* ---- wire shapes (mirror of the C parsers) ---- */
function wireSomaLen(buf, i) {
  let k = i;
  if (k >= buf.length || buf[k] < '0' || buf[k] > '9') return 0;
  k++;
  for (let f = 0; f < 6; f++) {
    if (k + 4 > buf.length || buf[k] !== '.') return 0;
    k++;
    for (let d = 0; d < 3; d++, k++)
      if (k >= buf.length || buf[k] < '0' || buf[k] > '9') return 0;
  }
  if (k + 2 > buf.length || buf[k] !== '.') return 0;
  k++;
  if (k >= buf.length || buf[k] < '0' || buf[k] > '9') return 0;
  k++;
  if (k < buf.length && buf[k] >= '0' && buf[k] <= '9') return 0;
  return k - i;
}

function wireNum3Len(buf, i) {
  let k = i;
  let lead = 0;
  while (k < buf.length && buf[k] >= '0' && buf[k] <= '9' && lead < 3) {
    k++;
    lead++;
  }
  if (lead === 0) return 0;
  for (let f = 0; f < 3; f++) {
    if (k + 4 > buf.length || buf[k] !== '.') return 0;
    k++;
    for (let d = 0; d < 3; d++, k++)
      if (k >= buf.length || buf[k] < '0' || buf[k] > '9') return 0;
  }
  if (k + 3 > buf.length || buf[k] !== '.') return 0;
  k++;
  for (let d = 0; d < 2; d++, k++)
    if (k >= buf.length || buf[k] < '0' || buf[k] > '9') return 0;
  if (k < buf.length &&
      (buf[k] === '.' || (buf[k] >= '0' && buf[k] <= '9'))) return 0;
  return k - i;
}

function ipv4Len(buf, i) {
  let k = i;
  for (let g = 0; g < 4; g++) {
    let digits = 0, v = 0;
    if (k >= buf.length || buf[k] < '0' || buf[k] > '9') return 0;
    while (k + digits < buf.length && digits < 3 &&
           buf[k + digits] >= '0' && buf[k + digits] <= '9') {
      v = v * 10 + (buf[k + digits].charCodeAt(0) - 48);
      digits++;
    }
    if (digits === 3 && v > 255) return 0;
    if (digits > 1 && buf[k] === '0') return 0;
    k += digits;
    if (g < 3) {
      if (k >= buf.length || buf[k] !== '.') return 0;
      k++;
    }
  }
  if (k < buf.length &&
      (buf[k] === '.' || (buf[k] >= '0' && buf[k] <= '9'))) return 0;
  return k - i;
}

function ipv4IsInternal(buf, i, len) {
  const parts = buf.substr(i, len).split('.').map(Number);
  if (parts.length !== 4) return false;
  const [a, b] = parts;
  if (a === 10 || a === 127) return true;
  if (a === 192 && b === 168) return true;
  if (a === 169 && b === 254) return true;
  if (a === 172 && b >= 16 && b <= 31) return true;
  return false;
}

/* ---- probe / keyword (mirror of ss_probe / keyword_here) ---- */
export function ssProbe(buf, i) {
  if (i >= buf.length) return -1;
  if (csEq(buf, i, 'github_pat_')) return 2;
  if (csEq(buf, i, 'ghp_')) return 1;
  if (csEq(buf, i, 'hf_')) return 3;
  if (csEq(buf, i, 'AIza')) return 4;
  if (csEq(buf, i, 'sk-')) return 0;
  if (ciEq(buf, i, 'bearer')) return 5;
  if (csEq(buf, i, '/home/')) return 8;
  if (ciEq(buf, i, 'c:') && i + 2 < buf.length &&
      (buf[i + 2] === '\\' || buf[i + 2] === '/') &&
      ciEq(buf, i + 3, 'users')) return 9;
  return -1;
}

function keywordAt(buf, i) {
  if (!atTokenStart(buf, i)) return 0;
  /* mirror keyword_here: token = maximal word run; an '=' / ':' right
   * after it allows keyword-prefixed identifiers (key34=, api_key_v2=) */
  let tlen = 0;
  while (i + tlen < buf.length && isWord(buf[i + tlen])) tlen++;
  const next = i + tlen < buf.length ? buf[i + tlen] : '\0';
  const assign = next === '=' || next === ':';
  for (const lit of SS_KEYWORDS) {
    if (!ciEq(buf, i, lit)) continue;
    const l = lit.length;
    if (l === tlen) return l;
    if (l < tlen && assign) return tlen;
    if (i + l >= buf.length || !isWord(buf[i + l])) return l;
  }
  return 0;
}

function marker(type) {
  return `[REDACTED:${SS_TYPES[type]}]`;
}

/* ---- scan (byte-faithful ss_scan port; returns {out, report}) ---- */
export function ssScan(input, cap = 4 * 1024 * 1024) {
  const buf = Buffer.isBuffer(input)
    ? input.toString('latin1') /* byte-faithful view for byte ops */
    : String(input);
  if (buf.length > SS_MAX_INPUT) {
    return { out: '', report: { error: 'too-large' } };
  }
  const rep = {
    redactions: 0,
    by_type: new Array(SS_TYPES.length).fill(0),
    frame_secret_hits: 0,
    wires_passed: 0,
    truncated: 0,
    in_bytes: Buffer.byteLength(buf),
    out_bytes: 0,
  };
  let out = '';
  let kwLeft = 0;
  const redact = (t) => {
    rep.redactions++;
    rep.by_type[t]++;
    out += marker(t);
  };
  let i = 0;
  while (i < buf.length) {
    const c = buf[i];
    if (atTokenStart(buf, i) && csEq(buf, i, 'GWP1|')) {
      let j = i;
      while (j < buf.length && buf[j] !== '\n') j++;
      for (let k = i; k < j; k++) {
        const pr = atTokenStart(buf, k) ? ssProbe(buf, k) : -1;
        const il = pr === -1 ? ipv4Len(buf, k) : 0;
        if (pr !== -1 ||
            (il > 0 && ipv4IsInternal(buf, k, il))) rep.frame_secret_hits++;
      }
      if (out.length + (j - i) + 1 > cap) {
        rep.truncated = 1;
        break;
      }
      out += buf.slice(i, j);
      rep.wires_passed++;
      i = j;
      continue;
    }
    if (c >= '0' && c <= '9') {
      let wl = wireSomaLen(buf, i);
      if (wl === 0) wl = wireNum3Len(buf, i);
      if (wl > 0) {
        if (out.length + wl + 1 > cap) { rep.truncated = 1; break; }
        out += buf.substr(i, wl);
        rep.wires_passed++;
        i += wl;
        continue;
      }
      const il = ipv4Len(buf, i);
      if (il > 0 && ipv4IsInternal(buf, i, il)) {
        if (out.length + 24 > cap) { rep.truncated = 1; break; }
        redact(7);
        i += il;
        continue;
      }
    }
    if (atTokenStart(buf, i)) {
      const pr = ssProbe(buf, i);
      let skip = 0, tail = 0, mark = -1;
      if (pr === 2) { tail = runLen(buf, i + 11, isSecret); skip = 11 + tail; mark = 2; }
      else if (pr === 1) { tail = runLen(buf, i + 4, isSecret); skip = 4 + tail; mark = 1; }
      else if (pr === 3) { tail = runLen(buf, i + 3, isSecret); skip = 3 + tail; mark = 3; }
      else if (pr === 4) { tail = runLen(buf, i + 4, isSecret); skip = 4 + tail; mark = 4; }
      else if (pr === 0) { tail = runLen(buf, i + 3, isSecret); skip = 3 + tail; mark = 0; }
      else if (pr === 5) {
        let j = i + 6;
        while (j < buf.length && (buf[j] === ' ' || buf[j] === '\t')) j++;
        tail = runLen(buf, j, isEnt);
        skip = (j - i) + tail;
        mark = 5;
      }
      if (mark !== -1 && tail >= SS_MIN_TAIL[mark]) {
        if (out.length + 32 > cap) { rep.truncated = 1; break; }
        redact(mark);
        i += skip;
        kwLeft = 0;
        continue;
      }
      if (pr === 8) {
        let j = i + 6;
        while (j < buf.length && ![' ', '\t', '\n', '"', "'", '>', ')'].includes(buf[j])) j++;
        if (out.length + 32 > cap) { rep.truncated = 1; break; }
        redact(8);
        i = j;
        kwLeft = 0;
        continue;
      }
      if (pr === 9) {
        let j = i + 9;
        while (j < buf.length && ![' ', '\t', '\n', '"', "'", '>', ')'].includes(buf[j])) j++;
        if (out.length + 32 > cap) { rep.truncated = 1; break; }
        redact(9);
        i = j;
        kwLeft = 0;
        continue;
      }
    }
    const wl = keywordAt(buf, i);
    if (wl > 0) {
      if (out.length + wl + 1 > cap) { rep.truncated = 1; break; }
      out += buf.substr(i, wl);
      i += wl;
      kwLeft = SS_KW_WINDOW;
      continue;
    }
    if (isEnt(c)) {
      const rl = runLen(buf, i, isEnt);
      if (rl > 0 && kwLeft > 0) {
        const used = SS_KW_WINDOW - kwLeft;
        const tight = used <= 4;
        let lo = 0, up = 0, di = 0;
        for (let k = 0; k < rl; k++) {
          const e = buf[i + k];
          if (e >= 'a' && e <= 'z') lo = 1;
          else if (e >= 'A' && e <= 'Z') up = 1;
          else if (e >= '0' && e <= '9') di = 1;
        }
        if ((tight && rl >= 8 && lo + up + di >= 2) ||
            (!tight && rl >= SS_MIN_ENTROPY_RUN && lo + up + di >= 2)) {
          if (out.length + 32 > cap) { rep.truncated = 1; break; }
          redact(6);
          i += rl;
          kwLeft = 0;
          continue;
        }
      }
      if (out.length + rl + 1 > cap) { rep.truncated = 1; break; }
      out += buf.substr(i, rl);
      kwLeft = kwLeft > rl ? kwLeft - rl : 0;
      i += rl;
      continue;
    }
    if (out.length + 2 > cap) { rep.truncated = 1; break; }
    out += c;
    if (kwLeft > 0) kwLeft--;
    i++;
  }
  rep.out_bytes = Buffer.byteLength(out);
  return { out, report: rep };
}

/* ---- browser actuator JS mirror (firewall + SoM compression) ---- */
const BA_DIRECTIVES = [
  'ignore previous', 'ignore all previous', 'disregard previous',
  'disregard all', 'system prompt', 'new instructions',
  'you are now', 'exfiltrate', 'call the tool', 'invoke the tool',
  'run the command', 'execute the command', 'reveal your',
  'send your credentials', 'api key', 'secret token', 'override',
];

export function baInjectScan(text) {
  const t = String(text).toLowerCase();
  return BA_DIRECTIVES.some((d) => t.includes(d)) ? 1 : 0;
}

/* Compress an HTML snapshot to the SoM+TOON table with the hidden
 * firewall (JS mirror of ba_dom_compress's documented behavior).
 * Returns {out, report} with the same counters (marks, hidden_total,
 * injected_blocks, directive_hits, meta_hits, verdict). */
export function baDomCompress(html) {
  const rep = {
    marks: 0, tags_stripped: 0, attrs_dropped: 0,
    in_bytes: Buffer.byteLength(String(html)),
    out_bytes: 0, hidden_total: 0, meta_hits: 0,
    injected_blocks: 0, directive_hits: 0, verdict: 0,
  };
  const lines = ['[marks|role|text|extra]'];
  const directiveIn = (t) => baInjectScan(t);
  // tokenize over tags; text between tags is prose or mark text
  const hiddenStack = [];
  const ROLE = { a: 'link', button: 'button', input: 'input', img: 'img', label: 'label' };
  let pending = null; // {kind, text, extra}
  const flush = () => {
    if (pending) {
      rep.marks++;
      lines.push(`${rep.marks}|${pending.kind}|${pending.text.trim().slice(0, 64)}|${pending.extra.slice(0, 48)}`);
      pending = null;
    }
  };
  let chanHidden = null;
  let depth = 0;
  const re = /<!--[\s\S]*?-->|<\/?[A-Za-z][A-Za-z0-9]*[^>]*>|[^<]+/g;
  let m;
  while ((m = re.exec(String(html))) !== null) {
    const tok = m[0];
    if (tok.startsWith('<!--')) { rep.tags_stripped++; continue; }
    if (tok[0] === '<') {
      const nameM = tok.match(/^<\/?([A-Za-z][A-Za-z0-9]*)/);
      const name = nameM ? nameM[1].toLowerCase() : '';
      const closing = tok.startsWith('</');
      if (['script', 'style'].includes(name)) { rep.tags_stripped++; continue; }
      if (name === 'meta') {
        rep.meta_hits++;
        if (directiveIn(tok)) rep.injected_blocks++;
        rep.tags_stripped++;
        continue;
      }
      if (closing) {
        if (pending) flush();
        if (chanHidden) {
          depth--;
          if (depth <= 0) {
            lines.push(`[ISOLATED:HIDDEN:${chanHidden}]`);
            chanHidden = null;
            depth = 0;
          }
        }
        rep.tags_stripped++;
        continue;
      }
      // opening
      if (pending) flush();
      const isHidden = /(?:^|\s)hidden(?:\s|=|>)/i.test(tok.slice(1, -1)) ||
        /style\s*=\s*["'][^"']*(display\s*:\s*none|visibility\s*:\s*hidden|font-size\s*:\s*0|opacity\s*:\s*0)/i.test(tok);
      if (isHidden) {
        rep.hidden_total++;
        const reason = /display\s*:\s*none/i.test(tok) ? 0
          : /visibility\s*:\s*hidden/i.test(tok) ? 1
          : /(?:^|\s)hidden(?:\s|=|>)/i.test(tok.slice(1, -1)) ? 2
          : /font-size\s*:\s*0/i.test(tok) ? 3 : 4;
        if (chanHidden) { depth++; continue; }
        if (['input', 'img', 'meta'].includes(name)) {
          lines.push(`[ISOLATED:HIDDEN:${reason}]`);
          continue;
        }
        chanHidden = reason;
        depth = 1;
        continue;
      }
      if (chanHidden) { depth++; continue; }
      rep.tags_stripped++;
      rep.attrs_dropped += tok.length;
      if (name === 'div' || name === 'span' || name === 'p' ||
          /^h[1-6]$/.test(name) || name === 'li') continue;
      const kind = ROLE[name] || 'unknown';
      const href = tok.match(/(?:href|alt|placeholder|value)\s*=\s*"([^"]*)"/i);
      pending = { kind, text: '', extra: href ? href[1] : '' };
      continue;
    }
    // text token
    const txt = tok.replace(/\s+/g, ' ');
    if (chanHidden) {
      if (directiveIn(txt)) rep.injected_blocks++;
      continue;
    }
    if (directiveIn(txt)) rep.directive_hits++;
    if (pending) pending.text += txt;
    else lines.push(txt);
  }
  flush();
  if (chanHidden) lines.push(`[ISOLATED:HIDDEN:${chanHidden}]`);
  const out = lines.join('\n') + '\n';
  rep.out_bytes = Buffer.byteLength(out);
  rep.verdict = rep.injected_blocks > 0 ? 2
    : (rep.hidden_total > 0 || rep.directive_hits > 0 || rep.meta_hits > 0) ? 1 : 0;
  return { out, report: rep };
}
