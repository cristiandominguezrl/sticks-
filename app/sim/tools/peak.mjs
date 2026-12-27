// Prints the frames of an effect that ask for the most current on a stick, with where the light is.
const level = (n) => Math.min(1, Math.sqrt(((n > 600 ? 3000 : 2600) - n - 120) / 20 / n / 0.158));
import { STICKS, pipeline, evalEffect } from './stick.mjs';
const [file, id, stick = 'pvc', dur = '30', colorArg = '', kArg = '0'] = process.argv.slice(2);
const COLORS = { white: [1, 0.9, 0.78], pink: [1, 0.18, 0.58], blue: [0.1, 0.35, 1], green: [0.1, 1, 0.3], amber: [1, 0.55, 0.05] };
const color = COLORS[colorArg] || null, kk = +kArg;
const M = await import(file);
const fx = M.EFFECTS.find((e) => e.id === id);
const st = STICKS[stick];
const rows = [];
for (let f = 0; f < +dur * 38; f++) {
  const t = f / 38;
  const c = { t, k: kk, gx: kk / 2, gn: 3, color, reduced: false, bn: 0, ba: [99, 99, 99, 99], bl: [0, 0, 0, 0], wall: 720 };
  const vals = evalEffect(fx.fn, st.n, c);
  const { needMa } = pipeline(vals, st.n, { gain: fx.v2 ? level(st.n) : 1 });
  // light by tenth of the stick
  const tenth = new Array(10).fill(0);
  for (let i = 0; i < st.n; i++) { const p = vals[i * 3] ** 2 + vals[i * 3 + 1] ** 2 + vals[i * 3 + 2] ** 2; tenth[Math.min(9, Math.floor(i / st.n * 10))] += p; }
  rows.push({ t, needMa, tenth });
}
rows.sort((a, b) => b.needMa - a.needMa);
for (const r of rows.slice(0, 6)) console.log(r.t.toFixed(2), (r.needMa / 1000).toFixed(2) + ' A', r.tenth.map((x) => x.toFixed(0)).join(' '));
