// Builds palette lookup tables for the V2 effects: stops given as effect output values (the strip
// squares them), blended in OKLab on the light (value squared), written back as output values.
// usage: node palgen.mjs            -> prints JS and C++ tables, and writes a preview PNG
import { writePNG } from './png.mjs';

function toLab([r, g, b]) {
  const l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b;
  const m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b;
  const s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b;
  const l_ = Math.cbrt(l), m_ = Math.cbrt(m), s_ = Math.cbrt(s);
  return [
    0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_,
    1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_,
    0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_,
  ];
}
function fromLab([L, a, b]) {
  const l_ = L + 0.3963377774 * a + 0.2158037573 * b;
  const m_ = L - 0.1055613458 * a - 0.0638541728 * b;
  const s_ = L - 0.0894841775 * a - 1.2914855480 * b;
  const l = l_ ** 3, m = m_ ** 3, s = s_ ** 3;
  return [
    4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
    -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
    -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s,
  ];
}
const sq = (v) => v.map((x) => x * x);
const rt = (v) => v.map((x) => Math.sqrt(Math.max(0, Math.min(1, x))));
// Mix two output colors in OKLab with chroma kept (mix L, a, b, then restore the chroma lost by
// mixing two different hues, so a blend between neighbours stays as saturated as its ends).
export function mixOut(A, B, f) {
  const a = toLab(sq(A)), b = toLab(sq(B));
  const L = a[0] + (b[0] - a[0]) * f;
  let x = a[1] + (b[1] - a[1]) * f, y = a[2] + (b[2] - a[2]) * f;
  const ca = Math.hypot(a[1], a[2]), cb = Math.hypot(b[1], b[2]);
  const want = ca + (cb - ca) * f, have = Math.hypot(x, y);
  if (have > 1e-6 && want > have) { x *= want / have; y *= want / have; }
  let lin = fromLab([L, x, y]);
  // out of gamut: clip the light per channel, which keeps the blend saturated
  return rt(lin);
}
// A table of `size` entries through `stops` (equally spaced), cyclic or not; `dwell` > 0 holds near
// each stop (a smoothstep on each step), as autoColor does.
export function table(stops, size, { cyclic = false, dwell = false, equal = false } = {}) {
  const segs = cyclic ? stops.length : stops.length - 1;
  const out = [];
  for (let j = 0; j < size; j++) {
    const x = cyclic ? j / size : j / (size - 1);
    const y = x * segs;
    let k = Math.floor(y), f = y - k;
    if (k >= segs) { k = segs - 1; f = 1; }
    if (dwell) f = f * f * (3 - 2 * f);
    let c = mixOut(stops[k], stops[(k + 1) % stops.length], f);
    if (equal) {   // the same light (sum of squared outputs) for every entry, so no hue costs more
      const pw = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
      c = c.map((v) => v / Math.sqrt(pw));
    }
    out.push(c);
  }
  return out;
}
const fmt = (t) => t.map((c) => c.map((v) => +v.toFixed(4)));

export const PALETTES = {
  // an even spectrum: more room for orange, gold and yellow, and for aqua and cyan, than HSV gives
  SPECTRUM: { cyclic: true, size: 64, equal: true, stops: [
    [1, 0.03, 0.02], [1, 0.38, 0], [1, 0.6, 0], [1, 0.82, 0.02], [0.45, 1, 0.06], [0.05, 1, 0.2],
    [0, 0.95, 0.6], [0, 0.75, 1], [0, 0.42, 1], [0.15, 0.12, 1], [0.55, 0.18, 1], [0.9, 0.05, 0.9], [1, 0.08, 0.5]] },
  // the party palette as a cycle, held near each color, blended in OKLab
  PARTY: { cyclic: true, size: 48, dwell: true, stops: [
    [1, 0.08, 0.5], [1, 0.78, 0.02], [0, 0.75, 1], [0.45, 1, 0.06], [1, 0.38, 0], [0.55, 0.18, 1]] },
  // heat: black, ember red, orange, yellow, pale
  FIRE: { size: 32, stops: [
    [0, 0, 0], [0.32, 0.0, 0.0], [0.7, 0.03, 0.0], [0.95, 0.2, 0.0], [1, 0.42, 0.0], [1, 0.64, 0.04], [1, 0.84, 0.3], [1, 0.95, 0.72]] },
  // plasma moods: bright cycles of color (the effect makes its own dark)
  NEBULA: { cyclic: true, size: 48, stops: [
    [0.42, 0.1, 1], [0.95, 0.05, 0.75], [1, 0.3, 0.25], [1, 0.68, 0.2], [1, 0.08, 0.5], [0.7, 0.06, 0.95]] },
  LAGOON: { cyclic: true, size: 48, stops: [
    [0, 0.38, 1], [0, 0.78, 0.95], [0.08, 0.95, 0.55], [0.5, 1, 0.65], [0, 0.85, 0.75], [0.1, 0.5, 1]] },
  EMBER: { cyclic: true, size: 48, stops: [
    [0.9, 0, 0.12], [1, 0.32, 0], [1, 0.66, 0.05], [1, 0.42, 0.08], [1, 0.12, 0.4], [1, 0.05, 0.2]] },
  // aurora by height: green edge, teal, then violet at the top
  AURORA: { size: 32, stops: [
    [0.12, 1, 0.3], [0.04, 0.95, 0.42], [0, 0.8, 0.6], [0.08, 0.5, 0.85], [0.3, 0.25, 0.95], [0.5, 0.14, 0.95]] },
  // the holidays, each at one light: harvest (deep red, rust, amber, gold), Halloween's fog (purple
  // to violet, then orange), roses (deep red, crimson, rose, pink)
  HARVEST: { size: 32, equal: true, stops: [
    [0.9, 0.04, 0.0], [1, 0.26, 0.0], [1, 0.5, 0.03], [1, 0.7, 0.1]] },
  SPOOKY: { size: 32, equal: true, stops: [
    [0.42, 0.05, 1], [0.3, 0.0, 1], [1, 0.22, 0.0], [1, 0.42, 0]] },
  ROSES: { size: 32, equal: true, stops: [
    [1, 0.0, 0.05], [1, 0.05, 0.3], [1, 0.35, 0.55], [0.8, 0.0, 0.65]] },
};

if (import.meta.url === `file://${process.argv[1]}`) {
  const rows = [];
  for (const [name, p] of Object.entries(PALETTES)) {
    const t = fmt(table(p.stops, p.size, p));
    rows.push([name, t]);
    console.log(`// ${name}: ${p.size} entries${p.cyclic ? ', cyclic' : ''}`);
    console.log(`export const ${name} = new Float32Array([${t.flat().join(', ')}]);`);
  }
  // preview: one band per palette, as light on a screen
  const W = 640, BH = 40;
  const img = { w: W, h: BH * rows.length, data: new Uint8Array(W * BH * rows.length * 3) };
  rows.forEach(([, t], r) => {
    for (let x = 0; x < W; x++) {
      const y = (x / W) * t.length; const k = Math.min(t.length - 1, Math.floor(y));
      const c = t[k];
      for (let yy = 0; yy < BH - 4; yy++) for (let ch = 0; ch < 3; ch++)
        img.data[((r * BH + yy) * W + x) * 3 + ch] = Math.round(255 * Math.pow(c[ch] * c[ch], 1 / 2.2));
    }
  });
  writePNG('out/palettes.png', img);
}
