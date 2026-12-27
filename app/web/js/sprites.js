// Pre-rendered light sprites. Each kind has a pure red, green and blue copy so any color can be
// drawn additively ('lighter') with three drawImage calls and per-channel alpha.

const cache = new Map();

const PROFILES = {
  // tight halo around one LED
  halo: { size: 64, stops: [[0, 1], [0.1, 0.75], [0.28, 0.3], [0.55, 0.08], [1, 0]] },
  // wide spill of light onto the surroundings
  soft: { size: 128, stops: [[0, 1], [0.18, 0.62], [0.4, 0.26], [0.68, 0.08], [1, 0]] },
};

function channelCanvas(size, paint) {
  const c = document.createElement('canvas');
  c.width = size.w; c.height = size.h;
  paint(c.getContext('2d'));
  return c;
}

export function sprite(kind) {
  if (cache.has(kind)) return cache.get(kind);
  const out = {};
  const chans = { r: '255,0,0', g: '0,255,0', b: '0,0,255' };
  if (kind === 'cyl') {
    // horizontal shading across a round pipe, lit from the front-left
    const stops = [[0, 0.06], [0.18, 0.45], [0.38, 1], [0.62, 0.7], [0.86, 0.22], [1, 0.04]];
    for (const ch in chans) {
      out[ch] = channelCanvas({ w: 64, h: 2 }, (x) => {
        const g = x.createLinearGradient(0, 0, 64, 0);
        for (const [o, a] of stops) g.addColorStop(o, `rgba(${chans[ch]},${a})`);
        x.fillStyle = g; x.fillRect(0, 0, 64, 2);
      });
    }
  } else {
    const { size, stops } = PROFILES[kind];
    for (const ch in chans) {
      out[ch] = channelCanvas({ w: size, h: size }, (x) => {
        const g = x.createRadialGradient(size / 2, size / 2, 0, size / 2, size / 2, size / 2);
        for (const [o, a] of stops) g.addColorStop(o, `rgba(${chans[ch]},${a})`);
        x.fillStyle = g; x.fillRect(0, 0, size, size);
      });
    }
  }
  cache.set(kind, out);
  return out;
}

// Draw centered at (x, y). Assumes globalCompositeOperation = 'lighter'.
export function drawRGB(ctx, spr, x, y, w, h, r, g, b, gain) {
  const left = x - w * 0.5, top = y - h * 0.5;
  let a = r * gain;
  if (a > 0.004) { ctx.globalAlpha = a > 1 ? 1 : a; ctx.drawImage(spr.r, left, top, w, h); }
  a = g * gain;
  if (a > 0.004) { ctx.globalAlpha = a > 1 ? 1 : a; ctx.drawImage(spr.g, left, top, w, h); }
  a = b * gain;
  if (a > 0.004) { ctx.globalAlpha = a > 1 ? 1 : a; ctx.drawImage(spr.b, left, top, w, h); }
}

// Same, but positioned by top-left corner.
export function drawRGBRect(ctx, spr, left, top, w, h, r, g, b, gain) {
  let a = r * gain;
  if (a > 0.004) { ctx.globalAlpha = a > 1 ? 1 : a; ctx.drawImage(spr.r, left, top, w, h); }
  a = g * gain;
  if (a > 0.004) { ctx.globalAlpha = a > 1 ? 1 : a; ctx.drawImage(spr.g, left, top, w, h); }
  a = b * gain;
  if (a > 0.004) { ctx.globalAlpha = a > 1 ? 1 : a; ctx.drawImage(spr.b, left, top, w, h); }
}
