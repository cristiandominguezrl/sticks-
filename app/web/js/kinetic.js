// Kinetic • line effects for Sticks! V2. Height runs from foot (0) to tip (1).
// A frame is a short list of strokes rasterized once. Each LED samples the resulting
// RGB field. See kinetic.h for the matching on-stick implementation.
import { TAU, Frame, smooth, wrap, perTurn, place } from './fx2.js';

const H = 256, LEN = (H + 1) * 3;
const { sin, cos, sqrt, abs, floor, ceil, max, min } = Math;
const ease = (a, b, t) => smooth((t - a) / (b - a));
const blend = (a, b, f) => a + (b - a) * f;

// Flat or rounded strokes with antialiased edges. Overlap keeps each channel's
// strongest sample. Even when two paths coincide their highlights keep color.
export function stroke(f, y, radius, edge, ink, power, pearl = 0) {
  if (power <= 0 || radius <= 0) return;
  const a = max(0, ceil((y - radius) * H)), b = min(H, floor((y + radius) * H));
  const col = f.col || ink, w = min(edge, radius);
  const r = blend(col[0], 1, pearl) * power;
  const g = blend(col[1], 0.97, pearl) * power;
  const z = blend(col[2], 0.89, pearl) * power;
  const q = f.q;
  for (let j = a; j <= b; j++) {
    const x = smooth((radius - abs(j / H - y)) / w), i = j * 3;
    q[i] = max(q[i], x * r);
    q[i+1] = max(q[i+1], x * g);
    q[i+2] = max(q[i+2], x * z);
  }
}

export function drawing(period, paint) {
  const f = new Frame(LEN);
  let level = 1;
  return (s, i, n, c, out) => {
    if (f.stale(c, n)) {
      f.q.fill(0);
      const x = c.gn > 1 ? place(c) / (c.gn - 1) : 0.5;
      const t = wrap(c.t * (c.reduced ? 0.5 : 1), period);
      const turn = min(0.025, perTurn(c, n) / n);
      paint(f, t, x, c.gn, turn, c);
      // Integral of the light along the shaft. Linear interpolation can only
      // lower the mean squared value. Leave headroom for sampling on real strips.
      let load = 0;
      for (const v of f.q) load += v * v;
      level = load > H * 0.132 ? sqrt(H * 0.132 / load) : 1;
    }
    const y = s * H, j = min(H - 1, max(0, floor(y))), u = y - j;
    for (let k = 0; k < 3; k++) {
      const p = j * 3 + k;
      out[k] = level * blend(f.q[p], f.q[p + 3], u);
    }
  };
}

const LAGOON = [0.025, 0.86, 1], COPPER = [1, 0.34, 0.035], SOL = [1, 0.68, 0.11];

// Two circles share a horizontal axis. At each stick solve for both depths,
// then project them through a moving pair of tilt angles. A point on the
// circumference is brightest where the orbiting pearl is passing.
export const orrery = drawing(12, (f, t, gx, gn, turn) => {
  const a = TAU * t / 12;
  const x = (2 * gx - 1) * (gn <= 2 ? 0.52 : gn < 5 ? 0.79 : 0.946);
  const d = sqrt(1 - x*x);
  const bob = 0.032 * sin(2*a);
  // The sun is visible between the two middle sticks, even in an even row.
  const sun = 1 - smooth((abs(x) - 0.13) / 0.44);
  stroke(f, 0.5+bob, 0.092, 0.082, COPPER, sun * 0.46);
  stroke(f, 0.5+bob, 0.038, 0.024, SOL, sun * 0.96, 0.2);
  for (let k = 0; k < 2; k++) {
    const ink = k ? COPPER : LAGOON;
    const tilt = a + k * TAU * 0.25 + 0.24;
    const phase = k ? 0.72 - 3*a : 4*a;
    const reach = k ? 0.375 : 0.45;
    const rot = 0.88 * cos(a * 2 + k * 1.8 + 0.8);
    for (let side = -1; side <= 1; side += 2) {
      const z = side * d;
      const y = 0.5 + bob + reach * (x*sin(tilt) + z*cos(tilt)*rot);
      const light = 0.56 + 0.16*z;
      const dot = x*cos(phase) + z*sin(phase);
      const comet = smooth((dot - 0.78) / 0.22);
      const width = max(1.28 * turn, 0.017 + 0.007*z) + 0.012*comet;
      stroke(f, y, width + 0.035, 0.041, ink, light * 0.51);
      stroke(f, y, width, width*0.65, ink, light + 0.2*comet, 0.13*comet);
      stroke(f, y, max(turn, 0.011) + 0.007*comet, 0.007, ink, comet, 0.84);
    }
  }
});

const ROUGE = [1, 0.024, 0.092], PINK = [1, 0.03, 0.57], GOLD = [1, 0.65, 0.03];

// Seven cuts on a reel. The reels spin in opposite directions and take turns
// braking. The central key is asymmetric so its orientation remains legible.
export const locksmith = drawing(8, (f, t, gx, gn, turn) => {
  const j = Math.round(gx * (gn - 1));
  const dir = j % 2 ? -1 : 1;
  const stop = 2.34 + 1.90 * gx;
  const u = ease(0.16, stop, t);
  const click = max(0, min(1, (t-stop)/0.35));
  const recoil = 0.032 * sin(TAU*click) * (1-click);
  const offset = dir * ((1 + (j % 3 === 1 ? 1 : 0)) * u + recoil);
  const caught = ease(stop - 0.19, stop + 0.16, t) * (1 - ease(7.3, 8, t));
  const clamp = ease(4.45, 5.32, t) - ease(5.39, 6.18, t);
  const fan = ease(5.38, 6.32, t) - ease(6.93, 8, t);
  const arc = abs(2*gx-1);
  const opening = 0.44 - 0.336 * arc;
  const kick = 0.035 * sin(3.14159265 * ease(5.4, 6.23, t));
  const gap = blend(1/7, 0.023, clamp);
  for (let h = -3; h <= 3; h++) {
    const idx = abs(h);
    const y = 0.5 + h * (gap + fan*(opening/3 - 1/7) + kick/3);
    const anchor = idx === 0;
    const ink = anchor ? GOLD : idx === 1 ? ROUGE : idx === 2 ? PINK : COPPER;
    const width = (anchor ? 0.045 : 0.031) * (1 - 0.64*clamp);
    const rim = max(turn * 0.86, 0.009);
    const heat = anchor ? 0.36 + 0.6*caught : 0.10 + 0.48*fan;
    // Repeat at the seam so a drum never blinks as it rolls over the end.
    const center = y + offset;
    const pos = center - floor(center);
    for (let side = -1; side <= 1; side++) {
      const p = pos + side;
      if (p < -0.085 || p > 1.085) continue;
      stroke(f, p, width, 0.008, ink, anchor ? 0.8 : 0.46 + 0.14*fan, 0.05*caught);
      stroke(f, p + (h > 0 ? -1 : 1)*(width-rim), rim, 0.006, ink, 0.93, heat);
      if (anchor) stroke(f, p-width+rim, rim, 0.006, ink, 1, 0.56 + 0.38*caught);
      if (idx === 2) stroke(f, p + dir*width*1.6, rim*0.87, 0.006, ink, 0.69*(1-clamp));
    }
  }
});

const IRIS = [0.48, 0.10, 1], AZURE = [0.06, 0.42, 1], MINT = [0.04, 1, 0.60];

// Two flocks bank around a shared void. Each bird has a fixed rank and a
// slightly different turning time. No state or integration is lost on a seek.
export const murmur = drawing(10, (f, t, gx, gn, turn) => {
  const x = 2*gx - 1, a = t*TAU / 10;
  const wing = sin(a - x*0.94);
  const fold = ease(6.1, 7.45, t) - ease(7.63, 9.13, t);
  const eye = (ease(1.1, 3.34, t) - ease(4.06, 5.9, t)) * sqrt(1-0.91*x*x);
  const center = 0.5 + (1-0.83*eye)*0.207*wing + 0.055*sin(3*a+1.7*x);
  for (let k = 0; k < 2; k++) {
    const sign = 1 - k*2;
    const bank = 0.25*eye + 0.11*(1-eye)*sin(2*a + 1.72*x);
    const body = center + sign*bank*(1-fold);
    const width = (0.126 + 0.036*sin(3*a+2*x+k) - 0.043*eye)*(1-0.93*fold);
    const ink = k ? IRIS : MINT;
    stroke(f, body, width + 0.025, width+0.025, k ? IRIS : AZURE, 0.264);
    for (let h = 0; h < 12; h++) {
      const rank = h/12, b = a*(3 + h%3) + 4.7*rank + 2.6*x + k;
      const trail = sign * (2*rank - 1 + 0.38*sin(b) + 0.17*sin(2*b + h));
      const y = body + width*trail;
      const flash = smooth((sin(3*a + 6*rank - 2.1*x + k*2.7)-0.48)/0.52);
      const radius = max(0.90*turn, 0.008) + 0.005*flash + 0.003*rank;
      stroke(f, y, radius, radius*0.73, h%3 === 1 ? AZURE : ink,
             0.365 + 0.18*rank + 0.24*flash, 0.40*flash + 0.23*fold);
    }
    // A lead pair trades the foreground. The nearer bird catches light on
    // its breast. As the flock closes the two tips meet on the same contour.
    const lead = body + sign * width * (0.54 + 0.30 * sin(3*a - 1.8*x + k));
    const front = smooth(0.5 + sign * 1.7 * sin(2*a - 2.5*x));
    stroke(f, lead, 0.034, 0.030, ink, 0.64);
    stroke(f, lead, max(0.014, 1.44*turn), 0.005, ink, 0.60 + 0.40*front, 0.20 + 0.73*front);
  }
});

const inkCoral = [1, 0.106, 0.087];
const inkTide = [0.022, 0.835, 0.84];
const inkGold = [1, 0.67, 0.109];
const inkAmber = [1, 0.39, 0.03];
const inkIce = [0.53, 0.87, 1];

export const counter = drawing(12, (f, t, x, gn) => {
  // A suspended pair. Three detents, a hang, then a fall and damped rebound.
  // A solo stick uses opposing half-tracks so the weights cannot pass through each other.
  const u = t < 6 ? t : t - 6;
  const click = 0.094 * ease(0.38,0.51,u) + 0.063 * ease(1.14,1.26,u) + 0.035 * ease(1.87,1.97,u);
  const fall = ease(2.82,3.67,u);
  const recoil = 0.075 * sin(13 * (u - 3.67)) * ease(3.65,3.72,u) * (1 - ease(3.69,4.91,u));
  const progress = click + 0.808 * fall + recoil;
  const p = t < 6 ? progress : 1 - progress;
  if (gn > 2 && abs(x - 0.5) < 0.001) {
    for (let j=0; j<3; j++) {
      const lit = ease(0.38 + j*0.75,0.52 + j*0.75,u) * (1 - ease(3.48,3.78,u));
      stroke(f, 0.39 + j*0.11,0.027,0.01,inkGold,0.21 + 0.74*lit,0.23*lit);
    }
    stroke(f, 0.50,0.24,0.06,inkAmber,0.14);
  } else {
    for (let j=0; j<(gn === 1 ? 2 : 1); j++) {
      const left = gn === 1 ? j === 0 : x < 0.5;
      const level = left ? 1 - p : p;
      const spread = gn < 3 ? 1 : 0.65 + 0.70 * abs(x - 0.5);
      const ceiling = gn === 1 && !left ? 0.50 : 0.99;
      const y = gn === 1 ? ceiling - 0.407 + level*0.323 : 0.50 + spread*(level - 0.5)*0.714;
      const r = (gn === 1 ? 0.65 : spread)*(left ? 0.084 : 0.055);
      stroke(f, (ceiling+y)*0.5,(ceiling-y)*0.5,0.009,inkIce,0.25,0.35);
      stroke(f, ceiling-0.014,0.018,0.008,inkGold,0.62,0.42);
      stroke(f, y,r,0.012,left ? inkCoral : inkTide,0.73);
      stroke(f, y+r-0.013,0.014,0.008,left ? inkCoral : inkTide,1,0.68);
      stroke(f, y-r+0.009,0.010,0.006,left ? inkCoral : inkTide,0.89,0.21);
    }
  }
});

export const eclipse = drawing(12, (f, t, x, gn) => {
  // Two gilded rims surround an advancing shadow. Only the pin of light survives totality.
  const center = 0.50 + 0.074 * sin(TAU*t/12 + (x-0.5)*2.6);
  const lag = abs(x - 0.5) * 1.42;
  const open = ease(0.58 + lag,4.86 + lag,t) * (1 - ease(7.13 + lag,10.78 + lag,t));
  const gap = 0.327*open;
  const star = ease(5.30 + lag,6.84 + lag,t)*(1 - ease(7.40 + lag,9.92 + lag,t));
  for (let j=0; j<2; j++) {
    const d = j === 0 ? -1 : 1;
    const rim = center + gap*d;
    const end = j === 0 ? -0.038 : 1.038;
    stroke(f, (rim+end)*0.5,abs(rim-end)*0.5 + 0.008,0.026,inkAmber,0.34);
    stroke(f, rim,0.061,0.058,inkCoral,0.54*open);
    stroke(f, rim,0.019,0.014,inkGold,open,0.48);
  }
  stroke(f, center,0.014+0.016*star,0.014,inkGold,star,0.80);
  stroke(f, center,0.278*ease(7.13 + lag,8.95 + lag,t),0.024,inkAmber,0.48*star);
});

export const imprint = drawing(12, (f, t, x, gn) => {
  // Broad, narrow and medium impressions. Invert in the middle, then reconstruct.
  // Short groups take the missing steps in time. The next stamp travels in reverse.
  const back = t >= 6;
  const u = back ? t - 6 : t;
  const pos = back ? 1 - x : x;
  const delay = gn === 1 ? 0 : 2.23*pos;
  const local = u - delay;
  const visible = ease(0,0.34,local) * (1 - ease(5.12,5.94,u));
  const negative = gn === 1 ? ease(1.54,1.84,u)*(1-ease(3.21,3.52,u)) :
    (gn === 2 ? (pos > 0.5 ? 1 - ease(3.66,4.02,u) : 0) : (pos > 0.22 && pos < 0.78 ? 1 : 0));
  const sweep = ease(0,1.24,local);
  let last = 0.034;
  for (let j=0; j<3; j++) {
    const center = j === 0 ? 0.165 : j === 1 ? 0.454 : 0.789;
    const r = (back ? (j === 0 ? 0.049 : j === 1 ? 0.134 : 0.076) : (j === 0 ? 0.096 : j === 1 ? 0.042 : 0.145));
    const ink = visible*ease(center-0.12,center+0.09,sweep);
    stroke(f, (last+center-r)*0.5,(center-r-last)*0.5,0.009,inkGold,ink*negative*0.56);
    stroke(f, center,r,0.010,back ? inkCoral : inkTide,ink*(1-negative)*0.61);
    stroke(f, center+r-0.009,0.011,0.008,inkIce,ink*(1-negative)*0.96,0.51);
    last = center+r;
  }
  stroke(f, (last+0.978)*0.5,(0.978-last)*0.5,0.008,inkGold,visible*negative*sweep*0.56);
  stroke(f, sweep,0.021,0.016,inkIce,visible*(1-ease(0.95,1.24,local)),0.52);
});

export const refrain = drawing(16, (f, t, x, gn, turn, c) => {
  const bn = c.bn | 0, phrase = c.phrase || [], age = c.ba?.[0] ?? 99, strength = c.bl?.[0] ?? 0, reduced = c.reduced;
  // Write four heights, then play them backwards. The current beat accents a
  // remembered height. With no recent beat a thin low breath remains.
  const step = (bn - 1) & 7;
  const current = step < 4 ? step : 7 - step;
  const alive = bn > 0 ? 1 - ease(1.10,2.41,age) : 0;
  const hit = (1 - ease(0.04,0.47,age)) * (0.46 + 0.54 * strength) * (reduced ? 0.47 : 1);
  stroke(f, 0.12 + 0.065*sin(TAU*t/8 + x*1.6),0.094,0.087,inkTide,0.25*(1-alive));
  for (let j=0; j<4; j++) {
    if (step < 4 && j > step) continue;
    const note = phrase[j] > 0 ? phrase[j] : 0.50;
    const y = 0.048 + 0.217*j + 0.146*note;
    const lane = gn === 1 ? 1 : 1 - ease(0.01,0.48,abs(x - j/3.0));
    const emphasis = j === current ? 1 : 0;
    const guide = alive*(0.28 + 0.72*lane);
    const accent = guide*emphasis*hit;
    stroke(f, y,0.093,0.09,step < 4 ? inkTide : inkCoral,accent*0.82);
    stroke(f, y,0.011 + 0.021*note,0.012,step < 4 ? inkTide : inkCoral,guide*(0.43 + 0.45*emphasis));
    stroke(f, y,0.014,0.009,inkGold,accent,0.68);
  }
});
