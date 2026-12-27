// Worst current of a music effect over a long run of made-up beats: tempo 80..180 bpm changing
// every 8-20 s, strengths 0.3..1 with a full-strength one now and then, and gaps of silence.
// node mpeak.mjs <effects.js> <id> [pvc|big|short] [secs] [white|pink|blue|""] [k] [seed]
import { STICKS, pipeline, evalEffect } from './stick.mjs';
const level = (n) => Math.min(1, Math.sqrt(((n > 600 ? 3000 : 2600) - n - 120) / 20 / n / 0.158));
const [file, id, stick = 'pvc', dur = '120', colorArg = '', kArg = '0', seedArg = '7'] = process.argv.slice(2);
const COLORS = { white: [1, 0.9, 0.78], pink: [1, 0.18, 0.58], blue: [0.1, 0.35, 1], green: [0.1, 1, 0.3], amber: [1, 0.55, 0.05] };
const color = COLORS[colorArg] || null, kk = +kArg;
const M = await import(file);
const fx = M.EFFECTS.find((e) => e.id === id);
const st = STICKS[stick];
let seed = +seedArg >>> 0;
const rnd = () => (seed = (Math.imul(seed, 1103515245) + 12345) >>> 0) / 4294967296;
const bt = [], blv = [];
for (let t = 0.5; t < +dur;) {
  const bpm = 80 + 100 * rnd(), end = Math.min(+dur, t + 8 + 12 * rnd());
  if (rnd() < 0.15) { t = end + 2 + 3 * rnd(); continue; }
  for (; t < end; t += 60 / bpm) { bt.push(t); blv.push(rnd() < 0.2 ? 1 : 0.3 + 0.7 * rnd()); }
}
let peak = 0, peakT = 0, lim = 1, over = 0, nF = 0, litLed = 0, dimLed = 0, sum = 0;
let bn = 0;
for (let f = 0; f < +dur * 38; f++) {
  const t = f / 38;
  while (bn < bt.length && bt[bn] <= t) bn++;
  const ba = [], bl = [];
  for (let j = 0; j < 4; j++) { const b = bn - 1 - j; if (b < 0) { ba.push(99); bl.push(0); } else { ba.push(t - bt[b]); bl.push(blv[b]); } }
  const c = { t, k: kk, gx: kk / 2, gn: 3, color, reduced: false, bn, ba, bl, wall: 720 };
  const vals = evalEffect(fx.fn, st.n, c);
  const { bytes, needMa, limit } = pipeline(vals, st.n, { gain: fx.v2 ? level(st.n) : 1 });
  nF++; sum += needMa; if (needMa > peak) { peak = needMa; peakT = t; } lim = Math.min(lim, limit); if (limit < 0.999) over++;
  for (let i = 0; i < bytes.length; i += 3) { const m = Math.max(bytes[i], bytes[i + 1], bytes[i + 2]); if (m) { litLed++; if (m < 10) dimLed++; } }
}
console.log(`${id.padEnd(10)} ${stick.padEnd(4)} ${(colorArg || 'party').padEnd(5)} k${kk}  avg ${(sum / nF / 1000).toFixed(2)} A  peak ${(peak / 1000).toFixed(2)} A at ${peakT.toFixed(1)} s  limited ${(100 * over / nF).toFixed(1)}% (min ${lim.toFixed(2)})  dim ${(100 * dimLed / Math.max(1, litLed)).toFixed(1)}%  beats ${bt.length}`);
