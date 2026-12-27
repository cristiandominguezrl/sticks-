// New Year around midnight: frames at given clock times (seconds from 23:59:00), 3 sticks, and the
// power over the whole stretch. usage: node nyclock.mjs <effects.js> [stick]
import { writePNG } from './png.mjs';
import { STICKS, pipeline, evalEffect, renderRow, text, blank, blit } from './stick.mjs';
import { resolve } from 'node:path';
const level = (n) => Math.min(1, Math.sqrt(((n > 600 ? 3000 : 2600) - n - 120) / 20 / n / 0.158));
const m = await import(resolve(process.argv[2]));
const st = STICKS[process.argv[3] || 'pvc'];
const fx = m.EFFECTS.find((e) => e.id === 'newyear');
const count = 3, T0 = 1000;                    // the effect clock when the clock reads 23:59:00
const ctx = (k, sec) => ({ t: T0 + sec, k, gx: k / (count - 1), gn: count, color: null, reduced: false, bn: 0, ba: [99, 99, 99, 99], bl: [0, 0, 0, 0], wall: ((86340 + sec) % 86400) / 60 });
const shots = [0, 30, 50, 54.95, 55.05, 59.5, 60.3, 60.9, 61.6, 63, 70, 85, 99.2, 101.5, 103];
const tiles = [];
for (const sec of shots) {
  const frames = [];
  for (let k = 0; k < count; k++) frames.push({ st, bytes: pipeline(evalEffect(fx.fn, st.n, ctx(k, sec)), st.n, { gain: level(st.n) }).bytes });
  const img = renderRow(frames, { wide: 1.6, gapMm: 120, pxPerMm: 0.42 }).toImage();
  const w = 86340 + sec, hh = Math.floor(w / 3600) % 24, mm = Math.floor(w / 60) % 60, ss = (w % 60).toFixed(1);
  text(img, `${String(hh).padStart(2, '0')}:${String(mm).padStart(2, '0')}:${ss.padStart(4, '0')}`, 3, 3, 1, [160, 160, 170]);
  tiles.push(img);
}
const tw = tiles[0].w, th = tiles[0].h, per = 8;
const sheet = blank(tw * per + 3 * (per - 1), (th + 6) * Math.ceil(tiles.length / per), 6);
tiles.forEach((im, j) => blit(sheet, im, (j % per) * (tw + 3), Math.floor(j / per) * (th + 6)));
writePNG(resolve('out/nyclock-' + (process.argv[3] || 'pvc') + '.png'), sheet);
let peak = 0, sum = 0, nf = 0, lim = 1;
for (let f = 0; f < 110 * 38; f++) {
  const sec = f / 38;
  const r = pipeline(evalEffect(fx.fn, st.n, ctx(0, sec)), st.n, { gain: level(st.n) });
  peak = Math.max(peak, r.needMa); sum += r.needMa; nf++; lim = Math.min(lim, r.limit);
}
console.log(`newyear around midnight on ${st.name}: avg ${(sum / nf / 1000).toFixed(2)} A, peak ${(peak / 1000).toFixed(2)} A, limit min ${lim.toFixed(2)}`);
