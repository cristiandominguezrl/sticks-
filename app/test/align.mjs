// Run on Node: the sums behind the Align screen (js/align-math.js): the usual sizes of a stick, the
// heights of the two level lines, moving one line and leaving the other, and what may be typed.
import assert from 'node:assert/strict';

import { usual, bodyOf, lineHeights, nudged, typed, STEP_MM } from '../web/js/align-math.js';

// the same usual sizes as the firmware (firmware/src/model.h, usualBody; firmware/test/level)
assert.deepEqual(usual(597), { first: 334, length: 1184, set: false });
assert.deepEqual(usual(400), { first: 210, length: 984, set: false });
assert.ok(usual(0).length >= 1 && usual(2400).length <= 5000);

// a stick's own sizes win; a stick that reports none gets the usual for its LEDs
assert.deepEqual(bodyOf({ leds: 597, lights: { first: 430, length: 1190, set: true } }), { first: 430, length: 1190, set: true });
assert.deepEqual(bodyOf({ leds: 400, lights: null }), usual(400));

// the lines sit inside what every stick lights, on whole centimetres
const pvc = usual(597), wood = usual(400);
assert.deepEqual(lineHeights([pvc, wood, pvc]), [400, 1120]);
assert.deepEqual(lineHeights([]), [400, 1100]);
// sticks that share almost no height still get two lines apart
const far = lineHeights([{ first: 0, length: 500 }, { first: 900, length: 500 }, { first: 950, length: 500 }]);
assert.ok(far[1] - far[0] >= 200);

// Moving a line: a stick whose lights really are at `real` shows a line the app puts at h here.
const shown = (h, believed, real) => real.first + ((h - believed.first) / believed.length) * real.length;
const lines = [400, 1120];
{
  // bottom line up by one step: that line goes up about a step, the top line stays where it was
  const { body: b, lines: l } = nudged(pvc, lines, 0, STEP_MM);
  assert.equal(l, lines);
  assert.ok(Math.abs(shown(400, b, pvc) - 405) < 0.01, 'the bottom line moved up 5 mm');
  assert.ok(Math.abs(shown(1120, b, pvc) - 1120) < 0.01, 'the top line stayed');
  assert.equal(b.set, true);
  const t = nudged(pvc, lines, 1, -STEP_MM).body;
  assert.ok(Math.abs(shown(1120, t, pvc) - 1115) < 0.01 && Math.abs(shown(400, t, pvc) - 400) < 0.01);
}
// Press, as a person would, on whichever line is further off, until both are level.
function level(real, from) {
  let b = from, l = lines;
  for (let i = 0; i < 600; i++) {
    const e0 = shown(l[0], b, real) - l[0], e1 = shown(l[1], b, real) - l[1];
    if (Math.abs(e0) < 2.5 && Math.abs(e1) < 2.5) return { b, l, presses: i };
    const which = Math.abs(e0) >= Math.abs(e1) ? 0 : 1, e = which ? e1 : e0;
    const n = nudged(b, l, which, e > 0 ? -STEP_MM : STEP_MM);
    assert.ok(n, `a step was possible (press ${i})`);
    b = n.body; l = n.lines;
  }
  assert.fail('never level');
}
{
  // a stick a little off: level without the lines moving, and its sizes end at the real ones
  const real = { first: pvc.first - 30, length: pvc.length + 10 };
  const { b, l } = level(real, pvc);
  assert.equal(l, lines);
  assert.ok(Math.abs(b.first - real.first) < 6 && Math.abs(b.length - real.length) < 8, `ended at ${b.first}, ${b.length}`);
}
for (const [df, dl] of [[96, 10], [150, 0], [-140, -20], [60, 40]]) {
  // a stick on a base, far off: its line reaches the end of its lights, and from there the line
  // moves for the others instead. Still level at the end, with its real sizes.
  const real = { first: pvc.first + df, length: pvc.length + dl };
  const { b, l } = level(real, pvc);
  assert.ok(l[1] - l[0] >= 200);
  assert.ok(Math.abs(b.first - real.first) < 6 && Math.abs(b.length - real.length) < 8, `${df}, ${dl}: ended at ${b.first}, ${b.length}`);
}
{
  // at the end of the lights, the line itself moves the other way by the step
  const n = nudged({ first: 400, length: 800 }, lines, 0, -STEP_MM);
  assert.deepEqual(n.lines, [405, 1120]);
  assert.ok(Math.abs(shown(405, n.body, { first: 400, length: 800 }) - 400) < 0.01, 'this stick lights the same LEDs');
  assert.deepEqual(nudged({ first: 300, length: 820 }, lines, 1, STEP_MM).lines, [400, 1115]);
}
// it stops rather than bring the two lines together
let b = pvc, l = lines, n;
for (let i = 0; i < 1000 && (n = nudged(b, l, 0, STEP_MM)); i++) { b = n.body; l = n.lines; }
assert.ok((l[1] - b.first) / b.length - (l[0] - b.first) / b.length >= 0.15 && l[1] - l[0] >= 200);

// typing
assert.deepEqual(typed('350', ' 1540 '), { first: 350, length: 1190, set: true });
assert.deepEqual(typed('-20', '980,4'), { first: -20, length: 1000, set: true });
assert.ok(typed('', '1540').error && typed('abc', '1540').error);
assert.ok(typed('350', '300').error && typed('350', '420').error);
assert.ok(typed('0', '6000').error && typed('-9000', '100').error);

console.log('align: ok');
