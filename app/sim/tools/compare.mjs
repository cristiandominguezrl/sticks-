// V1 next to V2: one sheet per effect, V1 frames on top, V2 frames below, plus space-time images
// side by side and stats for both on a stick type.
// usage: node compare.mjs <v1 module> <v2 module> <ids> [--stick pvc] [--count 3] [--frames 6] [--dur 3]
//        [--t0 0] [--color pink] [--bpm 120] [--stdur 12] [--out out/cmp] [--speed 1] [--wall 720]
import { writePNG } from './png.mjs';
const level = (n) => Math.min(1, Math.sqrt(((n > 600 ? 3000 : 2600) - n - 120) / 20 / n / 0.158));
import { STICKS, pipeline, evalEffect, renderRow, spacetime, text, blank, blit } from './stick.mjs';
import { mkdirSync } from 'node:fs';
import { resolve } from 'node:path';

const args = process.argv.slice(2);
const opt = (k, d) => { const j = args.indexOf('--' + k); return j >= 0 ? args[j + 1] : d; };
const [m1, m2] = [await import(resolve(args[0])), await import(resolve(args[1]))];
const ids = args[2].split(',');
const st = STICKS[opt('stick', 'pvc')];
const count = +opt('count', 3), nFrames = +opt('frames', 6), dur = +opt('dur', 3), t0 = +opt('t0', 0);
const stDur = +opt('stdur', 12), fps = 38, speed = +opt('speed', 1), wall = +opt('wall', 720);
const outDir = resolve(opt('out', 'out/cmp')); mkdirSync(outDir, { recursive: true });
const bpm = opt('bpm', null);
const colorArg = opt('color', null);
const PAL = m1.PALETTE || [];
const color = !colorArg ? null : colorArg[0] === '#' ? [1, 2, 3].map((k) => parseInt(colorArg.slice(2 * k - 1, 2 * k + 1), 16) / 255) : (PAL.find((p) => p.id === colorArg) || {}).rgb;

function beats(tr) {
  if (!bpm) return { bn: 0, ba: [99, 99, 99, 99], bl: [0, 0, 0, 0] };
  const per = 60 / +bpm, nb = Math.floor(tr / per) + 1, ba = [], bl = [];
  for (let j = 0; j < 4; j++) { const b = nb - j; if (b < 1) { ba.push(99); bl.push(0); continue; } ba.push(tr - (b - 1) * per); bl.push(0.55 + 0.45 * (((b * 2654435761) >>> 0) % 1000) / 1000); }
  return { bn: nb, ba, bl };
}
const ctx = (k, tr) => { const b = beats(tr); return { t: tr * speed, k, gx: count > 1 ? k / (count - 1) : 0.5, gn: count, color, reduced: false, bn: b.bn, ba: b.ba, bl: b.bl, wall }; };

function stats(fx) {
  const cols = []; let need = 0, lim = 1, low = 0, lit = 0, nF = 0, over = 0, litLed = 0, dimLed = 0, peak = 0; const mean = [];
  for (let f = 0; f < stDur * fps; f++) {
    const tr = t0 + f / fps;
    const { bytes, limit, needMa } = pipeline(evalEffect(fx.fn, st.n, ctx(0, tr)), st.n, { gain: fx.v2 ? level(st.n) : 1 });
    cols.push(bytes); need += needMa; lim = Math.min(lim, limit); nF++; if (limit < 0.999) over++; if (needMa > peak) peak = needMa;
    let s = 0; for (const b of bytes) { if (b) { lit++; if (b < 8) low++; } s += b; } mean.push(s / bytes.length / 255);
    for (let i = 0; i < bytes.length; i += 3) { const m = Math.max(bytes[i], bytes[i + 1], bytes[i + 2]); if (m) { litLed++; if (m < 10) dimLed++; } }
  }
  let sw = 0, dir = 0, ext = mean[0];
  for (const v of mean) {
    if (dir >= 0 && v < ext * 0.8 && ext - v > 0.02) { sw++; dir = -1; ext = v; }
    else if (dir <= 0 && v > ext * 1.25 && v - ext > 0.02) { sw++; dir = 1; ext = v; }
    else if ((dir >= 0 && v > ext) || (dir <= 0 && v < ext)) ext = v;
  }
  return { cols, s: `need ${(need / nF / 1000).toFixed(2)} A, limit min ${lim.toFixed(2)} (${(100 * over / nF).toFixed(0)}% of frames limited), peak ${(peak / 1000).toFixed(2)} A, low steps ${(100 * low / Math.max(1, lit)).toFixed(0)}%, dim LEDs ${(100 * dimLed / Math.max(1, litLed)).toFixed(0)}%, lit ${(100 * litLed / (nF * st.n)).toFixed(0)}%, mean ${(100 * mean.reduce((a, b) => a + b) / mean.length).toFixed(1)}%, swings/s ${(sw / stDur).toFixed(1)}` };
}

for (const id of ids) {
  const f1 = m1.EFFECTS.find((e) => e.id === id), f2 = m2.EFFECTS.find((e) => e.id === id);
  const rows = [];
  for (const fx of [f1, f2]) {
    const tiles = [];
    for (let f = 0; f < nFrames; f++) {
      const tr = t0 + (dur * f) / Math.max(1, nFrames - 1);
      const frames = [];
      for (let k = 0; k < count; k++) frames.push({ st, bytes: pipeline(evalEffect(fx.fn, st.n, ctx(k, tr)), st.n, { gain: fx.v2 ? level(st.n) : 1 }).bytes });
      const img = renderRow(frames, { wide: 1.6, gapMm: 120, pxPerMm: 0.42 }).toImage();
      text(img, `${tr.toFixed(2)}S`, 3, 3, 1, [140, 140, 150]);
      tiles.push(img);
    }
    rows.push(tiles);
  }
  const tw = rows[0][0].w, th = rows[0][0].h;
  const sheet = blank(tw * nFrames + 3 * (nFrames - 1), th * 2 + 50, 6);
  rows.forEach((tiles, r) => tiles.forEach((im, j) => blit(sheet, im, j * (tw + 3), 22 + r * (th + 26))));
  text(sheet, `V1 ${f1.name} - ${st.name}${colorArg ? ' - ' + colorArg : ''}`, 4, 6, 2, [230, 230, 235]);
  text(sheet, `V2`, 4, 22 + th + 6, 2, [230, 230, 235]);
  writePNG(`${outDir}/${id}${colorArg ? '-' + colorArg : ''}${opt('stick', 'pvc') !== 'pvc' ? '-' + opt('stick') : ''}.png`, sheet);
  const a = stats(f1), b = stats(f2);
  const i1 = spacetime(a.cols, st.n, { colW: 1 }), i2 = spacetime(b.cols, st.n, { colW: 1 });
  const sp = blank(i1.w * 2 + 10, i1.h, 30); blit(sp, i1, 0, 0); blit(sp, i2, i1.w + 10, 0);
  writePNG(`${outDir}/${id}${colorArg ? '-' + colorArg : ''}-st.png`, sp);
  console.log(`${id.padEnd(10)} V1 ${a.s}\n${''.padEnd(10)} V2 ${b.s}`);
}
