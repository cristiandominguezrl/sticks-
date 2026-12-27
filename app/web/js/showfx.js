// Show effects mirror the firmware functions showDraw() and showPixel().
// showDraw works one frame out for one stick of the line; showPixel colours one pixel of it.
// Integer maths follows the C++: int32/uint32 wrap, int64 values are plain doubles (every
// product here stays below 2^53), shifts of int64 values are floors, division truncates.
// Checked against the C++ by firmware/tools/live/showfx_test.mjs.

// The effects, in the order of the C++ enum Prog.
export const PROG = {
  WASH: 0, TWINKLE: 1, PULSE: 2, CHASE: 3, SWEEP: 4, RISE: 5, PING: 6, STACK: 7, CHECKER: 8,
  BUILD: 9, FIREWORK: 10, HELIX: 11, RAIN: 12, TOWERS: 13, SNAKE: 14, SHATTER: 15, LADDER: 16,
  TIDE: 17, ZIPPER: 18, ECHO: 19, SUNRISE: 20, PROG_COUNT: 21,
};

// Flags in a cue's `set`.
export const FX_REVERSE = 1;   // the line mirrored
export const FX_BOUNCE = 2;    // there and back instead of round and round
export const FX_HIT = 4;       // a flash of the whole line at the cue
export const FX_SPARKLE = 8;   // twinkles laid over the effect
export const FX_BLOCKS = 16;   // hard-edged blocks that move in steps
export const FX_DOWN = 32;     // the stick drawn top to bottom
export const FX_BASE = 64;     // colour B held low under the effect

const MAX_BANDS = 12;          // bands in one frame
const BLOCKS = 6;              // blocks a stick, with a dark gap between them
const BLOCK_GAP = 5900;        // dark at each end of a block, of 65536
const WHITE = [255, 235, 205];

const sr = (x, k) => Math.floor(x / 2 ** k);   // arithmetic right shift of an int64 value
const clampi = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v | 0);

// 0..256 triangle over 65536
function tri(x) {
  x &= 0xFFFF;
  return (x < 0x8000 ? x : 0x10000 - x) >> 7;
}

// a sine from a parabola: -32768..32768 over 65536
function sinq(x) {
  x &= 0xFFFF;
  const t = x & 0x7FFF;
  const y = (t * (32768 - t)) >> 13;
  return x < 0x8000 ? y : -y;
}

// out = a towards b by m/256 (out is a Uint8Array: stores wrap like uint8_t)
function mix(out, a, b, m) {
  for (let k = 0; k < 3; k++) out[k] = (a[k] * (256 - m) + b[k] * m) >> 8;
}

// out = a at l/256
function dim(out, a, l) {
  for (let k = 0; k < 3; k++) out[k] = (a[k] * l) >> 8;
}

function copy(out, a) {
  out[0] = a[0]; out[1] = a[1]; out[2] = a[2];
}

function hash(a, b) {
  let h = (Math.imul((a + 0x9E3779B9) >>> 0, 2654435761) ^ Math.imul(b, 2246822519)) >>> 0;
  h = (h ^ (h >>> 15)) >>> 0;
  h = Math.imul(h, 3266489917) >>> 0;
  h = (h ^ (h >>> 13)) >>> 0;
  return h;
}

// Adds a band of light to the frame: head is its height (65536 = the top of the stick), it reaches
// `up` above and `down` below. Bands that miss the stick, or are dark, are dropped.
function band(f, head, up, down, col, lvl) {
  if (f.bands >= MAX_BANDS || lvl <= 0) return;
  if (up > 65535) up = 65535;
  if (down > 65535) down = 65535;
  if (head - down >= 65536 || head + up <= 0) return;
  f.band.push({
    head: head | 0,
    up: up & 0xFFFF,
    down: down & 0xFFFF,
    invUp: up ? Math.floor(16777216 / (up >>> 0)) : 0,
    invDown: down ? Math.floor(16777216 / (down >>> 0)) : 0,
    col: Uint8Array.of(col[0], col[1], col[2]),
    lvl: lvl > 255 ? 255 : lvl,
  });
  f.bands++;
}

function newFrame() {
  return {
    step24: 0, flip: false,
    grad: false, bgA: new Uint8Array(3), bgB: new Uint8Array(3), m0: 0, dm: 0,
    nb: 0, la: new Uint8Array(8), lb: new Uint8Array(8), blA: new Uint8Array(3), blB: new Uint8Array(3),
    fill: false, fillTop: 0, fillCol: new Uint8Array(3),
    bands: 0, band: [],
    spDensity: 0, spCol: new Uint8Array(3), spT: 0, spSeed: 0, spTop: 0x7FFFFFFF, spLow: -0x7FFFFFFF,
    flash: new Int32Array(3),
    scale: 0,
  };
}

// Live pads use the same integer colours, gradients and sparkle sampling.
export { WHITE, tri, mix, dim, hash, band, newFrame };

// The frame of cue `cue` for stick `pos` of `n`: rb beats since the cue (1024 a beat), lenB beats
// long in all (0: not known), prog how far through it (0..65535), dur its length in ms. feel is
// what the music is doing ({kickAge, beatMs, kick, bass, high, loud}) or null for a kick on
// every beat. cue is {effect, set, group, speed, brightness, color[8]}.
export function showDraw(cue, seedAt, rb, lenB, prog, dur, pos, n, pixels, feel, held = false) {
  const f = newFrame();
  rb |= 0; lenB |= 0; prog |= 0; dur |= 0; pos |= 0; n |= 0; pixels |= 0;
  if (n < 1) n = 1;
  if (pixels < 1) pixels = 1;
  let p0 = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  const flags = cue.set & 255;
  const effect = cue.effect & 255;
  const speed = cue.speed & 255;
  if (flags & FX_REVERSE) p0 = n - 1 - p0;
  f.flip = (flags & FX_DOWN) !== 0;
  f.step24 = Math.floor(16777216 / pixels);
  const cnt = (cue.group & 255) >> 4;
  const W = cue.color[6] & 255;
  const A = Uint8Array.of(cue.color[0], cue.color[1], cue.color[2]);
  const B = Uint8Array.of(cue.color[3], cue.color[4], cue.color[5]);
  const hot = new Uint8Array(3);
  mix(hot, A, WHITE, 150);
  if (rb < 0) rb = 0;
  const per = speed ? speed * 256 : 4096;
  const cyc = Math.trunc(rb / per);                         // whole periods since the cue
  const ph = Math.floor(((rb % per) * 65536) / per);        // how far into this one, of 65536
  const ph2 = (((cyc & 1) << 15) + (ph >> 1)) >>> 0;        // the same over two periods
  const ONE = 65536;
  const at = seedAt >>> 0;
  // the music: as heard, or a kick on every beat
  let kickAge, beatMs, fbass, fhigh;
  if (feel) {
    kickAge = feel.kickAge | 0; beatMs = feel.beatMs | 0;
    fbass = feel.bass & 255; fhigh = feel.high & 255;
  } else {
    kickAge = sr((rb & 1023) * 500, 10); beatMs = 500; fbass = 200; fhigh = 128;
  }
  // how much of the last kick is left: 65536 on it, gone after most of a beat
  const kickLeft = clampi(65536 - Math.trunc((kickAge * 65536) / (beatMs > 8 ? Math.trunc((beatMs * 7) / 8) : 440)), 0, 65536);
  const kick2 = sr(kickLeft * kickLeft, 16);
  let master = 256;
  const tmp3 = new Uint8Array(3);

  switch (effect) {
    default:
    case PROG.WASH: {
      const lvl = 150 + ((tri(ph2 + p0 * Math.floor(65536 / (2 * n))) * 106) >> 8);
      f.grad = true;
      dim(f.bgA, A, lvl); dim(f.bgB, B, (lvl * 115) >> 8);
      f.m0 = (ph + p0 * Math.floor(65536 / (2 * n))) >>> 0;
      f.dm = (-Math.floor((W * 257) / pixels)) >>> 0;
      if (held) {
        dim(f.bgA, A, (lvl * 55) >> 8); dim(f.bgB, B, (lvl * 27) >> 8);
        const crest = 32768 + sinq(f.m0);
        band(f, crest, 15900, 21300, A, 63);
      }
    } break;

    case PROG.TWINKLE: {
      const lvl = held ? 16 + ((tri(ph2 + p0 * Math.floor(32768 / n)) * 20) >> 8)
                       : 110 + ((tri(ph2) * 60) >> 8);
      f.grad = true;
      dim(f.bgA, A, lvl);
      mix(tmp3, A, B, 128); dim(f.bgB, tmp3, lvl);
      f.m0 = (p0 * 16384) >>> 0;
      f.dm = Math.floor(32768 / pixels);
      f.spDensity = W;
      mix(f.spCol, B, WHITE, 100);
      f.spT = Math.floor((rb * 65536) / per) >>> 0;
      f.spSeed = (p0 * 7919 + 13) >>> 0;
    } break;

    case PROG.PULSE: {
      dim(f.bgA, B, 48);
      const tall = (cyc % n === p0 || n === 1) ? 256 : 150;
      let H = 90 + Math.trunc((W * 166) / 255);
      H = (H * (160 + ((prog * 96) >> 16))) >> 8;
      const inv = 65536 - ph;
      const e2 = sr(inv * inv, 16);                          // 65536 on the beat, falling away
      f.fill = true;
      f.fillTop = (((H * tall) >> 8) * (16384 + ((e2 * 3) >> 2))) >> 8;
      dim(f.fillCol, A, 140 + ((e2 * 116) >> 16));
      band(f, f.fillTop, 700, 5000, hot, (e2 * 255) >> 16);
    } break;

    case PROG.CHASE: {
      const tail = clampi(6000 + W * 300, 3000, 65535);
      if (!(flags & FX_BOUNCE)) {
        const comets = cnt >= 2 ? 2 : 1;
        const g = ph * n;                                    // how far along the line, 65536 a stick
        for (let j = 0; j < comets; j++) {
          let gj = g + j * Math.trunc((n * ONE) / comets);
          const wrapped = gj >= n * ONE;
          if (wrapped) gj -= n * ONE;
          let h = gj - p0 * ONE;
          // not here yet this time round: what shows is the tail of the time before
          if (h < 0 && (cyc > 0 || wrapped)) h += n * ONE;
          band(f, h, 1500, tail, A, 255);
          band(f, h, 1500, 3500, hot, 255);
        }
      } else {
        const x2 = ph * 2 * n;                               // up the line in the first half
        const hu = x2 - p0 * ONE;
        band(f, hu, 1500, tail, A, 255);
        band(f, hu, 1500, 3500, hot, 255);
        if (ph >= 0x8000 || cyc > 0) {                       // and back down it in the second
          const hd = (ph >= 0x8000 ? 2 * n * ONE - x2 : -x2) - p0 * ONE;
          band(f, hd, tail, 1500, A, 255);
          band(f, hd, 3500, 1500, hot, 255);
        }
      }
    } break;

    case PROG.SWEEP: {
      if (held && n === 1) {
        // Ease into both corners of the stroke without an abrupt turnaround.
        const u = ph < 32768 ? ph >> 7 : (65536 - ph) >> 7;
        const y = 1680 + ((u*u*(768-2*u) >> 8)*243 >> 8);
        dim(f.bgA, B, 12);
        band(f, y, 13100, 13100, A, 154);
        band(f, y, 3200, 3200, hot, 136);
        break;
      }
      const wq = 40000 + W * 400;                            // half its width, 65536 a stick
      if (flags & FX_BLOCKS) {
        // one stick a period, on the beat, each ringing on into the next one's turn
        const round = ((flags & FX_BOUNCE) && n > 1) ? 2 * n - 2 : n;
        let cur = cyc % round, was = (cyc + round - 1) % round;
        if (cur >= n) cur = round - cur;
        if (was >= n) was = round - was;
        const a = 65536 - (ph >> 1), b = 32768 - (ph >> 1);
        let lvl = 0;
        if (p0 === cur) lvl = sr(a * a, 24);
        else if (p0 === was && cyc > 0) lvl = sr(b * b, 24);
        dim(tmp3, B, 48);
        mix(f.bgA, tmp3, A, lvl > 256 ? 256 : lvl);
        break;
      }
      let x;
      if (flags & FX_BOUNCE) x = (ph < 0x8000 ? ph : 0x10000 - ph) * 2 * (n - 1);
      else x = ph * n;
      if (cnt === 0) {
        let d = x - p0 * ONE;
        if (d < 0) d = -d;
        if (!(flags & FX_BOUNCE) && d > n * ONE - d) d = n * ONE - d;
        let lvl = d >= wq ? 0 : 256 - Math.trunc((d * 256) / wq);
        lvl = (lvl * lvl) >> 8;
        dim(tmp3, B, 48);
        mix(f.bgA, tmp3, A, lvl);
      } else {
        // slanted: on this stick the bar is a band that climbs as it crosses
        const hw = clampi(Math.trunc((wq * 2) / cnt), 2000, 65535);
        for (let ghost = -1; ghost <= 1; ghost++) {
          if (ghost && (flags & FX_BOUNCE)) continue;
          const y0 = Math.trunc(((x + ghost * n * ONE - p0 * ONE) * 2) / cnt);
          band(f, y0, hw, hw, A, 255);
        }
      }
    } break;

    case PROG.RISE: {
      const bandsN = cnt ? (cnt > 4 ? 4 : cnt) : 2;
      if (flags & FX_BLOCKS) {
        f.nb = BLOCKS;
        copy(f.blA, A); copy(f.blB, B);
        const every = bandsN + 1;
        const step = Math.trunc((rb * BLOCKS) / per);
        for (let b = 0; b < BLOCKS; b++) {
          const lit = ((((b - step - p0) % every) + every) % every) === 0;
          f.la[b] = lit ? 255 : 0;
          f.lb[b] = lit ? 0 : 48;
        }
        break;
      }
      const space = Math.trunc(65536 / bandsN);
      const tail = (space * (60 + Math.trunc((W * 160) / 255))) >> 8;
      const base = (ph + p0 * Math.trunc(space / n)) >>> 0;
      for (let j = 0; j < bandsN; j++) {
        const h = ((base + j * space) >>> 0) & 0xFFFF;
        const col = (j & 1) ? B : A;
        band(f, h, 1200, tail, col, 255);
        if (h < tail) band(f, h + ONE, 1200, tail, col, 255);
      }
    } break;

    case PROG.PING: {
      let side;
      if (cnt === 1) side = (p0 === 0 || p0 === n - 1) ? 0 : 1;
      else if (cnt === 2) side = p0 & 1;
      else side = p0 * 2 >= n ? 1 : 0;
      const inv = 65536 - ph;
      const e2 = sr(inv * inv, 16);
      if ((cyc & 1) === side) dim(f.bgA, A, 96 + ((e2 * 160) >> 16));
      else dim(f.bgA, B, 56 + (cyc > 0 ? ((e2 * 40) >> 16) : 0));
    } break;

    case PROG.STACK: {
      if (held) {
        const y = clampi(ph*n - p0*65536, 0, 65536);
        const clearing = (cyc & 1) !== 0;
        dim(f.bgA, clearing ? A : B, clearing ? 68 : 14);
        dim(f.fillCol, clearing ? B : A, clearing ? 14 : 68);
        f.fill = y > 0;
        f.fillTop = y;
        if (y > 0 && y < 65536) {
          band(f, y, 1250, 5650, A, 156);
          band(f, y, 675, 1550, hot, 177);
        }
        break;
      }
      const x = ph * n;
      const hgt = clampi(x - p0 * ONE, 0, 65536);
      const low = W ? W : 72;
      dim(tmp3, B, low);
      if (!(cyc & 1)) { copy(f.bgA, tmp3); copy(f.fillCol, A); }
      else { copy(f.bgA, A); copy(f.fillCol, tmp3); }
      if (cyc === 0) dim(f.bgA, B, low);
      f.fill = hgt > 0;
      f.fillTop = hgt;
      if (hgt > 0 && hgt < 65536) band(f, hgt, 800, 6000, hot, 255);
    } break;

    case PROG.CHECKER: {
      if (held) {
        // Crossfade a dim solid cell with two bright edges on its neighbour.
        f.nb = BLOCKS;
        copy(f.blA, A);
        const blend = clampi(ph >> 5, 0, 256);
        for (let b = 0; b < BLOCKS; ++b) {
          const solid = ((b + p0 + cyc) & 1) ? 256 - blend : blend;
          f.la[b] = (solid*80) >> 8;
          const edge = ((256 - solid)*128) >> 8;
          const y = Math.trunc((b*65536 + 32768)/BLOCKS);
          band(f, y-3940, 1060, 870, B, edge);
          band(f, y+3940, 870, 1060, B, edge);
        }
        break;
      }
      f.nb = BLOCKS;
      copy(f.blA, A); copy(f.blB, B);
      const fade = cyc === 0 ? 256 : clampi(sr(ph * 8, 8), 0, 256);
      for (let b = 0; b < BLOCKS; b++) {
        const parity = cnt === 1 ? (p0 & 1) : cnt === 2 ? (b & 1) : ((b + p0) & 1);
        const a = (parity ^ (cyc & 1)) === 0 ? fade : 256 - fade;   // the share of A
        f.la[b] = a > 255 ? 255 : a;
        f.lb[b] = ((256 - a) * 150) >> 8;
      }
    } break;

    case PROG.BUILD: {
      const p2 = sr(prog * prog, 16);
      dim(f.bgA, B, 40 + ((prog * 40) >> 16));
      f.fill = true;
      f.fillTop = (p2 + 3 * prog) >> 2;
      dim(f.fillCol, A, 110 + ((prog * 146) >> 16));
      let cycles = Math.trunc(dur / 800);
      if (cycles < 3) cycles = 3;
      const phb = ((cycles * p2) + p0 * Math.floor(65536 / (2 * n))) >>> 0;
      for (let j = 0; j < 2; j++) {
        const h = ((phb + j * 32768) >>> 0) & 0xFFFF;
        const tail = 9000 + ((prog * 9000) >> 16);
        const lvl = 120 + ((prog * 135) >> 16);
        band(f, h, 1200, tail, hot, lvl);
        if (h < tail) band(f, h + ONE, 1200, tail, hot, lvl);
      }
      if (flags & FX_SPARKLE) {
        f.spDensity = 4 + ((prog * 50) >> 16);
        copy(f.spCol, hot);
        f.spT = (rb << 6) >>> 0;
        f.spSeed = (p0 * 7919 + 29) >>> 0;
      }
      master = 150 + ((prog * 106) >> 16);
      if (W && lenB > 0 && lenB - rb < W * 256) master = 0;   // dark before what comes next
    } break;

    case PROG.FIREWORK: {
      if (held) {
        // A rocket leads into the following downbeat. The main burst opens at
        // the beat, then rings spread along the line or return from both ends.
        const axis = Math.abs(2*p0 - (n-1));
        const dist = n < 3 ? 0 : Math.trunc(((axis - ((n-1)&1))*256) / (n-1-((n-1)&1)));
        const delay = n === 1 ? 0 : n === 2 ? ((cyc & 1) === p0 ? 0 : 18432)
                          : ((cyc & 1) ? 256 - dist : dist)*93;
        const next = n === 1 ? 1 : n === 2 ? ((cyc & 1) !== p0 ? 1 : 0)
                         : ((cyc & 1) ? dist === 0 : dist === 256);
        const age = ph - delay;
        const y = 34816 + (cyc % 3)*2960;
        if (next && ph > 44032) {
          const u = Math.trunc(((ph - 44032)*256)/21504);
          const target = 34816 + ((cyc+1) % 3)*2960;
          const hd = (target*(u*(512-u) >> 8)) >> 8;
          band(f, hd, 1010, 8600, A, 198);
          band(f, hd, 820, 1800, hot, 164);
        }
        if (age >= 0 && age < 52500) {
          const u = Math.trunc((age*256)/52500);
          const spread = 25400 - (delay >> 2);
          const r = (spread*(u*(512-u) >> 8)) >> 8;
          const fall = (u*u*9700) >> 16;
          const level = ((256-u)*(256-u)*210) >> 16;
          const tail = 1780 + (r >> 1);
          band(f, y+r-fall, 1230, tail, (cyc & 1) ? B : A, level);
          band(f, y-r-fall, tail, 1230, (cyc & 1) ? A : B, level);
          if (u < 36) band(f, y, 4950, 4950, hot, 245-6*u);
          f.spDensity = (256-u) >> 2;
          copy(f.spCol, hot);
          f.spLow = y-r-fall;
          f.spTop = y+r-fall;
          f.spSeed = p0*7919 + cyc;
          f.spT = (rb << 7) >>> 0;
        }
        break;
      }
      const seed = (Math.imul(at, 31) + 7) >>> 0;
      for (let back = 0; back < 2; back++) {
        const e = cyc - back;
        if (e < 0) break;
        const h = hash(e, seed);
        const sb = h % n;
        const dist = sb > p0 ? sb - p0 : p0 - sb;
        if (dist > 1) continue;
        const age = back * 65536 + ph;                       // of a period
        if (age >= 98304) continue;
        const q = Math.floor((age * 65536) / 98304);
        const inv = 65536 - q;
        const inv2 = sr(inv * inv, 16);
        const centre = 19660 + ((h >>> 8) & 0xFF) * 115;
        let r = sr(26000 * (65536 - inv2), 16);
        let lvl = ((((inv + inv2) >>> 1) * 255) >>> 16);
        if (dist) { r = (r * 5) >> 3; lvl = (lvl * 115) >> 8; }
        const col = (e & 1) ? B : A;
        const tl = (r < 15000 ? r : 15000) + 1500;
        band(f, centre + r, 1200, tl, col, lvl);
        band(f, centre - r - ((q * 4000) >>> 16), tl, 1200, col, lvl);
        if (!back && !dist && q < 10923) band(f, centre, 3500, 3500, hot, 255 - Math.floor((q * 255) / 10923));
        if (!back && !dist) {
          f.spDensity = (inv * 70) >>> 16;
          copy(f.spCol, hot);
          f.spT = (rb << 7) >>> 0;
          f.spSeed = (p0 * 7919 + e) >>> 0;
        }
      }
      // the next one's rocket, climbing to where it will burst
      if (ph > 36000) {
        const h = hash(cyc + 1, seed);
        if (h % n === p0) {
          const centre = 19660 + ((h >>> 8) & 0xFF) * 115;
          const left = Math.floor(((65536 - ph) * 65536) / 29536);   // 65536 at the start of the climb, 0 at the burst
          const l2 = sr(left * left, 16);
          band(f, sr(centre * (65536 - l2), 16), 600, 3000, hot, 200);
        }
      }
    } break;

    case PROG.HELIX: {
      const strands = cnt >= 3 ? 3 : 2;
      const tail = 5000 + W * 45 + ((kick2 * 3000) >> 16);
      dim(f.bgA, B, 26);
      const twist = (ph + p0 * Math.floor(65536 / n)) >>> 0;
      for (let j = 0; j < strands; j++) {
        const a = (twist + j * Math.floor(65536 / strands)) >>> 0;
        const h = 32768 + ((sinq(a) * 27000) >> 15);
        const depth = sinq(a + 16384);                       // in front when positive
        const lvl = 165 + ((depth * 90) >> 15);
        const col = j === 0 ? A : (j === 1 ? B : hot);
        band(f, h, tail, tail, col, lvl);
        if (depth > 0) band(f, h, 1800, 1800, hot, (depth * 200) >> 15);
      }
    } break;

    case PROG.RAIN: {
      dim(f.bgA, B, 22);
      const drops = 2 + Math.trunc(W / 52);                  // 2..6 a stick
      mix(tmp3, A, WHITE, 90);
      for (let d = 0; d < drops; d++) {
        const hs = hash((d * 131 + p0 * 17) >>> 0, at);
        const perD = (per * (5 + (hs & 3))) >> 2;            // each drop its own time to fall
        const tq = rb + ((hs >>> 8) % perD);
        const e = Math.trunc(tq / perD);
        const q = Math.floor(((tq % perD) * 65536) / perD);
        const he = hash(e, hs);
        if ((he & 3) === 0) continue;                        // one fall in four is skipped
        const fallQ = q < 52000 ? Math.floor((q * 65536) / 52000) : 65536;   // falling, then the splash
        const f2 = sr(fallQ * fallQ, 16);
        const head = 72000 - sr(72000 * ((fallQ + f2) >>> 1), 16);
        if (q < 52000) band(f, head, 7000 + ((f2 * 6000) >>> 16), 700, tmp3, 150 + ((he >>> 4) & 63));
        else {
          const s2 = Math.floor(((q - 52000) * 65536) / 13536);   // 0..65536 through the splash
          const lvl = ((65536 - s2) * 220) >>> 16;
          band(f, (s2 * 7000) >>> 16, 1500, 4000, A, lvl);
          band(f, 0, 2500, 0, hot, lvl);
        }
      }
    } break;

    case PROG.TOWERS: {
      dim(f.bgA, B, 34);
      // the tall ones travel: a slow wave across the line, one stick on a period
      const wave = 150 + ((tri(ph2 + p0 * Math.floor(65536 / n)) * 106) >> 8);   // 150..256
      const Hmax = ((64 + Math.trunc((W * 150) / 255)) * wave) >> 8;               // of 256
      const loudness = 110 + Math.trunc((fbass * 146) / 255);
      const top = sr(Hmax * loudness * (16384 + ((kick2 * 3) >> 2)), 16) | 0;
      f.fill = true;
      f.fillTop = top;
      dim(f.fillCol, A, 120 + ((kick2 * 136) >> 16));
      band(f, top, 700, 4500, hot, (kick2 * 255) >> 16);
      // the cap: where the column's top was on the kick, sinking a third as fast
      const capFall = clampi(Math.trunc((kickAge * 65536) / (beatMs > 0 ? beatMs * 3 : 1500)), 0, 65536);
      const peak = sr(Hmax * loudness * 65536, 16) | 0;
      const cap = peak - (sr(peak * capFall, 17) | 0);
      band(f, cap + 1500, 900, 900, WHITE, 230);
      // the hats: sparks in the air above the column
      f.spDensity = Math.trunc((fhigh * 40) / 255);
      copy(f.spCol, B);
      f.spT = (rb << 6) >>> 0;
      f.spSeed = (p0 * 7919 + 41) >>> 0;
      f.spLow = top;
    } break;

    case PROG.SNAKE: {
      dim(f.bgA, B, 26);
      const tail = clampi(26000 + W * 150, 12000, 62000);
      const snakes = cnt >= 2 ? 2 : 1;
      const back = (flags & FX_BOUNCE) && (cyc & 1);
      for (let j = 0; j < snakes; j++) {
        let s = (back ? 65536 - ph : ph) * n + j * Math.trunc((n * ONE) / 2);   // along the path, 65536 a stick
        if (s >= n * ONE) s -= n * ONE;
        const col = j ? B : A;
        for (let ghost = -1; ghost <= 1; ghost++) {
          const sg = s + ghost * n * ONE;
          // an even stick is climbed, an odd one descended
          if (!(p0 & 1)) {
            const h = sg - p0 * ONE;
            if (back) { band(f, h, tail, 1500, col, 255); band(f, h, 3000, 1500, hot, 255); }
            else { band(f, h, 1500, tail, col, 255); band(f, h, 1500, 3000, hot, 255); }
          } else {
            const h = (p0 + 1) * ONE - sg;
            if (back) { band(f, h, 1500, tail, col, 255); band(f, h, 1500, 3000, hot, 255); }
            else { band(f, h, tail, 1500, col, 255); band(f, h, 3000, 1500, hot, 255); }
          }
        }
      }
    } break;

    case PROG.SHATTER: {
      dim(f.bgA, B, 30);
      // the middle of the line goes first, its neighbours a moment later
      const dist2 = 2 * p0 - (n - 1) < 0 ? (n - 1) - 2 * p0 : 2 * p0 - (n - 1);
      const late = dist2 * 3600;
      const reach = 12000 + W * 80;
      for (let backc = 0; backc < 2; backc++) {
        if (cyc - backc < 0) break;
        const age = backc * 65536 + ph - late;               // of a period, since this stick's flash
        if (age < 0 || age >= 81920) continue;
        const q = Math.floor((age * 65536) / 81920);
        const inv = 65536 - q;
        const out2 = 65536 - sr(inv * inv, 16);              // fast, then slowing
        const fade = sr(sr(inv * inv, 16) * 255, 16);
        for (let j = 0; j < 3; j++) {
          const r = sr((reach + j * 9000) * out2, 16) | 0;
          mix(tmp3, A, B, j * 100);
          const tl = 2500 + (r >> 2);
          band(f, 32768 + r, 900, tl, tmp3, fade - j * 30);
          band(f, 32768 - r, tl, 900, tmp3, fade - j * 30);
        }
        if (q < 14000) band(f, 32768, 9000, 9000, hot, 255 - Math.floor((q * 255) / 14000));
      }
    } break;

    case PROG.LADDER: {
      f.nb = BLOCKS;
      copy(f.blA, A); copy(f.blB, B);
      const total = n * BLOCKS, round = total + 8;
      const step = cyc % round;
      const inv = 65536 - ph;
      const fresh = sr(sr(inv * inv, 16) * 150, 16);         // the newest rung's extra, fading
      for (let b = 0; b < BLOCKS; b++) {
        const idx = p0 * BLOCKS + b;
        if (step >= total) {                                 // all lit: the line swaps A and B on the beat
          const a = ((step - total + b + p0) & 1) === 0;
          f.la[b] = a ? 255 : 0; f.lb[b] = a ? 0 : 230;
        } else if (idx < step) { f.la[b] = 105; f.lb[b] = 0; }
        else if (idx === step) { f.la[b] = 105 + fresh; f.lb[b] = fresh; }
        else { f.la[b] = 0; f.lb[b] = 26; }
      }
    } break;

    case PROG.TIDE: {
      dim(f.bgA, B, 40);
      const amp = 9000 + W * 60 + ((kick2 * 2500) >> 16);    // of 65536
      // a standing wave: each stick's water rises and falls in place, neighbours out of step
      const shape = sinq(16384 + p0 * Math.floor(32768 / (n > 1 ? n - 1 : 1)));
      const swing = sinq(ph);
      const lvl = 30000 + (sr(amp * ((shape * swing) >> 15), 15) | 0) * 2;
      f.fill = true;
      f.fillTop = clampi(lvl, 2000, 64000);
      dim(f.fillCol, A, 150);
      band(f, f.fillTop, 1200, 5000, hot, 210);
      band(f, f.fillTop - 9000, 4000, 4000, B, 90);
    } break;

    case PROG.ZIPPER: {
      dim(f.bgA, B, 26);
      const zp = (cnt === 1 || !(p0 & 1)) ? ph : (ph + 32768) & 0xFFFF;
      const first = (cnt !== 1 && (p0 & 1)) ? (cyc === 0 && ph < 32768) : cyc === 0;
      const z2 = sr(zp * zp, 16);                            // slow, then rushing together
      const h1 = (z2 * 32768) >>> 16, h2 = 65536 - h1;
      band(f, h1, 1300, 4000 + (h1 >> 1), A, 255);
      band(f, h2, 4000 + (h1 >> 1), 1300, B, 255);
      band(f, h1, 1300, 2500, hot, 230);
      band(f, h2, 2500, 1300, hot, 230);
      if (!first && zp < 16000) {                            // they have just met
        const lvl = 255 - Math.floor((zp * 255) / 16000);
        band(f, 32768, 11000, 11000, hot, lvl);
      }
    } break;

    case PROG.ECHO: {
      dim(f.bgA, B, 34);
      const H = 70 + Math.trunc((W * 120) / 255);            // of 256
      const inv = 65536 - ph;
      const e2 = sr(inv * inv, 16);
      const top = (H * (16384 + ((e2 * 3) >> 2))) >> 8;
      f.fill = true;
      f.fillTop = top;
      dim(f.fillCol, A, 130 + ((e2 * 126) >> 16));
      // each kick's top carries on upward as a ring, four of them in the air
      const start = H * 256;
      for (let backc = 0; backc < 4; backc++) {
        if (cyc - backc < 0) break;
        const age = backc * 65536 + ph;                      // of a period
        const h = start + (sr(age * 11000, 16) | 0) + p0 * 1200;
        const left = 262144 - age;
        const lvl = sr(sr(left * left, 20) * 235, 16);
        mix(tmp3, hot, B, backc * 80);
        band(f, h, 1400, 3200, tmp3, lvl);
      }
    } break;

    case PROG.SUNRISE: {
      // the outer sticks a little behind the middle ones: the light comes up as an arch
      const dist2 = 2 * p0 - (n - 1) < 0 ? (n - 1) - 2 * p0 : 2 * p0 - (n - 1);
      const pr = sr(prog * (256 - Math.trunc((dist2 * 56) / (n > 1 ? n - 1 : 1))), 8) | 0;
      const p2 = sr(pr * pr, 16);
      const hz = 2000 + (sr(60000 * ((pr + p2) >> 1), 16) | 0);
      dim(f.bgA, B, 18 + ((pr * 30) >> 16));
      f.fill = true;
      f.fillTop = hz;
      mix(tmp3, B, A, pr >> 8);
      dim(f.fillCol, tmp3, 80 + ((pr * 150) >> 16));
      band(f, hz, 3000 + ((pr * 5000) >> 16), 5000, hot, 140 + ((pr * 115) >> 16));
      f.spDensity = 34 - ((pr * 30) >> 16);
      mix(f.spCol, B, WHITE, 140);
      f.spT = (rb << 4) >>> 0;
      f.spSeed = (p0 * 7919 + 53) >>> 0;
      f.spLow = hz + 3000;
      master = 150 + ((pr * 106) >> 16);
    } break;
  }

  if ((flags & FX_SPARKLE) && !f.spDensity && effect !== PROG.BUILD) {
    f.spDensity = 22;
    copy(f.spCol, hot);
    f.spT = (rb << 5) >>> 0;
    f.spSeed = (p0 * 7919 + 13) >>> 0;
  }
  if ((flags & FX_BASE) && !f.nb && !f.grad) {
    dim(tmp3, B, 96);
    for (let j = 0; j < 3; j++) if (f.bgA[j] < tmp3[j]) f.bgA[j] = tmp3[j];
  }
  if ((flags & FX_HIT) && rb < 1536 && master > 0) {
    let e = 256 - Math.trunc((rb * 256) / 1536);
    e = (e * e) >> 8;
    for (let j = 0; j < 3; j++) f.flash[j] = hot[j] * e;
  }
  if (master <= 0) { f.spDensity = 0; f.bands = 0; f.band.length = 0; }
  f.scale = Math.fround((master < 0 ? 0 : master) / (256 * 65280));
  return f;
}

// Pixel i of n (0 at the bottom) of a frame: r, g, b 0..1 into out[0..2], before the brightness.
// The last multiply is done in float32, as on the stick.
export function showPixel(f, i, n, out) {
  if (f.flip) i = n - 1 - i;
  const y = ((Math.imul(i, f.step24) + (f.step24 >>> 1)) >>> 0) >>> 8;
  let r, g, b;   // 65280 = full
  if (f.nb) {
    const q = Math.imul(y, f.nb) >>> 0;
    const blk = q >>> 16, inn = q & 0xFFFF;
    if (inn < BLOCK_GAP || inn > 0x10000 - BLOCK_GAP || blk >= 8) { r = g = b = 0; }
    else {
      const a = f.la[blk], bb = f.lb[blk];
      r = f.blA[0] * a + f.blB[0] * bb; g = f.blA[1] * a + f.blB[1] * bb; b = f.blA[2] * a + f.blB[2] * bb;
    }
  } else if (f.grad) {
    const m = tri((f.m0 + Math.imul(i, f.dm)) >>> 0);
    r = f.bgA[0] * (256 - m) + f.bgB[0] * m; g = f.bgA[1] * (256 - m) + f.bgB[1] * m; b = f.bgA[2] * (256 - m) + f.bgB[2] * m;
  } else {
    r = f.bgA[0] << 8; g = f.bgA[1] << 8; b = f.bgA[2] << 8;
  }
  if (f.fill && y < f.fillTop) {
    const d = f.fillTop - y;
    if (d >= 1024) { r = f.fillCol[0] << 8; g = f.fillCol[1] << 8; b = f.fillCol[2] << 8; }
    else {   // a soft top edge, about a sixtieth of the stick
      const w = d >> 2;
      r += (((f.fillCol[0] << 8) - r) * w) >> 8; g += (((f.fillCol[1] << 8) - g) * w) >> 8; b += (((f.fillCol[2] << 8) - b) * w) >> 8;
    }
  }
  for (let k = 0; k < f.bands; k++) {
    const bd = f.band[k];
    let d = (y - bd.head) | 0;
    let w;
    if (d >= 0) { if (d >= bd.up) continue; w = 256 - (Math.imul(d, bd.invUp) >>> 16); }
    else { d = -d; if (d >= bd.down) continue; w = 256 - (Math.imul(d, bd.invDown) >>> 16); }
    w = (Math.imul(Math.imul(w, w), bd.lvl) >>> 16);
    r += bd.col[0] * w; g += bd.col[1] * w; b += bd.col[2] * w;
  }
  if (f.spDensity && y < f.spTop && y >= f.spLow) {
    let h = Math.imul((i + f.spSeed) >>> 0, 2654435761) >>> 0;
    h = (h ^ (h >>> 15)) >>> 0; h = Math.imul(h, 2246822519) >>> 0; h = (h ^ (h >>> 13)) >>> 0;
    const x = (f.spT + (h & 0xFFFF)) >>> 0;
    let h2 = Math.imul((h ^ Math.imul(x >>> 16, 3266489917)) >>> 0, 668265263) >>> 0;
    h2 = (h2 ^ (h2 >>> 15)) >>> 0;
    if ((h2 & 0xFF) < f.spDensity) {
      let w = tri(x);
      w = (w * w) >> 8;
      r += f.spCol[0] * w; g += f.spCol[1] * w; b += f.spCol[2] * w;
    }
  }
  r += f.flash[0]; g += f.flash[1]; b += f.flash[2];
  out[0] = Math.fround(Math.fround(r > 65280 ? 65280 : r) * f.scale);
  out[1] = Math.fround(Math.fround(g > 65280 ? 65280 : g) * f.scale);
  out[2] = Math.fround(Math.fround(b > 65280 ? 65280 : b) * f.scale);
}
