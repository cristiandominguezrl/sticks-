// Live player for songs with light cues stored in the firmware.
// The phone starts a song with {t:"show", song, pos, lead}; every stick then plays it by itself on
// the shared clock, so the phone may lock. Each score can follow a recording here or start
// in Lights only mode for an external player. Audio availability is separate from score availability.
//
// Keep song order and exclusions in localStorage.
// Audio follows the song list until a manual start is needed. Recordings are marked offline only
// after an IndexedDB readback. The lock screen and a headset drive it through the
// Media Session API. Re-syncs come from the audio element's own events, the 2 s timer (throttled
// in the background), coming back to the page, and the socket reconnecting.
//
// Crossfade (a setting, Off by default): the two audio elements are routed through Web Audio gain
// nodes only once it is turned on, because on iOS an element routed through an AudioContext can go
// silent when the phone locks. A fade needs the page visible and the context running; otherwise the
// next song starts as the last one ends, as without it. The lights change song at the fade's middle.
import * as store from './store.js';
import { chosenPads } from './pad-layout.js';
import { S } from './store.js';
import { recordingDatabase, readLivePreference } from './live-storage.js';

const $ = (sel, root = document) => root.querySelector(sel);
const DELAY_KEY = 'sticks.live.delay';
const SONGS_KEY = 'sticks.live.songs';
const FADE_KEY = 'sticks.live.fade';
const RESYNC_MS = 2000;
const lightOnly = new Set();
const catalogue = () => JSON.stringify(S.live.songs.map(s => s.id));
let audioPanel = false, optionId = null, focusReturn = null, removingCopy = false;
let requestId = 0, owner = null, lastStatus = '';
let replaceId = null, checking = false, checked = false;
const saving = new Set(), problems = new Map();
let undoNext = null;
const lightsFor = (id) => lightOnly.has(id) || !files.has(id);
const allowLive = () => !window.dispatchEvent || window.dispatchEvent(new Event('beforelive', { cancelable: true }));


const files = new Map();      // song id -> { name, blob, fromDb }; blob is null until read from IndexedDB
let order = [];               // every song id ever seen, in playback order
let out = new Set();          // ids excluded from Songs
let cur = null;               // song id loaded into the audio element
let curUrl = null;
let switching = false;        // a new src is loading: its pause/emptied events are not the user's
let manual = null;            // { id, start }: song started for music elsewhere; start = performance.now() at song time 0
let lastSent = 0;             // performance.now() of the last show sent for the audio here
let last = {};                // { song, pos, lead } of that message
let stopOwed = false;         // a stop could not be sent while the socket was down
let editing = false;
let dragging = false;
let listKey = '';
let view = null;              // Defaults to pads when the controller supports them.
let chain = [];               // songs put after the playing one with Add next, in press order
let added = { id: null, t: 0 };   // the row that just got Add next, for its moment of feedback
let deck = 0;                 // which of the two audio elements plays the current song
let fading = null;            // a crossfade in progress
let ctx = null;               // the AudioContext, made only when crossfade is turned on
const gains = new Map();      // audio element -> GainNode

const decks = () => [$('[data-live-audio]'), $('[data-live-audio2]')];
const audio = () => decks()[deck];
let sessionFade, sessionDelay;
const fadeMs = () => { const v = Number(sessionFade ?? readLivePreference(FADE_KEY)); return v === 3000 || v === 6000 ? v : 0; };
const lead = () => {
  const delay = sessionDelay ?? readLivePreference(DELAY_KEY);
  return delay !== null && Number.isFinite(Number(delay)) ? Number(delay) : 180;
};
const songById = (id) => S.live.songs.find((s) => s.id === id);
const esc = (t) => String(t).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const norm = (t) => String(t).toLowerCase().normalize('NFD').replace(/[̀-ͯ]/g, '').replace(/[^a-z0-9]/g, '');
function clock(ms) {
  if (ms == null || !Number.isFinite(ms) || ms < 0) ms = 0;
  const s = Math.floor(ms / 1000);
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
}
const icon = (d) => `<svg viewBox="0 0 24 24" aria-hidden="true"><path d="${d}"/></svg>`;

// ---------- song order ----------

function loadSongs() {
  try {
    const q = JSON.parse(readLivePreference(SONGS_KEY) || 'null');
    if (q && Array.isArray(q.order)) order = [...new Set(q.order.filter((x) => typeof x === 'string'))];
    if (Array.isArray(q?.lights)) for (const id of q.lights) if (typeof id === 'string') lightOnly.add(id);
    if (q && Array.isArray(q.out)) out = new Set(q.out.filter((x) => typeof x === 'string'));
    if (Array.isArray(q?.fav)) fav = new Set(q.fav.filter((x) => typeof x === 'string'));
  } catch (e) { /* a broken entry: start from the song list */ }
}
function saveSongs() {
  try { localStorage.setItem(SONGS_KEY, JSON.stringify({ order, out: [...out], lights: [...lightOnly], fav: [...fav] })); } catch (e) { /* storage full or off */ }
}
// songs new to this phone go to the end; ids the sticks no longer have keep their place
function mergeSongs() {
  let added = false;
  for (const s of S.live.songs) if (!order.includes(s.id)) { order.push(s.id); added = true; }
  if (added) saveSongs();
  if (wired && S.live.songs.length && !checking && checked !== catalogue()) verifyFiles();
}
// favorites are kept on this phone; with the Favorites list showing, next and previous stay inside it
let fav = new Set();
let favOnly = false;
const shownSongs = () => (favOnly && !editing ? includedSongs().filter((id) => fav.has(id)) : includedSongs());
const includedSongs = () => order.filter((id) => songById(id) && !out.has(id));
const outList = () => order.filter((id) => songById(id) && out.has(id));
// Every score is playable on its own. Only start an automatic transition to local audio.
const playable = (id) => !!(songById(id) && !out.has(id));

// the next (dir 1) or previous (dir -1) included score, after `from`
function step(from, dir) {
  const q = order;
  let i = from == null ? (dir > 0 ? -1 : q.length) : q.indexOf(from);
  if (i < 0 && from != null) i = dir > 0 ? -1 : q.length;
  // Preserve playback through an incompletely downloaded set. A deliberate lights-only
  // selection or an Add next request still gets its exact place in line.
  let fallback = null;
  for (i += dir; i >= 0 && i < q.length; i += dir) {
    const id = q[i];
    if (!playable(id)) continue;
    if (favOnly && !fav.has(id) && !chain.includes(id)) continue;
    if (files.has(id) || lightOnly.has(id) || chain.includes(id)) return id;
    fallback ??= id;
  }
  return fallback;
}

function move(id, dir) {
  const q = includedSongs(), i = q.indexOf(id), j = i + dir;
  if (i < 0 || j < 0 || j >= q.length) return;
  const a = order.indexOf(id), b = order.indexOf(q[j]);
  order[a] = q[j]; order[b] = id;
  resetChain();
  saveSongs();
  prefetch();
}

function resetChain() {
  chain = [];
  clearUndo();
}
function clearUndo() {
  undoNext = null;
  added = { id:null, t:0 };
}
function undoInsertion() {
  if (!undoNext) return;
  ({ order, out, chain } = undoNext);
  clearUndo();
  saveSongs();
  prefetch();
}
function restoreAll() {
  const source = S.live.songs.map(s => s.id);
  order = [...source, ...order.filter(id => !songById(id))];
  for (const id of source) out.delete(id);
  resetChain();
  editing = false;
  saveSongs();
  prefetch();
}

// Add next: straight after the playing song, after the ones already added; with nothing playing, at the top.
function addNext(id) {
  const anchor = cur || (manual && manual.id) || null;
  if (id === anchor) return;
  if (!songById(id)) return;
  undoNext = { order: [...order], out: new Set(out), chain: [...chain] };
  out.delete(id);
  chain = chain.filter((x) => x !== id && order.includes(x) && !out.has(x));
  order = order.filter((x) => x !== id);
  const after = chain.length ? chain[chain.length - 1] : anchor;
  const i = after ? order.indexOf(after) : -1;
  if (i >= 0) order.splice(i + 1, 0, id);
  else { const firstIncluded = order.findIndex((x) => songById(x) && !out.has(x)); order.splice(Math.max(0, firstIncluded), 0, id); }
  chain.push(id);
  added = { id, t: performance.now() };
  const notice = added;
  setTimeout(() => { if (added === notice) { clearUndo(); renderList(); } }, 4200);
  saveSongs();
  prefetch();
}

// ---------- music files, kept in IndexedDB ----------

let dbp = null;
function db() {
  if (!dbp) {
    dbp = recordingDatabase(window.indexedDB, 'sticks-live').then(name => new Promise((res, rej) => {
      const r = indexedDB.open(name, 1);
      r.onupgradeneeded = () => { const d = r.result; d.createObjectStore('meta'); d.createObjectStore('data'); };
      r.onsuccess = () => res(r.result);
      r.onerror = () => rej(r.error);
      r.onblocked = () => rej(new Error('Database unavailable'));
    }));
    dbp.catch(() => { dbp = null; });
  }
  return dbp;
}
function tx(stores, mode, fn) {
  return db().then((d) => new Promise((res, rej) => {
    const t = d.transaction(stores, mode);
    const out = fn(...[].concat(stores).map((n) => t.objectStore(n)));
    t.oncomplete = () => res(out && 'result' in out ? out.result : undefined);
    t.onerror = t.onabort = () => rej(t.error);
  }));
}
// Verify each recording independently. An IndexedDB metadata row is not proof of a download.
async function readRecord(id, bytes) {
  const rec = await tx('data', 'readonly', data => data.get(id));
  if (!rec?.buf?.byteLength || (bytes && rec.buf.byteLength !== bytes)) throw new Error('Incomplete recording');
  return rec;
}

function checkAudio(blob) {
  // Inspect metadata without starting playback. Never silently save an unsupported recording.
  return new Promise((resolve, reject) => {
    const el = document.createElement('audio');
    const url = URL.createObjectURL(blob);
    const finish = ok => {
      clearTimeout(timeout);
      el.onloadedmetadata = el.onerror = null;
      el.removeAttribute('src');
      URL.revokeObjectURL(url);
      if (ok) resolve();
      else reject(new Error('Unreadable audio'));
    };
    const timeout = setTimeout(() => finish(false), 8000);
    el.preload = 'metadata';
    el.onloadedmetadata = () => finish(el.duration > 0 && Number.isFinite(el.duration));
    el.onerror = () => finish(false);
    el.src = url;
  });
}

async function verifyFiles(user = false) {
  if (checking) return;
  checking = true;
  const scan = catalogue();
  if (user) render();
  let meta = [];
  try { meta = await tx('meta', 'readonly', table => table.getAll()); }
  catch { /* No local storage. Session files can still be used. */ }
  for (const s of S.live.songs) {
    const {id} = s;
    const prior = files.get(id);
    if (saving.has(id) || prior?.session) continue;
    const m = meta.find(entry => entry?.id === id);
    let source;
    if (m) {
      try {
        const rec = await readRecord(id, m.bytes);
        // Older versions stored the file without inspecting media metadata.
        if (!m.checked || user) await checkAudio(new Blob([rec.buf], {type:rec.type}));
        source = { name:m.name, bytes:rec.buf.byteLength, blob:null, fromDb:true };
      } catch { /* Incomplete or unreadable recording. The score still works on its own. */ }
    }
    // An explicit file choice during a scan always wins.
    if (saving.has(id) || files.get(id) !== prior) continue;
    if (source) {
      problems.delete(id);
      files.set(id, source);
    } else {
      files.delete(id);
    }
  }
  checking = false;
  checked = scan;
  prefetch();
  render();
  if (user) store.toast('File check complete');
}

// Safari may refuse Blobs in IndexedDB. Store the bytes and validate the readback first.
async function storeFile(id, file) {
  if (saving.has(id)) return false;
  saving.add(id);
  problems.delete(id);
  render();
  let verified = false;
  try {
    if (!file) throw new Error('Choose a recording');
    await checkAudio(file);
    verified = true;
    const buf = await file.arrayBuffer();
    await tx(['meta','data'], 'readwrite', (meta, data) => {
      data.put({ buf, type:file.type || '' }, id);
      meta.put({ id, name:file.name, bytes:buf.byteLength, checked:true }, id);
    });
    await readRecord(id, buf.byteLength);
    files.set(id, { name:file.name, bytes:buf.byteLength, blob:file, fromDb:true });
    return true;
  } catch {
    if (verified) {
      files.set(id, { name:file.name, blob:file, session:true });
      problems.set(id, 'Available until reload. Check browser storage and retry.');
    } else {
      problems.set(id, 'Couldn’t read the recording. Choose another audio file.');
    }
    return false;
  } finally {
    saving.delete(id);
    prefetch();
    render();
  }
}

async function blobOf(id) {
  const e = files.get(id);
  if (!e) return null;
  if (e.blob) return e.blob;
  try {
    const rec = await readRecord(id, e.bytes);
    e.blob = new Blob([rec.buf], { type:rec.type });
    return e.blob;
  } catch {
    if (files.get(id) === e) {
      files.delete(id);
      problems.set(id, 'Saved file unavailable. Check files or choose it again.');
      render();
    }
    return null;
  }
}
// keep the playing song and the next one in memory, so a song can follow another with the phone locked
function prefetch() {
  const nx = step(manual?.id || cur, 1);
  for (const [id, e] of files) if (e.fromDb && e.blob && id !== cur && id !== nx) e.blob = null;
  if (nx && !lightsFor(nx)) blobOf(nx);
}

// A file belongs to the song whose id or title its name holds; the longest match wins.
async function matchFiles(list) {
  let missed = 0, failed = 0;
  for (const f of list) {
    const name = norm(f.name.replace(/\.[^.]+$/, ''));
    let best = null, bestLen = 0;
    for (const s of S.live.songs) {
      for (const key of [norm(s.id), norm(s.title)]) if (key && name.includes(key) && key.length > bestLen) { best = s; bestLen = key.length; }
    }
    if (!best) { missed += 1; continue; }
    if (!await storeFile(best.id, f)) failed++;
  }
  const msg = [];
  if (missed) msg.push(missed + ' unmatched');
  if (failed) msg.push(failed + ' not saved');
  store.toast(msg.length ? msg.join(' · ') + '. Tap the song to retry.' : 'Saved offline');
}

// ---------- talking to the sticks ----------

// The rest of the app can report and stop the active output without owning a second player.
function claimOutput() {
  owner = { groupId:S.groupId, groupName:S.groupName };
}
export function liveStatus() {
  const local = active();
  const id = local ? (manual?.id || cur) : S.live.playing ? S.live.song : null;
  if (!id) return null;
  return {
    id, title:songById(id)?.title || id, lightsOnly:!local || !!manual, local:!!local,
    ...(local && owner ? owner : {groupId:S.groupId, groupName:S.groupName}),
  };
}
function publishStatus() {
  const key = JSON.stringify(liveStatus());
  if (lastStatus === key) return;
  lastStatus = key;
  window.dispatchEvent?.(new Event('livechange'));
}
export function stopLive() {
  if (!wired) wire();
  stop();
}

function sendStop() {
  if (!store.connected()) {
    if (!owner) claimOutput();
    if (!stopOwed) store.toast('Disconnected. Stop will retry when the sticks reconnect.');
    stopOwed = true;
    return;
  }
  stopOwed = false;
  store.sendShow({ t: 'show', stop: true, group: owner?.groupId || S.groupId });
  owner = null;
}

// force: at once; otherwise at most every RESYNC_MS
function sync(force) {
  const a = audio();
  if (!cur || !a || a.paused || switching || a.readyState < 2) return;
  const now = performance.now();
  if (!force && now - lastSent < RESYNC_MS) return;
  if (!store.connected()) return;   // the music goes on; the reconnect re-syncs
  const pos = Math.round(a.currentTime * 1000);
  // seek, seeked and playing often come together: one message for them
  if (last.song === cur && last.lead === lead() && now - lastSent < 300 && Math.abs(pos - (last.pos + (now - lastSent))) < 30) return;
  lastSent = now;
  last = { song: cur, pos, lead: lead() };
  stopOwed = false;
  store.sendShow({ t: 'show', song: cur, pos, lead: lead(), group:owner?.groupId || S.groupId });
}

function resync() {
  if (cur && !audio().paused) sync(true);
  else if (manual && manual.paused == null) nudge(0);
  else if (stopOwed) sendStop();
}

// ---------- playing ----------

function start(id, pos = 0, advance = false) {
  if (!songById(id) || !allowLive()) return false;
  if (checking && !checked && !lightOnly.has(id) && !files.has(id)) {
    store.toast('Checking recordings. Choose Lights only to start without audio.');
    return false;
  }
  if (lightsFor(id) && !store.connected()) { store.toast('Reconnect to start the lights'); return false; }
  if (out.delete(id)) saveSongs();
  const ticket = ++requestId;
  const groupAtTap = S.groupId;
  if (fading) finishFade();
  if (advance) {
    clearUndo();
    chain = chain[0] === id ? chain.slice(1) : [];
  } else resetChain();
  if (lightsFor(id)) return playManual(id, pos);
  const e = files.get(id);
  if (e.blob) { begin(id, e.blob, pos); return true; }
  blobOf(id).then(b => {
    if (ticket !== requestId || groupAtTap !== S.groupId || !songById(id)) return;
    if (b && allowLive()) begin(id, b, pos);
    else if (!b) store.toast('Choose this recording again');
  });
  return true;
}

function begin(id, blob, pos) {
  const a = audio();
  manual = null;
  claimOutput();
  cur = id;
  switching = true;
  const g = gains.get(a);
  if (g) { g.gain.cancelScheduledValues(0); g.gain.value = 1; }
  if (curUrl?.startsWith('blob:')) URL.revokeObjectURL(curUrl);
  curUrl = typeof blob === 'string' ? blob : URL.createObjectURL(blob);
  a.src = curUrl;
  if (pos > 0) a.addEventListener('loadedmetadata', () => { a.currentTime = pos / 1000; }, { once: true });
  const ticket = requestId;
  a.play().catch(() => {
    if (ticket !== requestId || cur !== id) return;
    switching = false;
    sendStop();
    store.toast('Tap Play');
    render();
  });
  meta();
  prefetch();
  render();
}

function playManual(id, pos = 0) {
  if (!store.connected()) { store.toast('Reconnect to start the lights'); return false; }
  if (fading) finishFade();
  const a = audio();
  cur = null;
  switching = false;
  if (!a.paused) a.pause();
  if (curUrl?.startsWith('blob:')) URL.revokeObjectURL(curUrl);
  curUrl = null;
  position();
  claimOutput();
  manual = { id, start: performance.now() - pos, paused:null };
  stopOwed = false;
  store.sendShow({ t: 'show', song:id, pos, lead:lead(), group:owner.groupId });
  render();
  return true;
}

// +d: the lights come d ms later
function nudge(d) {
  if (!manual) return false;
  if (manual.paused != null) { manual.paused = Math.max(0, manual.paused - d); return true; }
  manual.start += d;
  if (!store.connected()) return false;
  store.sendShow({ t: 'show', song: manual.id, pos: Math.max(0, Math.round(performance.now() - manual.start)), lead: lead(), group:owner?.groupId || S.groupId });
  return true;
}

function play() {
  const a = audio();
  if (manual) {
    if (manual.paused != null && allowLive()) {
      if (lightsFor(manual.id)) playManual(manual.id, Math.round(manual.paused));
      else start(manual.id, Math.round(manual.paused));
    }
    return;
  }
  if (cur && a.paused && !a.ended && lightOnly.has(cur)) {
    start(cur, Math.round(a.currentTime * 1000));
    return;
  }
  if (cur && files.has(cur) && !a.ended) {
    if (a.paused && allowLive()) {
      claimOutput();
      a.play().catch(() => store.toast('Tap Play'));
    }
    return;
  }
  const first = step(null, 1);
  if (first) start(first, 0, true);
  else if (outList().length) {
    editing = false;
    view = 'songs';
    closeAudio();
    render();
    $('[data-live-action="restore"]').focus();
  } else store.toast('No scores available');
}
function pause() {
  if (manual) {
    if (manual.paused == null) {
      manual.paused = Math.max(0, performance.now() - manual.start);
      sendStop();
      render();
    }
    return;
  }
  if (fading) finishFade();
  const a = audio();
  if (cur && !a.paused) a.pause();
}
function toggle() {
  if (active()) pause(); else play();
}
function next() {
  if (fading) finishFade();
  const n = step(manual?.id || cur, 1);
  if (!n) return;
  if (fadeMs() && cur && !audio().paused && !lightsFor(n) && files.get(n)?.blob && fadeTo(n)) return;
  start(n, 0, true);
}
function prev() {
  if (fading) finishFade();
  if (now().t > 3000 && (cur || manual)) { seek(0); return; }
  const p = step(manual?.id || cur, -1);
  if (p) start(p); else if (cur || manual) seek(0);
}
function seek(ms) {
  ms = Math.max(0, ms);
  if (manual) {
    if (manual.paused != null) manual.paused = ms;
    else { manual.start = performance.now() - ms; nudge(0); }
    return;
  }
  if (fading) finishFade();   // a seek during a fade ends it on the incoming song
  const a = audio();
  if (!cur) return;
  a.currentTime = ms / 1000;
  if (!a.paused) { lastSent = 0; sync(true); }   // 'seeked' re-syncs again with the settled time
  position();
}

function stop() {
  ++requestId; // pending IndexedDB reads must not restart playback after Stop
  resetChain();
  releaseAll();
  if (fading) { if (fading.switched) finishFade(); else abortFade(); }
  const a = audio();
  manual = null;
  switching = false;
  cur = null;
  if (!a.paused) a.pause();
  if (curUrl?.startsWith('blob:')) URL.revokeObjectURL(curUrl);
  curUrl = null;
  sendStop();
  position();
  last = {};
  render();
}

// External playback has its own start button. Leave that score ready at zero.
function finishTrack() {
  const n = step(cur ?? manual?.id, 1);
  if (n && !lightsFor(n)) { start(n, 0, true); return; }
  const arm = n && (lightOnly.has(n) || chain[0] === n);
  stop();
  if (arm) {
    manual = { id:n, start:performance.now(), paused:0 };
    store.toast('Tap Play with the external track');
    render();
  }
}

// A lights-only song has no audio element to say it ended: the clock does. It stops Live,
// unless Add next put a song after it.
function endManual() { if (chain.length) finishTrack(); else stop(); }

// ---------- crossfade ----------

// a tenth of a second of silence, to let the second element play once from a tap
const SILENCE = (() => {
  const n = 800, b = new Uint8Array(44 + n), v = new DataView(b.buffer);
  const str = (o, t) => { for (let i = 0; i < t.length; i++) b[o + i] = t.charCodeAt(i); };
  str(0, 'RIFF'); v.setUint32(4, 36 + n, true); str(8, 'WAVEfmt '); v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, 1, true);
  v.setUint32(24, 8000, true); v.setUint32(28, 8000, true); v.setUint16(32, 1, true); v.setUint16(34, 8, true); str(36, 'data'); v.setUint32(40, n, true);
  b.fill(128, 44);
  let bin = ''; for (const x of b) bin += String.fromCharCode(x);
  return `data:audio/wav;base64,${btoa(bin)}`;
})();

// Called from a tap: makes the context, routes both elements through gains, wakes the spare one.
function graph() {
  if (!fadeMs()) return;
  const AC = window.AudioContext || window.webkitAudioContext;
  if (!AC) return;
  try {
    if (!ctx) {
      ctx = new AC();
      try { if (navigator.audioSession) navigator.audioSession.type = 'playback'; } catch (e) { /* not offered */ }
    }
    for (const el of decks()) {
      if (gains.has(el)) continue;
      const g = ctx.createGain();
      ctx.createMediaElementSource(el).connect(g).connect(ctx.destination);
      gains.set(el, g);
    }
    if (ctx.state !== 'running') ctx.resume().catch(() => {});
    const spare = decks()[1 - deck];
    if (!spare.getAttribute('src')) { spare.src = SILENCE; spare.play().then(() => spare.pause()).catch(() => {}); }
  } catch (e) { /* no fades on this phone */ }
}

// Turning crossfade off: fresh elements that are not routed, so nothing depends on Web Audio again.
function unroute() {
  if (!ctx) return;
  if (fading) finishFade();
  const old = audio(), was = !old.paused && !!cur, t = old.currentTime;
  const fresh = decks().map((el) => {
    const n = document.createElement('audio');
    n.preload = 'auto'; n.setAttribute('playsinline', ''); n.hidden = true;
    for (const k of Object.keys(el.dataset)) n.dataset[k] = el.dataset[k];
    return n;
  });
  const olds = decks();
  olds.forEach((el, i) => el.replaceWith(fresh[i]));
  fresh.forEach(wireEl);
  deck = 0;
  for (const el of olds) { el.pause(); el.removeAttribute('src'); el.load(); }
  gains.clear();
  ctx.close().catch(() => {});
  ctx = null;
  if (cur && curUrl) {
    const a = audio();
    a.src = curUrl;
    a.addEventListener('loadedmetadata', () => { a.currentTime = t; }, { once: true });
    if (was) { switching = true; a.play().catch(() => { switching = false; store.toast('Tap Play'); render(); }); }
  }
  render();
}

function canFade(id) {
  const e = files.get(id);
  return !!(fadeMs() && ctx && ctx.state === 'running' && decks().every((el) => gains.has(el)) && document.visibilityState === 'visible'
    && !manual && !fading && cur && e && e.blob && !lightsFor(id) && !audio().paused);
}

function curve(up) {
  const c = new Float32Array(33);
  for (let i = 0; i < c.length; i++) { const x = i / (c.length - 1); c[i] = up ? Math.sin(x * Math.PI / 2) : Math.cos(x * Math.PI / 2); }
  return c;
}

// Starts the next song on the spare element and fades across; false when it cannot (then start it plainly).
function fadeTo(id) {
  if (!canFade(id) || !allowLive()) return false;
  const out = audio(), inc = decks()[1 - deck], T = fadeMs() / 1000;
  const gOut = gains.get(out), gIn = gains.get(inc);
  const src = files.get(id).blob;
  const url = typeof src === 'string' ? src : URL.createObjectURL(src);
  gIn.gain.cancelScheduledValues(0); gIn.gain.value = 0;
  inc.src = url;
  fading = { id, out, inc, url, T, switched: false, timers: [], oldUrl: null };
  const f = fading;
  inc.play().then(() => {
    if (fading !== f) return;
    const t = ctx.currentTime;
    gOut.gain.cancelScheduledValues(0);
    gOut.gain.setValueCurveAtTime(curve(false), t, T);
    gIn.gain.cancelScheduledValues(0);
    gIn.gain.setValueCurveAtTime(curve(true), t, T);
    f.timers.push(setTimeout(midFade, T * 500), setTimeout(finishFade, T * 1000 + 60));
    render();
  }).catch(() => { if (fading === f) { abortFade(); start(id); } });
  return true;
}

// the middle of the fade: title, scrubber and lights go over to the incoming song
function midFade() {
  const f = fading;
  if (!f || f.switched) return;
  f.switched = true;
  deck = decks().indexOf(f.inc);
  f.oldUrl = curUrl;
  curUrl = f.url;
  clearUndo();
  chain = chain[0] === f.id ? chain.slice(1) : [];
  cur = f.id;
  lastSent = 0;
  sync(true);
  meta(); position(); prefetch(); render();
}

// ends a fade at once on the incoming song (pause, seek, next, hidden page) or at its natural end
function finishFade() {
  const f = fading;
  if (!f) return;
  f.timers.forEach(clearTimeout);
  if (!f.switched) midFade();
  fading = null;
  const gOut = gains.get(f.out), gIn = gains.get(f.inc);
  f.out.pause();
  f.out.removeAttribute('src');
  f.out.load();
  if (gOut) { gOut.gain.cancelScheduledValues(0); gOut.gain.value = 1; }
  if (gIn) { gIn.gain.cancelScheduledValues(0); gIn.gain.value = 1; }
  if (f.oldUrl?.startsWith('blob:')) URL.revokeObjectURL(f.oldUrl);
  render();
}

function abortFade() {
  const f = fading;
  if (!f) return;
  f.timers.forEach(clearTimeout);
  fading = null;
  f.inc.pause(); f.inc.removeAttribute('src'); f.inc.load();
  if (f.url.startsWith('blob:')) URL.revokeObjectURL(f.url);
  for (const el of [f.out, f.inc]) { const g = gains.get(el); if (g) { g.gain.cancelScheduledValues(0); g.gain.value = 1; } }
}

// near the end of a song, fade into the next one if this phone can
function maybeFade(a) {
  if (!fadeMs() || fading || !cur || a.paused) return;
  const d = a.duration, T = fadeMs() / 1000;
  if (!Number.isFinite(d) || d < T * 2 || d - a.currentTime > T) return;
  const n = step(cur, 1);
  if (n) fadeTo(n);
}

// ---------- speaker delay ----------

let noteTimer = 0, delayOwed = false;
function delayNote(state) {
  const el = $('[data-live-delay-note]');
  if (!el) return;
  clearTimeout(noteTimer);
  const check = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M5 12.5l4.5 4.5L19 7.5"/></svg>';
  el.hidden = false;
  el.className = `slip slip--small live-note ${state === 'off' ? 'slip--pink' : 'slip--lime'}`;
  el.innerHTML = state === 'off' ? 'Not sent' : `${check}${state === 'sent' ? 'Applied' : 'Saved'}`;
  if (state !== 'off') noteTimer = setTimeout(() => { el.hidden = true; }, 1800);
}
// applies the delay at once: a re-sync with the new lead for whatever is playing
function applyDelay() {
  const playing = active();
  if (!playing) { delayOwed = false; delayNote('saved'); return; }
  if (!store.connected()) { delayOwed = true; delayNote('off'); return; }
  delayOwed = false;
  if (manual) nudge(0); else { lastSent = 0; sync(true); }
  delayNote('sent');
}
function setDelay(v) {
  if (!Number.isFinite(v)) return;
  sessionDelay = Math.max(-2000, Math.min(5000, Math.round(v)));
  try { localStorage.setItem(DELAY_KEY, String(sessionDelay)); }
  catch { store.toast('Delay will last until you reload.'); }
  $('[data-live-delay]').value = lead();
  applyDelay();
}

// ---------- lock screen and headset ----------

function meta() {
  if (!('mediaSession' in navigator) || !window.MediaMetadata) return;
  const s = songById(cur);
  try {
    navigator.mediaSession.metadata = new MediaMetadata({
      title: s ? s.title : 'Sticks!', artist: 'Sticks!', album: 'Live',
      artwork: [{ src: '/assets/bang-192.png', sizes: '192x192', type: 'image/png' }],
    });
  } catch (e) { /* metadata refused */ }
}
function position() {
  if (!('mediaSession' in navigator)) return;
  const a = audio(), ms = navigator.mediaSession;
  ms.playbackState = cur && !a.paused ? 'playing' : (cur ? 'paused' : 'none');
  if (!ms.setPositionState) return;
  const d = a.duration;
  try {
    if (cur && Number.isFinite(d) && d > 0) ms.setPositionState({ duration: d, playbackRate: a.playbackRate || 1, position: Math.min(d, Math.max(0, a.currentTime)) });
  } catch (e) { /* a position this browser refuses */ }
}
function mediaHandlers() {
  if (!('mediaSession' in navigator)) return;
  const ms = navigator.mediaSession;
  // No seekbackward/seekforward: iOS then shows skip-10 s buttons in place of previous and next.
  const set = (k, fn) => { try { ms.setActionHandler(k, fn); } catch (e) { /* an action this browser does not know */ } };
  set('play', () => play());
  set('pause', () => pause());
  set('stop', () => stop());
  set('previoustrack', () => prev());
  set('nexttrack', () => next());
  set('seekto', (e) => { if (e && e.seekTime != null) seek(e.seekTime * 1000); });
}

// ---------- wiring ----------

// Both elements get the same listeners; only the one playing the current song counts.
function wireEl(el) {
  const mine = () => el === audio();
  el.addEventListener('playing', () => { if (!mine()) return; switching = false; lastSent = 0; sync(true); position(); wake(); renderNow(); renderList(); });
  el.addEventListener('seeked', () => { if (mine()) { sync(true); position(); } });
  el.addEventListener('timeupdate', () => { if (!mine()) return; sync(false); maybeFade(el); renderNow(); });
  el.addEventListener('loadedmetadata', () => { if (mine()) position(); });
  el.addEventListener('pause', () => {
    if (!mine()) return;
    // a song that ended goes on to the next; a new src is not a pause either
    if (cur && !el.ended && !switching) sendStop();
    position(); wake(); render();
  });
  el.addEventListener('ended', () => {
    if (mine() && !fading && cur && !switching) finishTrack();
  });
  el.addEventListener('error', () => {
    if (!mine() || !cur || !el.getAttribute('src')) return;
    const id = cur;
    stop();
    files.delete(id);
    problems.set(id, 'Cannot play this file. Try Check files or choose a new one.');
    store.toast('Recording unavailable. Open Audio to retry.');
    render();
  });
}

let wired = false;
function wire() {
  const a = audio();
  if (!a || wired) return;
  wired = true;
  loadSongs();
  decks().forEach(wireEl);
  setInterval(() => sync(false), RESYNC_MS);
  setInterval(() => {
    if (manual && manual.paused == null && now().t >= now().total) { endManual(); return; }
    renderNow();
  }, 250);
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'visible') {
      if (ctx && ctx.state !== 'running') ctx.resume().catch(() => {});
      resync(); wake(); render();
    } else { releaseAll(); if (fading) finishFade(); }
  });
  window.addEventListener('pagehide', releaseAll);
  wirePads();
  window.addEventListener('pageshow', () => resync());
  store.on(what => {
    if (what === 'open') { resync(); if (delayOwed) applyDelay(); }
    if (what === 'live') publishStatus();
  });
  mediaHandlers();


  $('[data-live-files]').addEventListener('change', e => {
    if (e.target.files.length) matchFiles([...e.target.files]);
    e.target.value = '';
  });
  $('[data-audio-replace]').addEventListener('change', e => {
    const file = e.target.files[0];
    if (file && replaceId) storeFile(replaceId, file);
    e.target.value = '';
  });
  $('#s-live').addEventListener('keydown', e => {
    if (e.key === 'Escape' && audioPanel) { closeAudio(); render(); }
  });
  const delay = $('[data-live-delay]');
  delay.value = lead();
  delay.addEventListener('change', () => setDelay(Math.round(Number(delay.value))));

  const scrub = $('[data-live-scrub]');
  const fill = () => scrub.style.setProperty('--p', `${scrub.max > 0 ? (scrub.value / scrub.max) * 100 : 0}%`);
  scrub.addEventListener('input', () => { dragging = true; fill(); $('[data-live-at]').textContent = clock(Number(scrub.value)); });
  scrub.addEventListener('change', () => { dragging = false; seek(Number(scrub.value)); renderNow(); });

  $('#s-live').addEventListener('click', (e) => {
    const el = e.target.closest('[data-live-action]');
    if (!el) return;
    const id = el.dataset.id;
    const kind = el.dataset.liveAction;
    // a tap is the moment iOS lets the page start Web Audio and a second element
    if (fadeMs() && ['toggle', 'play', 'next', 'prev', 'fade', 'start-option'].includes(kind)) graph();
    else if (ctx && ctx.state !== 'running') ctx.resume().catch(() => {});
    switch (kind) {
      case 'play': start(id); break;
      case 'audio': if (audioPanel) closeAudio(); else openAudio(id, el); break;
      case 'close-audio': closeAudio(); break;
      case 'music': lightOnly.delete(optionId); saveSongs(); prefetch(); break;
      case 'lights': lightOnly.add(optionId); saveSongs(); prefetch(); break;
      case 'start-option': if (start(optionId)) closeAudio(); break;
      case 'verify': verifyFiles(true); break;
      case 'choose-file': removingCopy = false; replaceId = optionId; $('[data-audio-replace]').click(); break;
      case 'add-files': $('[data-live-files]').click(); break;
      case 'remove-copy':
        if (!removingCopy) { removingCopy = true; renderAudio(); }
        else removeCopy(optionId);
        break;
      case 'save-offline': {
        const entry = files.get(optionId);
        storeFile(optionId, entry?.session ? entry.blob : null);
        break;
      }
      case 'restore': restoreAll(); break;
      case 'undo-next': undoInsertion(); break;
      case 'toggle': toggle(); break;
      case 'prev': prev(); break;
      case 'next': next(); break;
      case 'nudge': nudge(Number(el.dataset.ms)); break;
      case 'stop': stop(); break;
      case 'edit': clearUndo(); editing = !editing; break;
      case 'fav': fav.has(id) ? fav.delete(id) : fav.add(id); saveSongs(); break;
      case 'fav-all': favOnly = false; break;
      case 'fav-only': favOnly = true; break;
      case 'view':
        closeAudio(false);
        clearUndo();
        editing = false; // Return to playback when switching views.
        view = viewNow() === 'pads' ? 'songs' : 'pads';
        break;
      case 'up': move(id, -1); break;
      case 'down': move(id, 1); break;
      case 'out': out.add(id); resetChain(); saveSongs(); prefetch(); break;
      case 'in': out.delete(id); resetChain(); saveSongs(); prefetch(); break;
      case 'addnext': addNext(id); break;
      case 'delay': setDelay(lead() + Number(el.dataset.ms)); break;
      case 'fade': {
        const ms = Number(el.dataset.ms);
        sessionFade = ms;
        try { localStorage.setItem(FADE_KEY, String(ms)); }
        catch { store.toast('Crossfade will last until you reload.'); }
        if (ms) graph(); else unroute();
        break;
      }
      default: return;
    }
    render();
  });
}

// ---------- keeping the screen on while a song plays ----------

let lock = null, locking = false;
const active = () => !!((manual && manual.paused == null) || switching || fading || (cur && !audio().paused));
async function wake() {
  if (!('wakeLock' in navigator)) return;
  const want = active() && document.visibilityState === 'visible';
  if (want && !lock && !locking) {
    locking = true;
    try {
      const l = await navigator.wakeLock.request('screen');
      l.addEventListener('release', () => { if (lock === l) lock = null; });
      lock = l;
      if (!active()) wake();   // stopped while it was being granted
    } catch (e) { /* refused: the screen sleeps as usual */ }
    locking = false;
  } else if (!want && lock) {
    const l = lock; lock = null;
    l.release().catch(() => {});
  }
}

// ---------- hit pads ----------
// Drawn from show.hits. A one-shot sends {t:"hit", fx} on touch down. A hold sends on:true at
// once and every 250 ms while held, and on:false when let go; the stick ends a hold by itself
// 600 ms after the last on:true. Each finger is its own pointer, so pads can be held together.

const HOLD_MS = 250;
const downs = new Map();     // pointer id (or 'key') -> { fx, hold, el, t }
const holding = new Map();   // fx -> { n, timer }
let padKey = '', demoPads = false;

export function leaveLive() {
  demoPads = false;
  closeAudio(false);
  releaseAll();
}

function renderPads() {
  const box = $('[data-live-pads]');
  if (!box) return;
  const list = chosenPads(S.live.hits, demoPads);
  const key = JSON.stringify(list);
  if (key === padKey) return;
  padKey = key;
  releaseAll();
  box.dataset.count = list.length;
  box.hidden = !list.length;
  box.style.setProperty('--rows', String(Math.max(1, Math.ceil(list.length / 2))));
  // A pad is its name on a slip of colour. Only a hold says so, because a tap is the default.
  box.innerHTML = list.map((h, i) => {
    const hint = h.hold ? 'Hold' : '';
    return `<button class="pad pad--${i + 1}" type="button" data-fx="${esc(h.id)}"${h.hold ? ' data-hold="1"' : ''} aria-label="${esc(h.title)}${hint ? ' · ' + esc(hint) : ''}">
      <span class="pad-name">${esc(h.title)}</span>${hint ? `<span class="pad-hold">${esc(hint)}</span>` : ''}
    </button>`;
  }).join('');
}

function press(id, el) {
  if (downs.has(id) || !window.dispatchEvent(new Event('beforelive', {cancelable:true}))) return;
  const fx = el.dataset.fx, hold = !!el.dataset.hold;
  if (!store.canPlayHit()) { store.toast('Connect a stick to play the pads.'); return; }
  if (!S.live.playing && store.online().every(store.isOff)) {
    store.toast('Turn on the lights in Effects to use the pads.');
    return;
  }
  const d = { fx, hold, el, t: performance.now() };
  downs.set(id, d);
  el.classList.add('is-down');
  if (hold) el.classList.add('is-held');
  const prior = holding.get(fx);
  if (hold && prior) { prior.n++; return; }
  if (!hold) { store.sendHit({ t: 'hit', fx }); return; }
  store.sendHit({ t: 'hit', fx, on: true });
  const group = S.groupId;
  const h = { n: 1, start:d.t, group, timer: setInterval(() => {
    if (group !== S.groupId || !store.canPlayHit()) { releaseAll(); return; }
    store.sendHit({ t: 'hit', fx, on: true });
  }, HOLD_MS) };
  // These timers belong to the hold, even if another finger joins it.
  if (fx === 'charge') {
    h.full = setTimeout(() => el.classList.add('is-full'), 6000);
    h.wild = setTimeout(() => el.classList.add('is-wild'), 9000);
  }
  holding.set(fx, h);
}

function release(id) {
  const d = downs.get(id);
  if (!d) return;
  downs.delete(id);
  if (d.hold) {
    const h = holding.get(d.fx);
    if (h && --h.n <= 0) {
      clearInterval(h.timer);
      if (d.fx === 'charge') {
        clearTimeout(h.full); clearTimeout(h.wild);
        d.el.classList.remove('is-full', 'is-wild');
        if (performance.now() - h.start >= 6000) {
          const box = $('[data-live-pads]');
          box.classList.remove('is-quake'); void box.offsetWidth; box.classList.add('is-quake');
          setTimeout(() => box.classList.remove('is-quake'), 600);
        }
      }
      holding.delete(d.fx);
      if (h.group === S.groupId) store.sendHit({ t: 'hit', fx:d.fx, on:false });
    }
  }
  // a quick tap still shows for a moment
  if (![...downs.values()].some((o) => o.el === d.el)) {
    const left = Math.max(0, 120 - (performance.now() - d.t));
    setTimeout(() => { if (![...downs.values()].some((o) => o.el === d.el)) d.el.classList.remove('is-down', 'is-held'); }, left);
  }
}
function releaseAll() {
  for (const id of [...downs.keys()]) release(id);
}

function wirePads() {
  const panel=$('#s-live');
  const box = $('[data-live-pads]');
  store.on(what => {
    if (what === 'pads-reset' || what === 'group') releaseAll();
  });
  // Assistive activation has no pointer-down event. Supply a short hold for it.
  box.addEventListener('click', e => {
    const el = e.target.closest('.pad');
    if (!el || e.detail || [...downs.values()].some(d => d.el === el)) return;
    const id = Symbol();
    press(id, el);
    if (el.dataset.hold) setTimeout(() => release(id), 900);
    else release(id);
  });
  window.addEventListener('blur',releaseAll);
  window.addEventListener('keydown',e=>{
    if(panel.hidden || audioPanel || viewNow()!=='pads'||e.repeat||e.ctrlKey||e.altKey||e.metaKey||panel.closest('[inert]')||e.target.matches('input,textarea,select,[contenteditable]'))return;
    if (!/^[1-8]$/.test(e.key)) return;
    const b=box.children[Number(e.key)-1];
    if(b){e.preventDefault();press(e.code,b);}
  });
  window.addEventListener('keyup',e=>release(e.code));

  box.addEventListener('pointerdown', (e) => {
    const el = e.target.closest('.pad');
    if (!el || (e.pointerType === 'mouse' && e.button !== 0)) return;
    e.preventDefault();   // no focus, selection or drag; the other pointer events still come
    try { el.setPointerCapture(e.pointerId); } catch (err) { /* released already */ }
    press(e.pointerId, el);
  });
  for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) box.addEventListener(type, (e) => release(e.pointerId));
  box.addEventListener('contextmenu', (e) => e.preventDefault());
  box.addEventListener('keydown', (e) => {
    const el = e.target.closest('.pad');
    if (!el || e.repeat || (e.key !== ' ' && e.key !== 'Enter')) return;
    e.preventDefault();
    press('key', el);
  });
  box.addEventListener('keyup', (e) => { if (e.key === ' ' || e.key === 'Enter') release('key'); });
  box.addEventListener('focusout', () => release('key'));
}

// ---------- drawing ----------

function now() {
  const a = audio();
  if (manual) {
    const s = songById(manual.id);
    return {s, t:manual.paused ?? performance.now() - manual.start, total:s?.durationMs || 0, on:manual.paused == null, seek:true};
  }
  if (cur) {
    const s = songById(cur), d = a.duration;
    return { s, t: a.currentTime * 1000, total: Number.isFinite(d) && d > 0 ? d * 1000 : (s ? s.durationMs : 0), on: !a.paused || switching || !!fading, seek: true };
  }
  const p = S.live, s = songById(p.song);
  if (p.playing && s) return { s, t: store.liveTime(), total: s.durationMs, on: true, seek: false };
  return { s: null, t: 0, total: 0, on: false, seek: false };
}

// the player's second line: the next song, or where this one is in the song list
function subLine(n) {
  if (!n.s) return '';
  const nx = step(n.s.id, 1);
  if (manual) return manual.paused != null ? (manual.paused ? 'Lights only · Paused' : 'Lights only · Ready') :
    nx && chain.length ? 'Lights only · Next ' + songById(nx).title : 'Lights only · External audio';
  if (nx && cur && (files.has(nx) || lightOnly.has(nx) || chain[0] === nx)) return `Next: ${songById(nx).title}`;
  const q = includedSongs(), i = q.indexOf(n.s.id);
  return i >= 0 ? `${i + 1} of ${q.length}` : '';
}

function renderNow() {
  publishStatus();
  const screen = $('#s-live');
  if (!screen || screen.hidden) return;
  const n = now();
  const title = $('[data-live-title]');
  const first=songById(step(null,1));
  const text = n.s ? n.s.title : first?.title || (outList().length ? 'No songs selected' : 'No scores on this stick');
  if (title.textContent !== text) title.textContent = text;
  title.classList.toggle('is-off', !n.s&&!first);
  const sub = $('[data-live-sub]');
  const count = includedSongs().length;
  const detail = n.s ? subLine(n) : first ? (lightsFor(first.id) ? 'Lights only' : 'Ready') + ' · ' + count + (count === 1 ? ' scored song' : ' scored songs') : outList().length ? 'Open Songs to restore' : '';
  const subText = demoPads ? 'Demo pads' + (detail ? ' · ' + detail : '') : detail;
  if (sub.textContent !== subText) sub.textContent = subText;
  const scrub = $('[data-live-scrub]');
  scrub.disabled = !n.seek;
  const total = Math.max(0, Math.round(n.total || first?.durationMs || 0));
  if (Number(scrub.max) !== total) scrub.max = String(total || 1);
  if (!dragging) {
    scrub.value = String(Math.max(0, Math.min(total, Math.round(n.t || 0))));
    scrub.style.setProperty('--p', `${total ? (scrub.value / total) * 100 : 0}%`);
    $('[data-live-at]').textContent = clock(n.t);
  }
  // remaining time, the way phone players show it
  const left = total - Math.max(0, Math.min(total, dragging ? Number(scrub.value) : (n.t || 0)));
  $('[data-live-total]').textContent = n.s ? `−${clock(left)}` : clock(total);
  const tog = $('[data-live-toggle]');
  const playing = n.on && !!(cur || manual);
  tog.classList.toggle('is-on', playing);
  const label = playing ? 'Pause' : 'Play';
  if (tog.getAttribute('aria-label') !== label) tog.setAttribute('aria-label', label);
  const nudges = $('[data-live-nudge]');
  if (nudges.hidden !== !manual) {
    nudges.hidden = !manual;
    nudges.innerHTML = manual ? [-100,-20,0,20,100].map(d => !d ? '<span>ms</span>' :
      `<button class="btn btn--ghost btn--small" type="button" data-live-action="nudge" data-ms="${d}" aria-label="Lights ${Math.abs(d)} ms ${d > 0 ? 'later' : 'earlier'}">${d > 0 ? '+' : '−'}${Math.abs(d)}</button>`).join('') : '';
  }
  const fade = fadeMs();
  for (const b of screen.querySelectorAll('[data-live-fade] button')) b.setAttribute('aria-pressed', String(Number(b.dataset.ms) === fade));
}

// The panel stays below the transport, in the same space as the song list or six pads.
function openAudio(id, el) {
  releaseAll();
  clearUndo();
  optionId = id || now().s?.id || step(null, 1) || S.live.songs[0]?.id || null;
  audioPanel = true;
  focusReturn = el;
  renderAudio();
  $('#live-audio').scrollTop = 0;
  $('[data-audio-title]').focus({preventScroll:true});
}
async function removeCopy(id) {
  if (!files.get(id)?.fromDb || saving.has(id) || checking || active()) return;
  removingCopy = false;
  saving.add(id);
  try {
    await tx(['meta','data'], 'readwrite', (meta, data) => { meta.delete(id); data.delete(id); });
    files.delete(id);
    problems.delete(id);
    store.toast('Browser copy removed. The score is still here.');
  } catch {
    store.toast('Could not remove this copy. Try again.');
  } finally {
    saving.delete(id);
    await verifyFiles();
  }
}
function closeAudio(focus = true) {
  removingCopy = false;
  if (!audioPanel) return;
  audioPanel = false;
  renderAudio();
  if (focus) (focusReturn?.isConnected ? focusReturn : $('[data-audio-open]')).focus({preventScroll:true});
  focusReturn = null;
}
function sourceLabel(id) {
  const f = files.get(id);
  if (saving.has(id)) return 'Saving…';
  if (f?.fromDb) return 'On this phone';
  if (f?.session) return 'Session only';
  if (checking && !checked) return 'Checking…';
  return 'File needed';
}
function renderAudio() {
  const panel = $('#live-audio');
  const screen = $('#s-live');
  panel.hidden = !audioPanel;
  screen.toggleAttribute('data-sound', audioPanel);
  $('[data-audio-open]').setAttribute('aria-expanded', String(audioPanel));
  $('[data-audio-done]').hidden = !audioPanel;
  const songs = S.live.songs;
  const offline = songs.filter(s => files.get(s.id)?.fromDb).length;
  const unavailable = songs.filter(s => !files.has(s.id)).length;
  $('[data-offline-summary]').textContent = checking ? 'Checking files…' : offline + ' of ' + songs.length + ' offline';
  if (!audioPanel) return;
  $('[data-audio-coverage]').textContent = checking ? 'Checking recordings…' : [
    offline + ' of ' + songs.length + ' offline in this browser',
    unavailable && unavailable + ' need a file'
  ].filter(Boolean).join(' · ');
  $('[data-live-action="verify"]').disabled = !songs.length || checking || !!saving.size;
  $('[data-live-action="add-files"]').disabled = !songs.length;
  const id = optionId;
  const song = songById(id);
  $('[data-song-options]').hidden = !song;
  if (!song) return;
  const f = files.get(id), lights = lightsFor(id);
  $('[data-audio-title]').textContent = song.title;
  const musicBtn = $('[data-live-action="music"]');
  musicBtn.disabled = !f;
  musicBtn.setAttribute('aria-pressed', String(!lights));
  $('[data-live-action="lights"]').setAttribute('aria-pressed', String(lights));
  $('[data-mode-hint]').textContent = lights ?
    'Start with music on another player. Use the timing buttons to adjust the lights.' :
    'Play the recording here with its light show.';
  const startBtn = $('[data-live-action="start-option"]');
  startBtn.textContent = out.has(id) ? (lights ? 'Add and start lights' : 'Add and play') :
    lights ? 'Start lights' : 'Play now';
  const state = $('[data-audio-state]');
  state.textContent = sourceLabel(id);
  state.toggleAttribute('data-saved', !!f?.fromDb);
  $('[data-audio-hint]').textContent = saving.has(id) ? 'Checking the recording and saving it here…' :
    problems.get(id) || (f?.fromDb ? 'Saved in this browser. Clearing site data removes this copy.' :
      f?.session ? 'This recording is available until you reload.' :
      'Add a recording for audio, or use Lights only.');
  const save = $('[data-live-action="save-offline"]');
  const remove = $('[data-live-action="remove-copy"]');
  remove.hidden = !f?.fromDb;
  remove.disabled = checking || active() || saving.has(id);
  remove.textContent = removingCopy ? 'Confirm removal' : 'Remove copy';
  if (removingCopy && f?.fromDb) $('[data-audio-hint]').textContent = 'Remove this recording from the browser? The original file and score will stay.';
  save.hidden = !f?.session;
  save.disabled = saving.has(id);
  save.textContent = saving.has(id) ? 'Saving…' : problems.has(id) ? 'Retry save' : 'Save offline';
  $('[data-live-action="choose-file"]').disabled = saving.has(id);
}

const STAR = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 3.6l2.6 5.3 5.8.8-4.2 4.1 1 5.8-5.2-2.7-5.2 2.7 1-5.8-4.2-4.1 5.8-.8z"/></svg>';
const BARS = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M6 18v-7M12 18V6M18 18v-4"/></svg>';

function row(s, i, count, isOut) {
  const f = files.get(s.id);
  const p = S.live;
  const on = (cur === s.id && (!audio().paused || fading)) || (manual && manual.paused == null && manual.id === s.id) || (!cur && !manual && p.playing && p.song === s.id);
  const label = sourceLabel(s.id);
  const state = f?.fromDb ? 'is-offline' : f ? '' : 'is-missing';
  const sub = `<span class="${state}">${lightOnly.has(s.id) ? 'Lights only' : clock(s.durationMs)} · ${label}</span>`;
  let acts;
  if (isOut) acts = `<button class="btn btn--ghost btn--small" type="button" data-live-action="in" data-id="${esc(s.id)}" aria-label="Add ${esc(s.title)} back to Songs">Add</button>`;
  else if (editing) {
    acts = `<button class="round round--small" type="button" data-live-action="up" data-id="${esc(s.id)}" aria-label="Move ${esc(s.title)} up"${i === 0 ? ' disabled' : ''}>${icon('M5 15l7-7 7 7')}</button>`
      + `<button class="round round--small" type="button" data-live-action="down" data-id="${esc(s.id)}" aria-label="Move ${esc(s.title)} down"${i === count - 1 ? ' disabled' : ''}>${icon('M5 9l7 7 7-7')}</button>`
      + `<button class="round round--small" type="button" data-live-action="out" data-id="${esc(s.id)}" aria-label="Remove ${esc(s.title)} from Songs">${icon('M6 6l12 12M18 6L6 18')}</button>`;
  } else {
    const isCur = cur === s.id || (manual && manual.id === s.id);
    acts = (isCur ? '' : `<button class="btn btn--ghost btn--small" type="button" data-live-action="addnext" data-id="${esc(s.id)}" aria-label="Play ${esc(s.title)} next">Add next</button>`)
      + `<button class="round" type="button" data-live-action="play" data-id="${esc(s.id)}" aria-label="Play ${esc(s.title)}"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M8 5.5v13l10.5-6.5z"/></svg></button>`;
  }
  const isFav = fav.has(s.id);
  const num = isOut ? "" : editing ? (on ? BARS : String(i + 1))
    : `<button type="button" class="song-star" data-live-action="fav" data-id="${esc(s.id)}" aria-pressed="${isFav}" aria-label="${isFav ? 'Remove' : 'Add'} ${esc(s.title)} ${isFav ? 'from' : 'to'} favorites">${STAR}</button>`;
  return `<li class="song-row${on ? ' is-on' : ''}${f ? '' : ' no-file'}" data-row="${esc(s.id)}">
      <span class="song-number">${num}</span>
      <button type="button" class="song-info" data-live-action="audio" data-id="${esc(s.id)}" aria-label="${esc(s.title)} · ${label} · Audio options"><span class="song-title">${esc(s.title)}</span><span class="song-subtitle">${sub}</span></button>
      <span class="song-actions">${acts}</span>
    </li>`;
}

function renderList() {
  const list = $('[data-live-list]');
  if (!list) return;
  const p = S.live, q = includedSongs(), o = outList();
  const a = audio();
  const key = JSON.stringify([q, o, p.songs.map(s => sourceLabel(s.id)), [...lightOnly], cur, a && a.paused, !!fading, manual && manual.id, manual?.paused != null, p.playing && p.song, editing, added.id, p.songs.map((s) => s.durationMs), [...fav], favOnly]);
  if (key === listKey) return;
  listKey = key;
  $('[data-live-empty]').hidden = !!q.length || !o.length;
  $('[data-live-empty-state]').textContent = 'All ' + o.length + ' songs are still available. Restore the original order or use Edit songs to choose a few.';
  $('[data-live-added]').hidden = !undoNext;
  $('[data-added-title]').textContent = added.id ? 'Added · ' + songById(added.id)?.title : '';
  const shown = shownSongs();
  list.innerHTML = shown.map((id, i) => row(songById(id), i, shown.length, false)).join('');
  const favCount = q.filter((id) => fav.has(id)).length;
  const filter = $('[data-live-filter]');
  if (filter) {
    filter.hidden = editing || !q.length;
    $('[data-live-action="fav-all"]').setAttribute('aria-pressed', String(!favOnly));
    $('[data-live-action="fav-only"]').setAttribute('aria-pressed', String(favOnly));
    $('[data-fav-count]').textContent = favCount ? ' ' + favCount : '';
    $('[data-live-nofav]').hidden = editing || !favOnly || !!shown.length || !q.length;
  }
  const outBox = $('[data-live-out]');
  outBox.hidden = !editing || !o.length;
  $('[data-live-out-list]').innerHTML = editing ? o.map((id) => row(songById(id), 0, 0, true)).join('') : '';
  const edit = $('[data-live-edit]');
  edit.hidden = !p.songs.length;
  edit.textContent = editing ? 'Done' : 'Edit songs';
  edit.setAttribute('aria-pressed', String(editing));
}

// Open on the pads even before local audio finishes loading.
function viewNow() {
  if (!(S.live.hits && S.live.hits.length)) return 'songs';
  return view || 'pads';
}
function renderView() {
  const screen = $('#s-live'), v = viewNow();
  const btn = $('[data-live-view]');
  btn.hidden = !(S.live.hits && S.live.hits.length);
  const label = v === 'pads' ? 'Songs' : 'Pads';
  if (btn.textContent !== label) btn.textContent = label;
  if (screen.dataset.view !== v) { screen.dataset.view = v; releaseAll(); }
}

export function render(demo = demoPads) {
  wire();
  if (demo !== demoPads) {
    closeAudio(false);
    releaseAll();
    view = 'pads';
    demoPads = demo;
  }
  if (!audio()) return;
  mergeSongs();
  wake();
  renderPads();
  renderView();
  renderAudio();
  renderList();
  renderNow();
}
