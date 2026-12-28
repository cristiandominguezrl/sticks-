// A running update: a stick that drops off for a moment is not skipped, a lost connection is waited
// for, and a long absence needs a tap. Simulated sticks only, on a clock that runs 50 times faster.
import assert from 'node:assert/strict';

const FAST = 50, real = {setTimeout, setInterval, now: Date.now};
const t0 = real.now();
let skipped = 0;                                    // time the phone slept
Date.now = () => t0 + (real.now() - t0) * FAST + skipped;
globalThis.setTimeout = (fn, ms, ...a) => real.setTimeout(fn, ms / FAST, ...a);
globalThis.setInterval = (fn, ms, ...a) => real.setInterval(fn, ms / FAST, ...a).unref();
const sleep = ms => new Promise(r => setTimeout(r, ms));
globalThis.window = new EventTarget();
globalThis.document = Object.assign(new EventTarget(), {hidden:false, documentElement:{dataset:{build:'dev'}}});
globalThis.location = {host:'sticks.local', protocol:'http:'};
const prefs = new Map();
globalThis.localStorage = {getItem:k => prefs.get(k) ?? null, setItem:(k,v) => prefs.set(k,v)};
window.matchMedia = () => ({matches:false});

let socket, refuse = false;
globalThis.WebSocket = class {
  constructor() {
    socket = this; this.readyState = 0;
    real.setTimeout(() => {
      if (refuse) { this.readyState = 3; this.onclose?.(); return; }
      this.readyState = 1; this.onopen?.(); hello();
    }, 1);
  }
  send() {}
  close() { this.readyState = 3; }
};
const post = m => { if (socket.readyState === 1) socket.onmessage?.({data:JSON.stringify(m)}); };
const OLD = '0.9.44', NEW = '0.9.45';
let sticks, installs, onInstall;
function hello() {
  post({t:'hello', system:{self:'s1', api:2, ownPower:true, group:{id:'g'}, groups:[{id:'g'}], sticks,
    scene:{on:true,effect:'confetti'}, network:{ssid:'Studio'}}});
}
const set = (st, online) => { st.online = online; post({t:'stick', id:st.id, patch:{online, fw:st.fw}}); };
globalThis.fetch = async (path, opts = {}) => {
  const url = new URL(path, 'http://sticks.local');
  const st = sticks.find(s => s.ip === url.hostname || s.id === 's1' && url.hostname === 'sticks.local');
  if (!st?.online || refuse) throw new Error('no answer');
  const reply = v => ({ok:true, json:async () => v});
  const action = opts.body && JSON.parse(opts.body).action;
  if (action === 'install') {
    installs.push(st.id);
    st.state = 'downloading';
    onInstall?.(st);
    setTimeout(() => { set(st, false); setTimeout(() => { st.fw = NEW; st.state = 'idle'; set(st, true); }, 3000); }, 3000);
    return reply({ok:true});
  }
  return reply({ok:true, fw:st.fw, channel:'stable', sigCheck:true, state:st.state, checked:true, songs:0, latest:{version:NEW}});
};
const store = await import('../web/js/store.js');
const {S} = store;
async function until(what, test, ms = 200000) {
  const end = real.now() + ms / FAST;
  while (!test()) { if (real.now() > end) throw new Error('waited too long: ' + what + ' ' + JSON.stringify({stage:S.ota?.stage,queue:S.ota?.queue,done:S.ota?.done,failed:S.ota?.failed})); await sleep(200); }
}
async function fresh() {
  store.clearOta(); installs = []; onInstall = null; refuse = false;
  sticks = ['s1','s2','s3','s4','s5'].map((id, i) => ({id, ip:id + '.local', name:id, slot:i + 1, group:'g', online:true, fw:OLD, state:'idle'}));
  if (socket?.readyState === 1) hello(); else store.start();
  await until('connection', () => store.connected() && S.ready && S.sticks.length === 5);
  await until('check', () => !S.fw.checking);
  await store.checkUpdates();
  assert.equal(store.behindLatest().length, 5);
}
const all = ['s1','s2','s3','s4','s5'];
const stick = id => sticks.find(s => s.id === id);

// s3 drops off for a moment while s2 updates
await fresh();
onInstall = st => { if (st.id === 's2') { set(stick('s3'), false); setTimeout(() => set(stick('s3'), true), 500); } };
store.updateAll();
assert.equal(store.updating(), true);
await until('dropped stick', () => !store.updating());
assert.equal(S.ota.stage, 'finished');
assert.deepEqual([...S.ota.done].sort(), all);
assert.deepEqual([...installs].sort(), all, 'each stick is told once');

// the phone loses the connection between two sticks, for a while
await fresh();
onInstall = st => { if (st.id === 's3') setTimeout(() => { refuse = true; socket.close(); socket.onclose?.(); setTimeout(() => { refuse = false; }, 8000); }, 1000); };
store.updateAll();
await until('lost connection', () => !store.updating());
assert.deepEqual([S.ota.stage, [...S.ota.done].sort()], ['finished', all]);

// the phone sleeps for a quarter of an hour: nothing more starts until somebody taps Resume
await fresh();
onInstall = st => { if (st.id === 's3') skipped += 15 * 60000; };
store.updateAll();
await until('long absence', () => !store.updating());
assert.equal(S.ota.stage, 'waiting');
const before = installs.length;
assert.ok(before < 5);
await until('check after', () => !S.fw.checking && store.resumable().length);
assert.equal(installs.length, before);
onInstall = null;
store.resumeBatch();
await until('resume', () => !store.updating());
assert.deepEqual([S.ota.stage, [...S.ota.done].sort()], ['finished', all]);

// the phone sleeps twice while one stick updates, past both waits: that stick is asked, not failed
await fresh();
onInstall = st => {
  if (st.id !== 's3') return;
  setTimeout(() => { skipped += 6 * 60000; }, 1500);
  setTimeout(() => { skipped += 3 * 60000; }, 4500);
};
store.updateAll();
await until('sleep during an install', () => !store.updating());
assert.deepEqual([S.ota.stage, S.ota.failed, [...S.ota.done].sort()], ['finished', [], all]);
assert.equal(installs.length, 5);

// a stick that stays away holds the update for a while only, and is still waiting for Resume
await fresh();
onInstall = st => { if (st.id === 's2') set(stick('s4'), false); };
store.updateAll();
await until('absent stick', () => !store.updating());
assert.deepEqual([S.ota.stage, S.ota.queue], ['waiting', ['s4']]);
assert.ok(!installs.includes('s4'));
// a stick that was off when the update started doesn't hold it up
await fresh();
set(stick('s5'), false);
store.updateSticks(['s1','s2','s3','s4','s5']);
await until('off from the start', () => !store.updating());
assert.deepEqual([S.ota.stage, [...S.ota.done].sort()], ['finished', ['s1','s2','s3','s4']]);
console.log('PASS · dropped stick, sleep during an install, lost connection, long absence with Resume, absent stick.');
process.exit(0);
