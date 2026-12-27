// A small QR code maker for the Wi-Fi join code (no other code needed). Byte mode, error
// correction level M, versions 1 to 10 (up to 213 bytes), the mask with the lowest penalty.
// qrSVG(text) returns an SVG string; wifiCode(ssid, pass) is the text phones read as "join this Wi-Fi".

// error correction codewords per block, and the blocks: [count, data codewords] (level M)
const EC = [0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26];
const BLOCKS = [null, [[1, 16]], [[1, 28]], [[1, 44]], [[2, 32]], [[2, 43]], [[4, 27]], [[4, 31]], [[2, 38], [2, 39]], [[3, 36], [2, 37]], [[4, 43], [1, 44]]];
const ALIGN = [null, [], [6, 18], [6, 22], [6, 26], [6, 30], [6, 34], [6, 22, 38], [6, 24, 42], [6, 26, 46], [6, 28, 50]];

const dataWords = (v) => BLOCKS[v].reduce((n, [k, d]) => n + k * d, 0);

// GF(256) with the QR polynomial 0x11d
const EXP = new Uint8Array(512), LOG = new Uint8Array(256);
for (let i = 0, x = 1; i < 255; i++) { EXP[i] = x; LOG[x] = i; x <<= 1; if (x & 256) x ^= 0x11d; }
for (let i = 255; i < 512; i++) EXP[i] = EXP[i - 255];
const mul = (a, b) => (a && b ? EXP[LOG[a] + LOG[b]] : 0);

function ecWords(data, n) {
  let gen = [1];
  for (let i = 0; i < n; i++) {
    const next = new Array(gen.length + 1).fill(0);
    for (let j = 0; j < gen.length; j++) { next[j] ^= gen[j]; next[j + 1] ^= mul(gen[j], EXP[i]); }
    gen = next;
  }
  const rem = new Array(n).fill(0);
  for (const b of data) {
    const f = b ^ rem[0];
    rem.shift(); rem.push(0);
    for (let j = 0; j < n; j++) rem[j] ^= mul(gen[j + 1], f);
  }
  return rem;
}

function codewords(bytes) {
  let v = 1;
  while (v <= 10 && 4 + (v < 10 ? 8 : 16) + bytes.length * 8 > dataWords(v) * 8) v++;
  if (v > 10) throw new Error('Too long for a QR code');
  const cap = dataWords(v) * 8, bits = [];
  const put = (val, n) => { for (let i = n - 1; i >= 0; i--) bits.push((val >>> i) & 1); };
  put(4, 4); put(bytes.length, v < 10 ? 8 : 16);
  for (const b of bytes) put(b, 8);
  put(0, Math.min(4, cap - bits.length));
  while (bits.length % 8) bits.push(0);
  for (let p = 0; bits.length < cap; p ^= 1) put(p ? 0x11 : 0xec, 8);
  const data = [];
  for (let i = 0; i < bits.length; i += 8) data.push(bits.slice(i, i + 8).reduce((a, b) => (a << 1) | b, 0));
  // split into blocks, add error correction, interleave
  const blocks = [];
  let at = 0;
  for (const [k, d] of BLOCKS[v]) for (let i = 0; i < k; i++) { const part = data.slice(at, at + d); at += d; blocks.push([part, ecWords(part, EC[v])]); }
  const out = [], most = Math.max(...blocks.map((b) => b[0].length));
  for (let i = 0; i < most; i++) for (const [d] of blocks) if (i < d.length) out.push(d[i]);
  for (let i = 0; i < EC[v]; i++) for (const [, e] of blocks) out.push(e[i]);
  return { v, words: out };
}

function bch(value, poly, polyBits) {
  let r = value << (polyBits - 1);
  for (let i = 31; i >= polyBits - 1; i--) if ((r >>> i) & 1) r ^= poly << (i - (polyBits - 1));
  return r;
}

const MASKS = [
  (r, c) => (r + c) % 2 === 0, (r) => r % 2 === 0, (r, c) => c % 3 === 0, (r, c) => (r + c) % 3 === 0,
  (r, c) => (Math.floor(r / 2) + Math.floor(c / 3)) % 2 === 0, (r, c) => ((r * c) % 2) + ((r * c) % 3) === 0,
  (r, c) => (((r * c) % 2) + ((r * c) % 3)) % 2 === 0, (r, c) => (((r + c) % 2) + ((r * c) % 3)) % 2 === 0,
];

function build(v, words, mask) {
  const n = 17 + 4 * v;
  const m = Array.from({ length: n }, () => new Array(n).fill(0));
  const fixed = Array.from({ length: n }, () => new Array(n).fill(false));
  const set = (r, c, on) => { if (r >= 0 && r < n && c >= 0 && c < n) { m[r][c] = on ? 1 : 0; fixed[r][c] = true; } };
  // finders with their white border
  for (const [fr, fc] of [[0, 0], [0, n - 7], [n - 7, 0]]) {
    for (let r = -1; r <= 7; r++) for (let c = -1; c <= 7; c++) {
      const d = Math.max(Math.abs(r - 3), Math.abs(c - 3));
      set(fr + r, fc + c, d !== 2 && d !== 4);
    }
  }
  // timing lines
  for (let i = 8; i < n - 8; i++) { set(6, i, i % 2 === 0); set(i, 6, i % 2 === 0); }
  // alignment patterns
  const al = ALIGN[v];
  const last = al.length - 1;
  for (let i = 0; i <= last; i++) for (let j = 0; j <= last; j++) {
    if ((i === 0 && j === 0) || (i === 0 && j === last) || (i === last && j === 0)) continue;   // under a finder
    const r = al[i], c = al[j];
    for (let dr = -2; dr <= 2; dr++) for (let dc = -2; dc <= 2; dc++) set(r + dr, c + dc, Math.max(Math.abs(dr), Math.abs(dc)) !== 1);
  }
  // format info (level M = 00), written twice
  const fbits = (((0 << 3) | mask) << 10 | bch((0 << 3) | mask, 0x537, 11)) ^ 0x5412;
  const fb = (i) => ((fbits >>> i) & 1) === 1;
  for (let i = 0; i <= 5; i++) set(i, 8, fb(i));
  set(7, 8, fb(6)); set(8, 8, fb(7)); set(8, 7, fb(8));
  for (let i = 9; i < 15; i++) set(8, 14 - i, fb(i));
  for (let i = 0; i < 8; i++) set(8, n - 1 - i, fb(i));
  for (let i = 8; i < 15; i++) set(n - 15 + i, 8, fb(i));
  set(n - 8, 8, true);   // the dark module
  // version info (7 and up)
  if (v >= 7) {
    const vbits = (v << 12) | bch(v, 0x1f25, 13);
    for (let i = 0; i < 18; i++) {
      const on = ((vbits >>> i) & 1) === 1, a = n - 11 + (i % 3), b = Math.floor(i / 3);
      set(a, b, on); set(b, a, on);
    }
  }
  // data in the zigzag, masked
  let bit = 0;
  const total = words.length * 8;
  for (let right = n - 1; right >= 1; right -= 2) {
    if (right === 6) right = 5;
    for (let vert = 0; vert < n; vert++) {
      for (let j = 0; j < 2; j++) {
        const c = right - j, up = ((right + 1) & 2) === 0, r = up ? n - 1 - vert : vert;
        if (fixed[r][c]) continue;
        let on = false;
        if (bit < total) { on = ((words[bit >>> 3] >>> (7 - (bit & 7))) & 1) === 1; bit++; }
        if (MASKS[mask](r, c)) on = !on;
        m[r][c] = on ? 1 : 0;
      }
    }
  }
  return m;
}

function penalty(m) {
  const n = m.length;
  let p = 0;
  const line = (get) => {
    for (let i = 0; i < n; i++) {
      let run = 1;
      for (let j = 1; j <= n; j++) {
        if (j < n && get(i, j) === get(i, j - 1)) run++;
        else { if (run >= 5) p += run - 2; run = 1; }
      }
      for (let j = 0; j + 10 < n + 1; j++) {
        const s = Array.from({ length: 11 }, (_, k) => (j + k < n ? get(i, j + k) : 0)).join('');
        if (j + 11 <= n && (s === '10111010000' || s === '00001011101')) p += 40;
      }
    }
  };
  line((i, j) => m[i][j]);
  line((i, j) => m[j][i]);
  for (let r = 0; r < n - 1; r++) for (let c = 0; c < n - 1; c++) {
    const x = m[r][c];
    if (x === m[r][c + 1] && x === m[r + 1][c] && x === m[r + 1][c + 1]) p += 3;
  }
  const dark = m.reduce((a, row) => a + row.reduce((b, x) => b + x, 0), 0);
  p += Math.floor(Math.abs(dark * 20 - n * n * 10) / (n * n)) * 10;
  return p;
}

// The modules of the code: an array of rows of 0 and 1.
export function qrMatrix(text) {
  const { v, words } = codewords([...new TextEncoder().encode(text)]);
  let best = null, bestP = Infinity;
  for (let k = 0; k < 8; k++) {
    const m = build(v, words, k), p = penalty(m);
    if (p < bestP) { best = m; bestP = p; }
  }
  return best;
}

// The code as an SVG with a quiet zone of 4 modules, dark on transparent.
export function qrSVG(text, { label = 'QR code', color = '#17171b', bg = '', cls = '' } = {}) {
  const m = qrMatrix(text), n = m.length, q = 4, size = n + q * 2;
  let d = '';
  for (let r = 0; r < n; r++) {
    for (let c = 0; c < n; c++) {
      if (!m[r][c]) continue;
      let w = 1;
      while (c + w < n && m[r][c + w]) w++;
      d += `M${c + q} ${r + q}h${w}v1h-${w}z`;
      c += w - 1;
    }
  }
  const esc = (s) => String(s).replace(/[&<>"]/g, (x) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[x]));
  return `<svg xmlns="http://www.w3.org/2000/svg"${cls ? ` class="${cls}"` : ''} role="img" aria-label="${esc(label)}" viewBox="0 0 ${size} ${size}" shape-rendering="crispEdges">${bg ? `<rect width="${size}" height="${size}" fill="${bg}"/>` : ''}<path d="${d}" fill="${color}"/></svg>`;
}

// The same code as an image, so that a long press on a phone offers what it does for a photo of
// a code (on an iPhone: join the network).
export function qrImg(text, { label = 'QR code', ...opts } = {}) {
  const esc = (s) => String(s).replace(/[&<>"]/g, (x) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[x]));
  return `<img src="data:image/svg+xml,${encodeURIComponent(qrSVG(text, { label, ...opts }))}" alt="${esc(label)}">`;
}

// What a phone camera reads as "join this Wi-Fi". \ ; , : and " are escaped.
export function wifiCode(ssid, pass) {
  const e = (s) => String(s).replace(/([\\;,:"])/g, '\\$1');
  return `WIFI:T:WPA;S:${e(ssid)};P:${e(pass)};;`;
}
