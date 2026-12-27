// Stick models, the firmware's output pipeline, and renderers for looking at effects on the Mac.
import { Canvas, blank, blit } from './png.mjs';

// Geometry in millimetres. L = LEDs per turn of the helix, dir = +1: the strip climbs to the right
// on the side facing the viewer.
export const STICKS = {
  pvc:  { name: 'PVC 5 ft', n: 597, L: 5.2, dir: 1, pitch: 10.3, dia: 28.2, length: 1524, top: 6 },
  short: { name: '4 ft', n: 400, L: 4.35, dir: 1, pitch: 10.7, dia: 23.7, length: 1219, top: 25 },
  big:  { name: 'Big 6 ft', n: 1008, L: 6.12, dir: 1, pitch: 10.7, dia: 33.2, length: 1803, top: 25 },
};
export function geom(st) {
  const wound = ((st.n - 1) / st.L) * st.pitch;
  const start = st.length - st.top - wound;
  return { wound, start };
}

// The firmware's frame pipeline for one stick: effect values (0..1+, r g b per LED) -> the bytes
// the strip is sent, as src/lights.cpp does it (gamma 2, the current limit, 8 bits).
// Returns { bytes, limit, needMa }.
export function pipeline(vals, n, opts = {}) {
  const long = n > 600;
  const supply = opts.supply || (long ? 3000 : 2600);
  const gain = opts.gain ?? 1;
  let sum = 0;
  for (let k = 0; k < n * 3; k++) { let v = vals[k] * gain; v = v < 0 ? 0 : v > 1 ? 1 : v; sum += v * v; }
  const need = sum * 20 + n * 1 + 120;
  const budget = supply - n - 120;
  const limit = need <= supply ? 1 : budget / (sum * 20);
  const bytes = new Uint8Array(n * 3);
  const frameNo = opts.frameNo || 0;
  const TH = [0.125, 0.625, 0.375, 0.875];
  for (let i = 0; i < n; i++) {
    const ph = Math.floor(((i * 2654435761) >>> 0) / 2 ** 30);
    for (let c = 0; c < 3; c++) {
      let v = vals[i * 3 + c] * gain; v = v < 0 ? 0 : v > 1 ? 1 : v;
      const x = v * v * limit * 255;
      let b;
      if (x >= 255) b = 255;
      else if (!long && !opts.dither) b = Math.floor(x + 0.5);
      else {
        const lo = Math.floor(x), fr = x - lo;
        if (lo >= 8) b = fr > TH[(frameNo + ph + c) & 3] ? lo + 1 : lo;
        else b = fr >= 0.5 ? lo + 1 : lo;
      }
      bytes[i * 3 + c] = b;
    }
  }
  return { bytes, limit, needMa: need };
}

// Evaluate an effect function fn(s, i, n, c, out) for every LED.
export function evalEffect(fn, n, c) {
  const vals = new Float32Array(n * 3);
  const out = [0, 0, 0];
  for (let i = 0; i < n; i++) {
    out[0] = out[1] = out[2] = 0;
    fn((i + 0.5) / n, i, n, c, out);
    vals[i * 3] = out[0]; vals[i * 3 + 1] = out[1]; vals[i * 3 + 2] = out[2];
  }
  return vals;
}

// Front view of a row of sticks. frames: array of { st, bytes }. Returns a float Canvas.
// pxPerMm: vertical scale; wide: horizontal exaggeration of the stick's width.
export function renderRow(frames, o = {}) {
  const pxPerMm = o.pxPerMm || 0.55;
  const wide = o.wide || 1.0;
  const gapMm = o.gapMm || 260;
  const view = o.view || 0;
  const maxLen = Math.max(...frames.map((f) => f.st.length));
  const marginMm = 60;
  const W = Math.round((frames.length * gapMm) * pxPerMm);
  const H = Math.round((maxLen + marginMm * 2) * pxPerMm);
  const cv = new Canvas(W, H);
  const floorY = H - marginMm * pxPerMm;
  const core = new Canvas(W, H);
  frames.forEach((f, s) => {
    const st = f.st, { wound, start } = geom(st);
    const cx = (s + 0.5) * gapMm * pxPerMm;
    const R = (st.dia / 2) * pxPerMm * wide;
    // the pole, dim
    const poleR = (st.dia / 2 - 0.8) * pxPerMm * wide;
    for (let y = Math.round(floorY - st.length * pxPerMm); y < floorY; y++)
      for (let x = Math.round(cx - poleR); x <= Math.round(cx + poleR); x++) cv.add(x, y, 0.0022, 0.0022, 0.0025);
    const stepMm = wound / Math.max(1, st.n - 1);
    const twoPiL = (st.dir * 2 * Math.PI) / st.L;
    const ledPx = Math.max(1.2, 5 * pxPerMm);
    for (let i = 0; i < st.n; i++) {
      const a = twoPiL * i + view;
      const c = Math.cos(a);
      if (c <= 0.02) continue;
      const face = Math.pow(c, 0.7);
      const x = cx - R * Math.sin(a);   // the strip climbs to the left, seen from the front
      const y = floorY - (start + i * stepMm) * pxPerMm;
      const r = f.bytes[i * 3] / 255, g = f.bytes[i * 3 + 1] / 255, b = f.bytes[i * 3 + 2] / 255;
      if (r + g + b <= 0) continue;
      // LED core: a small square of energy, sub-pixel spread
      const e = face * 1.6;
      const half = ledPx / 2;
      for (let yy = Math.floor(y - half); yy <= Math.ceil(y + half); yy++)
        for (let xx = Math.floor(x - half * Math.max(0.25, c)); xx <= Math.ceil(x + half * Math.max(0.25, c)); xx++)
          core.add(xx, yy, r * e, g * e, b * e);
    }
  });
  // bloom: the eye/camera spreads bright points
  const b1 = core.blurred(Math.max(1.2, 3.5 * pxPerMm * 2));
  const b2 = core.blurred(Math.max(2.5, 14 * pxPerMm * 2));
  for (let k = 0; k < cv.f.length; k++) cv.f[k] += core.f[k] * 0.55 + b1[k] * 1.4 + b2[k] * 1.2;
  return cv;
}

// Spacetime: one column per frame, one row per LED (top of the stick at the top).
export function spacetime(byteFrames, n, o = {}) {
  const rowH = o.rowH || 1, colW = o.colW || 1;
  const W = byteFrames.length * colW, H = n * rowH;
  const img = blank(W, H);
  byteFrames.forEach((bytes, t) => {
    for (let i = 0; i < n; i++) {
      for (let c = 0; c < 3; c++) {
        const v = Math.pow(bytes[i * 3 + c] / 255, 1 / 2.2);
        const b = Math.round(v * 255);
        for (let dy = 0; dy < rowH; dy++) for (let dx = 0; dx < colW; dx++) {
          const y = (n - 1 - i) * rowH + dy, x = t * colW + dx;
          img.data[(y * W + x) * 3 + c] = b;
        }
      }
    }
  });
  return img;
}

// Unwrapped cylinder: columns = position around the stick, rows = turns (bottom turn at the bottom).
export function unwrapped(bytes, st, o = {}) {
  const cell = o.cell || 6;
  const cols = Math.ceil(st.L * 4);           // 4 cells per LED around
  const turns = Math.ceil(st.n / st.L) + 1;
  const W = cols * cell / 2, H = turns * (o.rowH || 4);
  const rowH = o.rowH || 4;
  const img = blank(Math.round(W), H);
  for (let i = 0; i < st.n; i++) {
    const turn = Math.floor(i / st.L), ang = (i / st.L) - turn;
    const x0 = Math.round(ang * W), y0 = H - (turn + 1) * rowH;
    const r = Math.pow(bytes[i * 3] / 255, 1 / 2.2) * 255, g = Math.pow(bytes[i * 3 + 1] / 255, 1 / 2.2) * 255, b = Math.pow(bytes[i * 3 + 2] / 255, 1 / 2.2) * 255;
    const w = Math.max(2, Math.round(W / st.L) - 1);
    for (let y = y0; y < y0 + rowH - 1; y++) for (let x = x0; x < x0 + w; x++) {
      const xx = ((x % img.w) + img.w) % img.w;
      if (y < 0 || y >= H) continue;
      const k = (y * img.w + xx) * 3; img.data[k] = r; img.data[k + 1] = g; img.data[k + 2] = b;
    }
  }
  return img;
}

// Tiny 5x7 font for labels.
const FONT = {
  'A': '01110100011000111111100011000110001', 'B': '11110100011111010001100011000111110', 'C': '01110100011000010000100001000101110',
  'D': '11110100011000110001100011000111110', 'E': '11111100001111010000100001000011111', 'F': '11111100001111010000100001000010000',
  'G': '01110100011000010111100011000101111', 'H': '10001100011111110001100011000110001', 'I': '01110001000010000100001000010001110',
  'J': '00111000100001000010100101001001100', 'K': '10001100101010011000101001001010001', 'L': '10000100001000010000100001000011111',
  'M': '10001110111010110001100011000110001', 'N': '10001110011010110011100011000110001', 'O': '01110100011000110001100011000101110',
  'P': '11110100011000111110100001000010000', 'Q': '01110100011000110001101011001001101', 'R': '11110100011000111110101001001010001',
  'S': '01111100001000001110000010000111110', 'T': '11111001000010000100001000010000100', 'U': '10001100011000110001100011000101110',
  'V': '10001100011000110001100010101000100', 'W': '10001100011000110101101011010101010', 'X': '10001100010101000100010101000110001',
  'Y': '10001100010101000100001000010000100', 'Z': '11111000010001000100010001000011111', '0': '01110100011001110101110011000101110',
  '1': '00100011000010000100001000010001110', '2': '01110100010000100010001000100011111', '3': '11111000100010000010000011000101110',
  '4': '00010001100101010010111110001000010', '5': '11111100001111000001000011000101110', '6': '00110010001000011110100011000101110',
  '7': '11111000010001000100010000100001000', '8': '01110100011000101110100011000101110', '9': '01110100011000101111000010001001100',
  '.': '00000000000000000000000000110001100', ':': '00000011000110000000011000110000000', '-': '00000000000000011111000000000000000',
  ' ': '00000000000000000000000000000000000', '/': '00001000010001000100010001000010000', '%': '11001110010001000100010001001110011',
  '=': '00000000001111100000111110000000000', '(': '00010001000100001000010000010000010', ')': '01000001000001000010000100010001000',
};
export function text(img, str, x0, y0, scale = 2, col = [200, 200, 210]) {
  let x = x0;
  for (const ch of String(str).toUpperCase()) {
    const g = FONT[ch] || FONT[' '];
    for (let r = 0; r < 7; r++) for (let c = 0; c < 5; c++) {
      if (g[r * 5 + c] !== '1') continue;
      for (let dy = 0; dy < scale; dy++) for (let dx = 0; dx < scale; dx++) {
        const xx = x + c * scale + dx, yy = y0 + r * scale + dy;
        if (xx < 0 || yy < 0 || xx >= img.w || yy >= img.h) continue;
        const k = (yy * img.w + xx) * 3; img.data[k] = col[0]; img.data[k + 1] = col[1]; img.data[k + 2] = col[2];
      }
    }
    x += 6 * scale;
  }
}
export { blank, blit };
