// Time per picture of effects on a stick of n LEDs, with beats at 128 bpm: node cpu.mjs <effects.js> <ids,...> [n]
const [file, ids, nArg = '1008'] = process.argv.slice(2);
const M = await import(file);
const n = +nArg, out = [0, 0, 0];
for (const id of ids.split(',')) {
  const fx = M.EFFECTS.find((e) => e.id === id);
  const per = 60 / 128, frames = 600;
  let sink = 0;
  const run = (f0) => {
    for (let f = f0; f < f0 + frames; f++) {
      const t = 10 + f / 60, nb = Math.floor(t / per) + 1, ba = [], bl = [];
      for (let j = 0; j < 4; j++) { const b = nb - j; ba.push(t - (b - 1) * per); bl.push(0.9); }
      const c = { t, k: 1, gx: 0.5, gn: 3, color: null, reduced: false, bn: nb, ba, bl, wall: 720 };
      for (let i = 0; i < n; i++) { out[0] = out[1] = out[2] = 0; fx.fn(i / (n - 1), i, n, c, out); sink += out[0]; }
    }
  };
  run(0);
  const t0 = performance.now(); run(frames); const dt = performance.now() - t0;
  console.log(id.padEnd(10), (dt / frames).toFixed(3), 'ms a picture on', n, 'LEDs', sink > 0 ? '' : '(dark)');
}
