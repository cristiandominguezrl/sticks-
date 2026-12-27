// The show effects as effects of their own, and the music-driven show's tile.
// The firmware has the same list (firmware/src/livewire.h): ids, names and settings must match.
import { PROG, FX_BOUNCE, FX_SPARKLE, showDraw, showPixel } from './showfx.js';

const look = (prog, beats, width, count, flags) => ({ prog, beats, width, count, flags });
const LIBRARY = [
  ['s-wash', 'Wash', look(PROG.WASH, 16, 128, 0, FX_SPARKLE)],
  ['s-twinkle', 'Twinkle', look(PROG.TWINKLE, 2, 31, 0, 0)],
  ['s-pulse', 'Piston', look(PROG.PULSE, 1, 204, 0, FX_SPARKLE)],
  ['s-chase', 'Round Trip', look(PROG.CHASE, 8, 153, 0, FX_BOUNCE)],
  ['s-sweep', 'Sweep', look(PROG.SWEEP, 4, 77, 0, FX_BOUNCE)],
  ['s-rise', 'Rise', look(PROG.RISE, 4, 153, 2, 0)],
  ['s-ping', 'Ping', look(PROG.PING, 2, 0, 0, 0)],
  ['s-stack', 'Cascade Fill', look(PROG.STACK, 4, 0, 0, 0)],
  ['s-checker', 'Checker', look(PROG.CHECKER, 2, 0, 0, 0)],
  ['s-build', 'Build', look(PROG.BUILD, 1, 0, 0, FX_SPARKLE)],
  ['s-firework', 'Fireworks', look(PROG.FIREWORK, 2, 0, 0, 0)],
  ['s-helix', 'Helix', look(PROG.HELIX, 8, 140, 0, 0)],
  ['s-rain', 'Splash', look(PROG.RAIN, 4, 110, 0, 0)],
  ['s-towers', 'Towers', look(PROG.TOWERS, 8, 200, 0, 0)],
  ['s-snake', 'Switchback', look(PROG.SNAKE, 8, 180, 0, 0)],
  ['s-shatter', 'Shatter', look(PROG.SHATTER, 2, 200, 0, 0)],
  ['s-ladder', 'Ladder', look(PROG.LADDER, 1, 0, 0, 0)],
  ['s-tide', 'Tide', look(PROG.TIDE, 8, 160, 0, 0)],
  ['s-zipper', 'Zipper', look(PROG.ZIPPER, 2, 0, 0, 0)],
  ['s-echo', 'Echo', look(PROG.ECHO, 1, 180, 0, 0)],
  ['s-sunrise', 'Sunrise', look(PROG.SUNRISE, 4, 0, 0, 0)],
];
const HELD_BARS = 16;

function hsl(h, s, l, out) {
  h = (((h % 360) + 360) % 360) / 60;
  const c = (1 - Math.abs(2 * l - 1)) * s, x = c * (1 - Math.abs((h % 2) - 1)), m = l - c / 2;
  const [r, g, b] = [[c, x, 0], [x, c, 0], [0, c, x], [0, x, c], [x, 0, c], [c, 0, x]][Math.floor(h) % 6];
  out[0] = Math.round((r + m) * 255); out[1] = Math.round((g + m) * 255); out[2] = Math.round((b + m) * 255);
}
// the scene's colour and a neighbour, as the firmware picks them (livewire::colours)
function colours(rgb, A, B) {
  if (!rgb) { A[0] = 255; A[1] = 150; A[2] = 40; B[0] = 255; B[1] = 70; B[2] = 150; return; }
  const v = rgb.map((x) => Math.max(0, Math.min(255, Math.floor(x * 255 + 0.5))));
  A[0] = v[0]; A[1] = v[1]; A[2] = v[2];
  let hi = 0, lo = 0;
  for (let j = 1; j < 3; j++) { if (v[j] > v[hi]) hi = j; if (v[j] < v[lo]) lo = j; }
  const span = v[hi] - v[lo];
  if (span < 20) { B[0] = Math.trunc(v[0] * 140 / 255); B[1] = Math.trunc(v[1] * 180 / 255); B[2] = v[2]; return; }
  let deg = hi * 120 + Math.trunc((v[(hi + 1) % 3] - v[(hi + 2) % 3]) * 60 / span);
  if (deg < 0) deg += 360;
  hsl(deg + 40, 0.95, 0.53, B);
}

// One frame a stick and instant: asked pixel by pixel, worked out when the instant or stick changes.
function drawer(lookAt, held = false) {
  let frame = null, key = '';
  const A = [0, 0, 0], B = [0, 0, 0];
  return function fn(s, i, n, c, out) {
    const gn = Math.max(1, c.gn | 0), pos = Math.round((c.gx || 0) * (gn - 1)) + 1;
    const col = c.color || null;
    const k = `${c.t}|${pos}|${gn}|${n}|${col ? col.join() : ''}|${c.bn | 0}`;
    if (k !== key) {
      key = k;
      // two beats a second of the effect's time; with music heard, the last beat is the kick
      const q = Math.floor(c.t * 2 * 1024);
      const heard = c.ba && c.ba[0] < 2;
      const feel = heard ? { kickAge: Math.round(c.ba[0] * 1000), beatMs: 500, kick: 255, bass: 200, high: 128, loud: 200 }
        : { kickAge: Math.round(((c.t * 2) % 1) * 500), beatMs: 500, kick: 255, bass: 200, high: 128, loud: 200 };
      const { look: L, startQ } = lookAt(q);
      colours(col, A, B);
      const timed = L.prog === PROG.BUILD || L.prog === PROG.SUNRISE;
      const lenQ = timed ? HELD_BARS * 4 * 1024 : 0;
      const from = timed ? q - (q % lenQ) : startQ;
      const rb = q - from;
      const cue = { effect: L.prog, set: L.flags, group: L.count << 4, speed: Math.min(255, L.beats * 4), brightness: 255,
        color: [A[0], A[1], A[2], B[0], B[1], B[2], L.width, 0] };
      const prog = lenQ ? Math.max(0, Math.min(65535, Math.floor(rb * 65536 / lenQ))) : 0;
      frame = showDraw(cue, 980, rb, lenQ, prog, lenQ ? Math.round(lenQ * 500 / 1024) : 0, pos, gn, n, feel, held);
    }
    showPixel(frame, i, n, out);
  };
}

export const SHOW_EFFECTS = LIBRARY.map(([id, name, L]) => ({ id, name, group: 'show', fn: drawer(() => ({ look: L, startQ: 0 }), true) }));

// The music-driven show is made up by the stick that listens; the app cannot know what it will
// pick. Its tile and the on-screen sticks show a round of its looks, two bars each.
const ROUND = ['s-pulse', 's-snake', 's-echo', 's-helix', 's-towers', 's-shatter', 's-zipper', 's-chase'].map((id) => LIBRARY.find((e) => e[0] === id)[2]);
export const LIVE_EFFECT = {
  id: 'live', name: 'Auto DJ', group: 'audio',
  fn: drawer((q) => { const unit = 8 * 1024, at = Math.floor(q / unit); return { look: ROUND[at % ROUND.length], startQ: at * unit }; }),
};
