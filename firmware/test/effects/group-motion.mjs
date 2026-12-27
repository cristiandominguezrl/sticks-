// Run with node firmware/test/effects/group-motion.mjs. App model only, no hardware.
import assert from 'node:assert/strict';
import * as fx from '../../../app/web/js/fx2.js';
import { evalEffect, pipeline } from '../../../app/sim/tools/stick.mjs';

function read(id, t, gn, k, n = 598, color = null, reduced = false) {
  const gx = gn > 1 ? k / (gn - 1) : 0.5;
  const v = evalEffect(fx[id], n, { gn, k, gx, t, color, reduced });
  let energy = 0, lo = 1, hi = 0, peak = 0, head = 0;
  for (let i = 0; i < n; i++) {
    const y = (i + 0.5) / n;
    const a = v[3*i] ** 2 + v[3*i+1] ** 2 + v[3*i+2] ** 2;
    energy += a;
    if (a > 0.01) { hi = y; if (y < lo) lo = y; }
    if (a > peak) { peak = a; head = y; }
  }
  assert.ok(Number.isFinite(energy), id);
  return { v, lo, hi, head, energy };
}
const line = (id, t, gn) => Array.from({length: gn}, (_, k) => read(id, t, gn, k));
const leader = (id, t, gn) => line(id, t, gn).reduce((best, p, j, a) => p.energy > a[best].energy ? j : best, 0);
const mean = (id, t, gn, k) => Array.from({length: 64}, (_, j) => read(id, t + j/16, gn, k).energy).reduce((a,b) => a+b, 0)/64;

assert.ok(read('relay', 1.27, 1, 0).head > 0.95 && read('relay', 2.4, 1, 0).head < 0.1, 'solo return');
for (const gn of [1,2,3,4,6]) {
  for (let i = 0; i < 400; i++) {
    const t = i / 32;
    assert.ok(line('relay', t, gn).some(p => p.energy > 0.01), 'no missing Relay leg, group ' + gn + ' at ' + t);
  }
  for (let k = 0; k < gn; k++) assert.equal(leader('relay', (k + 0.7) / 0.8, gn), k);
}
assert.deepEqual([0,1.39,4.39].map(t => leader('pingpong', t, 2)), [0,1,0]);
assert.equal(leader('pingpong', 0.69, 3), 1);
const breathe = line('breathe', 0.7, 3);
assert.ok(breathe[1].hi > breathe[0].hi && breathe[0].hi === breathe[2].hi, 'center outward');
assert.equal(new Set(line('breathe', 3.8, 3).map(p => p.hi)).size, 1, 'shared release');
const [left,right] = line('stack', 3.33, 2);
assert.ok(left.hi < 0.51 && right.lo > 0.49 && Math.abs(left.hi-right.lo) < 0.03, 'meet at center');
assert.ok(line('stack', 6.73, 4).every(p => p.hi > 0.98), 'level skyline');
assert.ok(read('aurora', 7, 2, 0).lo < read('aurora', 7, 2, 1).lo && read('aurora', 21, 2, 0).lo > read('aurora', 21, 2, 1).lo, 'alternating folds');
for (const t of [24,76]) assert.ok(mean('rain', t, 3, 0) > mean('rain', t, 3, 2), 'arrival');
for (const t of [44,96]) assert.ok(mean('rain', t, 3, 0) < mean('rain', t, 3, 2), 'clearing');
const burst = 6 + 18 * fx.hash(0,0,611);
assert.equal(leader('confetti', burst + 0.4, 2), 0);
assert.equal(leader('confetti', burst + 1.6, 2), 1);
assert.deepEqual([0.9,2.6].map(t => leader('celebrate', t, 3)), [0,2]);
assert.ok(line('celebrate', 9.25, 6).every(p => p.energy > 1), 'shared finale');

const layouts = [[598], [1016,1008], [598,597,597], [403,400,396,402], Array(6).fill(598)];
let frames = 0;
for (const id of ['relay','pingpong','breathe','stack','aurora','rain','confetti','celebrate']) {
  for (const n of layouts) for (const color of [null,[0.95,0.19,0.22]]) for (const reduced of [false,true]) {
    for (let f = 0; f < 96; f++) for (let k = 0; k < n.length; k++) {
      const t = f < 64 ? f + 0.037 : burst + (f-64)/5;
      const {v} = read(id, t, n.length, k, n[k], color, reduced);
      const {limit} = pipeline(v, n[k], {gain: fx.stickLevel(n[k])});
      assert.equal(limit, 1, id + ' at ' + t + ' position ' + k + ' of ' + n.length);
      frames++;
    }
  }
}
console.log('Group choreography and ' + frames + ' simulated stick-frames passed.');
