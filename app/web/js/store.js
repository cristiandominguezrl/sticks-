// State of the sticks and the connection to them. The app talks to whichever stick served this
// page: one WebSocket at /ws for live state and commands, plain HTTP for Wi-Fi setup and firmware
// upload. The interface is described in docs/interface.md. This file also runs the on-screen preview:
// the sticks render their own pixels; the app draws the same effects from the same settings.
import { CUES, EFFECT_BY_ID, PALETTE, TAU, clamp, cueLength, cuePixel, hash } from './effects.js';

import {makeDeck} from './hits.js';
import { far, farTakes, farQuiet, NEEDS_HOME } from './far.js';
import { usual as usualLights } from './align-math.js';
const liveDeck = makeDeck(), held = new Set();
export const N = 180;               // pixels drawn per stick on screen (a real stick has more)
export const LEDS_PER_TURN = 7.25;  // the strip is wound round the pipe
export const SEG = 8;

export const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)');

export const S = {
  games: '',                        // a Sticks! Games program's address, while one is on (AIL-329)
  mode: 'run',                      // 'setup' while a new stick serves its own Wi-Fi
  sticks: [],                       // this group's sticks, in position order, left to right
  others: [],                       // sticks in other groups (docs/interface.md, "Groups")
  groupId: 'main',                  // the group this phone controls: the group of the stick it talks to
  groupName: '',
  groups: [],                       // every group: { id, name, sticks, online }
  pending: [],                      // new sticks nearby that have no Wi-Fi yet
  full: [],                         // sticks left out: the network has `limit` already (AIL-232)
  limit: 16,
  expected: 0,
  group: { effect: 'rainbow', color: 'auto', brightness: 0.85, speed: 1 },
  sync: true,
  audio: false,
  audioSource: null,
  allOff: false,                    // base scene off; individual sticks can still have own.on
  ownPower: false,                  // supports waking just one stick with its neighbours asleep
  clock: null,                      // controller's local time and Living Day schedule at hello
  target: new Set(),                // explicit IDs survive a disconnect. Only an empty set means all sticks.
  syncTest: false,                  // temporary check on the group clock
  search: { active: true, done: false, t0: performance.now() },
  net: { reachable: true, lost: false, ssid: '', address: 'http://sticks.local', channel: null, ap: '', saved: [], own: null, hosting: false, guests: 0, away: false, hostId: '', hostIp: '', home: '', readyLeft: 0 },
  ota: null,                        // { file, name, version, queue, current, pct, stage, done, failed }
  lineup: false,                    // order sheet open somewhere: sticks show their identification patterns
  self: null,                       // id of the stick this page came from
  ready: false,                     // first state has arrived
  api: 1,                           // interface version the stick reports (2: groups)
  show: { on: false, n: 0, of: 0 }, // a light show from the computer is playing: n of the of sticks show it
  // Live scores stored by the firmware. Song time = clock - anchor, where
  // clock is the shared clock when the state arrived (`at`, performance.now()) plus the time since
  live: { songs: [], song: null, playing: false, anchor: 0, clock: 0, at: 0, hits: null },
  farSong: false,                   // from afar: a song is playing on the sticks (the stick says no more than that)
};

function applyLive(o) {
  if (!o) return;
  // hits: the hit pads the firmware offers, [{id, title, hold}]; null on firmware without them
  const hits = Array.isArray(o.hits) ? o.hits.filter((h) => h && typeof h.id === 'string').map((h) => ({ id: h.id, title: String(h.title || h.id), hold: !!h.hold })) : null;
  Object.assign(S.live, { songs: o.songs || [], song: o.song || null, playing: !!o.playing, anchor: o.anchor >>> 0, clock: o.clock >>> 0, at: performance.now(), hits });
}
// Milliseconds into the active Live score, or null.
export function liveTime() {
  const p = S.live;
  if (!p.playing || !p.song) return null;
  return ((p.clock + Math.round(performance.now() - p.at) - p.anchor) | 0);
}
export function clearPerformance() {
  held.clear(); liveDeck.clear(); cues.length = 0;
}
export function sendShow(m) {
  if (m.stop) clearPerformance();
  return send(m);
}
// From afar a stick says whether a song plays only in its hello, so after the stop it is asked again.
export function stopFarSong() {
  if (!send({ t: 'show', stop: true })) return;
  S.farSong = false; emit('live');
  setTimeout(() => { if (ws && ws.readyState === 1) ws.send(JSON.stringify({ t: 'hello', c: clientId })); }, 1200);
}
/** A Games tab message for a game the sticks run themselves (firmware/src/gamehost.h). */
export function sendGame(m) { if (ws && ws.readyState === 1) ws.send(JSON.stringify({ t: 'game', m })); }
export function canPlayHit() {
  return connected() && rosterSocket === ws && S.ready && !S.net.lost && online().length > 0;
}
// Animate the initial press and release once. Keep-alives only renew the hold on the controller.
export function sendHit(m) {
  if (m.on === false) {
    held.delete(m.fx);
    liveDeck.stop(m.fx, performance.now());
  } else if (!held.has(m.fx)) {
    liveDeck.start(m.fx, performance.now());
    if (m.on) held.add(m.fx);
  }
  return ws && ws.readyState === 1 ? send(m) : 0;
}
// the socket to the stick is open now
export function connected() { return !!(ws && ws.readyState === 1); }

// ---------- events ----------

const subs = new Set();
export function on(fn) { subs.add(fn); return () => subs.delete(fn); }
export function emit(what, data) { subs.forEach((fn) => fn(what, data)); }
export function toast(text, opts = {}) { emit('toast', { text, ...opts }); }

// ---------- sticks ----------

export function blank(id) {
  const st = {
    id, num: 0, name: '', rssi: -60, fw: '', ip: '', leds: 0, direction: 'up', lights: null,
    online: false, checking: false, lastSeen: null, upSince: Date.now(), restarts: 0, own: {}, otaPath: '',
    // drawing
    col: new Float32Array(N * 3), seg: new Float32Array(SEG * 3),
    s: new Float32Array(N), sinT: new Float32Array(N), cosT: new Float32Array(N),
    len: 1, power: 0, boot: null, comets: [], blink: 0, mix: 1, fx: null, fxPrev: null,
    tOwn: 0, gain: 0, wob: 0, wobV: 0, updating: false, stream: false, dmx: null,
  };
  const phase0 = (parseInt(id.slice(-4), 16) % 97) * 0.21;
  for (let i = 0; i < N; i++) {
    st.s[i] = (i + 0.5) / N;
    const th = (TAU * i) / LEDS_PER_TURN + phase0;
    st.sinT[i] = Math.sin(th); st.cosT[i] = Math.cos(th);
  }
  return st;
}

const known = new Map();
function patch(st, p) {
  if ('slot' in p) st.num = p.slot;
  if ('ota' in p) st.otaPath = p.ota;
  if ('stream' in p) st.stream = p.stream === true;
  if ('dmx' in p) st.dmx = p.dmx && typeof p.dmx === 'object' ? { ...p.dmx } : null;   // firmware 0.9.13-dmx and later
  if ('group' in p) st.group = p.group;
  // where its lights are (js/align.js); a stick on older firmware says nothing and cannot be aligned
  if ('lights' in p) st.lights = p.lights && p.lights.length > 0 ? { first: Number(p.lights.first) || 0, length: Number(p.lights.length), set: p.lights.set === true } : null;
  if ('from' in p) { st.from = p.from && p.from.id ? { id: p.from.id, name: p.from.name || '' } : null; st.tellsFrom = true; }
  for (const k of ['name', 'rssi', 'fw', 'ip', 'leds', 'direction', 'restarts']) if (k in p) st[k] = p[k];
  // sticks report ages in seconds; the app turns them into times on this phone's clock
  if ('uptime' in p) st.upSince = Date.now() - p.uptime * 1000;
  if ('seenAgo' in p) st.lastSeen = p.seenAgo == null ? null : Date.now() - p.seenAgo * 1000;
  if ('own' in p) {
    const next = { ...p.own };
    for (const k of Object.keys(pendOwn)) { const [id, key] = k.split('/'); if (id === st.id && key in st.own) next[key] = st.own[key]; else if (id === st.id) delete next[key]; }
    st.own = next;
  }
  if ('online' in p && p.online !== st.online) {
    st.online = p.online;
    if (!st.updating) fwInfo.delete(st.id);
    if (p.online) { st.checking = false; st.boot = 0; st.power = 0; st.comets.push({ p: -0.04, v: 1.15, r: 1, g: 0.85, b: 0.6 }); } else { st.boot = null; st.blink = 0; if (S.target.has(st.id)) discardPendingSettings(); }
  }
}
function setRoster(list, group, groups) {
  if (group?.id && group.id !== S.groupId) { emit('pads-reset'); clearPerformance(); }
  if (group && group.id) { S.groupId = group.id; S.groupName = group.name || ''; }
  if (groups) S.groups = groups;
  const all = list.map((rec) => {
    let st = known.get(rec.id);
    const fresh = !st;
    if (fresh) { st = blank(rec.id); known.set(rec.id, st); }
    patch(st, rec);
    if (fresh && rec.online) { st.boot = 10; st.power = 1; st.comets.length = 0; }
    return st;
  });
  // a stick from before groups reports none: it is in the group of the stick that reported it
  S.sticks = all.filter((st) => !st.group || st.group === S.groupId);
  S.others = all.filter((st) => st.group && st.group !== S.groupId);
  // Order and slot numbers can both change during setup. Assign the pattern
  // by immutable ID within the group, including missing devices on the roster.
  [...S.sticks].sort((a,b) => a.id < b.id ? -1 : a.id > b.id ? 1 : 0)
    .forEach((st,i) => { st.lineupMark = lineupMark(i); });
  if (!S.groups.length || !S.groups.some((g) => g.id === S.groupId)) S.groups = [{ id: S.groupId, name: S.groupName, sticks: S.sticks.length, online: S.sticks.filter((x) => x.online).length }, ...S.groups.filter((g) => g.id !== S.groupId)];
  // Only an explicit group choice resets the selection. A fallback connection
  // to the default group must not silently expand a single-stick command.
  if (requestedGroup === S.groupId) {
    requestedGroup = '';
    S.target.clear();
    discardPendingSettings();
  }
  // A picked stick that was moved to another group is not offline: it leaves the selection,
  // and this phone says where it went.
  const moved = S.others.filter((st) => S.target.has(st.id));
  if (moved.length) {
    for (const st of moved) S.target.delete(st.id);
    discardPendingSettings();
    const to = S.groups.find((g) => g.id === moved[0].group)?.name || 'another group';
    toast(moved.length === 1 ? `${moved[0].name} moved to ${to}` : `${moved.length} sticks moved to another group`);
    changedTarget();
  }
  // Do not reinterpret a missing selection as a request to control everyone.
  if ([...S.target].some(id => !byId(id))) discardPendingSettings();
  S.expected = S.sticks.length;
  const longest = Math.max(1, ...S.sticks.map((s) => s.leds || 0));
  for (const st of S.sticks) st.len = st.leds ? clamp(st.leds / longest, 0.35, 1) : 1;
  updateShow();
}

// A show is playing when any stick says it shows live frames. Whole app is then paused (see
// pausedNow); the sticks that are not in the show count in "of", missing sticks do not.
let lineupSent = false, lineupOffLater = false;
function updateShow() {
  const was = S.show.on;
  const n = S.sticks.filter((s) => s.stream).length;
  S.show = { on: n > 0, n, of: Math.max(n, S.sticks.filter((s) => s.online).length) };
  if (was && !S.show.on && lineupOffLater) { lineupOffLater = false; lineupSent = false; send({ t: 'test', on: false }); }
}
// Live and Games own output just as a streamed Composer show does. Settings and
// the four tabs remain available. The owner can always release its own output.
let program = '', programMine = false;
export function setProgram(next, mine = true) {
  if (next === program && mine === programMine) return;
  program = next; programMine = !!next && mine;
  if (!paused() && lineupOffLater) {
    lineupOffLater = false; lineupSent = false; send({ t:'test', on:false });
  }
}
export const paused = () => S.show.on || !!program;
// Live or a game started on another phone holds back only what would spoil it (see paused).
// This phone keeps brightness, effect, color and power; a Composer show or a program of this
// phone's own holds those back too.
export const lightsHeld = () => S.show.on || programMine;

export const byId = (id) => S.sticks.find((s) => s.id === id);
export const online = () => S.sticks.filter((s) => s.online);
// Firmware is not a group's business: updates are offered to every stick this one can see, whatever
// its group. The rest of the app keeps to the group on screen.
export const everyStick = () => [...S.sticks, ...(S.others || [])];
export const everyOnline = () => everyStick().filter((s) => s.online);
export const anyById = (id) => everyStick().find((s) => s.id === id);
export const newestFwAll = () => everyStick().reduce((m, s) => (s.fw && cmpVer(s.fw, m) > 0 ? s.fw : m), '0');
export function behindAll() { const top = S.ota && S.ota.version ? S.ota.version : newestFwAll(); return everyStick().filter((s) => s.fw && cmpVer(s.fw, top) < 0); }
export const position = (st) => S.sticks.indexOf(st) + 1;
export const eff = (st) => ({ ...S.group, ...st.own });
export const hasOwn = (st) => Object.keys(st.own).some((k) => k !== 'on');   // switched off on its own is not a setting
export const isOff = (st) => st.own.on === false || (S.allOff && !st.own.on && S.sticks.includes(st));
export const withOwn = () => S.sticks.filter((s) => s.online && hasOwn(s));

export function signalWord(rssi) { return rssi >= -60 ? 'Strong' : rssi >= -72 ? 'OK' : 'Weak'; }
export function signalBars(rssi) { return rssi >= -55 ? 4 : rssi >= -63 ? 3 : rssi >= -72 ? 2 : 1; }

export function ago(ms) {
  if (ms == null) return 'never';
  const s = Math.max(0, (Date.now() - ms) / 1000);
  if (s < 50) return 'just now';
  if (s < 3600) return `${Math.max(1, Math.round(s / 60))} min ago`;
  if (s < 86400) return `${Math.round(s / 3600)} h ago`;
  return `${Math.round(s / 86400)} days ago`;
}
export function upFor(ms) {
  const m = Math.max(0, Math.round((Date.now() - ms) / 60000));
  return m < 60 ? `${m} min` : `${Math.floor(m / 60)} h ${m % 60} min`;
}

export function colorRGB(v) {
  if (!v || v === 'auto') return null;
  if (v === 'white') return [1, 0.9, 0.78];
  if (v[0] === '#') {
    const n = parseInt(v.slice(1), 16);
    return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255];
  }
  const p = PALETTE.find((x) => x.id === v);
  return p ? p.rgb : null;
}
export function colorName(v) {
  if (v === 'auto') return 'Auto';
  if (v === 'white') return 'White';
  if (v && v[0] === '#') return 'Custom';
  const p = PALETTE.find((x) => x.id === v);
  return p ? p.name : '';
}

// firmware versions: "older" means older than the newest version any stick is running
const ver = (v) => String(v || '0').split('.').map((n) => parseInt(n, 10) || 0);
export function cmpVer(a, b) { const x = ver(a), y = ver(b); for (let i = 0; i < 3; i++) { if ((x[i] || 0) !== (y[i] || 0)) return (x[i] || 0) - (y[i] || 0); } return 0; }
export function newestFw() { return S.sticks.reduce((m, s) => (s.fw && cmpVer(s.fw, m) > 0 ? s.fw : m), '0'); }
export function behind() { const top = S.ota && S.ota.version ? S.ota.version : newestFw(); return S.sticks.filter((s) => s.fw && cmpVer(s.fw, top) < 0); }

// ---------- connection ----------

const clientId = `p-${Math.random().toString(16).slice(2, 8)}`;
let ws = null, seq = 0, retry = 0, everOpen = false, searchTimer = 0;
const pendScene = {};   // key -> seq of our newest change still on its way
const pendOwn = {};     // "id/key" -> seq
let lastUnsent = -1e9, lastHomeOnly = -1e9;

// What the sticks show is not changed from the app while a show plays: the commands that change
// it are not sent. The controls are disabled as well; this is the second lock.
const WHILE_SHOW = new Set(['set', 'global', 'match', 'useGroup', 'identify', 'fire', 'sweep', 'cue', 'test', 'count', 'hardware', 'level']);
const LIGHTS = new Set(['set', 'global', 'match', 'useGroup']);
function send(m) {
  // From afar a stick takes only what changes the light (far.js). The rest is not sent, and a
  // tap that would have sent it is told why, at most every 3 s.
  if (far && !farTakes(m)) {
    if (!farQuiet(m) && performance.now() - lastHomeOnly > 3000) { lastHomeOnly = performance.now(); emit('toast', { text: NEEDS_HOME }); }
    return 0;
  }
  if ((LIGHTS.has(m.t) ? lightsHeld() : paused()) && WHILE_SHOW.has(m.t)) return 0;
  m.seq = ++seq;
  if (S.api >= 2 && !('group' in m)) m.group = S.groupId;   // a stick in another group refuses it (nack)
  if (ws && ws.readyState === 1) { ws.send(JSON.stringify(m)); return m.seq; }
  // nothing was sent: say so, at most every 3 s, unless the lost-connection banner already says it
  if (m.t !== 'count' && !S.net.lost && S.ready && performance.now() - lastUnsent > 3000) { lastUnsent = performance.now(); emit('toast', { text: 'Not connected. Nothing was sent.' }); }
  return 0;
}

// A socket write is not proof of a saved setting. Only an ack from this
// connection and for this exact sequence may complete a network change.
const pendingChanges = new Map();
function confirmed(m) {
  if (!connected() || S.net.lost || !S.ready) return Promise.resolve(false);
  let key;
  try { key = send(m); } catch { return Promise.resolve(false); }
  if (!key) return Promise.resolve(false);
  return new Promise(resolve => {
    const finish = ok => {
      clearTimeout(timer);
      pendingChanges.delete(key);
      resolve(ok);
    };
    const timer = setTimeout(() => finish(false), 5000);
    pendingChanges.set(key, finish);
  });
}
function cancelChanges() {
  for (const finish of pendingChanges.values()) finish(false);
}

function beginSearch(ms = 8000) {
  S.search = { active: true, done: false, t0: performance.now() };
  for (const s of S.sticks) s.checking = !s.online;
  clearTimeout(searchTimer);
  searchTimer = setTimeout(endSearch, ms);
  emit('search');
}
function endSearch() {
  if (!S.search.active) return;
  clearTimeout(searchTimer);
  S.search.active = false; S.search.done = true;
  for (const s of S.sticks) s.checking = false;
  emit('search');
}
const maybeEndSearch = () => { if (S.search.active && S.sticks.length && S.sticks.every((s) => s.online) && performance.now() - S.search.t0 > 900) endSearch(); };

function applyScene(sc, m) {
  const mine = m.by === clientId;
  const take = (key, value, assign) => {
    const p = pendScene[key];
    if (p && (!mine || m.seq < p)) return;          // a newer change of ours is still on its way
    if (p && mine && m.seq >= p) delete pendScene[key];
    assign(value);
  };
  for (const k of ['effect', 'color', 'brightness', 'speed']) take(k, sc[k], (v) => { S.group[k] = v; });
  take('sync', sc.sync, (v) => { if (v && !S.sync) resyncSoon = true; S.sync = v; });
  take('audio', sc.audio, (v) => { S.audio = v; });
  take('on', sc.on, (v) => {
    S.allOff = !v;
    if (v) for (const st of S.sticks) if (st.own.on === true) delete st.own.on;
  });
  S.audioSource = sc.audioSource;
  if (m.clear) for (const st of S.sticks) for (const k of m.clear) if (!pendOwn[`${st.id}/${k}`]) delete st.own[k];
}

// The stick says which copy of the app it serves. A phone can keep showing an older copy (a page
// kept open in the background, a home-screen app that was never closed): then load the new one.
// Once per copy, so a browser that insists on its old page cannot reload forever.
let staleBuild = '';
function staleApp(build) {
  const mine = document.documentElement.dataset.build;
  if (!build || !mine || mine === 'dev' || build === mine) return false;
  // an update that is running or has just finished stays on screen: the newer app loads when it is closed
  if (S.ota) { staleBuild = build; return false; }
  try {
    if (sessionStorage.getItem('sticks-reloaded') === build) return false;
    sessionStorage.setItem('sticks-reloaded', build);
  } catch (e) { return false; }
  location.reload();
  return true;
}

// Network keys of firmware with the away Wi-Fi (AIL-376): away (the sticks run on their away Wi-Fi),
// hostId / hostIp (the stick hosting it), home (the home Wi-Fi's name), readyLeft (seconds left of
// "Get this phone ready"). Older firmware leaves them out.
const NET_NEW = { away: false, hostId: '', hostIp: '', home: '', readyLeft: 0 };
function onHello(sys) {
  if (!via && staleApp(sys.build)) return;
  S.mock = sys.mock === true;
  const first = !S.ready;
  S.mode = sys.mode || 'run';
  S.self = sys.self || null;
  S.api = sys.api || 1;
  S.ownPower = sys.ownPower === true;
  S.clock = sys.clock ? { ...sys.clock, received: performance.now() } : null;
  S.pending = sys.pending || [];
  S.full = sys.full || [];
  S.limit = sys.limit || 16;
  S.lineup = !!sys.test;
  S.games = sys.games || '';               // where a Sticks! Games program is, if one is on (AIL-329)
  Object.assign(S.net, { ssid: '', channel: null, ap: '', saved: [], own: null, hosting: false, guests: 0, ...NET_NEW }, sys.network || {});
  discardPendingSettings();
  setRoster(sys.sticks || [], sys.group || { id: 'main', name: '' }, sys.groups || null);
  applyScene(sys.scene || {}, {});
  applyLive(sys.show);
  S.farSong = far && sys.playing === true;
  rosterSocket = ws;
  followGroup();
  S.ready = true;
  if (first || sys.restart) beginSearch(); else { for (const s of S.sticks) s.checking = false; }
  emit('sticks'); emit('net'); emit('pending'); emit('live'); emit('games');
  maybeEndSearch();
}

function onMessage(m) {
  switch (m.t) {
    case 'ack': case 'nack': pendingChanges.get(m.seq)?.(m.t === 'ack'); break;
    case 'hello': onHello(m.system); break;
    case 'scene': applyScene(m.scene, m); emit('settings'); break;
    case 'stick': {
      const st = byId(m.id);
      if (!st) { const other = known.get(m.id); if (other && S.others.includes(other)) { patch(other, m.patch); emit('groups'); } break; }
      const was = st.online;
      if (m.patch.own && m.by === clientId) {
        // our own change coming back: keep whatever newer values are still on their way
        for (const k of Object.keys(pendOwn)) if (k.startsWith(`${st.id}/`) && m.seq >= pendOwn[k]) delete pendOwn[k];
      }
      patch(st, m.patch);
      if (m.why === 'restarting' || m.why === 'updating') st.checking = true;
      if (!was && st.online && !S.search.active) toast(m.why === 'restarted' ? `${st.name} is back` : `${st.name} joined`, { stick: st.id, tone: 'good' });
      if (was && !st.online && m.why === 'lost' && !S.net.away) toast(`${st.name} is not responding`, { stick: st.id, tone: 'bad' });
      if (S.sticks.some((s) => s.leds)) { const longest = Math.max(1, ...S.sticks.map((s) => s.leds || 0)); for (const s of S.sticks) s.len = s.leds ? clamp(s.leds / longest, 0.35, 1) : 1; }
      updateShow();
      emit(was !== st.online || 'name' in m.patch || 'leds' in m.patch || 'stream' in m.patch ? 'sticks' : 'settings');
      maybeEndSearch();
      break;
    }
    case 'sticks': {
      // our own change coming back: the values we were waiting on have arrived
      if (m.by === clientId) for (const k of Object.keys(pendOwn)) if (m.seq >= pendOwn[k]) delete pendOwn[k];
      const was = new Map(S.sticks.map((s) => [s.id, s.online]));
      const before = S.groupId;
      if (m.group?.id && m.group.id !== before) discardPendingSettings();
      setRoster(m.sticks, m.group, m.groups);
      S.full = m.full || [];
      if (S.groupId !== before) { followGroup(); emit('group'); }
      emit('groups');
      if (!S.search.active) {
        for (const st of S.sticks) {
          if (!was.has(st.id) || was.get(st.id) === st.online) continue;
          if (st.online) toast(`${st.name} is back`, { stick: st.id, tone: 'good' });
          else if (!st.checking && !S.net.away) toast(`${st.name} is not responding`, { stick: st.id, tone: 'bad' });
        }
      }
      emit('sticks');
      maybeEndSearch();
      break;
    }
    case 'games': S.games = m.url || ''; emit('games'); break;
    case 'game': emit('game', m.m); break;
    case 'pending': S.pending = m.pending || []; emit('pending'); break;
    case 'network': Object.assign(S.net, { ap: '', saved: [], own: null, hosting: false, guests: 0, ...NET_NEW }, m.network || {}); emit('net'); break;
    case 'test': S.lineup = !!m.on; emit('settings'); break;
    case 'beat': onBeat(m); break;
    case 'show': applyLive(m.show); emit('live'); break;
    case 'event': {
      if (m.kind === 'cue') { const kind = CUES.findIndex((c) => c.id === m.cue); if (kind >= 0) { if (cues.length >= 8) cues.shift(); cues.push({ kind, e: 0 }); } break; }
      if (m.kind === 'sweep') { online().forEach((s) => { const k = S.sticks.indexOf(s); setTimeout(() => s.comets.push({ p: -0.04, v: 1.6, r: 1, g: 1, b: 1 }), k * 170); }); break; }
      const st = byId(m.id);
      if (!st || !st.online) break;
      if (m.kind === 'identify') {
        if (S.lineup) for (const other of S.sticks) other.blink = 0;
        st.blink = 3;
        if (!S.lineup) st.wobV += 1.4;
        emit('blink', st.id);
      }
      if (m.kind === 'fire') st.comets.push({ p: -0.04, v: 1.1 + Math.random() * 0.2, r: 1, g: 0.85, b: 0.6 });
      break;
    }
    case 'ping': if (ws && ws.readyState === 1) ws.send(JSON.stringify({ t: 'pong', now: m.now })); break;
    default:
  }
}

let silence = 0, retryTimer = 0;
function drop() {   // lets go of the current socket without scheduling a retry
  discardPendingSettings();
  cancelChanges();
  if (ws) { emit('pads-reset'); clearPerformance(); }
  const o = ws; ws = null;
  if (o) { o.onopen = o.onmessage = o.onclose = o.onerror = null; try { o.close(); } catch (e) { /* already closed */ } }
}
// Which stick the phone talks to. At first the one that served this page; to control another group,
// a stick in that group. On a computer the simulated sticks all share one address, so the app names
// the stick it means with ?s= (the firmware ignores it).
let via = null;   // { id, ip } or null for the stick that served the page
// Sticks in the wanted group that would not answer lately: the next try goes to another one, so one
// stuck stick can't keep the phone going round in circles.
const failed = new Map();   // id -> when it failed
const FAILED_FOR = 120000;
const local = /^(localhost|127\.0\.0\.1|\[::1\])(:\d+)?$/.test(location.host);
function socketUrl() {
  const proto = location.protocol === 'https:' ? 'wss' : 'ws';
  const host = via && via.ip && !local ? via.ip : location.host;
  return `${proto}://${host}/ws?c=${clientId}${via ? `&s=${via.id}` : ''}`;
}
function connect() {
  clearTimeout(retryTimer); retryTimer = 0;
  drop();
  let sock;
  try { sock = new WebSocket(socketUrl()); } catch (e) { scheduleRetry(); return; }
  ws = sock; silence = 0;
  sock.onopen = () => {
    everOpen = true; retry = 0; silence = 0;
    if (via) failed.delete(via.id);
    sock.send(JSON.stringify({ t: 'hello', c: clientId }));   // ask for everything
    if (S.net.lost || !S.net.reachable) { S.net.lost = false; S.net.reachable = true; emit('net'); }
    emit('open');
  };
  sock.onmessage = (e) => { if (ws !== sock) return; silence = 0; let m; try { m = JSON.parse(e.data); } catch (err) { return; } onMessage(m); };
  sock.onclose = () => { if (ws === sock) { ws = null; emit('pads-reset'); clearPerformance(); cancelChanges(); scheduleRetry(); } };
  sock.onerror = () => { try { sock.close(); } catch (e) { /* already closed */ } };
}
function scheduleRetry() {
  retry += 1;
  if (via && retry >= 3) {   // the stick it moved to won't answer: back to the one that served the page
    failed.set(via.id, performance.now()); via = null; retry = 0;
    clearTimeout(retryTimer); retryTimer = setTimeout(connect, 200);
    return;
  }
  if (via) { /* trying another stick: the one that served the page is still there to fall back on */ }
  else if (everOpen) { if (!S.net.lost) { S.net.lost = true; S.net.lostAt = performance.now(); emit('net'); setTimeout(() => emit('net'), 8200); } } else if (retry >= 2 && S.net.reachable) { S.net.reachable = false; endSearch(); emit('net'); }
  clearTimeout(retryTimer);
  retryTimer = setTimeout(connect, Math.min(5000, 600 * retry));
}
// A socket that has gone quiet (phone slept, Wi-Fi changed) or never opens is replaced.
setInterval(() => {
  silence += 1;
  if (!ws) return;
  if ((ws.readyState === 1 && silence > 15) || (ws.readyState === 0 && silence > 6)) { drop(); scheduleRetry(); }
}, 1000);
// Coming back to the app: a socket that was quiet while the phone slept is not trusted.
let hiddenAt = 0;
function comeBack() {
  if (document.hidden) { hiddenAt = performance.now(); return; }
  const away = hiddenAt ? performance.now() - hiddenAt : 0;
  hiddenAt = 0;
  if (!ws || ws.readyState > 1 || away > 4000 || silence > 7) { retry = 0; connect(); }
}
document.addEventListener('visibilitychange', comeBack);
window.addEventListener('pageshow', (e) => { if (e.persisted) { retry = 0; connect(); } });
window.addEventListener('online', () => { if (!ws || ws.readyState !== 1) { retry = 0; connect(); } });

export function start() { connect(); }

// ---------- groups ----------

const WANT_KEY = 'sticks-group';
function wanted() { try { return localStorage.getItem(WANT_KEY) || ''; } catch (e) { return ''; } }
function want(id) { try { localStorage.setItem(WANT_KEY, id); } catch (e) { /* private window */ } }
// The phone keeps controlling the group it picked: if the stick it talks to is in another group
// (it was moved, or this page came from a stick in another group), it moves to one in that group.
let followedAt = -Infinity;
function followGroup() {
  const id = wanted();
  if (!id || id === S.groupId) { if (!id) want(S.groupId); return; }
  const there = S.others.filter((s) => s.group === id && s.online && s.ip);
  const now = performance.now();
  const fresh = there.filter((s) => !(now - (failed.get(s.id) ?? -Infinity) < FAILED_FOR));
  if (!there.length) { if (!S.groups.some((g) => g.id === id)) want(S.groupId); return; }
  if (performance.now() - followedAt < 4000) return;
  followedAt = performance.now();
  // all of them failed lately: the one that failed longest ago
  talkTo(fresh[0] || there.slice().sort((a, b) => (failed.get(a.id) ?? 0) - (failed.get(b.id) ?? 0))[0]);
}
function talkTo(st) {
  via = { id: st.id, ip: st.ip };
  retry = 0;
  connect();
}
export function pickGroup(id) {
  if (id === S.groupId) return;
  if (program) { toast('Stop ' + program + ' before switching groups.'); return; }
  requestedGroup = id;
  want(id);
  followedAt = -Infinity;
  followGroup();
  emit('group');
}

// What the screens call a group. A stick that was never put in a group is in "main", which the
// sticks call "Sticks": once there is a second group it shows as "Group 1".
export function shownName(g) {
  if (!g) return 'Group 1';
  return !g.name || (g.id === 'main' && g.name === 'Sticks') ? 'Group 1' : g.name;
}
export const groupName = (id) => shownName(allGroups().find((g) => g.id === id) || { id, name: '' });
// The name a new group is offered: Group 2, or the next number no group has.
export function nextGroupName() {
  const used = new Set(allGroups().map((g) => shownName(g).toLowerCase()));
  let n = 2;
  while (used.has(`group ${n}`)) n++;
  return `Group ${n}`;
}

// A stick moved into a group that already had sticks is on loan: it can be sent back to the group
// it came from. A stick whose firmware reports `from` keeps that itself, so any phone can send it
// back. Firmware 0.9.13-dmx-groups does not: for those sticks this phone remembers its own moves.
const LENT_KEY = 'sticks-lent';
let lent = {};
try { lent = JSON.parse(localStorage.getItem(LENT_KEY) || '{}') || {}; } catch (e) { lent = {}; }
function saveLent() { try { localStorage.setItem(LENT_KEY, JSON.stringify(lent)); } catch (e) { /* private window */ } }
const groupOfStick = (st) => st.group || S.groupId;
export function lentFrom(st) {
  const f = st.tellsFrom ? st.from : lent[st.id];
  return f && f.id !== groupOfStick(st) ? f : null;
}
// The sticks of a group that are in another group for now.
export const awayFrom = (gid) => everyStick().filter((st) => { const f = lentFrom(st); return f && f.id === gid; });
// Every group: the ones with sticks, this one first, then groups whose sticks are all on loan.
export function allGroups() {
  const out = S.groups.map((g) => ({ ...g }));
  for (const st of everyStick()) {
    const f = lentFrom(st);
    if (f && !out.some((g) => g.id === f.id)) out.push({ id: f.id, name: f.name, sticks: 0, online: 0 });
  }
  // always in the same order, whichever group the phone controls: the first group, then by id
  return out.sort((a, b) => (b.id === 'main') - (a.id === 'main') || (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
}
export const manyGroups = () => allGroups().length > 1;

// The stick this phone talks to moves last, so the phone can still pass on the other moves.
const selfLast = (ids) => [...ids].sort((a, b) => (a === ((via && via.id) || S.self)) - (b === ((via && via.id) || S.self)));
function moveOne(st, to, name, stay) {
  const f = lentFrom(st);
  if (!st.tellsFrom) {
    if (!to || stay || (f && f.id === to)) delete lent[st.id];
    else if (!f) lent[st.id] = { id: groupOfStick(st), name: (S.groups.find((g) => g.id === groupOfStick(st)) || {}).name || '' };
  }
  const m = { t: 'group', id: st.id };
  if (to) m.to = to;
  if (name) m.name = name;
  if (stay) m.stay = true;             // it belongs to the new group: not on loan from the old one
  return send(m);
}
// Puts sticks in another group (`to`: its id), or in a new group called `name`. The first stick
// makes the new group; the others follow once the sticks have said what its id is.
export function moveSticks(ids, to, name) {
  const list = selfLast(ids).map((id) => known.get(id)).filter(Boolean);
  if (!list.length) return;
  if (to) {
    // a group whose sticks are all away is named again by the first stick that comes back
    const g = allGroups().find((x) => x.id === to);
    for (const st of list) moveOne(st, to, g && !g.sticks ? g.name || 'Sticks' : '');
    saveLent();
    return;
  }
  const n = String(name || '').trim().slice(0, 20);
  if (!n) return;
  const [first, ...rest] = list;
  const before = groupOfStick(first);
  if (!moveOne(first, '', n)) return;
  saveLent();
  if (!rest.length) return;
  const t0 = performance.now();
  const off = on((what) => {
    if (what !== 'sticks' && what !== 'groups') return;
    const made = groupOfStick(first);
    if (made !== before) { off(); for (const st of rest) moveOne(st, made, '', true); saveLent(); } else if (performance.now() - t0 > 6000) off();
  });
}
export const moveToGroup = (id, to, name) => moveSticks([id], to, name);
// Sends lent sticks back to the group each came from.
export function sendBack(ids) {
  for (const id of selfLast(ids)) {
    const st = known.get(id), f = st && lentFrom(st);
    if (f) moveOne(st, f.id, f.name || 'Sticks');
  }
  saveLent();
}
// The sticks stay where they are for good: the group they came from is forgotten.
export function keepHere(ids) {
  for (const id of ids) {
    const st = known.get(id);
    if (!st || !lentFrom(st)) continue;
    if (st.tellsFrom) send({ t: 'group', id, to: groupOfStick(st) }); else delete lent[id];
  }
  saveLent();
  emit('groups');
}

// One control for every group: each other group is reached through one of its own sticks, the
// way the phone reaches the group it controls. The connection is closed again when it goes quiet.
const side = new Map();   // group id -> { sock, queue, timer }
function sendToGroup(gid, m) {
  const st = S.others.find((s) => s.group === gid && s.online && (s.ip || local));
  if (!st) return;
  let c = side.get(gid);
  if (!c || c.sock.readyState > 1) {
    const proto = location.protocol === 'https:' ? 'wss' : 'ws';
    let sock;
    try { sock = new WebSocket(`${proto}://${st.ip && !local ? st.ip : location.host}/ws?c=${clientId}&s=${st.id}`); } catch (e) { return; }
    c = { sock, queue: [], timer: 0 };
    side.set(gid, c);
    sock.onopen = () => { for (const text of c.queue.splice(0)) sock.send(text); };
    sock.onerror = () => { try { sock.close(); } catch (e) { /* already closed */ } };
    sock.onclose = () => { if (side.get(gid) === c) side.delete(gid); };
  }
  const text = JSON.stringify({ ...m, group: gid, seq: ++seq });
  if (c.sock.readyState === 1) c.sock.send(text); else c.queue.push(text);
  clearTimeout(c.timer);
  c.timer = setTimeout(() => { try { c.sock.close(); } catch (e) { /* already closed */ } }, 5000);
}
const otherGroups = () => S.groups.filter((g) => g.id !== S.groupId).map((g) => g.id);
export function everyGroupOn(on) {
  if (!canEditLights()) return;
  setAllOff(!on);
  for (const gid of otherGroups()) sendToGroup(gid, { t: 'global', set: { on } });
}
let everyTimer = 0, everyValue = 0;
export function everyGroupBrightness(value) {
  if (!canEditLights()) return;
  for (const s of S.sticks) {
    delete s.own.brightness;
    if (s.own.on === true) delete s.own.on;
  }
  S.group.brightness = value;
  S.allOff = false;                    // a look set for all sticks switches them on, here and in the other groups
  sendSet('brightness', 'all', value);
  emit('settings', 'brightness');
  everyValue = value;
  if (!everyTimer) everyTimer = setTimeout(() => {
    everyTimer = 0;
    if (canEditLights()) for (const gid of otherGroups()) sendToGroup(gid, { t: 'set', target: 'all', set: { brightness: everyValue } });
  }, 80);
}
export function renameGroup(name) {
  const n = name.trim().slice(0, 20);
  if (!n || n === S.groupName || n === shownName({ id: S.groupId, name: S.groupName })) return;
  // sticks on loan from this group, and the phone's own notes, carry its name: they follow
  for (const st of everyStick()) if (st.from && st.from.id === S.groupId) st.from.name = n;
  for (const f of Object.values(lent)) if (f.id === S.groupId) f.name = n;
  saveLent();
  S.groupName = n;
  const g = S.groups.find((x) => x.id === S.groupId);
  if (g) g.name = n;
  send({ t: 'group-name', name: n });
  emit('groups');
}
export function searchAgain() {
  if (!ws || ws.readyState !== 1) { retry = 0; S.net.reachable = true; emit('net'); connect(); }
  beginSearch(5000);
}

// ---------- target and settings ----------

export function targets() {
  if (!S.target.size) return online();
  return S.sticks.filter((s) => S.target.has(s.id) && s.online);
}
// Keep the selection intact even if a device left the roster entirely. The
// controls remain paused until the IDs return or the user picks another scope.
export function missingTargets() {
  return [...S.target].filter(id => !byId(id)?.online).map(id => known.get(id)?.name || 'Selected stick');
}
let requestedGroup = '', rosterSocket = null;
export const canEditLights = () => connected() && rosterSocket === ws && S.ready && !S.net.lost && S.net.reachable && !lightsHeld() && !S.syncTest && !missingTargets().length;
export let targetRevision = 0;
function changedTarget() {
  requestedGroup = '';
  targetRevision++;
  emit('target');
}
export function targetAll() { if (S.target.size) { S.target.clear(); changedTarget(); } }
export function toggleTarget(id) {
  if (!byId(id)?.online) return;
  if (missingTargets().length) return targetOnly(id);
  if (S.target.has(id)) S.target.delete(id); else S.target.add(id);
  if (S.target.size === S.sticks.length && S.sticks.every(s => S.target.has(s.id))) S.target.clear();
  changedTarget();
}
export function targetOnly(id) { S.target.clear(); S.target.add(id); changedTarget(); }

// The firmware times out the overlay if this tab goes away.
// Underlying clocks, individual power and per-stick overrides keep running.
let syncElapsed = 0, syncLease = 0;
export function syncTest(on) {
  if (S.syncTest === on || (on && (!canEditLights() || !online().length || S.lineup || S.live.playing))) return false;
  clearInterval(syncLease);
  if (on) {
    const group = S.groupId;
    if (!send({t:'sync-check',on:true,group})) return false;
    syncLease = setInterval(() => {
      if (!S.syncTest || group !== S.groupId || paused() || !connected()) { clearInterval(syncLease); return; }
      send({t:'sync-check',on:true,group});
    }, 2500);
  } else if (connected()) send({t:'sync-check',on:false});
  S.syncTest = on;
  syncElapsed = 0;
  targetRevision++;
  emit('settings', 'syncTest');
  return true;
}

// Reads one setting for the current target. mixed is true when the target sticks differ.
export function readSetting(key) {
  const list = targets();
  if (!S.target.size) {
    const mixed = list.some((s) => key in s.own && s.own[key] !== S.group[key]);
    return { value: S.group[key], mixed };
  }
  if (!list.length) return { value: S.group[key], mixed: false };
  const v = eff(list[0])[key];
  return { value: v, mixed: list.some((s) => eff(s)[key] !== v) };
}

// Sliders send at most every 50 ms and always send the last value.
const throttle = {};
// A trailing slider value belongs to the socket and group where it started.
function discardPendingSettings() {
  targetRevision++;
  for (const k of Object.keys(throttle)) { clearTimeout(throttle[k].timer); delete throttle[k]; }
  clearTimeout(everyTimer); everyTimer = 0;
  for (const k of Object.keys(pendScene)) delete pendScene[k];
  for (const k of Object.keys(pendOwn)) delete pendOwn[k];
}

function sendSet(key, target, value) {
  const go = () => {
    const t = throttle[key];
    t.timer = 0; t.last = performance.now();
    const n = send({ t: 'set', target: t.target, set: { [key]: t.value } });
    if (t.target === 'all') { if (n) pendScene[key] = n; else delete pendScene[key]; }
    else for (const id of t.target) { if (n) pendOwn[`${id}/${key}`] = n; else delete pendOwn[`${id}/${key}`]; }
  };
  const t = throttle[key] || (throttle[key] = { timer: 0, last: 0 });
  t.target = target; t.value = value;
  // marked as on its way before it is sent, so the echo of an earlier value cannot pull a slider back
  if (target === 'all') pendScene[key] = pendScene[key] || Infinity; else for (const id of target) pendOwn[`${id}/${key}`] = pendOwn[`${id}/${key}`] || Infinity;
  const wait = 50 - (performance.now() - t.last);
  if (key === 'effect' || wait <= 0) { clearTimeout(t.timer); go(); }
  else if (!t.timer) t.timer = setTimeout(go, wait);
}

// Earlier controllers wake the whole group on a targeted edit. When the group
// is asleep, never send them a command intended for only a few sticks.
function canWake(ids) {
  if (!S.allOff) return true;
  const host = byId(S.self);
  if (S.ownPower && ids.every((id) => {
    const st = byId(id);
    return st && st.online && (!host?.fw || host.fw === st.fw || st.own.on === true);
  })) return true;
  toast('Update the selected sticks to wake them separately.', { tone: 'bad' });
  return false;
}

// With all sticks as the target, a control changes that one setting on every stick, including
// sticks with own settings. With a few sticks as the target, those sticks get own settings.
export function setSetting(key, value) {
  if (!canEditLights()) return;
  if (!S.target.size) {
    S.group[key] = value;
    S.allOff = false;
    for (const s of S.sticks) {
      delete s.own[key];
      if (s.own.on === true) delete s.own.on;
    }
    sendSet(key, 'all', value);
  } else {
    const selected = targets(), ids = selected.map((s) => s.id);
    if (!ids.length || !canWake(ids)) return;
    for (const s of selected) {
      // An explicit effect, even one matching the group, gets its own composition.
      if (key !== 'effect' && value === S.group[key]) delete s.own[key]; else s.own[key] = value;
      if (S.allOff) s.own.on = true; else delete s.own.on;
    }
    sendSet(key, ids, value);
  }
  emit('settings', key);
}
export function makeAllMatch() { if (!canEditLights()) return; for (const s of S.sticks) s.own = {}; send({ t: 'match' }); emit('settings'); }
export function useGroup(id) { if (!canEditLights()) return; const s = byId(id); if (s) { s.own = {}; send({ t: 'useGroup', id }); emit('settings'); } }

export function setGlobal(key, value) {
  if (!canEditLights()) return;
  S[key] = value;
  if (key === 'sync' && value) resyncSoon = true;
  const n = send({ t: 'global', set: { [key]: value } });
  if (n) pendScene[key] = n;
  emit('settings', key);
}
export function setAllOff(off) {
  if (!canEditLights()) return;
  S.allOff = off;
  for (const s of S.sticks) if (!off || s.own.on === true) delete s.own.on;
  const n = send({ t: 'global', set: { on: !off } });
  if (n) pendScene.on = n;
  emit('settings', 'allOff');
}
// Switches some sticks off or on by themselves; the others keep showing what they show.
export function setSticksOn(ids, on) {
  if (!canEditLights() || !ids.length || (on && !canWake(ids))) return;
  for (const id of ids) {
    const s = byId(id);
    if (!s) continue;
    if (on && !S.allOff) delete s.own.on; else s.own.on = on;
  }
  const n = send({ t: 'set', target: ids, set: { on } });
  for (const id of ids) { if (n) pendOwn[`${id}/on`] = n; else delete pendOwn[`${id}/on`]; }
  emit('settings', 'on');
}
export function setAudioSource(id) { if (!canEditLights()) return; S.audioSource = id; send({ t: 'global', set: { audioSource: id } }); emit('settings', 'audioSource'); }

// ---------- actions on sticks ----------

export function identify(id) { if (!paused()) send({ t: 'identify', id }); }
export function fire(id) { if (!paused()) send({ t: 'fire', id }); }
export function rename(id, name) {
  const s = byId(id);
  if (!s) return;
  s.name = name.trim().slice(0, 20) || `Stick ${s.num}`;
  send({ t: 'rename', id, name: s.name });
  emit('sticks');
}
export function setSlot(id, slot) { send({ t: 'slot', id, slot }); }
export function renumber() { send({ t: 'renumber' }); }
// While the owner counts a stick's LEDs: light the first n, with a green light on the last. 0 ends it.
export function countLeds(id, n) { if (paused()) return; send({ t: 'count', id, n }); }
export function setHardware(id, leds, direction) { if (paused()) return; send({ t: 'hardware', id, leds, direction }); }
// Where a stick's lights are: { first, length } in millimetres, or null for the usual of its build.
// `shown`: the caller has already put the new sizes on the stick here (js/align.js, while a button is held).
export function setLights(id, lights, shown) {
  const st = byId(id);
  if (!st || !st.lights || paused()) return;
  const set = lights ? { first: Math.round(lights.first), length: Math.round(lights.length) } : null;
  if (!send({ t: 'hardware', id, lights: set })) return;
  if (!shown) { st.lights = set ? { ...set, set: true } : null; if (!set) st.lights = usualLights(st.leds); emit('sticks'); }
}
// Level lines on the group's sticks (firmware/src/level.h): `lines` are heights above the floor in
// millimetres, `pick` the stick whose lines are yellow. The sticks end them 6.5 s after the last
// message, so a closed tab leaves nothing lit.
let levelLease = 0, levelNow = null;
export function levelLines(on, lines, pick) {
  clearInterval(levelLease);
  const was = levelNow;
  levelNow = null;
  if (!on || paused()) { if (was && connected()) send({ t: 'level', on: false, group: was.group }); return; }
  const m = levelNow = { group: S.groupId, lines: lines.map(Math.round), pick };
  const say = () => send({ t: 'level', on: true, lines: m.lines, pick: m.pick, group: m.group });
  say();
  levelLease = setInterval(() => {
    if (levelNow !== m || m.group !== S.groupId || paused() || !connected()) { clearInterval(levelLease); if (levelNow === m) levelNow = null; return; }
    say();
  }, 2500);
}
// A lighting desk (docs/interface.md, "Lighting desks"): any of desk ("off", "auto", "desk"),
// mode ("standard", "extended"), universe, address (0 = the default for the stick's number).
export function setDesk(id, set) {
  const st = byId(id);
  if (!st || !st.dmx) return;
  Object.assign(st.dmx, set);
  if ('address' in set) { st.dmx.auto = set.address === 0; if (set.address === 0) st.dmx.address = deskDefault(st); }
  if ('desk' in set) st.dmx.on = set.desk === 'desk';
  send({ t: 'dmx', id, ...set });
  emit('sticks');
}
export function deskDefault(st) { return st.num ? ((st.num - 1) % 32) * 16 + 1 : 1; }
// A stick a desk is driving: the app's look controls leave it alone.
export function onDesk(st) { return !!(st && st.online && st.dmx && st.dmx.on); }
export function move(id, toIndex) {
  const i = S.sticks.findIndex((s) => s.id === id);
  const j = clamp(toIndex, 0, S.sticks.length - 1);
  if (i < 0 || i === j) return;
  const [s] = S.sticks.splice(i, 1);
  S.sticks.splice(j, 0, s);
  send({ t: 'order', order: S.sticks.map((x) => x.id) });
  emit('order');
}
// Put the sticks back in an order they had, for Undo. A stick that is new since then stays where it is, after the others.
export function setOrder(ids) {
  const rank = (st) => { const i = ids.indexOf(st.id); return i < 0 ? ids.length : i; };
  const back = S.sticks.map((st, i) => [st, i]).sort((a, b) => rank(a[0]) - rank(b[0]) || a[1] - b[1]).map(([st]) => st);
  S.sticks.splice(0, S.sticks.length, ...back);
  send({ t: 'order', order: S.sticks.map((x) => x.id) });
  emit('order');
}
export function reverse() { S.sticks.reverse(); send({ t: 'order', order: S.sticks.map((x) => x.id) }); emit('order'); }
export function checkSweep() {
  if (paused()) return;
  if (S.lineup) clearLineupBlink();
  send({ t: 'sweep' });
}
export function playCue(id) { if (!paused()) send({ t: 'cue', kind: id }); }
// The line-up colours are not switched on during a show. One that was on before the show is
// switched off when the sheet closes, or when the show ends if the sheet closed during it.
function clearLineupBlink() {
  for (const st of S.sticks) st.blink = 0;
  emit('blink', null);
}
export function setLineup(v) {
  if (!v && S.lineup) clearLineupBlink();
  if (paused()) { S.lineup = false; lineupOffLater = !v && lineupSent; return; }
  S.lineup = v; lineupSent = v; lineupOffLater = false;
  send({ t:'test', on:v, marks:v ? S.sticks.map(st=>st.id).sort() : undefined });
}
export function restart(id) { return confirmed({ t: 'restart', id }); }
export function restartAll() { return confirmed({ t: 'restart', id: 'all' }); }
export function removeStick(id) { send({ t: 'forget', id }); }
export function resetSettings(id) { send({ t: 'reset', id, level: 'settings' }); }
export function forgetWifi(id) { return confirmed({ t: 'reset', id, level: 'wifi' }); }
export function adopt(ids) { send({ t: 'adopt', ids }); }
// Saves a network on every stick. With `use`, every stick moves to it. Leave `pass` out to keep the saved password.
export function wifiSave(ssid, pass, use) { const m = { t: 'wifi', ssid, use: !!use }; if (pass != null) m.pass = pass; return confirmed(m); }
export function wifiForget(ssid) { return confirmed({ t: 'wifi-forget', ssid }); }
// The set's own network, for when there is no router (AIL-236): made once, saved on every stick.
export function setNet(on) { return confirmed(on ? { t: 'setnet' } : { t: 'setnet', off: true }); }
// A new name and password for the away Wi-Fi. `ssid` starts with "Sticks! ".
export function setNetName(ssid, pass) { return confirmed({ t: 'setnet', ssid, pass }); }
// "Get this phone ready": a stick switches the away Wi-Fi on for two minutes, here at home.
export function awayReady() { return confirmed({ t: 'awayready' }); }

// ---------- Wi-Fi setup (a new stick serving its own network) ----------

export async function wifiScan() {
  const r = await fetch('/api/wifi/scan', { cache: 'no-store' });
  return (await r.json()).networks || [];
}
export async function wifiJoin(ssid, pass) {
  const r = await fetch('/api/wifi', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ ssid, pass }) });
  return r.json();
}

// A new stick with no router: the name and password of a network it can host (not saved yet),
// then the go-ahead, after which the stick restarts hosting it.
export async function setNetOffer() {
  const r = await fetch('/api/setnet', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: '{}' });
  return r.json();
}
export async function setNetStart(ssid, pass) {
  const r = await fetch('/api/setnet', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ ssid, pass, start: true }) });
  return r.json();
}

// ---------- firmware update: one stick at a time, the one serving this page last ----------

// An ESP32 application image carries its version in a descriptor near the start of the file.
function versionOf(buf, name) {
  const v = new DataView(buf);
  if (buf.byteLength > 80 && v.getUint32(32, true) === 0xabcd5432) {
    let s = '';
    for (let i = 48; i < 80; i++) { const c = v.getUint8(i); if (!c) break; s += String.fromCharCode(c); }
    const m = s.match(/\d+\.\d+\.\d+/);
    if (m) return m[0];
  }
  const m = name.match(/\d+\.\d+\.\d+/);
  return m ? m[0] : '';
}
export async function pickFile(file) {
  const buf = await file.arrayBuffer();
  if (S.ota?.stage === 'waiting' && S.ota.name) {
    if (S.ota.name !== file.name || S.ota.version !== versionOf(buf, file.name)) {
      toast('Choose the same firmware file to resume.');
      return;
    }
    S.ota.file = buf;
    emit('ota');
    return;
  }
  S.ota = { file: buf, name: file.name, version: versionOf(buf, file.name), queue: [], current: null, pct: 0, stage: 'picked', done: [], failed: [], cut: [] };
  emit('ota');
}
export function clearOta() { rememberPlan(null); S.ota = null; for (const s of everyStick()) s.updating = false; if (staleBuild && staleApp(staleBuild)) return; emit('ota'); }
export function startUpdate(ids) {
  if (!S.ota || paused()) return;      // a stick that is updating cannot show frames: the show is stopped first
  const list = ids.filter((id) => anyById(id) && anyById(id).online);
  list.sort((a, b) => (a === S.self) - (b === S.self));
  if (!list.length) return;
  const o = S.ota;
  S.ota = { ...batch(list, o.version), name:o.name, file:o.file };
  rememberPlan(S.ota);
  nextUpdate();
}
function nextUpdate() {
  const o = S.ota;
  if (!o) return;
  const at = o.queue.findIndex(id => anyById(id)?.online);
  if (at < 0 || !connected() || paused()) { finishBatch(o); return; }
  rememberPlan(o);
  const id = o.queue.splice(at, 1)[0];
  const st = anyById(id);
  o.current = id; o.pct = 0; o.stage = 'uploading';
  st.updating = true;
  emit('ota');
  const fail = () => { st.updating = false; o.failed.push(id); nextUpdate(); };
  const base = st.otaPath || stickUrl(st, '/api/ota');
  if (!base) { fail(); return; }
  const xhr = new XMLHttpRequest();
  xhr.open('POST', base + (o.version ? `${base.includes('?') ? '&' : '?'}v=${encodeURIComponent(o.version)}` : ''));
  xhr.setRequestHeader('Content-Type', 'application/octet-stream');
  xhr.upload.onprogress = (e) => { if (S.ota === o && e.lengthComputable) { o.pct = (e.loaded / e.total) * 100; emit('ota'); } };
  xhr.onerror = fail;
  xhr.onload = () => {
    if (S.ota !== o) return;
    if (xhr.status !== 200) { fail(); return; }
    o.pct = 100; o.stage = 'restarting'; emit('ota');
    // done when the stick is back; a stick that does not report the new version within 40 s failed
    const t0 = Date.now();
    let gone = false;
    const wait = setInterval(() => {
      if (S.ota !== o) { clearInterval(wait); return; }
      if (!st.online) gone = true;
      const back = gone && st.online;
      if (back || Date.now() - t0 > 40000) {
        clearInterval(wait);
        st.updating = false;
        if (back && (!o.version || st.fw === o.version)) o.done.push(id); else o.failed.push(id);
        nextUpdate();
      }
    }, 300);
  };
  xhr.send(o.file);
}

// ---------- Firmware updates (AIL-345) ----------
// Each stick reports availability through GET /api/update. A phone can cache
// the signed build for an offline set.
const FEED = 'https://sticks.party/firmware/';
S.fw = { latest: null, available: false, saved: false, source: null, rolledBack: [], channel: 'stable', checking: false, error: '' };
const fwInfo = new Map();          // stick id -> its last GET /api/update (null: firmware without it)
let fwFile = null;                 // { version, sig, buf } the build this phone holds

const wait = (ms) => new Promise((r) => setTimeout(r, ms));
// The WebSocket can follow a group while the page is still hosted by a different stick.
const stickUrl = (st, path) => S.mock ? path + '?s=' + encodeURIComponent(st.id)
  : !via && st.id === S.self ? path : st.ip ? `http://${st.ip}${path}` : null;
async function getJson(url, opts = {}, ms = 6000) {
  if (!url) return null;
  const ctl = new AbortController(), t = setTimeout(() => ctl.abort(), ms);
  try {
    const r = await fetch(url, { cache: 'no-store', ...opts, signal: ctl.signal });
    if (!r.ok) return null;
    return await r.json();
  } catch (e) { return null; } finally { clearTimeout(t); }
}
const postJson = (url, body) => getJson(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }, 8000);

// Linking a stick to an account (js/account.js). Null: no answer, or firmware without it.
export const linkInfo = (st) => getJson(stickUrl(st, '/api/link'), {}, 3000);
export const linkAsk = (st, body) => (st ? postJson(stickUrl(st, '/api/link'), body) : Promise.resolve(null));

// The build this phone saved, in IndexedDB (one record: the newest).
function fwDb() {
  return new Promise((res) => {
    if (!('indexedDB' in window)) { res(null); return; }
    const rq = indexedDB.open('sticks-fw', 1);
    rq.onupgradeneeded = () => rq.result.createObjectStore('builds');
    rq.onsuccess = () => res(rq.result);
    rq.onerror = () => res(null);
  });
}
async function fwLoad() {
  const db = await fwDb().catch(() => null);
  if (!db) return null;
  return new Promise((res) => {
    const rq = db.transaction('builds').objectStore('builds').get(S.fw.channel);
    rq.onsuccess = () => res(rq.result || null);
    rq.onerror = () => res(null);
  });
}
async function fwStore(rec) {
  const db = await fwDb().catch(() => null);
  if (!db) return;
  await new Promise((res) => {
    const tx = db.transaction('builds', 'readwrite');
    tx.objectStore('builds').put(rec, S.fw.channel);
    tx.oncomplete = tx.onerror = () => res();
  });
}
// Downloads the build named in the feed unless this phone already holds it.
async function fwSave(feed) {
  if (fwFile && fwFile.version === feed.version && fwFile.sig === feed.sig) return true;
  const have = await fwLoad();
  if (have && have.feed && have.feed.version === feed.version && have.feed.sig === feed.sig) { fwFile = { version: feed.version, sig: feed.sig, buf: have.buf }; return true; }
  try {
    const r = await fetch(feed.bin, { cache: 'no-store', signal:AbortSignal.timeout(30000) });
    if (!r.ok) return false;
    const buf = await r.arrayBuffer();
    if (feed.size && buf.byteLength !== feed.size) return false;
    if (feed.sha256 && crypto.subtle) {
      const h = [...new Uint8Array(await crypto.subtle.digest('SHA-256', buf))].map((b) => b.toString(16).padStart(2, '0')).join('');
      if (h !== String(feed.sha256).toLowerCase()) return false;
    }
    fwFile = { version: feed.version, sig: feed.sig, buf };
    await fwStore({ feed, buf });
    return true;
  } catch (e) { return false; }
}

export const firmwareLinked = () => S.ready && connected() && rosterSocket === ws && S.net.reachable && !S.net.lost;
const knownSongs = i => Number.isInteger(i?.songs) && i.songs >= 0 &&
  (i.songs === 0 || typeof i.songsStored === 'boolean');

async function readUpdate(st, manual) {
  const url = stickUrl(st, '/api/update');
  let info = await getJson(url);
  if (!info?.fw) return null;
  if (!S.net.away && info.state === 'idle' && (manual || !info.checked)) {
    // This command only refreshes metadata. Old releases can otherwise wait
    // up to twelve hours after rejoining. Never send an install from a check.
    const ack = await postJson(url, { action:'check' });
    if (ack?.ok) {
      for (let i = 0; i < 8; i++) {
        await wait(1000);
        const status = await getJson(url);
        if (!status?.fw) return null;
        info = status;
        if (info.state !== 'checking') break;
      }
    }
  }
  // Older controllers omit song storage from the update endpoint. A failed
  // read must never look like an empty song library.
  if (!knownSongs(info)) {
    const sys = await getJson(stickUrl(st, '/api/system'));
    if (sys?.self === st.id && Array.isArray(sys.show?.songs)) {
      info.songs = sys.show.songs.length;
      info.songsStored = sys.show.stored === true;
    }
  }
  return info;
}

export async function checkUpdates({manual = false} = {}) {
  const f = S.fw;
  if (f.checking || updating() || !firmwareLinked()) return;
  f.checking = true; f.error = ''; emit('fw');
  try {
    const socket = ws, rows = everyOnline();
    const replies = await Promise.all(rows.map(async st => {
      const url = stickUrl(st, '/api/update');
      const info = await readUpdate(st, manual);
      return [st, url, info];
    }));
    if (socket !== ws || !firmwareLinked()) return;
    const self = replies.find(([st]) => st.id === S.self)?.[2];
    if (self?.channel) f.channel = self.channel;
    // Simulated devices only talk to the local mock. A phone can cache a
    // published build for a set that doesn't have internet of its own.
    let feed = S.mock ? null : await getJson(FEED + f.channel + '.json', { mode:'cors' });
    let saved = false;
    if (feed?.version && feed.sig && feed.bin) saved = await fwSave(feed);
    else {
      const have = !S.mock && await fwLoad();
      feed = have?.feed || null;
      if (feed?.sig && have.buf) { fwFile = { version:feed.version, sig:feed.sig, buf:have.buf }; saved = true; }
    }
    if (socket !== ws || !firmwareLinked()) return;
    fwInfo.clear();
    let latest = feed;
    for (const [st, url, info] of replies) {
      if (!st.online || st !== anyById(st.id) || url !== stickUrl(st, '/api/update') || !info) continue;
      fwInfo.set(st.id, info);
      st.fw = info.fw;
      if (onChannel(st) && info.latest?.version && (!latest || cmpVer(info.latest.version,latest.version)>0)) latest = info.latest;
    }
    f.latest = latest ? { version:latest.version, date:latest.date || '', notes:Array.isArray(latest.notes) ? latest.notes : [], size:latest.size || 0, bin:latest.bin || '', sig:latest.sig || '', github:latest.github || '' } : null;
    f.saved = !!(saved && latest && fwFile?.version === latest.version);
    f.unverified = everyOnline().filter(st => !knownSongs(fwInfo.get(st.id))).map(st => st.id);
    const todo = behindLatest();
    f.pending = [...fwInfo.values()].some(i => i.state === 'checking') ||
      behindAny().some(st => !songsInFirmware(st) && !canInstall(st.id, latest.version));
    f.source = todo.length && todo.every(st => fwInfo.get(st.id).latest?.version === latest.version)
      ? 'sticks' : f.saved ? 'phone' : null;
    f.available = todo.length > 0;
    f.rolledBack = [...fwInfo.entries()].filter(([,v]) => v.rolledBack).map(([id,v]) => ({id,version:v.rolledBack}));
    if (!latest) f.error = self?.error || 'noFeed';
    if (S.ota?.stage === 'waiting') {
      // Someone may have finished a waiting device from another phone.
      const o = S.ota;
      o.queue = o.queue.filter(id => {
        const info = anyById(id)?.online && fwInfo.get(id);
        if (!o.version || !info?.fw || cmpVer(info.fw, o.version) < 0) return true;
        o.done.push(id);
        return false;
      });
      finishBatch(o);
    }
    recoverPlan();
  } catch {
    f.error = 'noFeed';
    f.source = null;
    f.available = false;
    fwInfo.clear();
  } finally {
    f.checking = false;
    emit('fw');
  }
}

// A stick follows one channel (stable or beta). An update only goes to the sticks on the channel it
// came from, so a beta test stick in a set never updates the others. Firmware from before one-tap
// updates (no /api/update) counts as stable.
const onChannel = (st) => { const i = fwInfo.get(st.id); return (i && i.channel ? i.channel : 'stable') === S.fw.channel; };
// A stick whose songs are built into its firmware and not stored on it would lose them to a build
// from the feed (which has none): it is never offered one. Its songs go into storage first.
export const songsInFirmware = (st) => { const i = fwInfo.get(st.id); return !!(i && i.songs > 0 && !i.songsStored); };
const behindAny = () => (S.fw.latest ? everyOnline().filter((st) => st.fw && cmpVer(st.fw, S.fw.latest.version) < 0 && onChannel(st)) : []);
export const behindLatest = () => behindAny().filter(st => canInstall(st.id, S.fw.latest.version));
export const songsHeld = () => behindAny().filter(songsInFirmware);   // behind, and kept back for their songs
export function updateAll() { updateSticks(behindLatest().map((st) => st.id)); }

// Only the batch plan is persisted. After a reload, inspect the installation
// already underway and wait for a person to resume the remaining IDs.
const BATCH_KEY = 'sticks.firmware.plan.v1';
function readPlan() {
  try {
    const p = JSON.parse(localStorage.getItem(BATCH_KEY));
    if (p && typeof p.version === 'string' && typeof p.channel === 'string' &&
        Array.isArray(p.ids) && p.ids.length && p.ids.length <= 32 &&
        p.ids.every(id => typeof id === 'string') && new Set(p.ids).size === p.ids.length) return p;
  } catch { /* unavailable or malformed storage */ }
  return null;
}
// An update is running: also in the moments between two sticks, when none is the current one.
export const updating = () => !!S.ota && !['picked', 'waiting', 'finished'].includes(S.ota.stage);
export const pendingUpdate = () => !!readPlan();
function rememberPlan(o) {
  const plan = o ? {
    version: o.version, channel: S.fw.channel, ids: o.ids, names: o.names,
    done: o.done, failed: o.failed, cut: o.cut, fileName: o.name || ''
  } : null;
  try { localStorage.setItem(BATCH_KEY, JSON.stringify(plan)); }
  catch { if (o) o.volatile = true; }
}
const installing = i => i && ['downloading','installing','done'].includes(i.state);
function batch(ids, version) {
  return { version, name: '', ids: [...ids], names: Object.fromEntries(ids.map(id => [id, anyById(id)?.name || id])),
    queue: [...ids], current: null, pct: 0, stage: 'waiting', done: [], failed: [], cut: [] };
}
function recoverPlan() {
  if (S.ota) return;
  const saved = readPlan();
  const p = saved && saved.channel === S.fw.channel ? saved : null;
  const busy = everyOnline().find(st => {
    const i = fwInfo.get(st.id);
    return i?.latest?.version && installing(i) && cmpVer(i.fw || st.fw, i.latest.version) < 0;
  });
  if (!p && !busy) return;
  if (p && !p.ids.some(anyById)) return;
  const o = S.ota = p ? batch(p.ids, p.version) : batch([busy.id], fwInfo.get(busy.id).latest.version);
  if (p) {
    o.name = p.fileName || '';
    o.names = { ...o.names, ...p.names };
    o.queue = p.ids.filter(id => {
      const info = anyById(id)?.online && fwInfo.get(id);
      if (info?.fw && o.version && cmpVer(info.fw, o.version) >= 0 || !info && p.done?.includes(id)) {
        o.done.push(id);
        return false;
      }
      if (p.failed?.includes(id) && !installing(info)) {
        o.failed.push(id);
        if (p.cut?.includes(id)) o.cut.push(id);
        return false;
      }
      return true;
    });
  }
  if (busy && o.queue.includes(busy.id) && fwInfo.get(busy.id).latest.version === o.version) {
    o.queue = o.queue.filter(id => id !== busy.id);
    resumeUpdate(busy, fwInfo.get(busy.id), o);
  } else finishBatch(o);
}
function finishBatch(o) {
  o.current = null;
  o.stage = o.queue.length ? 'waiting' : 'finished';
  rememberPlan(o.queue.length ? o : null);
  emit('ota');
}
function canInstall(id, version) {
  const st = anyById(id), i = fwInfo.get(id);
  return st?.online && knownSongs(i) && !installing(i) && i.state !== 'checking' && i.sigCheck !== false && i.fw && cmpVer(i.fw, version) < 0 && cmpVer(st.fw, version) < 0 &&
    onChannel(st) && !songsInFirmware(st) && (i.latest?.version === version || fwFile?.version === version);
}
export function resumable() {
  const o = S.ota;
  if (!o || o.stage !== 'waiting' || S.fw.checking || paused() || !connected()) return [];
  if (o.name) return o.file ? o.queue.filter(id => anyById(id)?.online) : [];
  if (S.fw.latest?.version !== o.version) return [];
  return o.queue.filter(id => canInstall(id, o.version));
}
export function resumeBatch() {
  const ids = resumable();
  if (!ids.length) return;
  const o = S.ota;
  if (o.file) nextUpdate();
  else runUpdates(o);
}
export function updateSticks(ids) {
  const f = S.fw;
  if (!f.latest || paused() || !connected() || f.checking || (S.ota && S.ota.stage !== 'finished')) return;
  const list = [...new Set(ids)].filter(id => canInstall(id, f.latest.version));
  list.sort((a, b) => (a === S.self) - (b === S.self));
  if (!list.length) return;
  S.ota = batch(list, f.latest.version);
  rememberPlan(S.ota);
  runUpdates(S.ota);
}

// How long a running update waits for a stick, or for the connection, that went missing. Counted in
// turns of the loop: a phone that sleeps doesn't use them up. After a longer absence than AWAY_MS
// nothing starts without a tap (Resume): somebody may be using the sticks by then.
const MISSING_TURNS = 45, AWAY_MS = 10 * 60000;

// A stick that dropped off for a moment lost its saved status (patch): ask it again, or it would be
// passed over for the rest of the update.
async function askAgain(o) {
  for (const id of [...o.queue]) {
    const st = anyById(id), had = fwInfo.get(id);
    if (!st?.online || (had && had.state !== 'checking')) continue;
    const info = await readUpdate(st, false);
    if (S.ota !== o) return null;
    if (!info || !st.online) continue;
    fwInfo.set(id, info);
    st.fw = info.fw;
    if (cmpVer(info.fw, o.version) >= 0) {        // updated meanwhile, from another phone for instance
      o.queue = o.queue.filter(x => x !== id);
      o.done.push(id);
      rememberPlan(o);
      emit('ota');
    } else if (canInstall(id, o.version)) return id;
  }
  return null;
}

// The waits below go by the clock, and the clock runs on while the phone sleeps: they can be over the
// moment the page wakes. So the stick itself is asked before it is said to have failed.
async function hasVersion(o, st, v) {
  for (let turn = 0; S.ota === o && turn < MISSING_TURNS; turn++) {
    const s = await getJson(stickUrl(st, '/api/update'), {}, 3000);
    if (s?.fw === v) {
      st.fw = v;
      o.cut = o.cut.filter(id => id !== st.id);
      return true;
    }
    if (s?.fw && !installing(s)) return false;
    await wait(1000);
  }
  return false;
}

async function runUpdates(o) {
  let missing = 0, seen = Date.now();
  const here = new Set(o.queue.filter(id => anyById(id)?.online));   // a stick that was off from the start is not waited for
  const known = id => { const i = anyById(id)?.online && fwInfo.get(id); return !!i && i.state !== 'checking'; };
  o.stage = 'looking';
  emit('ota');
  while (S.ota === o && o.queue.length && !paused() && missing < MISSING_TURNS) {
    const ready = () => connected() ? o.queue.find(q => canInstall(q, o.version)) : null;
    const id = ready() || (connected() ? await askAgain(o) : null);
    if (S.ota !== o) return;
    if (Date.now() - seen > AWAY_MS) break;
    seen = Date.now();
    if (!id || !connected() || paused()) {
      if (connected() && !o.queue.some(q => here.has(q) && !known(q))) break;
      missing++;
      o.current = null; o.stage = 'looking';
      emit('ota');
      await wait(1000);
      continue;
    }
    missing = 0;
    o.queue = o.queue.filter(x => x !== id);
    const st = anyById(id);
    o.current = id; o.pct = 0;
    st.updating = true;
    const ok = await updateOne(o, st) || await hasVersion(o, st, o.version);
    st.updating = false;
    if (S.ota !== o) return;
    (ok ? o.done : o.failed).push(id);
    o.current = null; o.stage = 'looking';
    rememberPlan(o);
  }
  if (S.ota !== o) return;
  finishBatch(o);
  checkUpdates();
}

// Follows a stick that is installing a build it downloaded itself, asking once a second. The stick
// restarts within a few seconds of "done", often before three questions go unanswered, so what ends
// this is the stick reporting the new version. true: on the new version. 'failed': it said so.
// 'gone': it left or the wait ran out, and backOn decides.
async function watchStick(o, st, v) {
  const t0 = Date.now();
  let quiet = 0, left = false, wrote = false;
  while (S.ota === o && Date.now() - t0 < 300000) {
    await wait(1000);
    const s = await getJson(stickUrl(st, '/api/update'), {}, 3000);
    if (!s) {
      // gone. After the build was written it is restarting; before that the download was cut short
      left = true;
      if (++quiet >= 3 && wrote) break;
      if (quiet >= 60) return 'cut';
      continue;
    }
    quiet = 0;
    if (s.fw === v && st.online) { st.fw = v; return true; }                     // back on the new version
    if (s.state === 'downloading') { o.stage = 'downloading'; o.pct = s.pct || 0; emit('ota'); }
    else if (s.state === 'installing') { wrote = true; o.stage = 'installing'; o.pct = 100; emit('ota'); }
    else if (s.state === 'done') { wrote = left = true; o.stage = 'restarting'; o.pct = 100; emit('ota'); }
    else if (s.state === 'failed') return 'failed';
    else if (left) return wrote ? 'gone' : 'cut';                   // back, and not on the new version
  }
  return 'gone';
}

// The page was opened or reloaded while a stick was already updating: the Update screen picks it up
// and follows it to the end, instead of offering the update a second time.
function resumeUpdate(st, info, o) {
  const v = info.latest.version;
  o.current = st.id;
  o.stage = info.state === 'done' ? 'restarting' : info.state;
  o.pct = info.state === 'downloading' ? info.pct || 0 : 100;
  rememberPlan(o);
  st.updating = true;
  emit('ota');
  (async () => {
    const how = await watchStick(o, st, v);
    if (how === 'cut') o.cut.push(st.id);
    const ok = how === true || (how === 'gone' && await backOn(o, st, v)) || await hasVersion(o, st, v);
    st.updating = false;
    if (S.ota !== o) return;
    (ok ? o.done : o.failed).push(st.id);
    finishBatch(o);
    checkUpdates();
  })();
}

async function updateOne(o, st) {
  const v = o.version, info = fwInfo.get(st.id);
  const self = info && info.latest && info.latest.version === v && info.state !== 'failed';
  if (self) {
    // the stick downloads it itself
    o.stage = 'downloading'; emit('ota');
    const r = await postJson(stickUrl(st, '/api/update'), { action: 'install' });
    if (!r?.ok) {
      // A lost acknowledgement does not mean the install failed. Never send
      // a second image while the first may be downloading or restarting.
      const state = await getJson(stickUrl(st, '/api/update'));
      if (state?.fw === v) return true;
      if (!installing(state) || state.latest?.version !== v) return false;
    }
    const how = await watchStick(o, st, v);
    if (how === true) return true;
    if (how === 'failed') return sendFromPhone(o, st);
    if (how === 'cut') { o.cut.push(st.id); return false; }         // nothing was installed
  } else {
    const sent = await sendFromPhone(o, st, true);
    if (!sent) return false;
  }
  return backOn(o, st, v);
}

// Sends the saved build to the stick (POST /api/ota with its signature). Resolves when sent.
function sendFromPhone(o, st, last) {
  if (!fwFile?.sig || fwFile.version !== o.version) return Promise.resolve(false);
  return new Promise((res) => {
    o.stage = 'uploading'; o.pct = 0; emit('ota');
    const xhr = new XMLHttpRequest();
    // the signature goes as base64url: the stick does not undo %-escapes in the address
    const sig = String(fwFile.sig || '').replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
    xhr.open('POST', stickUrl(st, `/api/ota?v=${encodeURIComponent(o.version)}&sig=${sig}`));
    xhr.setRequestHeader('Content-Type', 'application/octet-stream');
    xhr.upload.onprogress = (e) => { if (S.ota === o && e.lengthComputable) { o.pct = (e.loaded / e.total) * 100; emit('ota'); } };
    // sent: the stick is still writing it
    xhr.upload.onload = () => { if (S.ota === o) { o.stage = 'installing'; o.pct = 100; emit('ota'); } };
    xhr.onerror = () => res(false);
    xhr.onload = () => {
      if (xhr.status !== 200) { res(false); return; }
      o.pct = 100; o.stage = 'restarting'; emit('ota');
      res(last ? true : backOn(o, st, o.version));
    };
    xhr.send(fwFile.buf);
  });
}

// Waits for the stick to come back. Back on the new version: done. Back on the old one: the new
// build failed to start and the stick went back by itself (it can take three starts, so allow 2 min).
async function backOn(o, st, v) {
  o.stage = 'restarting'; emit('ota');
  const t0 = Date.now();
  let gone = false;
  while (S.ota === o && Date.now() - t0 < 120000) {
    await wait(500);
    if (!st.online) gone = true;
    if (st.online && st.fw === v) return true;
    // the stick's own answer counts too: the list of sticks can lag behind a quick restart
    if ((Date.now() - t0) % 2000 < 500) {
      const s = await getJson(stickUrl(st, '/api/update'), {}, 2000);
      if (s && s.fw === v) { st.fw = v; return true; }
    }
    if (gone && st.online && st.fw && st.fw !== v && Date.now() - t0 > 20000) {
      const s = await getJson(stickUrl(st, '/api/update'), {}, 3000);
      if (s && s.rolledBack) {
        if (!S.fw.rolledBack.some((r) => r.id === st.id)) S.fw.rolledBack.push({ id: st.id, version: s.rolledBack });
        emit('fw');
        return false;
      }
      if (s && s.fw && s.fw !== v && s.state !== 'installing' && s.state !== 'done' && Date.now() - t0 > 40000) return false;
    }
  }
  return false;
}

// ---------- per-frame preview ----------

let T = 0, real = 0, syncAmt = 0, resyncSoon = false;

// ---------- beats ----------
// The last four beats the listening stick sent, newest first: when they arrived (performance.now())
// and how strong they were. beatCount is the stick's own count when the message carries one.
const beatAt = [-1e9, -1e9, -1e9, -1e9], beatLv = [0, 0, 0, 0];
const phrase = [0, 0, 0, 0];  // Refrain keeps the opening four beats through the reply
let beatCount = 0;
function onBeat(m) {
  const now = performance.now(), n = Number.isFinite(m.n) ? m.n : beatCount + 1;
  const step = (n - 1) & 7, level = m.level == null ? 1 : clamp(Number(m.level) || 0);
  if (!step || now - beatAt[0] > 3000 || n < beatCount) phrase.fill(0);
  if (step < 4) phrase[step] = level;
  beatAt.pop(); beatAt.unshift(now);
  beatLv.pop(); beatLv.unshift(level);
  beatCount = n;
}
// What the music effects in the previews see this frame: bn, ba (seconds, newest first, 99 = none)
// and bl, as in the effect context. With no real beat in the last 3 s the previews use a made-up
// steady beat at 2 per second instead (made = true), so the tiles and drawings show what the effect
// does. The real beats above are never changed by it.
export const beats = { bn: 0, ba: [99, 99, 99, 99], bl: [0, 0, 0, 0], phrase: [0, 0, 0, 0], made: false };
function fillBeats(now) {
  const b = beats;
  if (now - beatAt[0] < 3000) {
    b.made = false; b.bn = beatCount;
    for (let j = 0; j < 4; j++) { b.ba[j] = beatAt[j] > -1e8 ? Math.min(99, (now - beatAt[j]) / 1000) : 99; b.bl[j] = beatLv[j]; b.phrase[j] = phrase[j]; }
  } else {
    const x = now / 500, n = Math.floor(x);
    b.made = true; b.bn = n;
    const start = n - ((n - 1) & 7);
    for (let j = 0; j < 4; j++) {
      b.ba[j] = (x - n + j) * 0.5;
      b.bl[j] = 0.65 + 0.35 * hash(n - j, 5, 77);
      b.phrase[j] = 0.65 + 0.35 * hash(start + j, 5, 77);
    }
  }
}
// The level multiplier for the other effects while Audio is on: a short rise, then an easy fall.
function beatShape(age) { return age < 0 ? 0 : age < 0.04 ? age / 0.04 : Math.exp(-(age - 0.04) * 5); }

const offsets = Array.from({ length: 16 }, (_, k) => 0.35 + hash(k, 3, 9) * 2.6);
const ec = { t: 0, k: 0, gx: 0, gn: 1, color: null, reduced: false, bn: 0, ba: beats.ba, bl: beats.bl, phrase: beats.phrase, wall: -1 };
const o1 = [0, 0, 0], o2 = [0, 0, 0];
// The controller broadcasts test mode, not individual pixels. All
// preview clients derive the same colors and gaps from the same roster.
const orderPalette = [
  ['Cyan',   [0, .82, 1],    '#41eaff'],
  ['Yellow', [1, .84, 0],    '#ffe100'],
  ['Pink',   [1, 0, .44],    '#ff58a3'],
  ['Green',  [.08, 1, .06],  '#6dff68'],
  ['Violet', [.41, .04, 1],  '#b493ff'],
  ['Orange', [1, .22, 0],    '#ff8a35'],
];
// Seven different arrangements of three dark bands. The first three put
// one break high, in the middle or low. Six hues × seven masks covers 32
// sticks without repeating a pair. Patterns don't depend on color vision.
const bandMasks = [1, 2, 4, 5, 3, 6, 7];
const bandCenters = [.76, .5, .24]; // bottom to top coordinates
const orderMarks = Array.from({ length: orderPalette.length * bandMasks.length }, (_, rank) => {
  const [name, rgb, ink] = orderPalette[rank % orderPalette.length];
  const mask = bandMasks[rank % bandMasks.length];
  const pixels = new Float32Array(N*3);
  for (let i=0; i<N; i++) {
    const y = (i+.5)/N;
    if (bandCenters.some((c, bit) => (mask & (1<<bit)) && Math.abs(y-c) < .049)) continue;
    for (let k=0; k<3; k++) pixels[i*3+k] = rgb[k] * .46;
  }
  return {name, ink, pixels};
});
function lineupMark(rank) { return orderMarks[rank % orderMarks.length]; }

export let beatLevel = 0;
const cues = []; // overlapping pad triggers, bounded even during rapid taps
const WARM = [1, 0.85, 0.6];

// Count matching participants, ignoring offline and dark sticks. Explicit overrides
// (even with the same effect ID as the group) perform on a separate line.
export function effectLine(st) {
  const own = st.own.effect;
  return S.sticks.filter((s) => s.online && !isOff(s) && s.own.effect === own);
}

// Follow the controller's local minutes. The receiving phone may use a different zone.
// Without a clock the renderer keeps its built-in daytime fallback.
function readSky(c, now) {
  const clock = S.clock;
  c.wake = clock?.wake ?? -1;
  c.bed = clock?.bed ?? -1;
  c.tick = real % 4096;
  c.wall = c.day = -1;
  if (!clock?.known || clock.minutes == null) return;
  const base = clock.minutes + ((clock.now || 0) % 60) / 60;
  const elapsed = (now - clock.received) / 60000;
  c.wall = (base + elapsed) % 1440;
  // The weather changes at dawn. Older firmware lacks a day number.
  const utc = (clock.now || Date.now() / 1000) / 60;
  const day = clock.day ?? Math.round((utc - base) / 1440);
  c.day = day + Math.floor((base + elapsed) / 1440) - (c.wall < (c.wake >= 0 ? c.wake : 420) - 30 ? 1 : 0);
}

export function step(dt) {
  const reduced = reducedMotion.matches;
  real += dt;
  const slow = reduced ? 0.45 : 1;
  T += dt * S.group.speed * slow;
  if (S.syncTest) syncElapsed += dt * slow;

  const target = S.sync ? 0 : 1;
  if (syncAmt !== target) {
    const prev = syncAmt;
    syncAmt = target > syncAmt ? Math.min(1, syncAmt + dt / 1.1) : Math.max(0, syncAmt - dt / 0.7);
    if (prev > 0 && syncAmt === 0 && resyncSoon) { resyncSoon = false; for (const s of online()) s.comets.push({ p: -0.04, v: 1.15, r: 1, g: 0.85, b: 0.6 }); }
  }

  const now = performance.now();
  fillBeats(now);
  readSky(ec, now);
  let beat = 1;
  if (S.audio) {
    // the listening stick sends each beat; the other effects swell with it and fall away between
    const env = beatLv[0] * beatShape((now - beatAt[0]) / 1000);
    beatLevel = env;
    beat = reduced ? 0.8 + 0.2 * env : 0.45 + 0.55 * env;
  } else beatLevel = 0;

  const someoneBlinks = S.sticks.some((s) => s.blink > 0);
  const count = S.sticks.length;
  for (let i = cues.length-1; i >= 0; --i) {
    const cue = cues[i];
    cue.e += dt;
    if (cue.e > cueLength(cue.kind, count)) cues.splice(i,1);
  }

  S.sticks.forEach((st, index) => {
    const e = eff(st);
    const fx = EFFECT_BY_ID[e.effect] || EFFECT_BY_ID.rainbow;
    if (st.fx !== fx) { st.fxPrev = st.fx || fx; st.fx = fx; st.mix = 0; }
    st.mix = Math.min(1, st.mix + dt / 0.5);
    st.tOwn += dt * e.speed * slow;

    if (st.boot !== null && st.boot < 10) { st.boot += dt; st.power = clamp((st.boot - 0.3) / 0.9); }
    if (!st.online) st.power = Math.max(0, st.power - dt * 2.5);

    if (!reduced) { st.wobV += (-80 * st.wob - 7 * st.wobV) * dt; st.wob += st.wobV * dt; } else { st.wob = 0; st.wobV = 0; }

    let g = Math.pow(e.brightness, 1.1) * (st.fx.group === 'audio' ? 1 : beat);   // the music effects follow the beats themselves
    if (isOff(st)) g = 0;
    if (someoneBlinks && st.blink <= 0) g *= 0.25;         // the others dim while one stick identifies itself
    st.gain += (g - st.gain) * Math.min(1, dt * 14);

    let t = 'speed' in st.own ? st.tOwn : T;
    // with Sync off the sticks drift apart a little; the drift holds still too at speed 0
    st.drift = st.drift === undefined ? real : st.drift + (e.speed > 0 ? dt : 0);
    if (syncAmt > 0) t += syncAmt * (offsets[st.num % 16] + 0.7 * Math.sin(st.drift * 0.37 + st.num * 1.93));
    const line = effectLine(st);
    ec.t = t; ec.k = Math.max(0, st.num - 1); ec.gn = Math.max(1, line.length);
    ec.gx = ec.gn > 1 ? Math.max(0, line.indexOf(st)) / (ec.gn - 1) : 0.5;
    ec.color = colorRGB(e.color); ec.reduced = reduced; ec.bn = beats.bn;

    const col = st.col, s = st.s, p = st.gain * st.power;
    const A = st.fx.fn, B = st.fxPrev.fn, mix = st.mix;

    if (S.lineup && !st.online) {
      col.fill(0);
    } else if (st.blink > 0) {
      // identify: three warm-white flashes, well under 3 Hz
      st.blink -= dt;
      const ph = ((3 - st.blink) * (reduced ? 1 : 1.5)) % 1;
      const v = S.lineup ? (reduced || (3-st.blink)%1 < .62 ? 1 : 0) : (ph < .5 ? 1 : .04);
      for (let i = 0; i < N; i++) { const j = i * 3; col[j] = v; col[j + 1] = v * 0.95; col[j + 2] = v * 0.8; }
      if (st.blink <= 0) emit('blink', null);
    } else if (st.updating) {
      // firmware update: a fixed progress pattern
      const pct = S.ota ? S.ota.pct / 100 : 0;
      for (let i = 0; i < N; i++) { const j = i * 3; const v = s[i] < pct ? 0.8 : 0.03; col[j] = 0; col[j + 1] = v * 0.75; col[j + 2] = v; }
    } else if (st.stream) {
      // in the show: the app cannot know what the sticks show, so it draws a quiet, even light
      const v = 0.1 * st.power;
      for (let i = 0; i < N; i++) { const j = i * 3; col[j] = v; col[j + 1] = v * 0.95; col[j + 2] = v * 0.85; }
    } else if (S.lineup && st.online) {
      col.set(st.lineupMark.pixels);
      if (someoneBlinks) for (let j=0; j<col.length; j++) col[j] *= .045;
    } else {
      for (let i = 0; i < N; i++) {
        A(s[i], i, N, ec, o1);
        let r = o1[0], gg = o1[1], b = o1[2];
        if (mix < 1) { B(s[i], i, N, ec, o2); r = o2[0] + (r - o2[0]) * mix; gg = o2[1] + (gg - o2[1]) * mix; b = o2[2] + (b - o2[2]) * mix; }
        const j = i * 3;
        col[j] = r * p; col[j + 1] = gg * p; col[j + 2] = b * p;
      }
    }

    for (const c of st.comets) {
      c.p += c.v * dt;
      if (S.lineup && (!st.online || someoneBlinks)) continue;
      const tail = 0.34;
      const i0 = Math.max(0, Math.floor((c.p - tail) * N)), i1 = Math.min(N - 1, Math.ceil(c.p * N));
      for (let i = i0; i <= i1; i++) {
        const d = c.p - s[i];
        if (d < 0 || d > tail) continue;
        let w = 1 - d / tail; w = w * w * w * 1.25;
        const j = i * 3;
        col[j] += c.r * w; col[j + 1] += c.g * w; col[j + 2] += c.b * w;
        if (d < 0.03) { const h = (1 - d / 0.03) * 0.9; col[j] += h; col[j + 1] += h; col[j + 2] += h; }
      }
    }
    if (st.comets.length && st.comets[0].p > 1.4) st.comets = st.comets.filter((c) => c.p <= 1.4);

    if (st.online && !st.stream && !st.updating && !S.lineup && st.blink<=0) {
      const on = !isOff(st);
      const hit = (on || S.live.playing) ? liveDeck.frame(now, index, count, N, ec.color) : null;
      const addCue = on && cues.length;
      const color = ec.color || WARM;
      if(hit || addCue) for(let i=0;i<N;i++){
        const j=i*3;
        o1[0]=col[j];o1[1]=col[j+1];o1[2]=col[j+2];
        if(addCue) for (const cue of cues) cuePixel(cue.kind, cue.e, s[i], index, count, color, o1);
        if(hit) hit(o1,s[i],i);
        for(let k=0;k<3;k++) col[j+k]=o1[k];
      }
    }
    if (S.syncTest && st.online && !st.updating && !S.lineup && !st.stream && !S.live.playing) {
      ec.t = syncElapsed;
      ec.color = colorRGB(S.group.color);
      const gain = Math.max(.35, S.group.brightness);
      for (let i = 0; i < N; i++) {
        EFFECT_BY_ID.insync.fn(s[i], i, N, ec, o1);
        for (let k = 0; k < 3; k++) col[i*3+k] = gain * o1[k];
      }
    }
    const seg = st.seg; seg.fill(0);
    const per = N / SEG;
    for (let i = 0; i < N; i++) {
      const q = Math.min(SEG - 1, Math.floor(i / per)) * 3, j = i * 3;
      seg[q] += col[j]; seg[q + 1] += col[j + 1]; seg[q + 2] += col[j + 2];
    }
    for (let q = 0; q < SEG * 3; q++) seg[q] /= per;
  });
}

// Preview the line that would play if a tile were tapped. An explicit selection
// wakes the selected sticks. On a group change, individual "off" settings survive.
export function previewTargets() {
  const picked = targets();
  if (S.target.size) return picked;
  const playing = picked.filter((s) => s.own.on !== false);
  return playing.length ? playing : picked;
}

const pe = {};
export function previewStrip(st, index, count, color) {
  Object.assign(pe, ec);
  pe.t = st && 'speed' in st.own ? st.tOwn : T;
  pe.k = st ? Math.max(0, st.num - 1) : index;
  pe.gn = count;
  pe.gx = count > 1 ? index / (count - 1) : 0.5;
  pe.color = color;
  pe.bn = beats.bn;
  return pe;
}
