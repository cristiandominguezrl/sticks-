// Node-only stick ordering test. An in-memory socket captures messages and supplies
// the local roster. No browser, controller or network is required.
import assert from 'node:assert/strict';

const sent = [], noop = () => {};
let socket;
globalThis.document = { addEventListener: noop, documentElement: { dataset: { build: 'dev' } } };
globalThis.window = { addEventListener: noop, matchMedia: () => ({ matches: false }) };
const prefs = new Map();
globalThis.localStorage = { getItem: (k) => prefs.get(k) || null, setItem: (k,v) => prefs.set(k,v) };
globalThis.location = { host: 'localhost', protocol: 'http:' };
globalThis.WebSocket = class {
  constructor() { socket = this; this.readyState = 1; }
  send(packet) { sent.push(JSON.parse(packet)); }
  close() {}
};
const interval = globalThis.setInterval, timeout = globalThis.setTimeout;
globalThis.setInterval = (...args) => interval(...args).unref();
globalThis.setTimeout = (...args) => timeout(...args).unref();

const store = await import('../web/js/store.js');
const { S } = store;
store.start();
const receive = (msg) => socket.onmessage({ data: JSON.stringify(msg) });
const stick = (id, group, slot) => ({ id, name: id, group, slot, online: true, ip: 'localhost', own: {}, leds: 597, fw: 'test' });
const sticks = [stick('a', 'main', 1), stick('b', 'main', 2), stick('c', 'main', 3), stick('d', 'home', 1)];
const scene = { effect: 'confetti', color: 'auto', speed: 1, brightness: .4, sync: true, audio: false, on: false };
const system = { api: 2, self: 'a', ownPower: true, scene, sticks, group: { id: 'main' },
  clock: { known: true, day: 42, now: 57600, minutes: 420, wake: 420, bed: 1350 } };
const hello = (changes = {}) => receive({ t: 'hello', system: { ...system, ...changes } });
const render = () => store.step(.016);
const identify = id => receive({ t:'event', kind:'identify', id });
const patch = (id,online) => receive({ t:'stick', id, patch:{ online } });
const checkPixels = st => assert.ok(st.col.every((v,i) => v === st.lineupMark.pixels[i]), st.id);
const roster = [1,11,24].map((slot,i) => stick('abc'[i],'main',slot));
hello({sticks: roster});
store.setLineup(true);
render();
const [a,b,c] = S.sticks;
const marks = new Map(S.sticks.map(st => [st.id,st.lineupMark]));
assert.deepEqual(S.sticks.map(st => st.lineupMark.name),['Cyan','Yellow','Pink']);
for (const [i,st] of S.sticks.entries()) {
  checkPixels(st);
  const n = st.col.length/3;
  const gaps = [.76,.5,.24].map(y => st.col.slice(Math.floor(n*y)*3, Math.floor(n*y)*3+3).every(v => v === 0));
  assert.deepEqual(gaps, [0,1,2].map(j => j === i));
}
store.move('a',2);
store.reverse();
assert.equal(S.sticks.map(st => st.id).join(''),'acb');
// Undo puts an earlier order back, and a stick it does not know keeps its turn after the others.
store.setOrder(['b','a']);
assert.equal(S.sticks.map(st => st.id).join(''),'bac');
assert.equal(sent.at(-1).t,'order');
assert.deepEqual(sent.at(-1).order,['b','a','c']);
store.setOrder(['a','c','b']);
store.renumber();
assert.equal(sent.at(-1).t,'renumber');
receive({t:'sticks', sticks: S.sticks.map((st,i) => stick(st.id,'main',i+1)), group:{id:'main'}});
render();
for (const st of S.sticks) {
  assert.ok(st.lineupMark === marks.get(st.id));
  checkPixels(st);
}
identify('c');
render();
assert.equal(c.col[0],1);
assert.ok(Math.max(...a.col) < .04);
identify('b');
render();
assert.equal(c.blink,0);
assert.equal(b.col[0],1);
patch('b',false);
identify('b');
render();
assert.equal(b.blink,0);
assert.ok(b.col.every(v => v === 0));
checkPixels(c);
patch('b',true);
render();
checkPixels(b);
identify('a');
store.checkSweep();
assert.equal(sent.at(-1).t,'sweep');
assert.equal(a.blink,0);
identify('c');
store.setLineup(false);
assert.equal(c.blink,0);
assert.equal(S.lineup,false);
hello({ sticks:Array.from({length:32}, (_,i) => stick('id'+i, 'main',i+1)) });
store.setLineup(true);
render();
assert.equal(new Set(S.sticks.map(st => st.col.join(','))).size,32);
console.log('Order passed for 32 unique patterns, number collisions, moves, undo, reverse, renumbering, identification, offline, reconnect, sweep and exit.');
