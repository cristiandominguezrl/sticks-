// The sums behind the Align screen (js/align.js), kept apart so they run on Node too (test/align.mjs).
export const MIN_MM = 100, MAX_MM = 5000;
export const STEP_MM = 5;

// The usual sizes from the number of LEDs, for the two builds there are (firmware/src/model.h, usualBody).
export function usual(leds) {
  leds = Math.max(1, Math.round(leds) || 1);
  const pvc = leds >= 500;
  const length = Math.max(1, Math.min(MAX_MM, Math.floor((leds * (pvc ? 1983 : 2460) + 500) / 1000)));
  return { first: (pvc ? 1518 : 1194) - length, length, set: false };
}
/** Where a stick's lights are: what it reports, else the usual for its LEDs. */
export const bodyOf = (st) => (st.lights && st.lights.length > 0 ? st.lights : usual(st.leds));

/** The two line heights for these bodies: inside what every stick lights, 70 mm in from each end, on whole centimetres. */
export function lineHeights(bodies) {
  if (!bodies.length) return [400, 1100];
  const mid = (a) => { const s = [...a].sort((x, y) => x - y); return s[Math.floor(s.length / 2)]; };
  let lo = Math.max(...bodies.map((b) => b.first)), hi = Math.min(...bodies.map((b) => b.first + b.length));
  // sticks that share too little height (one on a shelf): the lines suit most, the others show them at an end
  if (hi - lo < 340) { lo = mid(bodies.map((b) => b.first)); hi = Math.max(lo + 340, mid(bodies.map((b) => b.first + b.length))); }
  return [Math.round((lo + 70) / 10) * 10, Math.round((hi - 70) / 10) * 10];
}

/**
 * Move one line on a stick by d mm and leave its other line where it is. which: 0 the bottom line,
 * 1 the top one. Gives { body, lines }: the sizes that make the stick light that line d higher.
 * When the line is already at the end of the stick's lights it cannot go further on this stick, so
 * the line itself moves the other way for every stick, which closes the same gap: `lines` is then
 * the new pair of heights (else the pair as given). Null when nothing can move.
 */
export function nudged(body, lines, which, d) {
  const u0 = (lines[0] - body.first) / body.length, u1 = (lines[1] - body.first) / body.length;
  let v0 = u0, v1 = u1, to = lines;
  if (which === 0) v0 += d / body.length; else v1 += d / body.length;
  if (v0 < 0 || v1 > 1) {
    v0 = u0; v1 = u1;
    to = which === 0 ? [lines[0] - d, lines[1]] : [lines[0], lines[1] - d];
    if (to[1] - to[0] < 200 || to[0] < -MAX_MM || to[1] > 2 * MAX_MM) return null;
  }
  if (v1 - v0 < 0.15) return null;
  const length = (to[1] - to[0]) / (v1 - v0), first = to[0] - v0 * length;
  if (length < MIN_MM || length > MAX_MM || first < -MAX_MM || first > MAX_MM) return null;
  return { body: { first, length, set: true }, lines: to };
}

/** What is typed in the sheet, as a body, or the reason it cannot be one. */
export function typed(a, b) {
  const first = Number(String(a).trim().replace(',', '.')), last = Number(String(b).trim().replace(',', '.'));
  if (String(a).trim() === '' || String(b).trim() === '' || !Number.isFinite(first) || !Number.isFinite(last)) return { error: 'Both in millimetres.' };
  if (first < -MAX_MM || last > 2 * MAX_MM) return { error: 'That is too far from the floor.' };
  if (last - first < MIN_MM) return { error: `The last light is at least ${MIN_MM} mm above the first.` };
  if (last - first > MAX_MM) return { error: `At most ${MAX_MM} mm between the two.` };
  return { first: Math.round(first), length: Math.round(last - first), set: true };
}
