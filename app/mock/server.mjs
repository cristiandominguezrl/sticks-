// Simulated sticks for developing the Sticks! control app without hardware.
// Serves ../web and speaks the same HTTP + WebSocket interface the firmware will
// (see ../../docs/interface.md).
// No dependencies. Run: node server.mjs [--port 8794] [--sticks 10] [--missing 7] [--slow 9]
//                                       [--pending 0] [--setup] [--fresh] [--lan] [--group2 10]
//                                       [--big 7,8] [--no-from] [--songs 2] [--no-hits] [--hits 4]
// --lan listens on every network interface so a phone on the same Wi-Fi can open it.
// --group2 10 (or 9,10) puts those sticks in a second group, "Group 2", with a scene of its own;
// --group3 the same for a third group, "Group 3"; --group-names "Show,Christmas Tree,Home" renames them.
// (--home is the older name of the same flag). --big 7,8 makes those sticks long ones (988 LEDs).
// --no-from leaves out the `from` field of a stick, as firmware 0.9.13-dmx-groups does.
// --router Studio names the simulated home router (default Sticks).
// The away Wi-Fi (AIL-376): /mock/own, /mock/away, /mock/lost and /mock/ready, listed on /mock.
//
// Groups: like the firmware, every stick is in one group, and a phone controls the group of the
// stick it talks to. A real phone picks that stick by its address; here every stick shares this
// one address, so the app adds ?s=<stick id> to /ws and the simulation answers as that stick.
import { spawn } from 'node:child_process';
import http from 'node:http';
import { pageFor } from '../web/js/routes.js';
import { EFFECT_BY_ID } from '../web/js/effects.js';
import dgram from 'node:dgram';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const WEB = path.join(HERE, '..', 'web');
const arg = (name, dflt) => { const i = process.argv.indexOf(`--${name}`); return i < 0 ? dflt : (process.argv[i + 1] && !process.argv[i + 1].startsWith('--') ? process.argv[i + 1] : true); };
const PORT = Number(arg('port', 8794));
const FAR = arg('far', '');
const COUNT = Number(arg('sticks', 10));
const MISSING = String(arg('missing', '7')).split(',').map(Number).filter(Boolean);
const SLOW = String(arg('slow', '9')).split(',').map(Number).filter(Boolean);
const LATEST = String(arg('fw', '0.9.51'));   // --fw 0.9.47: sticks on older firmware
// --update 0.9.42 simulates a new release without contacting a real controller or the feed.
const OFFER = arg('update', LATEST);
const LIMIT = 32;   // sticks on one network (firmware/src/model.h, MAX_STICKS); --sticks 34 shows the two left out
const GROUP2 = String(arg('group2', arg('home', ''))).split(',').map(Number).filter(Boolean);
const GROUP3 = String(arg('group3', '')).split(',').map(Number).filter(Boolean);
// --group-names "Show,Christmas Tree,Home" names the first, second and third group
// --groups "Show:1,9;Tree:2,4,5;Porch:3" sets any number of groups at once (the first is the main group)
const GROUPS_SPEC = String(arg('groups', '') === true ? '' : arg('groups', '')).split(';').filter(Boolean).map((part) => {
  const [name, slots = ''] = part.split(':');
  return { name: name.trim(), slots: slots.split(',').map(Number).filter(Boolean) };
});
const GROUP_NAMES = String(arg('group-names', '') === true ? '' : arg('group-names', '')).split(',').map((s) => s.trim());
const BIG = String(arg('big', '')).split(',').map(Number).filter(Boolean);
const FROM = !arg('no-from', false);
const ROUTER = String(arg('router', 'Sticks'));
const links = new Map();   // stick id -> how far its linking to an account is
// A ticket as a stick makes it, signed with a key this simulated stick keeps until the server stops.
// The server in fleet/tools/dev.mjs takes it.
function linkTicket(st, l) {
  l.keys ||= crypto.generateKeyPairSync('ec', { namedCurve: 'P-256' });
  const { x, y } = l.keys.publicKey.export({ format: 'jwk' }), key = Buffer.concat([Buffer.from(x, 'base64url'), Buffer.from(y, 'base64url')]);
  const said = `L1.${st.id}.${++l.tickets}.${st.slot}.${Math.floor(Date.now() / 1000)}.${key.toString('base64url')}`;
  return `${said}.${crypto.sign('sha256', Buffer.from(said), { key: l.keys.privateKey, dsaEncoding: 'ieee-p1363' }).toString('base64url')}`;
}
const AWAY = { ssid: 'Sticks! Party', pass: 'rocketswing57' };   // the away Wi-Fi the sticks make by default
// the network keys of firmware with the away Wi-Fi
const awayKeys = (saved) => ({ away: false, hostId: '', hostIp: '', home: saved[0] || '', readyLeft: 0 });
let readyTimer = null;   // sticks say which group they were lent from (docs/interface.md, "Groups")

// ---------- state ----------

const LEDS = String(arg('leds', '') === true ? '' : arg('leds', '')).split(',').map(Number).filter(Boolean);   // --leds 597,400: the LED counts, in turn
if (!LEDS.length) LEDS.push(389, 389, 389, 300, 389, 389, 240, 389, 389, 300);   // sticks differ in length
// Where a stick's lights are when nothing is set (firmware/src/model.h, usualBody). --no-lights: sticks on firmware from before Align
const NO_LIGHTS = !!arg('no-lights', false);
const usualLights = (leds) => {
  const pvc = leds >= 500, length = Math.max(1, Math.min(5000, Math.floor((Math.max(1, leds) * (pvc ? 1983 : 2460) + 500) / 1000)));
  return { first: (pvc ? 1518 : 1194) - length, length, set: false };
};
const RSSI = [-48, -52, -57, -61, -55, -63, -72, -59, -80, -66];
const hex = (n) => n.toString(16).padStart(2, '0');
const makeId = (k) => `a0b7653${(0xc1 + k).toString(16).padStart(3, '0')}${hex((k * 73 + 0xf4) & 255)}`;   // the same ids as before for the first 62

const deskDefault = (slot) => (slot ? ((slot - 1) % 32) * 16 + 1 : 1);   // firmware/src/dmxpacket.h

function makeStick(k, slot) {
  return {
    id: makeId(k), slot, name: `Stick ${slot}`, online: false, lastSeen: Date.now() - 3 * 86400000,
    rssi: RSSI[k % 10], ip: `192.168.8.${101 + k}`, fw: LATEST,
    leds: BIG.includes(slot) ? 988 : LEDS[k % LEDS.length], direction: 'up', ...(NO_LIGHTS ? {} : { lights: usualLights(BIG.includes(slot) ? 988 : LEDS[k % LEDS.length]) }), own: {}, stream: false, dmx: { desk: 'off', mode: 'standard', universe: 1, address: deskDefault(slot), auto: true, state: 'off', on: false }, upSince: Date.now() - (38 + k * 3) * 60000, restarts: 0,
    ota: `/api/ota?id=${makeId(k)}`, group: 'main', ...(FROM ? { from: null } : {}),
  };
}

let sys, timers = [], beatTimer = null, beatCount = 0;
let showSince = 0, showTimer = null;   // when the simulated light show started; the timer that pushes a change to the phones
const received = [];                   // the commands phones sent, newest last: /mock/log
function later(ms, fn) { const t = setTimeout(fn, ms); timers.push(t); return t; }

function boot({ fresh = !!arg('fresh', false), setup = !!arg('setup', false), pending = Number(arg('pending', 0)) } = {}) {
  timers.forEach(clearTimeout); timers = [];
  const first = fresh || setup;
  sys = {
    api: 2, ownPower: true, mode: setup ? 'setup' : 'run', mock: true, latestFw: LATEST,
    groups: { main: newGroup('Sticks') },
    sticks: [], pending: [], full: [], limit: LIMIT,
    network: { ssid: setup ? '' : ROUTER, channel: 6, address: 'http://sticks.local', saved: setup ? [] : [ROUTER, 'Home 2.4'], ...awayKeys(setup ? [] : [ROUTER]) },
    self: makeId(0),
    games: String(arg('games', '') === true ? '' : arg('games', '')),   // --games http://localhost:8177/ : where a Sticks! Games program is
  };
  if (setup) {
    // one stick, fresh from the box, serving its own access point
    sys.sticks = [Object.assign(makeStick(0, 1), { online: true, lastSeen: Date.now() })];
    sys.network.ap = 'Setup new stick C1F4';
    sys.spare = Array.from({ length: COUNT - 1 }, (_, i) => i + 1);
  } else if (first) {
    sys.sticks = [Object.assign(makeStick(0, 1), { online: true, lastSeen: Date.now() })];
    sys.pending = Array.from({ length: COUNT - 1 }, (_, i) => ({ id: makeId(i + 1), rssi: RSSI[(i + 1) % 10] }));
  } else {
    sys.sticks = Array.from({ length: Math.min(COUNT, LIMIT) }, (_, k) => makeStick(k, k + 1));
    for (let k = LIMIT; k < COUNT; k++) later(2500 + (k - LIMIT) * 900, () => { sys.full.push({ id: makeId(k), name: `Stick ${k + 1}`, slot: k + 1 }); sendRoster(); });
    sys.sticks.forEach((st, k) => {
      if (MISSING.includes(st.slot)) return;
      later(SLOW.includes(st.slot) ? 7000 : 400 + k * 260, () => comeOnline(st));
    });
    for (let i = 0; i < pending; i++) sys.pending.push({ id: makeId(COUNT + i), rssi: -60 - i * 4 });
    if (GROUP2.length) {
      sys.groups.gr0up2 = newGroup('Group 2', { effect: 'candle', brightness: 0.6, speed: 0.5 });
      for (const st of sys.sticks) if (GROUP2.includes(st.slot)) st.group = 'gr0up2';
    }
    if (GROUP3.length) {
      sys.groups.gr0up3 = newGroup('Group 3', { effect: 'breathe', brightness: 0.5, speed: 0.6 });
      for (const st of sys.sticks) if (GROUP3.includes(st.slot)) st.group = 'gr0up3';
    }
    ['main', 'gr0up2', 'gr0up3'].forEach((g, k) => { if (GROUP_NAMES[k] && sys.groups[g]) sys.groups[g].name = GROUP_NAMES[k]; });
    const LOOKS = ['candle', 'breathe', 'sparkle', 'wave', 'plasma', 'comet', 'confetti', 'chase', 'pulse'];
    GROUPS_SPEC.forEach((g, k) => {
      const id = k === 0 ? 'main' : `g${String(k).padStart(5, '0')}`;
      if (k === 0) sys.groups.main.name = g.name;
      else sys.groups[id] = newGroup(g.name, { effect: LOOKS[k % LOOKS.length], brightness: 0.6 });
      for (const st of sys.sticks) if (g.slots.includes(st.slot)) st.group = id;
    });
  }
  setBeat();
  for (const c of clients) send(c.sock, { t: 'hello', system: view(c) });
}

function newGroup(name, look = {}) {
  return { name, rev: 0, test: false, scene: { rev: 1, on: true, effect: 'rainbow', color: 'auto', brightness: 0.85, speed: 1, sync: true, audio: false, audioSource: null, ...look } };
}
// which stick a phone talks to (?s= on /ws), and so which group it controls
const meOf = (client) => (client && byId(client.stick)) || byId(sys.self) || sys.sticks[0];
const gidOf = (client) => { const me = meOf(client); return me && sys.groups[me.group] ? me.group : 'main'; };
const groupOf = (client) => sys.groups[gidOf(client)];
const members = (gid) => sys.sticks.filter((s) => s.group === gid);
// the roster as a stick reports it: its own group first, in the order of its line, then the others
function roster(client) {
  const gid = gidOf(client);
  return [...members(gid), ...sys.sticks.filter((s) => s.group !== gid).sort((a, b) => (a.group < b.group ? -1 : a.group > b.group ? 1 : a.slot - b.slot))];
}
function groupsList(client) {
  const gid = gidOf(client);
  const ids = [gid, ...Object.keys(sys.groups).filter((g) => g !== gid && members(g).length)];
  return ids.map((id) => ({ id, name: sys.groups[id].name, sticks: members(id).length, online: members(id).filter((s) => s.online).length }));
}
function leaderOf(gid) {
  const on = members(gid).filter((s) => s.online).sort((a, b) => a.slot - b.slot);
  return on[0] ? on[0].id : null;
}
const groupView = (client) => ({ id: gidOf(client), name: groupOf(client).name, leader: leaderOf(gidOf(client)) });
function sendGroup(gid, obj) { for (const c of clients) if (gidOf(c) === gid) send(c.sock, obj); }
function sendRoster(tag = {}) { for (const c of clients) send(c.sock, { t: 'sticks', sticks: roster(c), full: sys.full, group: groupView(c), groups: groupsList(c), ...tag }); }

// The firmware's "stream" block, for the stick that answers: on while that stick shows frames.
function streamInfo(client) {
  const me = meOf(client);
  const on = !!(me && me.stream);
  const frames = on ? Math.floor((Date.now() - showSince) / 33) : 0;
  return { on, frames, dropped: 0, bad: 0, seq: frames & 65535, ago: on ? 12 : 0 };
}
// Parade songs baked into the firmware (firmware/parade): two fake ones. Clock: ms since start.
const PARADE_SONGS = [{ id: 'test-a', title: 'Test A', durationMs: 60000 }, { id: 'test-b', title: 'Test B', durationMs: 30000 }];
// --songs 5 adds made-up songs Test C, Test D ... up to that many, to try a longer queue
for (let n = 2; n < Math.min(26, Number(arg('songs', 2)) || 2); n++) { const L = String.fromCharCode(65 + n); PARADE_SONGS.push({ id: `test-${L.toLowerCase()}`, title: `Test ${L}`, durationMs: 20000 + n * 5000 }); }
const paradeT0 = Date.now();
const parade = { song: null, anchor: 0, playing: false, epoch: 0 };
const paradeClock = () => (Date.now() - paradeT0) >>> 0;
function paradeView() {
  const s = PARADE_SONGS.find((x) => x.id === parade.song);
  const playing = !!(parade.playing && s && ((paradeClock() - parade.anchor) | 0) <= s.durationMs);
  return { songs: PARADE_SONGS, song: parade.song, playing, anchor: parade.anchor, clock: paradeClock(), epoch: parade.epoch, ...(NO_HITS ? {} : { hits: PARADE_HITS }) };
}
// Hit pads (firmware: show.hits; message {t:"hit", fx, on}). --no-hits leaves `hits` out, as older firmware.
// A hold ends by itself 600 ms after its last on:true. Every hit is logged with its time: GET /mock/hits (?clear=1 empties it).
const NO_HITS = !!arg('no-hits', false);
// Eight by default, in the order the firmware wants them shown (two wide, filled row by row);
// --hits 4 offers the four of firmware 0.9.14-parade-2.
const HITS_8 = [['charge', 'Charge', true], ['fire', 'Fireworks', false], ['storm', 'Storm', true], ['comet', 'Comet', false],
  ['black', 'Blackout', true], ['sides', 'Sides', true], ['blind', 'Blinders', true], ['kick', 'Kick', false]].map(([id, title, hold]) => ({ id, title, hold }));
const HITS_4 = [{ id: 'comet', title: 'Comet', hold: false }, { id: 'blind', title: 'Blinders', hold: true }, { id: 'fire', title: 'Fireworks', hold: false }, { id: 'wave', title: 'Wave', hold: false }];
const extraPads = ['run','wave','burst','pop'].map((id,i)=>({id,title:['Run','Wave','Burst','Pop'][i],hold:false,cue:true}));
const padCount = Number(arg('hits',8));
const PARADE_HITS = padCount===4 ? HITS_4 : padCount===12 ? [...HITS_8,...extraPads] : HITS_8;
const hitLog = [];
const holds = new Map();   // fx -> timer
function hit(m) {
  const h = PARADE_HITS.find((x) => x.id === m.fx);
  if (NO_HITS || !h) return false;
  const entry = { at: Date.now(), fx: m.fx };
  if (h.hold) {
    entry.on = m.on === true;
    clearTimeout(holds.get(m.fx));
    if (entry.on) holds.set(m.fx, setTimeout(() => { holds.delete(m.fx); hitLog.push({ at: Date.now(), fx: m.fx, on: false, expired: true }); }, 600));
    else holds.delete(m.fx);
  }
  hitLog.push(entry);
  if (hitLog.length > 2000) hitLog.shift();
  return true;
}
const view = (client) => {
  const g = groupOf(client);
  return { ...sys, groups: groupsList(client), group: groupView(client), scene: g.scene, test: g.test, sticks: roster(client),
    self: (meOf(client) || {}).id, stream: streamInfo(client), show: paradeView(), spare: undefined };
};

// A simulated show from Sticks! Composer: the chosen sticks (all online ones when none is chosen)
// show frames. Like the firmware, this sends the list of sticks to every phone, at most 4 times a second.
function show(slots) {
  const was = sys.sticks.some((s) => s.stream);
  for (const s of sys.sticks) s.stream = !!(slots && s.online && (slots === 'all' || slots.includes(s.slot)));
  const now = sys.sticks.some((s) => s.stream);
  if (now && !was) showSince = Date.now();
  if (!now && !was) return;
  if (showTimer) return;
  showTimer = setTimeout(() => { showTimer = null; sendRoster(); }, 250);
}
const byId = (id) => sys.sticks.find((s) => s.id === id);

function comeOnline(st, restarted) {
  st.online = true; st.lastSeen = Date.now(); st.own = {};
  if (restarted) { st.restarts += 1; st.upSince = Date.now(); }
  broadcast({ t: 'stick', id: st.id, patch: { online: true, lastSeen: st.lastSeen, own: {}, restarts: st.restarts, upSince: st.upSince, fw: st.fw }, why: restarted ? 'restarted' : 'joined' });
  fixAudioSource();
}
function goOffline(st, why) {
  if (!st.online) return;
  st.online = false; st.lastSeen = Date.now(); st.stream = false;
  broadcast({ t: 'stick', id: st.id, patch: { online: false, lastSeen: st.lastSeen, stream: false }, why });
  fixAudioSource();
}
function fixAudioSource() {
  for (const [gid, g] of Object.entries(sys.groups)) {
    const src = byId(g.scene.audioSource);
    if (src && src.online && src.group === gid) continue;
    const next = members(gid).find((s) => s.online);
    const id = next ? next.id : null;
    if (id !== g.scene.audioSource) { g.scene.audioSource = id; g.scene.rev++; sendGroup(gid, { t: 'scene', scene: g.scene }); }
  }
}
// every group that listens hears the same simulated music
function setBeat() {
  clearInterval(beatTimer); beatTimer = null;
  const listening = () => Object.keys(sys.groups).filter((gid) => sys.groups[gid].scene.audio && members(gid).some(s => s.online && s.own.on !== false && (sys.groups[gid].scene.on || s.own.on === true)));
  if (listening().length) beatTimer = setInterval(() => { beatCount++; const b = { t: 'beat', level: 0.7 + Math.random() * 0.3, n: beatCount }; for (const gid of listening()) sendGroup(gid, b); }, 500);   // 120 BPM
}
function nextSlot() { let n = 1; while (sys.sticks.some((s) => s.slot === n)) n++; return n; }
function adopt(id) {
  const i = sys.pending.findIndex((p) => p.id === id);
  if (i < 0) return;
  const [p] = sys.pending.splice(i, 1);
  const k = parseInt(id.slice(7, 10), 16) - 0xc1;
  const st = makeStick(k, nextSlot());
  st.id = id; st.rssi = p.rssi; st.upSince = Date.now(); st.lastSeen = null; st.ota = `/api/ota?id=${id}`;
  sys.sticks.push(st);
  broadcast({ t: 'pending', pending: sys.pending });
  sendRoster();
  later(1800 + Math.random() * 1200, () => comeOnline(st));
}

// ---------- commands (the same messages the firmware will accept) ----------

const SCENE_KEYS = ['effect', 'color', 'brightness', 'speed'];
const EFFECT_IDS = Object.keys(EFFECT_BY_ID);
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

function clean(set) {
  const out = {};
  if (typeof set.effect === 'string' && EFFECT_IDS.includes(set.effect)) out.effect = set.effect;
  if (typeof set.color === 'string' && /^(auto|white|[a-z]{2,12}|#[0-9a-f]{6})$/i.test(set.color)) out.color = set.color;
  if (Number.isFinite(set.brightness)) out.brightness = clamp(set.brightness, 0.05, 1);
  if (Number.isFinite(set.speed)) out.speed = clamp(set.speed, 0, 2.5);
  return out;
}

function command(m, by, client) {
  const tag = { by, seq: m.seq };
  const st = m.id ? byId(m.id) : null;
  const gid = gidOf(client), G = sys.groups[gid], scene = G.scene, mine = members(gid);
  // a command may name its group; one meant for another group reached the wrong stick
  if (typeof m.group === 'string' && m.group !== gid) return false;
  switch (m.t) {
    case 'set': {
      const set = clean(m.set || {});
      if (m.target === 'all') {
        Object.assign(scene, set); scene.on = true; scene.rev++;
        for (const s of mine) { for (const k of Object.keys(set)) delete s.own[k]; if (s.own.on === true) delete s.own.on; }
        sendGroup(gid, { t: 'scene', scene, clear: Object.keys(set), ...tag });
      } else if (Array.isArray(m.target)) {
        const on = typeof m.set?.on === 'boolean' ? m.set.on : null;
        for (const id of m.target) {
          const s = byId(id);
          if (!s || s.group !== gid) continue;
          for (const [k, v] of Object.entries(set)) { if (k !== 'effect' && v === sys.groups[s.group].scene[k]) delete s.own[k]; else s.own[k] = v; }
          // "on" switches this stick alone off or on; changing how it looks switches it on
          if (on === false) s.own.on = false; else if (on === true || Object.keys(set).length) { if (scene.on) delete s.own.on; else s.own.on = true; }
          broadcast({ t: 'stick', id, patch: { own: s.own }, ...tag });
        }
      }
      setBeat();
      break;
    }
    case 'global': {
      const g = m.set || {};
      for (const k of ['sync', 'audio', 'on']) if (typeof g[k] === 'boolean') scene[k] = g[k];
      if (typeof g.audioSource === 'string' && byId(g.audioSource)) scene.audioSource = g.audioSource;
      if (scene.audio && !scene.audioSource) fixAudioSource();
      scene.rev++; setBeat();
      sendGroup(gid, { t: 'scene', scene, ...tag });
      // all on: sticks switched off on their own come back on too
      if (typeof g.on === 'boolean') { for (const s of mine) if (g.on || s.own.on === true) delete s.own.on; sendRoster(tag); }
      break;
    }
    case 'recall': {
      if (!m.set || !m.own || typeof m.set.on !== 'boolean') return false;
      Object.assign(scene, clean(m.set));
      for (const key of ['sync','audio','on']) if (typeof m.set[key] === 'boolean') scene[key] = m.set[key];
      if ('audioSource' in m.set) scene.audioSource = mine.some(st=>st.id === m.set.audioSource) ? m.set.audioSource : '';
      if (scene.audio && !scene.audioSource) fixAudioSource();
      for (const st of mine) {
        const own = m.own[st.id] || {};
        st.own = clean(own);
        if (typeof own.on === 'boolean') st.own.on = own.on;
      }
      scene.rev++;
      sendGroup(gid,{t:'scene',scene,...tag});
      sendRoster(tag);
      setBeat();
      break;
    }
    case 'sync-check': break;
    case 'wifi': {
      // every stick saves the network; with `use` they all move to it
      const name = String(m.ssid || '').slice(0, 32);
      if (!name) break;
      sys.network.saved = [name, ...sys.network.saved.filter((n) => n !== name)].slice(0, 6);
      if (m.use) sys.network.ssid = name;
      broadcast({ t: 'network', network: sys.network });
      break;
    }
    case 'setnet': {
      // the set's own network for when there is no router (AIL-236), saved on every stick
      if (m.off) { delete sys.network.own; sys.network.hosting = false; delete sys.network.guests; }
      else if (m.ssid && m.pass) { if (String(m.ssid).startsWith('Sticks! ') && String(m.pass).length >= 8) sys.network.own = { ssid: m.ssid, pass: m.pass }; }
      else if (!sys.network.own) sys.network.own = { ...AWAY };
      broadcast({ t: 'network', network: sys.network });
      break;
    }
    case 'wifi-forget': {
      sys.network.saved = sys.network.saved.filter((n) => n !== m.ssid);
      if (sys.network.ssid === m.ssid) sys.network.ssid = sys.network.saved[0] || '';
      broadcast({ t: 'network', network: sys.network });
      break;
    }
    case 'awayready': {
      // "Get this phone ready": the away Wi-Fi is on for two minutes, counted down by the stick
      clearInterval(readyTimer);
      sys.network.readyLeft = 120;
      broadcast({ t: 'network', network: sys.network });
      readyTimer = setInterval(() => {
        sys.network.readyLeft = Math.max(0, sys.network.readyLeft - 10);
        if (!sys.network.readyLeft) clearInterval(readyTimer);
        broadcast({ t: 'network', network: sys.network });
      }, 10000);
      break;
    }
    case 'match': for (const s of mine) s.own = {}; sendRoster(tag); break;
    case 'useGroup': if (st) { st.own = {}; broadcast({ t: 'stick', id: st.id, patch: { own: {} }, ...tag }); } break;
    case 'count': break;   // a real stick lights its first n LEDs; nothing to simulate
    case 'identify': if (st && st.online) broadcast({ t: 'event', kind: 'identify', id: st.id }); break;
    case 'fire': if (st && st.online) broadcast({ t: 'event', kind: 'fire', id: st.id }); break;
    case 'sweep': sendGroup(gid, { t: 'event', kind: 'sweep' }); break;
    case 'cue': if (['run', 'wave', 'burst', 'pop'].includes(m.kind)) sendGroup(gid, { t: 'event', kind: 'cue', cue: m.kind }); break;
    case 'show': {
      if (m.stop) { parade.playing = false; parade.epoch++; broadcast({ t: 'show', show: paradeView() }); break; }
      if (!PARADE_SONGS.some((x) => x.id === m.song) || !(m.pos >= 0)) return false;
      const anchor = (paradeClock() - Math.round(m.pos) + Math.round(Number(m.lead) || 0)) >>> 0;
      const same = parade.playing && parade.song === m.song && Math.abs((anchor - parade.anchor) | 0) < 15;
      Object.assign(parade, { song: m.song, anchor: same ? parade.anchor : anchor, playing: true, epoch: parade.epoch + 1 });
      broadcast({ t: 'show', show: paradeView() });
      break;
    }
    case 'hit': return hit(m);
    case 'level': G.level = m.on ? { lines: (Array.isArray(m.lines) ? m.lines : []).slice(0, 4).map(Number), pick: String(m.pick || '') } : null; break;
    case 'test': G.test = !!m.on; sendGroup(gid, { t: 'test', on: G.test }); break;
    case 'rename': if (st) { st.name = String(m.name || '').trim().slice(0, 20) || `Stick ${st.slot}`; broadcast({ t: 'stick', id: st.id, patch: { name: st.name }, ...tag }); } break;
    case 'slot': {
      const n = Math.round(m.slot);
      if (!st || !(n >= 1 && n <= 99)) break;
      const other = sys.sticks.find((s) => s.slot === n && s !== st);
      const wasDefault = (s) => s.name === `Stick ${s.slot}`;
      const d1 = wasDefault(st), d2 = other && wasDefault(other);
      if (other) { other.slot = st.slot; if (d2) other.name = `Stick ${other.slot}`; }
      st.slot = n; if (d1) st.name = `Stick ${n}`;
      sendRoster(tag);
      break;
    }
    case 'order': {
      // the line of this group; the other groups keep theirs
      const list = (m.order || []).map(byId).filter((s) => s && s.group === gid);
      if (list.length === mine.length && new Set(list).size === list.length) { sys.sticks = [...list, ...sys.sticks.filter((s) => s.group !== gid)]; sendRoster(tag); }
      break;
    }
    case 'renumber': {
      // 1, 2, 3 along this group's line, passing over numbers sticks in other groups have
      const taken = new Set(sys.sticks.filter((s) => s.group !== gid).map((s) => s.slot));
      let n = 0;
      for (const s of mine) { do n++; while (taken.has(n)); const d = s.name === `Stick ${s.slot}`; s.slot = n; if (d) s.name = `Stick ${s.slot}`; }
      sendRoster(tag);
      break;
    }
    case 'group': {
      // put one stick in another group: an existing one (to) or a new one (name only)
      const name = String(m.name || '').trim().slice(0, 20);
      let to = typeof m.to === 'string' ? m.to : '';
      if (!st) return false;
      const made = !to;
      if (!to) { if (!name) return false; do to = crypto.randomBytes(3).toString('hex'); while (sys.groups[to] || to === 'main'); sys.groups[to] = newGroup(name, { ...sys.groups[st.group].scene }); }
      if (!/^[a-z0-9]{1,8}$/.test(to)) return false;
      if (!sys.groups[to]) { if (!name) return false; sys.groups[to] = newGroup(name); }
      if (to === st.group) {
        // "moved" to the group it is in: it stays, and is no longer on loan from another group
        if (FROM && st.from) { st.from = null; sendRoster(tag); }
        break;
      }
      const lonely = !members(to).length;
      // alone in a group it keeps its look; joining sticks that run, it takes theirs
      if (lonely) Object.assign(sys.groups[to].scene, { ...sys.groups[st.group].scene, rev: 1 });
      if (lonely && name && !made) sys.groups[to].name = name;
      // The stick remembers the group it was lent from, so any phone can send it back. A stick
      // that founds a new group, or goes back, is not on loan.
      if (FROM) {
        if (made || m.stay === true || (st.from && st.from.id === to)) st.from = null;
        else if (!st.from) st.from = { id: st.group, name: sys.groups[st.group].name };
      }
      st.group = to;
      sys.sticks = [...sys.sticks.filter((s) => s !== st), st];   // it stands at the end of its new line
      fixAudioSource();
      sendRoster(tag);
      for (const c of clients) if (c.stick === st.id || (!c.stick && st.id === sys.self)) send(c.sock, { t: 'hello', system: view(c) });
      break;
    }
    case 'group-name': {
      const name = String(m.name || '').trim().slice(0, 20);
      if (!name) return false;
      G.name = name; G.rev++;
      sendRoster(tag);
      break;
    }
    case 'hardware': {
      if (!st) break;
      if (Number.isFinite(m.leds)) st.leds = clamp(Math.round(m.leds), 1, 1200);
      if (m.direction === 'up' || m.direction === 'down') st.direction = m.direction;
      if (st.lights && 'lights' in m) {
        const l = m.lights;
        if (l === null) st.lights = usualLights(st.leds);
        else if (l && Number.isInteger(l.first) && Number.isInteger(l.length) && Math.abs(l.first) <= 5000 && l.length >= 100 && l.length <= 5000) st.lights = { first: l.first, length: l.length, set: true };
        else return false;
      } else if (st.lights && !st.lights.set) st.lights = usualLights(st.leds);
      broadcast({ t: 'stick', id: st.id, patch: { leds: st.leds, direction: st.direction, ...(st.lights ? { lights: st.lights } : {}) }, ...tag });
      break;
    }
    case 'dmx': {
      // a lighting desk: desk off/auto/desk, mode standard/extended, universe 1-63999, address (0 = the default for its number)
      if (!st) break;
      const { desk, mode, universe: u, address: a } = m;
      const max = (mode || st.dmx.mode) === 'extended' ? 500 : 502;
      if ((desk !== undefined && !['off', 'auto', 'desk'].includes(desk)) || (mode !== undefined && !['standard', 'extended'].includes(mode)) ||
          (u !== undefined && !(Number.isInteger(u) && u >= 1 && u <= 63999)) || (a !== undefined && !(Number.isInteger(a) && a >= 0 && a <= max))) return false;
      if (desk !== undefined) { st.dmx.desk = desk; deskUpdate(st, deskHeard); }
      if (mode !== undefined) st.dmx.mode = mode;
      if (u !== undefined) st.dmx.universe = u;
      if (a !== undefined) { st.dmx.auto = a === 0; st.dmx.address = a || deskDefault(st.slot); }
      broadcast({ t: 'stick', id: st.id, patch: { dmx: { ...st.dmx } }, ...tag });
      break;
    }
    case 'restart': {
      const list = m.id === 'all' ? mine.filter((s) => s.online) : st && st.online ? [st] : [];
      list.forEach((s, k) => later(k * 120, () => { goOffline(s, 'restarting'); later(2600, () => comeOnline(s, true)); }));
      break;
    }
    case 'reset': {
      if (!st) break;
      if (m.level === 'wifi') {
        // the stick forgets the network and shows up again as a new stick nearby
        sys.sticks = sys.sticks.filter((s) => s !== st);
        sendRoster(tag);
        later(2500, () => { sys.pending.push({ id: st.id, rssi: st.rssi }); broadcast({ t: 'pending', pending: sys.pending }); });
        fixAudioSource();
      } else {
        st.name = `Stick ${st.slot}`; st.own = {};
        broadcast({ t: 'stick', id: st.id, patch: { name: st.name, own: {} }, ...tag });
      }
      break;
    }
    case 'forget': if (st && !st.online) { sys.sticks = sys.sticks.filter((s) => s !== st); sendRoster(tag); } break;
    case 'adopt': {
      const ids = m.ids === 'all' ? sys.pending.map((p) => p.id) : (m.ids || []);
      ids.forEach((id, k) => later(k * 350, () => adopt(id)));
      break;
    }
    default: return false;
  }
  return true;
}

// ---------- WebSocket (RFC 6455, text frames only) ----------

const clients = new Set();
function frame(text) {
  const data = Buffer.from(text);
  const head = data.length < 126 ? Buffer.from([0x81, data.length])
    : data.length < 65536 ? Buffer.from([0x81, 126, data.length >> 8, data.length & 255])
      : (() => { const b = Buffer.alloc(10); b[0] = 0x81; b[1] = 127; b.writeBigUInt64BE(BigInt(data.length), 2); return b; })();
  return Buffer.concat([head, data]);
}
// Sticks have no clock that knows the date, so they report ages in seconds: `uptime` and `seenAgo`.
// The simulation keeps real timestamps and converts them on the way out.
function wire(v) {
  if (Array.isArray(v)) return v.map(wire);
  if (!v || typeof v !== 'object') return v;
  const out = {};
  for (const [k, x] of Object.entries(v)) {
    if (k === 'lastSeen') out.seenAgo = x == null ? null : Math.max(0, Math.round((Date.now() - x) / 1000));
    else if (k === 'upSince') out.uptime = Math.max(0, Math.round((Date.now() - x) / 1000));
    else out[k] = wire(x);
  }
  return out;
}
function send(sock, obj) { if (!sock.destroyed) sock.write(frame(JSON.stringify(wire(obj)))); }
function broadcast(obj) { for (const c of clients) send(c.sock, obj); }

// Games on the sticks with no computer: the firmware's own room (firmware/src/gamehost.h), built as
// a program by firmware/test/games and started with --gamesim <path>. Each phone is a number to it.
let sim = null, simFd = 0;
const simClients = new Map();
function gameSim(client, m) {
  const path = arg('gamesim', '');
  if (!path || path === true || !m || typeof m !== 'object') return;
  if (!sim) {
    // --gamesticks 4 gives the games four sticks in one group; without it they get the sticks that
    // are on here, each in its group, so a game is played in the group of the phone that starts it
    const on = sys.sticks.filter((st) => st.online);
    const fixed = arg('gamesticks', '');
    sim = spawn(path, fixed ? [String(fixed)] : [String(on.length), '99', '', on.map((st) => st.group).join(',')], { stdio: ['pipe', 'pipe', 'inherit'] });
    let buf = '';
    sim.stdout.on('data', (d) => {
      buf += d;
      for (let nl; (nl = buf.indexOf('\n')) >= 0; buf = buf.slice(nl + 1)) {
        const l = buf.slice(0, nl), a = l.indexOf(' ', 2);
        if (l[0] !== 'P' || a < 0) continue;
        const c = simClients.get(Number(l.slice(2, a)));
        if (c && !c.sock.destroyed) c.sock.write(frame(`{"t":"game","m":${l.slice(a + 1)}}`));
      }
    });
    sim.on('exit', () => { sim = null; });
  }
  if (!client.gameFd) { client.gameFd = ++simFd; simClients.set(client.gameFd, client); }
  sim.stdin.write(`${client.gameFd} ${JSON.stringify(m)}\n`);
}

function upgrade(req, sock) {
  const key = req.headers['sec-websocket-key'];
  if (!key) { sock.destroy(); return; }
  const accept = crypto.createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
  sock.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
  const q = new URL(req.url, 'http://x').searchParams;
  const by = q.get('c') || '';
  const client = { sock, by, stick: q.get('s') || '' };
  clients.add(client);
  let buf = Buffer.alloc(0);
  sock.on('data', (chunk) => {
    buf = Buffer.concat([buf, chunk]);
    for (;;) {
      if (buf.length < 2) return;
      const op = buf[0] & 15, masked = buf[1] & 128;
      let len = buf[1] & 127, off = 2;
      if (len === 126) { if (buf.length < 4) return; len = buf.readUInt16BE(2); off = 4; } else if (len === 127) { if (buf.length < 10) return; len = Number(buf.readBigUInt64BE(2)); off = 10; }
      const need = off + (masked ? 4 : 0) + len;
      if (buf.length < need) return;
      let payload = buf.subarray(off + (masked ? 4 : 0), need);
      if (masked) { const mask = buf.subarray(off, off + 4); payload = Buffer.from(payload.map((b, i) => b ^ mask[i & 3])); }
      buf = buf.subarray(need);
      if (op === 8) { sock.end(); return; }
      if (op === 9) { sock.write(Buffer.concat([Buffer.from([0x8a, payload.length]), payload])); continue; }
      if (op !== 1) continue;
      let m; try { m = JSON.parse(payload.toString()); } catch (e) { continue; }
      if (m.t === 'pong') continue;
      if (m.t === 'game') { gameSim(client, m.m); continue; }
      if (m.t === 'hello') { if (m.c) client.by = m.c; send(sock, { t: 'hello', system: view(client) }); continue; }
      received.push({ n: received.length + 1, from: client.by, ...m });
      if (received.length > 500) received.shift();
      const ok = command(m, client.by, client);
      if (m.seq != null) send(sock, { t: ok ? 'ack' : 'nack', seq: m.seq });
    }
  });
  const drop = () => clients.delete(client);
  sock.on('close', drop); sock.on('error', drop);
}
setInterval(() => broadcast({ t: 'ping', now: Date.now() }), 5000);

// signal strength drifts a little, as it does
setInterval(() => {
  if (sys.mode !== 'run') return;
  const on = sys.sticks.filter((s) => s.online);
  const st = on[Math.floor(Math.random() * on.length)];
  if (!st) return;
  st.rssi = clamp(st.rssi + Math.round(Math.random() * 4 - 2), -88, -40);
  broadcast({ t: 'stick', id: st.id, patch: { rssi: st.rssi } });
}, 4000);

// ---------- HTTP ----------

const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.webmanifest': 'application/manifest+json', '.jpg': 'image/jpeg', '.png': 'image/png', '.webp': 'image/webp', '.svg': 'image/svg+xml' };
const json = (res, code, obj) => { res.writeHead(code, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); res.end(JSON.stringify(wire(obj))); };
const body = (req, limit = 1 << 20) => new Promise((resolve, reject) => {
  const parts = []; let n = 0;
  req.on('data', (c) => { n += c.length; if (n > limit) { reject(new Error('too large')); req.destroy(); } else parts.push(c); });
  req.on('end', () => resolve(Buffer.concat(parts))); req.on('error', reject);
});

const NETWORKS = [
  { ssid: ROUTER, rssi: -41, lock: true }, { ssid: 'Home 2.4', rssi: -58, lock: true },
  { ssid: 'Cafe Guest', rssi: -74, lock: false }, { ssid: 'NETGEAR-5G', rssi: -80, lock: true },
];

const MOCK_PAGE = `<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Simulated sticks</title>
<style>body{font:16px/1.5 system-ui;margin:24px;max-width:560px}a{display:block;padding:6px 0}h1{font-size:20px}p{color:#555}</style>
<h1>Simulated sticks</h1><p>These links change what the simulated sticks do. They are not part of the app. Open the app at <a style="display:inline" href="/">/</a>.</p>
<a href="/mock/boot">Power everything on again (one slow, one missing)</a>
<a href="/mock/boot?all=1">Power everything on, all answer</a>
<a href="/mock/fresh">Start over: one stick on the Wi-Fi, nine new sticks nearby</a>
<a href="/mock/setup">Start over: a new stick serving its own setup Wi-Fi</a>
<h1>The away Wi-Fi</h1>
<a href="/mock/own?on=1">The sticks have made their away Wi-Fi</a>
<a href="/mock/own?on=0">No away Wi-Fi yet</a>
<a href="/mock/away?on=1&amp;with=4,5&amp;host=4">Away: sticks 4 and 5 came along, stick 4 hosts</a>
<a href="/mock/away?on=0">Back home</a>
<a href="/mock/ready?left=95">Get this phone ready: 1:35 left</a>
<a href="/mock/lost">A set-up stick on its own (setup page)</a>
<a href="/mock/lost?own=0">The same, before the sticks made an away Wi-Fi</a>
<a href="/mock/drop?slot=3">Stick 3 stops responding</a>
<a href="/mock/back">A missing stick comes back</a>
<a href="/mock/pending?n=2">Two new sticks appear nearby</a>
<a href="/mock/hangup">Cut the connection to every phone (the app reconnects)</a>
<h1>A light show from Sticks! Composer</h1>
<p>While a show plays, a stick reports <code>stream: true</code> and the app pauses its controls.</p>
<a href="/mock/show?on=1">A show plays on every stick</a>
<a href="/mock/show?on=1&amp;slots=1,2,3,4">A show plays on sticks 1 to 4</a>
<a href="/mock/show?on=1&amp;slots=2,3">A show plays on sticks 2 and 3</a>
<a href="/mock/show?on=0">The show ends</a>
<h1>Commands received</h1>
<p>What the phones sent since the simulated sticks started.</p>
<a href="/mock/log">Show the list (JSON)</a>
<a href="/mock/log?clear=1">Clear the list</a>`;

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://x');
  const p = url.pathname;
  try {
    if (p === '/api/system') return json(res, 200, view({ stick: url.searchParams.get('s') || '' }));
    if (p === '/api/wifi/scan') return json(res, 200, { networks: NETWORKS });
    if (p === '/api/setnet' && req.method === 'POST') {
      // a new stick with no router: offers the set's own network, then hosts it (AIL-236)
      const m = JSON.parse((await body(req)).toString() || '{}');
      if (sys.mode !== 'setup') return json(res, 200, { ok: false, error: 'notInSetup' });
      const own = sys.network.own || { ...AWAY };
      if (!m.start) return json(res, 200, { ok: true, ...own });
      if (!String(m.ssid || '').startsWith('Sticks! ') || String(m.pass || '').length < 8) return json(res, 200, { ok: false, error: 'badRequest' });
      return setTimeout(() => {
        json(res, 200, { ok: true, ssid: m.ssid, address: 'http://sticks.local' });
        const spare = sys.spare || [];
        sys.mode = 'run'; sys.network = { ssid: m.ssid, channel: 6, address: 'http://sticks.local', saved: sys.network.saved || [], own: { ssid: m.ssid, pass: m.pass }, hosting: true, guests: 1, ...awayKeys(sys.network.saved || []), away: true, hostId: sys.self };
        sys.pending = spare.map((k) => ({ id: makeId(k), rssi: RSSI[k % 10] }));
        for (const c of clients) send(c.sock, { t: 'hello', system: view(c) });
      }, 1200);
    }
    if (p === '/api/wifi' && req.method === 'POST') {
      const m = JSON.parse((await body(req)).toString() || '{}');
      const net = NETWORKS.find((n) => n.ssid === m.ssid);
      if (!m.ssid) return json(res, 400, { ok: false, error: 'badRequest' });
      // the simulated router accepts any password of 8 or more characters
      if (net && net.lock && !(m.pass == null && sys.network.saved.includes(m.ssid)) && String(m.pass || '').length < 8) return setTimeout(() => json(res, 200, { ok: false, error: 'wrongPassword' }), 1500);
      setTimeout(() => {
        json(res, 200, { ok: true, ssid: m.ssid, address: 'http://sticks.local' });
        const spare = sys.spare || [];
        const saved = [m.ssid, ...sys.network.saved.filter((n) => n !== m.ssid)];
        sys.mode = 'run'; sys.network = { ssid: m.ssid, channel: 6, address: 'http://sticks.local', saved, ...(sys.network.own ? { own: sys.network.own } : {}), ...awayKeys(saved) };
        sys.pending = spare.map((k) => ({ id: makeId(k), rssi: RSSI[k % 10] }));
        for (const c of clients) send(c.sock, { t: 'hello', system: view(c) });
      }, 1800);
      return;
    }
    if (p === '/api/update') {
      const st = byId(url.searchParams.get('s') || sys.self);
      if (!st?.online) return json(res,404,{ok:false});
      const info = () => ({fw:st.fw,channel:'stable',checked:true,state:st.installing?'downloading':'idle',
        pct:st.installing?50:0,sigCheck:true,songs:2,songsStored:true,latest:{version:OFFER,notes:['New effects and Live pads.']}});
      if (req.method !== 'POST') return json(res,200,info());
      const {action} = JSON.parse((await body(req)).toString());
      if (action === 'check') return json(res,200,{...info(),ok:true});
      if (action !== 'install' || st.installing || st.fw === OFFER) return json(res,200,{ok:false});
      st.installing = true;
      later(1500, () => {
        goOffline(st,'updating');
        later(1200, () => { st.fw = OFFER; st.installing = false; comeOnline(st,true); });
      });
      return json(res,200,{...info(),ok:true});
    }
    if (p === '/api/link') {
      // linking to an account: the colors are always white, yellow, green from the top (215, bottom first)
      const st = byId(url.searchParams.get('s') || sys.self);
      if (!st?.online) return json(res, 404, { ok: false });
      const l = links.get(st.id) || links.set(st.id, { linked: false, share: false, until: 0, misses: 0, locked: 0, tickets: 0 }).get(st.id), now = Date.now();
      const left = (t) => Math.max(0, Math.ceil((t - now) / 1000));
      if (req.method !== 'POST') return json(res, 200, { linked: l.linked, share: l.share, showing: l.until > now });
      const m = JSON.parse((await body(req)).toString() || '{}');
      if (m.action === 'show') {
        if (left(l.locked)) return json(res, 200, { ok: false, error: 'locked', seconds: left(l.locked) });
        l.until = now + 60000;
        return json(res, 200, { ok: true, seconds: 60 });
      }
      if (m.action === 'stop') { l.until = 0; return json(res, 200, { ok: true }); }
      if (m.action === 'linked') {
        const far = FAR && await fetch(`http://${FAR}/stick/${st.id}/api/far`).then((r) => r.json(), () => null);
        return json(res, 200, { ok: true, in: (far?.phones || []).map((p) => p.id) });
      }
      if (l.until <= now) return json(res, 200, { ok: false, error: 'noColors' });
      l.until = 0;
      if (m.code !== '215') { l.locked = ++l.misses < 3 ? 0 : now + (30 << (l.misses - 3)) * 1000; return json(res, 200, { ok: false, error: 'wrongColors', seconds: left(l.locked) || undefined }); }
      l.misses = 0;
      later(20000, () => { l.linked = l.share = true; });      // as if its owner had gone through sticks.party
      // --far <address>: whoever plays the sticks' side of control from afar lets the phone in (the
      // iPhone app's repository has one); without it the answer is that of firmware that has none
      let far = null;
      if (m.far && FAR) far = await fetch(`http://${FAR}/stick/${st.id}/let-in`, { method: 'POST', body: JSON.stringify(m.far) }).then((r) => r.json(), () => ({ error: 'failed' }));
      return json(res, 200, { ok: true, ticket: linkTicket(st, l), ...(far ? { far } : {}) });
    }
    if (p === '/api/ota' && req.method === 'POST') {
      const st = byId(url.searchParams.get('id'));
      if (!st) return json(res, 404, { ok: false, error: 'unknownStick' });
      const bin = await body(req, 8 << 20);
      const version = url.searchParams.get('v') || LATEST;
      json(res, 200, { ok: true, bytes: bin.length });
      later(300, () => { goOffline(st, 'updating'); later(2400, () => { st.fw = version; comeOnline(st, true); }); });
      return;
    }
    if (p === '/mock' || p === '/mock/') { res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' }); return res.end(MOCK_PAGE); }
    if (p === '/mock/hits') {
      if (url.searchParams.get('clear')) hitLog.length = 0;
      return json(res, 200, { now: Date.now(), hits: hitLog });
    }
    if (p === '/mock/log') {
      if (url.searchParams.get('clear')) { received.length = 0; res.writeHead(302, { Location: '/mock' }); return res.end(); }
      return json(res, 200, { received });
    }
    if (p === '/mock/show') {
      // /mock/show?on=1 or ?on=1&slots=1,2,3 starts a show; ?on=0 ends it. Answers with what the sticks report.
      const q = url.searchParams;
      const slots = q.get('slots') ? q.get('slots').split(',').map(Number).filter(Boolean) : 'all';
      show(q.get('on') === '0' ? null : slots);
      if (req.method === 'POST' || q.get('json')) return json(res, 200, { ok: true, streaming: sys.sticks.filter((s) => s.stream).map((s) => s.slot) });
      res.writeHead(302, { Location: '/mock' }); return res.end();
    }
    if (p.startsWith('/mock/')) {
      const q = url.searchParams;
      if (p === '/mock/boot') { boot({ fresh: false, setup: false, pending: 0 }); if (q.get('all')) sys.sticks.forEach((s, k) => { if (!s.online) later(400 + k * 260, () => { if (!s.online) comeOnline(s); }); }); }
      if (p === '/mock/fresh') boot({ fresh: true, setup: false });
      if (p === '/mock/setup') boot({ setup: true });
      // no router: the stick the phone talks to hosts the set's network (AIL-236)
      if (p === '/mock/hosting' && sys.network.own) { const on = q.get('on') !== '0'; sys.network.hosting = on; sys.network.guests = on ? Math.min(7, sys.sticks.filter((s) => s.online).length) : 0; sys.network.ssid = on ? sys.network.own.ssid : (sys.network.saved[0] || ''); broadcast({ t: 'network', network: sys.network }); }
      // the away Wi-Fi (AIL-376)
      if (p === '/mock/own') { if (q.get('on') === '0') delete sys.network.own; else sys.network.own = { ...AWAY }; broadcast({ t: 'network', network: sys.network }); }
      if (p === '/mock/ready') { sys.network.readyLeft = Number(q.get('left') || 0); broadcast({ t: 'network', network: sys.network }); }
      if (p === '/mock/away') {
        // ?on=1&with=4,5&host=4: sticks 4 and 5 came along, stick 4 hosts; the others stay at home
        const on = q.get('on') !== '0';
        if (!sys.network.own) sys.network.own = { ...AWAY };
        const along = String(q.get('with') || '1,2').split(',').map(Number);
        const host = sys.sticks.find((s) => s.slot === Number(q.get('host') || along[0]));
        Object.assign(sys.network, on
          ? { away: true, ssid: sys.network.own.ssid, hosting: !!host && host.id === sys.self, hostId: host && host.id === sys.self ? host.id : '', hostIp: host && host.id !== sys.self ? host.ip : '', guests: along.length - 1 }
          : { away: false, ssid: sys.network.saved[0] || '', hosting: false, hostId: '', hostIp: '', guests: 0 });
        for (const s of sys.sticks) {
          if (on && !along.includes(s.slot)) { if (s.online) { s.online = false; s.lastSeen = Date.now(); s.stream = false; } }
          else if (!s.online) { s.online = true; s.lastSeen = Date.now(); }
        }
        broadcast({ t: 'network', network: sys.network });
        sendRoster();
      }
      if (p === '/mock/lost') {
        // a stick that was set up, in setup mode because it finds neither Wi-Fi; ?own=0: no away Wi-Fi yet
        boot({ setup: true });
        sys.sticks[0].name = 'Stick 5'; sys.sticks[0].slot = 5;
        Object.assign(sys.network, { ap: 'Setup Stick 5', saved: [ROUTER, 'Home 2.4'], home: ROUTER });
        if (q.get('own') !== '0') sys.network.own = { ...AWAY };
        for (const c of clients) send(c.sock, { t: 'hello', system: view(c) });
      }
      if (p === '/mock/drop') { const s = sys.sticks.find((x) => x.slot === Number(q.get('slot') || 3)); if (s) goOffline(s, 'lost'); }
      if (p === '/mock/hangup') for (const c of [...clients]) c.sock.destroy();
      if (p === '/mock/back') { const s = sys.sticks.find((x) => !x.online); if (s) comeOnline(s, true); }
      if (p === '/mock/pending') { const n = Number(q.get('n') || 1); for (let i = 0; i < n; i++) sys.pending.push({ id: makeId(40 + sys.pending.length + sys.sticks.length), rssi: -58 - i * 5 }); broadcast({ t: 'pending', pending: sys.pending }); }
      res.writeHead(302, { Location: '/mock' }); return res.end();
    }
    // the app itself
    let file = path.normalize(path.join(WEB, pageFor(p) ? 'index.html' : decodeURIComponent(p)));
    if (!file.startsWith(WEB)) { res.writeHead(403); return res.end(); }
    fs.readFile(file, (err, data) => {
      if (err) { res.writeHead(404); return res.end('Not found'); }
      res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
      res.end(data);
    });
  } catch (e) { json(res, 500, { ok: false, error: String(e.message || e) }); }
});
server.on('upgrade', (req, sock) => { if (new URL(req.url, 'http://x').pathname === '/ws') upgrade(req, sock); else sock.destroy(); });

// --desk: listen for a lighting desk as the sticks do (Art-Net on UDP 6454, sACN on UDP 5568, and
// the sACN multicast group of every stick's universe). A stick whose universe arrives reports
// dmx.on until 3 s after the last sACN packet or 10 s after the last Art-Net one. Only the universe is read here; the firmware decodes the
// channels (firmware/src/dmxpacket.cpp, and firmware/test/dmx/listen.sh to watch them).
function deskUniverse(b, sacn) {
  if (!sacn && b.length >= 18 && b.toString('latin1', 0, 8) === 'Art-Net\0' && b.readUInt16LE(8) === 0x5000) return ((b[15] & 0x7f) << 8 | b[14]) + 1;
  if (sacn && b.length >= 126 && b.toString('latin1', 4, 13) === 'ASC-E1.17' && b.readUInt32BE(18) === 4 && !(b[112] & 0x80)) return (b[112] & 0x40) ? -b.readUInt16BE(113) : b.readUInt16BE(113);
  return 0;
}
// what a stick's desk state is now: Desk mode waits (dark), then is live or holds; Auto is live or idle
function deskUpdate(st, heard) {
  const d = st.dmx, h = heard && heard.get(d.universe);
  const live = !!(st.online && h && Date.now() - h.at <= h.hold);
  if (live) d.seen = true;
  if (d.desk === 'off') { d.seen = false; d.state = 'off'; d.on = false; }
  else if (d.desk === 'auto') { d.state = live ? 'live' : 'idle'; d.on = live; }
  else { d.state = live ? 'live' : d.seen ? 'holding' : 'waiting'; d.on = true; }
}
let deskHeard = null;
function listenForDesk() {
  const heard = new Map();   // universe -> when it last arrived
  deskHeard = heard;
  const take = (sacn) => (b) => {
    const u = deskUniverse(b, sacn);
    if (u > 0) heard.set(u, { at: Date.now(), hold: sacn ? 3000 : 10000 }); else if (u < 0) heard.delete(-u);   // a stream end counts as loss
  };
  for (const [port, sacn] of [[6454, false], [5568, true]]) {
    const sock = dgram.createSocket({ type: 'udp4', reuseAddr: true });
    sock.on('message', take(sacn));
    sock.on('error', (e) => console.log(`desk: cannot listen on UDP ${port}: ${e.message}`));
    sock.bind(port, () => {
      if (sacn) for (let u = 1; u <= 8; u++) try { sock.addMembership(`239.255.0.${u}`); } catch { /* no multicast here */ }
      console.log(`desk: listening on UDP ${port} (${sacn ? 'sACN' : 'Art-Net'})`);
    });
  }
  setInterval(() => {
    for (const st of sys.sticks) {
      const was = `${st.dmx.state}/${st.dmx.on}`;
      deskUpdate(st, heard);
      if (`${st.dmx.state}/${st.dmx.on}` !== was) broadcast({ t: 'stick', id: st.id, patch: { dmx: { ...st.dmx } } });
    }
  }, 250);
}

boot();
if (arg('desk', false)) listenForDesk();
server.listen(PORT, arg('lan', false) ? '0.0.0.0' : '127.0.0.1', () => console.log(`Simulated sticks on http://localhost:${PORT}/  (states: http://localhost:${PORT}/mock)`));
