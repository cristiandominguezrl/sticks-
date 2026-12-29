// Node-only Control test. An in-memory socket captures messages and supplies
// the local roster. No browser, controller or network is required.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { EFFECTS, EFFECT_BY_ID, SHOW_EFFECTS, LIVE_EFFECT, CUES } from '../web/js/effects.js';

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
hello();
const [a,b,c] = S.sticks;
const control = [...EFFECTS.filter((e) => !['sync','audio'].includes(e.group)), ...SHOW_EFFECTS];
const audio = [LIVE_EFFECT, ...EFFECTS.filter((e) => e.group === 'audio')];
assert.equal(control.length, 68);
assert.equal(audio.length, 10);
assert.equal(new Set([...control, ...audio].map((e) => e.id)).size, 78);
assert.equal(new Set(control.map((e) => e.name)).size, 68);
assert.equal(LIVE_EFFECT.name, 'Auto DJ');
assert.equal(CUES.find((e) => e.id === 'wave').name, 'Wave hit');
const source = readFileSync(new URL('../web/js/app.js', import.meta.url), 'utf8');
const heroes = [...source.match(/const heroPicks = \[([^\]]+)\]/)[1].matchAll(/'([^']+)'/g)].map((m) => m[1]);
assert.deepEqual(heroes, ['confetti','celebrate','s-firework','orrery','locksmith','murmur','relay','pingpong','stack','aurora','rain','breathe']);
assert.equal(store.previewTargets().length, 3);
store.targetOnly('b');
assert.equal(store.previewTargets().length, 1);
store.setSetting('effect', 'confetti');
assert.deepEqual(sent.at(-1).target, ['b']);
assert.equal(sent.at(-1).group, 'main');
assert.equal(S.allOff, true);
assert.deepEqual(a.own, {});
assert.deepEqual(c.own, {});
assert.deepEqual(b.own, { on: true, effect: 'confetti' });
assert.equal(store.isOff(a), true);
assert.equal(store.isOff(b), false);
assert.equal(store.effectLine(b).length, 1);
store.setAllOff(false);
assert.equal(store.effectLine(b).length, 1);
assert.equal(store.effectLine(a).length, 2);
store.targetAll();
for (const id of heroes) {
  store.setSetting('effect', id);
  assert.equal(sent.at(-1).target, 'all');
  assert.equal(sent.at(-1).group, 'main');
  assert.equal(sent.at(-1).set.effect, id);
  assert.equal(store.effectLine(b).length, 3);
}
store.setSticksOn(['c'], false);
assert.deepEqual(store.previewTargets().map((e) => e.id), ['a','b']);
store.setSticksOn(['a'], false);
assert.equal(store.previewTargets().length, 1);
store.setAllOff(false);
receive({ t: 'stick', id: 'b', patch: { online: false } });
assert.deepEqual(store.previewTargets().map((s) => s.id), ['a','c']);
receive({ t: 'stick', id: 'b', patch: { online: true } });
assert.equal(store.previewTargets().length, 3);
store.step(.03);
const first = store.previewStrip(a, 0, 3, null);
assert.equal(first.gn, 3);
assert.equal(first.gx, 0);
assert.equal(first.day, 42);
assert.ok(Math.abs(first.wall - 420) < 1);
const rgb = [0,0,0];
for (const fx of [...control, ...audio]) {
  assert.equal(typeof EFFECT_BY_ID[fx.id].fn, 'function', fx.id);
  for (const n of [1, 2, 3, 6]) for (let k = 0; k < n; k++) {
    const ctx = store.previewStrip(null, k, n, null);
    assert.equal(ctx.gx, n === 1 ? .5 : k/(n-1));
    for (let i = 0; i < 597; i+=17) {
      fx.fn((i+.5)/597, i, 597, ctx, rgb);
      assert.ok(rgb.every(Number.isFinite), fx.id);
    }
  }
}
for (let n = 1; n <= 8; n++) receive({ t: 'beat', level: n/10, n });
store.step(.03);
assert.deepEqual(store.previewStrip(b, 0, 1, null).phrase, [.1,.2,.3,.4]);
receive({ t: 'beat', level: .8, n: 9 });
store.step(.03);
assert.deepEqual(store.beats.phrase, [.8,0,0,0]);
hello({ ownPower: false });
store.targetOnly('b');
const prior = sent.length;
store.setSetting('effect', 'confetti');
store.setSticksOn(['b'], true);
assert.equal(sent.length, prior);
hello({ sticks: sticks.map(s => s.id === 'b' ? {...s, fw:'older'} : s) });
store.setSetting('effect', 'confetti');
assert.equal(sent.length, prior);
store.targetAll();
store.setSetting('brightness', .2);
store.setSetting('brightness', .3);
const before = sent.length, priorSocket = socket;
store.pickGroup('home');
assert.notEqual(socket, priorSocket);
assert.equal(priorSocket.onmessage, null);
hello({ self: 'd', group: { id: 'home' } });
await new Promise((done) => timeout(done, 90));
assert.equal(sent.length, before);
assert.equal(store.previewTargets().length, 1);
store.setSetting('effect', 'livingday');
assert.equal(sent.at(-1).group, 'home');
assert.equal(sent.at(-1).target, 'all');
console.log('Control passed: 12 shortcuts, 68 effects, 10 music choices, 1/2/3/6 previews, target isolation, power, group switching, clock and beat memory.');
