// Run with node app/test/motion.mjs. Exact cross-language samples live in firmware/test/parade/pads.mjs.
import assert from 'node:assert/strict';
import {makeDeck, COMET_TRAVEL_MS, HIT_LENGTHS, RELEASE_MS, chargeBurstMs, fireVolley} from '../web/js/hits.js';

const dark = [0,0,0], base = [.28,.52,.8];
function strip(deck,ms,stick=0,background=dark) {
  const apply = deck.frame(ms,stick,3,180);
  return Array.from({length:180},(_,i)=>{
    const pixel = [...background];
    if (apply) apply(pixel,(i+.5)/180,i);
    assert.ok(pixel.every(v=>Number.isFinite(v) && v>=0), 'Invalid LED sample at '+ms);
    return pixel;
  });
}
const sum = line=>line.flat().reduce((n,v)=>n+v,0);
const deck=makeDeck();

assert.equal(COMET_TRAVEL_MS,340);
assert.equal(HIT_LENGTHS.comet,990);
deck.start('comet',0);
for (const t of [0,85,170,255,340]) {
  const line = strip(deck,t);
  const head = line.findLastIndex(([r]) => r>.3);
  const u = t/340;
  const y = Math.min(1,u*(1.5-.5*u)*69000/65536);
  assert.ok(Math.abs((head+.5)/180-y)<.04,'rising head at '+t);
}
assert.ok(sum(strip(deck,500))>sum(strip(deck,850)));
assert.equal(deck.frame(990,0,3),null);
deck.start('comet',1500);
const beforeRetry = strip(deck,1560);
deck.start('comet',1560);
assert.deepEqual(strip(deck,1560),beforeRetry);
deck.start('comet',1750);
const layered = strip(deck,1800);
deck.start('comet',1900);
const pair = makeDeck();
pair.start('comet',1750);
assert.ok(sum(layered)>sum(strip(pair,1800)));
pair.start('comet',1900);
assert.deepEqual(strip(deck,2000),strip(pair,2000));
deck.clear();
console.log('PASS · Comet climbs in 340 ms, glows for 650 ms, ignores retries and overlaps two distinct taps.');

const shells = fireVolley(0,3);
assert.equal(shells.length,14);
assert.equal(shells.filter(s=>s.finale && s.at===3000).length,1);
assert.notDeepEqual(shells,fireVolley(80,3));
deck.start('fire',0);
const first = shells.find(s=>s.at===0);
assert.ok(sum(strip(deck,0,first.stick))>0);
assert.equal(sum(strip(deck,0,(first.stick+1)%3)),0);
for (let i=0;i<3;i++) {
  const middle = strip(deck,3000,i)[89];
  assert.ok(middle.every(c=>c>.9));
  assert.ok(sum(strip(deck,3600,i))>sum(strip(deck,4100,i)));
}
deck.clear();
console.log('PASS · Fireworks starts with a different volley per seed and converges on a shared finale.');

deck.start('storm',0);
const held = strip(deck,1000);
assert.notDeepEqual(held,strip(deck,1000,1));
deck.stop('storm',1000);
assert.deepEqual(strip(deck,1000),held);
assert.ok(sum(strip(deck,1100))>sum(strip(deck,1400)));
assert.equal(deck.frame(1450,0,3),null);
deck.start('blind',0);
assert.deepEqual(strip(deck,90),strip(deck,8999));
assert.deepEqual(strip(deck,1500),strip(deck,4285));
deck.clear();
console.log('PASS · Storm sparkles independently and fades over 450 ms. Blinders stays steady.');

for (const [id,duration] of Object.entries(HIT_LENGTHS)) {
  deck.start(id,0);
  for (let ms=0;ms<duration;ms+=31) strip(deck,ms,0,base);
  assert.equal(deck.frame(duration,0,3),null);
}
assert.deepEqual([0,3000,6000,12000,19000].map(chargeBurstMs),[450,975,1500,3000,3000]);
for (const ms of [0,50,498,6000,12000]) {
  for (const [id,tail] of Object.entries({...RELEASE_MS,charge:chargeBurstMs(ms)})) {
    deck.start(id,0);
    strip(deck,ms,2,base);
    deck.stop(id,ms);
    strip(deck,ms+tail-1,2,base);
    const after = strip(deck,ms+tail,2,base);
    assert.equal(deck.frame(ms+tail,2,3),null);
    assert.ok(after.every(p=>p.every((v,i)=>v===base[i])));
  }
}
deck.start('black',0);
const falling = strip(deck,70,0,base);
assert.deepEqual(falling[89],base);
assert.deepEqual(falling[90],dark);
for (let i=0;i<24;i++) deck.start('comet',200+i*60);
assert.ok(sum(strip(deck,1600,0,base))>0);
assert.equal(sum(strip(deck,3000,0,base)),0);
deck.stop('black',3000);
assert.equal(deck.frame(3380,0,3),null);
for (const id of ['run','wave','burst','pop','unknown']) {
  deck.start(id,4000);
  assert.equal(deck.frame(4000,0,3),null);
}
console.log('PASS · All eight pads restore the underlying look. Rapid hits preserve holds. Cues stay separate.');
