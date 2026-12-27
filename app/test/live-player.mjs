import {readLivePreference as readPreference, previousPreferences} from '../web/js/live-storage.js';
// Run with Node.js 22 from the repository root: node app/test/live-player.mjs
// Tests playback decisions against synthetic audio elements, metadata, storage and messages.
// No network connections, real music, browser state or controllers are involved.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';

const player = readFileSync(new URL('../web/js/live.js', import.meta.url), 'utf8')
  .replace(/^import .* from .*;$/gm, '').replace(/^export /gm, '');
const storage = new Map(), tables = {meta:new Map(), data:new Map()};
const localStorage = {getItem:k => storage.get(k) ?? null, setItem:(k,v) => storage.set(k,v)};
let ms = 1000, blocked = false, loseWrites = false, connected = true;
const packets = [], notices = [];
const songs = [...'ABCDE'].map(id => ({id, title:id, durationMs:10000}));
const S = {sticks:[{},{}], groupId:'main', groupName:'Show', live:{ songs }};
function createPlayer() {
  const timers = new Set(), hits = [], trails = [];
  const a = {
    paused:true, currentTime:0, duration:10, readyState:4, plays:0,
    play() { this.paused = false; this.plays++; return Promise.resolve(); },
    pause() { this.paused = true; }
  };
  // Simulate only a readable audio file's metadata, not a decoder.
  const document = {
    querySelector:selector => {
      if (selector === '[data-live-action="restore"]') return {focus:()=>{}};
      assert.match(selector, /^\[data-live-audio2?\]$/);
      return a;
    },
    createElement:tag => {
      assert.equal(tag, 'audio');
      return {duration:10, set src(v) {queueMicrotask(() => this.onloadedmetadata());}, removeAttribute() {}};
    }
  };
  const store = {
    canPlayHit:()=>connected, sendHit:m=>hits.push({...m}),
    online:()=>S.sticks, isOff:st=>!!st.off,
    connected:()=>connected, sendShow:m => packets.push({...m}), toast:m=>notices.push(m)
  };
  const window = {dispatchEvent:e => !(e.type === 'beforelive' && blocked)};
  const transaction = async (names, mode, fn) => {
    if (mode === 'readwrite' && loseWrites) throw new Error('Storage full');
    const targets = [].concat(names).map(name => {
      const m = tables[name];
      return {put:(v,k)=>m.set(k,v), delete:k=>m.delete(k), get:k=>m.get(k), getAll:()=>Array.from(m.values())};
    });
    return fn(...targets);
  };
  const api = runInNewContext("'use strict';\n"+player+`
    render = () => {};
    tx = transaction;
    loadSongs(); mergeSongs();
    wired = true;
    ({ press, release, leaveLive, start, next, finishTrack, endManual, stopLive, pause, play, nudge, now, seek, liveStatus, resync,
       addNext, undoInsertion, move, restoreAll, verifyFiles, sourceLabel, storeFile, files, removeCopy, fadeMs, lead,
       lightsFor, lightOnly, saveSongs, removeAll:()=>includedSongs().forEach(id=>out.add(id)), includedSongs, step, loaded:()=>cur, chain:()=>chain.join(''),
       mode:()=>view, list:()=>includedSongs().join(''), status:()=>subLine(now()) })
  `, { window, document, S, store, localStorage, clearFeedback:()=>{}, readLivePreference:key=>readPreference(key,localStorage), transaction, Event, Blob, File, URL,
    pressFeedback:(_,fx)=>trails.push(fx), releaseFeedback:(_,fx,duration)=>trails.push([fx,duration]),
    setInterval:fn=>{timers.add(fn);return fn;}, clearInterval:fn=>timers.delete(fn),
    navigator:{}, performance:{now:()=>ms}, setTimeout(){}, clearTimeout(){}, btoa },
    {filename:'live.js', timeout:1000});
  return {api, a, hits, timers, trails};
}

const recording = id => new File(['sample'], id+'.mp3', {type:'audio/mpeg'});
const fill = q => { for (const s of songs) q.files.set(s.id,{blob:recording(s.id), session:true}); };
storage.set(previousPreferences.delay,'0');
storage.set(previousPreferences.fade,'3000');
storage.set(previousPreferences.songs,JSON.stringify({order:['C','A','B'],out:['A']}));
tables.meta.set('B',{id:'B',name:'B.mp3'});
tables.data.set('B',{buf:await recording('B').arrayBuffer(),type:'audio/mpeg'});
const {api:m} = createPlayer();
assert.equal(m.lead(),0);
assert.equal(m.fadeMs(),3000);
assert.equal(m.list(),'CBDE');
await m.verifyFiles();
assert.equal(m.sourceLabel('B'),'On this phone');
assert.equal(m.sourceLabel('C'),'File needed');
assert.equal(m.step(null,1),'B');
m.restoreAll();
storage.clear(); tables.meta.clear(); tables.data.clear();
console.log('PASS · Prior browser preferences and audio metadata, including zero delay and excluded songs.');

const {api:q, a} = createPlayer();
fill(q);
q.start('A'); q.addNext('C'); q.addNext('D');
assert.equal(q.list(), 'ACDBE');
q.undoInsertion(); assert.equal(q.list(),'ACBDE'); assert.equal(q.chain(),'C');
q.start('D'); q.addNext('B'); q.next(); assert.equal(q.loaded(), 'B');
q.restoreAll(); q.start('A'); q.addNext('C'); q.move('C',1); q.addNext('D'); q.next();
assert.equal(q.loaded(),'D'); q.addNext('B'); q.stopLive(); q.addNext('E');
assert.equal(q.list()[0],'E'); assert.equal(q.chain(),'E');
q.removeAll();
q.play(); assert.equal(q.mode(),'songs'); assert.equal(q.list(),''); assert.deepEqual(notices, []);
q.restoreAll(); assert.equal(q.list(),'ABCDE');
console.log('PASS · Ordered Add next, Undo, jump, manual move, stop, excluded list and Restore all.');

blocked = true; assert.equal(q.start('A'),false); blocked = false;
const starts = a.plays;
q.lightOnly.add('A'); q.saveSongs();
q.start('A');
assert.equal(q.liveStatus().lightsOnly, true); assert.equal(q.liveStatus().groupName,'Show');
assert.equal(a.plays,starts); assert.equal(packets.at(-1).song,'A');
ms += 800; q.nudge(100); assert.equal(packets.at(-1).pos,700);
q.nudge(-20); assert.equal(packets.at(-1).pos,720);
q.pause(); assert.equal(q.liveStatus(),null); ms+=500; assert.equal(q.now().t,720);
q.play(); assert.equal(packets.at(-1).pos,720); q.seek(2500); assert.equal(packets.at(-1).pos,2500);
q.next(); assert.equal(q.loaded(),'B'); assert.equal(q.liveStatus().lightsOnly,false);
assert.equal(a.plays,starts+1); assert.equal(a.paused,false);
connected = false; q.stopLive(); assert.equal(a.paused,true); assert.equal(q.liveStatus(),null);
connected = true; q.resync();
assert.equal(packets.at(-1).stop,true); assert.equal(packets.at(-1).group,'main');
console.log('PASS · Game guard, matched lights-only playback, nudges, pause, seek, audio Next, Stop Live and reconnect.');

q.files.clear();
await q.verifyFiles();
assert.equal(q.sourceLabel('A'),'File needed');
assert.equal(q.sourceLabel('E'),'File needed');
assert.equal(await q.storeFile('A',recording('A')),true);
assert.equal(q.sourceLabel('A'),'On this phone');
const {api:r} = createPlayer();
await r.verifyFiles(); assert.equal(r.sourceLabel('A'),'On this phone'); assert.equal(r.lightsFor('A'),true);
r.lightOnly.delete('A');
r.start('A'); r.stopLive(); await new Promise(resolve => setImmediate(resolve));
assert.equal(r.loaded(),null);
tables.data.delete('A'); await r.verifyFiles(true); assert.equal(r.sourceLabel('A'),'File needed');
loseWrites = true;
assert.equal(await r.storeFile('C',recording('C')),false); assert.equal(r.sourceLabel('C'),'Session only');
loseWrites = false;
assert.equal(await r.storeFile('C', r.files.get('C').blob),true); assert.equal(r.sourceLabel('C'),'On this phone');
console.log('PASS · Missing recordings, explicit save, reload, mode persistence, stop during a read, stale metadata, quota failure and retry.');

const {api:t, a:deck} = createPlayer();
fill(t);
t.lightOnly.clear();
t.files.delete('B');
t.start('A'); t.finishTrack(); assert.equal(t.loaded(),'C');
t.lightOnly.add('D'); const prior = deck.plays;
t.finishTrack(); assert.equal(t.liveStatus(),null); assert.equal(t.now().s.id,'D');
assert.equal(t.now().t,0); assert.equal(deck.plays,prior);
t.play(); assert.equal(t.liveStatus().id,'D'); assert.equal(t.liveStatus().lightsOnly,true);
assert.equal(deck.plays,prior);
t.stopLive(); t.start('A'); t.addNext('B'); t.finishTrack();
assert.equal(t.now().s.id,'B'); assert.equal(t.liveStatus(),null);
console.log('PASS · Missing ordinary audio skipped, external starts armed at zero and deliberate Add next preserved.');

await r.removeCopy('C');
assert.equal(tables.meta.has('C'),false);
assert.equal(tables.data.has('C'),false);
assert.equal(r.sourceLabel('C'),'File needed');
assert.equal(r.list().includes('C'),true);
assert.equal(r.start('C'),true);
assert.equal(r.liveStatus().lightsOnly,true);
assert.equal(packets.at(-1).song,'C');
assert.equal(packets.at(-1).group,'main');
console.log('PASS · Removing a recording leaves its firmware score playable.');

const {api:p, hits, timers, trails} = createPlayer();
const pad = (fx,hold) => ({dataset:{fx,hold}, classList:{add(){}, remove(){}}});
const charge = pad('charge','1'), comet = pad('comet'), storm = pad('storm','1');
S.sticks.forEach(st => st.off = true);
S.live.playing = false;
p.press(1, charge);
assert.match(notices.at(-1), /Turn on the lights in Effects/);
assert.equal(hits.length, 0);
S.sticks[0].off = false;
p.press(1, charge);
ms += 300;
p.press(2, charge);
p.release(1);
assert.deepEqual(hits,[{t:'hit',fx:'charge',on:true}]);
assert.equal(timers.size,1);
p.press(3,comet); p.release(3);
p.press(4,comet); p.release(4);
assert.deepEqual(hits.slice(1).map(h=>h.fx),['comet','comet']);   // a tap plays at once, without waiting for the hold
ms += 400;
for (const repeat of timers) repeat();
assert.equal(hits.at(-1).on,true);
p.release(2);
assert.deepEqual(hits.at(-1),{t:'hit',fx:'charge',on:false});
assert.equal(timers.size,0);
p.press(1,storm); p.leaveLive();
assert.deepEqual(hits.at(-1),{t:'hit',fx:'storm',on:false});
assert.equal(timers.size,0);
p.press(1,storm);
const sent=hits.length;
S.groupId='other';
for (const repeat of timers) repeat();
assert.equal(timers.size,0);
assert.equal(hits.length,sent);
S.sticks[0].off = true;
S.live.playing = true;
p.press(2,comet); p.release(2);
assert.equal(hits.at(-1).fx, 'comet');
assert.equal(hits.length, sent + 1);
// Add next after a lights-only song: a recorded song starts, another lights-only one waits for Play.
{
  const {api:n} = createPlayer(); fill(n); n.restoreAll();
  n.lightOnly.clear(); n.lightOnly.add('A'); n.lightOnly.add('E');
  n.start('A'); assert.equal(n.liveStatus().lightsOnly, true);
  n.addNext('D'); n.endManual();
  assert.equal(n.loaded(), 'D', 'the added song plays after a lights-only song');
  n.stopLive(); n.start('A'); n.addNext('E'); n.endManual();
  assert.equal(n.liveStatus(), null); assert.equal(n.now().s.id, 'E', 'a lights-only song added next is ready at zero');
  n.stopLive(); n.start('A'); n.endManual();
  assert.equal(n.liveStatus(), null, 'with nothing added, a lights-only song still ends Live');
  n.stopLive();
}
connected=false;
p.press(2,comet);
assert.equal(hits.length,sent+1);
console.log('PASS · Overlapping taps, two fingers on one hold, leaving Live, changing groups, all-off behavior and disconnected taps.');
