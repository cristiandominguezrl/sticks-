// Max-channel byte histogram of lit LEDs for V2 effects on a stick type: node dimhist.mjs <effects.js> <stick> <ids,...> [secs] [bpm]
import { STICKS, pipeline, evalEffect } from './stick.mjs';
const level = (n) => Math.min(1, Math.sqrt(((n > 600 ? 3000 : 2600) - n - 120) / 20 / n / 0.158));
const [file, stick, ids, dur = '20', bpm = '122'] = process.argv.slice(2);
const M = await import(file);
const st = STICKS[stick];
for (const id of ids.split(',')) {
  const fx = M.EFFECTS.find((e) => e.id === id);
  const hist = new Array(8).fill(0); let lit = 0;
  const per = 60 / +bpm;
  for (let f = 0; f < +dur * 30; f++) {
    const t = f / 30, nb = Math.floor(t / per) + 1, ba = [], bl = [];
    for (let j = 0; j < 4; j++) { const b = nb - j; ba.push(b < 1 ? 99 : t - (b - 1) * per); bl.push(b < 1 ? 0 : 0.55 + 0.45 * (((b * 2654435761) >>> 0) % 1000) / 1000); }
    const c = { t, k: 0, gx: 0, gn: 3, color: null, reduced: false, bn: nb, ba, bl, wall: 720 };
    const { bytes } = pipeline(evalEffect(fx.fn, st.n, c), st.n, { gain: fx.v2 ? level(st.n) : 1 });
    for (let i = 0; i < bytes.length; i += 3) { const m = Math.max(bytes[i], bytes[i + 1], bytes[i + 2]); if (!m) continue; lit++; hist[m < 3 ? 0 : m < 6 ? 1 : m < 10 ? 2 : m < 16 ? 3 : m < 32 ? 4 : m < 64 ? 5 : m < 128 ? 6 : 7]++; }
  }
  console.log(id.padEnd(10), stick, 'lit LEDs by max byte  1-2/3-5/6-9/10-15/16-31/32-63/64-127/128+ :', hist.map((h) => (100 * h / Math.max(1, lit)).toFixed(0) + '%').join(' / '));
}
