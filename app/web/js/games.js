// The Games tab: Sticks! Games played from inside the app. The pages are here, on the stick. The
// games themselves run in one of two places, and this file speaks the same words to both:
//   a computer   the Sticks! Games program on the same network, over a WebSocket of its own (its
//                address comes from the stick: S.games). All the games.
//   the sticks   when no computer is on: the stick that answers at sticks.local runs the game
//                (firmware/src/gamehost.h). The words travel inside the app's own connection as
//                {"t":"game","m":{...}}; if this phone is on another stick, it is told where the
//                host is and opens a connection to it.
// The address bar never leaves the app.
//
// What is drawn where:
//   in the tab       the list of games, a game's page (how to play, the table, Start), its tutorial, the scores
//   over everything  while you are in a round: get ready, the controller, the result
//
// Protocol: see games/server/room.js in the games branch ("welcome", "state", "boards", "cue", "fb", "note").

import { unlock, play, hum, buzz } from './gsound.js';
import { gamePath } from './routes.js';
import { S } from './store.js';

const KEY = 'sticks-games-me';
const HEX = { pink: '#ff2d95', cyan: '#00c8ff', lime: '#7dff1a', orange: '#ff7a00', violet: '#b98cff', yellow: '#ffe100' };
const COLOR_NAMES = { pink: 'Pink', cyan: 'Blue', lime: 'Green', orange: 'Orange', violet: 'Violet', yellow: 'Yellow' };
const esc = (s) => String(s ?? '').replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const hex = (id) => HEX[id] || HEX.pink;

let root = null, full = null, go = () => {}, changed = () => {};
let link = '', pipe = null;   // where the games run: '' nowhere, 'computer', 'stick' (through the app's connection), 'far' (the host is another stick)
let url = '', ws = null, up = false, retry = null, wait = 400, pingTimer = null, offset = 0, best = Infinity, samples = 0;
let W = null;                 // welcome: the games, the colors, the setup
let G = null;                 // the latest state
let boards = [];
let me = load();
let active = false;           // the Games tab is the screen in front
let view = { page: 'home', game: null };
let ask = null;               // uncommitted name and color, plus optional game to join
function profileDraft(next = {}) { return { ...next, name:me.name || '', color:me.color }; }
let note = '', noteTimer = null;
let scoresOf = null, period = 'tonight';
let mini = null;              // the last small live picture
let fb = null, fbTimer = null;
let slideY = 0.5, slideAt = 0;
let overlay = '';             // which full-screen part is built now: '', 'ready', 'play', 'result'
let lastTableGame = null;

function load() { try { return JSON.parse(localStorage.getItem(KEY)) || {}; } catch { return {}; } }
function save() { try { localStorage.setItem(KEY, JSON.stringify(me)); } catch {} }

// ---------- the connection ----------

const now = () => performance.now() + offset;
function send(o) {
  if (['sit','tut','start'].includes(o.t) && !window.dispatchEvent(new Event('beforegame', {cancelable:true}))) return;
  // the sticks play a game in the group this phone controls
  if (['hello','sit','tut'].includes(o.t) && link !== 'computer' && S.groupId) o = { ...o, group: S.groupId };
  if (link === 'stick') { if (pipe && pipe.up()) pipe.send(o); return; }
  if (ws && ws.readyState === 1) ws.send(JSON.stringify(link === 'far' ? { t: 'game', m: o } : o));
}

// The connection is there: say who this phone is and start keeping time.
function hail() {
  wait = 400; up = true; best = Infinity; samples = 0;
  send({ t: 'hello', token: me.token, name: me.name, color: me.color });
  ping(); clearInterval(pingTimer); pingTimer = setInterval(ping, 2000);
  wantMini();
  if (active && view.page === 'tutorial') send({ t: 'tut', game: view.game });
  changed();
  render();
}

function onMessage(m) {
  if (m.t === 'pong') {
    const rtt = performance.now() - m.c;
    if (rtt < best || ++samples > 20) { best = rtt; samples = 0; offset = m.now + rtt / 2 - performance.now(); }
  } else if (m.t === 'welcome') { W = m; if (m.token) { me.token = m.token; save(); } render(); }
  else if (m.t === 'state') onState(m);
  else if (m.t === 'boards') { boards = m.boards || []; if (view.page === 'scores') render(); }
  else if (m.t === 'cue') { if (m.at) m.delay = Math.max(0, (m.at - now()) / 1000); play(m.voice, m); if (m.buzz) buzz(200); }
  else if (m.t === 'fb') showFb(m);
  else if (m.t === 'note') say(m.text);
  else if (m.t === 'mini' && typeof m.h === 'string') {
    // a stick's small live picture of one stick: r, g, b for each cell, as hex
    const n = m.h.length / 6 | 0;
    mini = new Uint8Array(3 + n * 3); mini[0] = 1; mini[1] = 1; mini[2] = n;
    for (let i = 0; i < n * 3; i++) mini[3 + i] = parseInt(m.h.substr(i * 2, 2), 16);
    drawStick();
  } else if (m.t === 'host' && m.ip && m.ip !== '0.0.0.0') {
    // the games are on another stick: talk to that one
    const next = `http://${m.ip}`;
    if (link === 'far' && url === next) return;
    if (ws) { const old = ws; ws = null; try { old.close(); } catch {} }
    clearInterval(pingTimer);
    link = 'far'; url = next; up = false;
    open();
  }
}

function open() {
  clearTimeout(retry);
  if (!url || (ws && ws.readyState <= 1)) return;
  let at;
  try { at = new URL(url); } catch { return; }
  ws = new WebSocket(`${at.protocol === 'https:' ? 'wss' : 'ws'}://${at.host}/ws${link === 'far' ? '?c=games' : ''}`);
  ws.binaryType = 'arraybuffer';
  const mine = ws;
  ws.onopen = () => { if (ws === mine) hail(); };
  ws.onmessage = (e) => {
    if (ws !== mine) return;
    if (typeof e.data !== 'string') { mini = new Uint8Array(e.data); drawStick(); return; }
    let m; try { m = JSON.parse(e.data); } catch { return; }
    if (link === 'far') { if (m.t === 'game' && m.m) onMessage(m.m); return; }   // a stick also sends the app's own news here
    onMessage(m);
  };
  ws.onclose = () => {
    if (ws !== mine) return;
    up = false; clearInterval(pingTimer); changed();
    retry = setTimeout(open, wait); wait = Math.min(3000, wait * 1.6);
    render();
  };
  ws.onerror = () => { try { mine.close(); } catch {} };
}
const ping = () => {
  if (link === 'stick' && !(pipe && pipe.up())) { if (up) { up = false; render(); } return; }
  send({ t: 'ping', c: performance.now() });
};
function wantMini() { send({ t: 'mini', on: active && view.page === 'tutorial' }); }

document.addEventListener('visibilitychange', () => { if (!document.hidden && url && link !== 'stick') { wait = 400; open(); } });

function onState(m) {
  const was = G;
  G = m;
  if (!was || was.live !== m.live || was.phase !== m.phase || was.round?.game !== m.round?.game ||
      was.you?.player !== m.you?.player || was.you?.seat !== m.you?.seat ||
      was.you?.tut !== m.you?.tut || !!was.you?.result !== !!m.you?.result ||
      was.table?.game !== m.table?.game) changed();
  if (m.you) { if (m.you.name && m.you.name !== me.name) { me.name = m.you.name; } if (m.you.color !== me.color) { me.color = m.you.color; } save(); }
  // the table moved to another game while you sit at it: follow it
  const seated = m.you && m.you.seat >= 0, tg = m.table ? m.table.game : null;
  if (seated && tg && tg !== lastTableGame && active && (view.page === 'game' || view.page === 'home') && view.game !== tg) go(gamePath(tg));
  lastTableGame = seated ? tg : null;
  // a tutorial that the program ended (a round began): back to the game's page
  if (was && was.you && was.you.tut && !(m.you && m.you.tut) && view.page === 'tutorial' && active) go(gamePath(view.game));
  render();
}

function say(text) { note = text; clearTimeout(noteTimer); noteTimer = setTimeout(() => { note = ''; render(); }, 4500); render(); }

// ---------- small pieces ----------

const game = (id) => (W && W.games.find((g) => g.id === id)) || null;
const dot = (color, px = 18) => `<span class="g-dot" style="width:${px}px;height:${px}px;background:${hex(color)}" aria-hidden="true"></span>`;
const ORD = ['', 'second ', 'third ', 'fourth ', 'fifth ', 'sixth '];
function whichStick(i, n) {
  if (n === 2) return i === 0 ? 'the left stick' : 'the right stick';
  if (i === 0) return 'the stick on the far left';
  if (i === n - 1) return 'the stick on the far right';
  return i < n / 2 ? `the ${ORD[i]}stick from the left` : `the ${ORD[n - 1 - i]}stick from the right`;
}
const cap = (s) => s.charAt(0).toUpperCase() + s.slice(1);
const clock = (s) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;

// what each game looks like, in two small sticks, for its card
const PIC = {
  puff: [[[0, 38, 'rgba(255,45,149,.35)'], [38, 3, '#ff2d95']], [[40, 3, '#fff'], [66, 3, '#fff'], [50, 9, '#ff2d95']]],
  landing: [[[30, 3, '#fff'], [37, 10, '#7dff1a']], [[30, 3, '#fff'], [70, 10, '#00c8ff']]],
  upandover: [[[55, 45, 'linear-gradient(#00c8ff, rgba(0,200,255,0))']], [[0, 6, '#ffe100'], [94, 6, '#ffe100']]],
  baton: [[[58, 5, '#fff'], [46, 9, '#b98cff']], [[30, 5, '#fff'], [28, 9, '#ffe100']]],
  bonfire: [[[0, 60, 'linear-gradient(rgba(255,122,0,.9), rgba(255,122,0,.25))']], [[0, 48, 'linear-gradient(rgba(255,122,0,.9), rgba(255,122,0,.25))'], [78, 5, '#00c8ff']]],
};
const pic = (id) => `<span class="g-pic" aria-hidden="true">${(PIC[id] || PIC.puff).map((s) => `<span class="g-ministick">${s.map(([b, h, c]) => `<i style="bottom:${b}%;height:${h}%;background:${c}"></i>`).join('')}</span>`).join('')}</span>`;

// ---------- the tab ----------

function head(title, back) {
  return `${back ? `<a class="g-back" href="${back.href}">‹ ${esc(back.label)}</a>` : ''}`;
}

function chip() {
  if (!me.name) return `<button class="btn btn--ghost btn--small player-name" type="button" data-g="who">Your name</button>`;
  return `<button class="btn btn--ghost btn--small player-name" type="button" data-g="who" aria-label="You are ${esc(me.name)}. Change name or color">${dot(me.color)}<span>${esc(me.name)}</span></button>`;
}

function gamesHeader(ready) {
  return `<header class="page-head">
    <h1 class="marker page-title">Games</h1>
    ${ready ? chip()+'<a class="btn btn--yellow btn--small" href="/games/scores">Scores</a>' : ''}
  </header>`;
}

function offPage() {
  // from afar (the iPhone app, through the relay) the sticks take no games: they are played on the sticks' own Wi-Fi
  if (window.SticksNative?.far) return `${gamesHeader(false)}
    <div class="g-card g-off"><p class="g-lead">Games need you at home</p>
    <p class="g-dim">The games are played on the sticks themselves, with every phone on their Wi-Fi as a controller. With Remote Control you can still switch the sticks on and off and change the effect, color, brightness and speed.</p></div>`;
  // the app's demo sticks (no hardware) show effects and pads; a game needs a real stick to run on
  if (window.SticksNative?.demo) return `${gamesHeader(false)}
    <div class="g-card g-off"><p class="g-lead">Games need real sticks</p>
    <p class="g-dim">Puff, Stick the Landing, Up and Over, Baton and Bonfire are played on the sticks themselves, with every phone on the Wi-Fi as a controller. The demo sticks cannot play them.</p></div>`;
  return `${gamesHeader(false)}
    <div class="g-card g-off"><p class="g-lead">${link ? 'Looking for the games…' : 'The games are off right now.'}</p>
    <p class="g-dim">${link === 'computer' ? 'This phone cannot reach the Sticks! Games program yet. It keeps trying.' : link ? 'This phone cannot reach the sticks yet. It keeps trying.' : 'The games come back when the sticks are on your Wi-Fi.'}</p></div>`;
}

function homePage() {
  const r = G.round, t = G.table, you = G.you || {}, n = G.sticks;
  let top = '';
  if (r && you.player < 0) {
    const gm = game(r.game);
    top = `<div class="g-now"><span class="g-kicker">PLAYING NOW</span><b>${esc(gm ? gm.name : '')}</b>
      <span class="g-nowrow">${r.players.slice(0, 4).map((p) => `<span>${dot(p.color, 12)}${esc(p.name)} <em>${esc(p.text)}</em></span>`).join('')}${r.players.length > 4 ? `<span>+${r.players.length - 4}</span>` : ''}</span></div>`;
  } else if (t && you.seat < 0 && t.seats.length) {
    const gm = game(t.game), mode = gm && gm.modes.find((m) => m.id === t.mode), room = t.seats.length < t.max;
    top = `<div class="g-invite" style="background:${hex(gm ? gm.color : 'pink')}"><span class="g-kicker">${esc(t.seats.map((s) => s.name).join(' AND '))} ${t.seats.length > 1 ? 'ARE' : 'IS'} STARTING</span><b>${esc(gm ? gm.name : '')}</b>
      <span>${esc(mode ? mode.label : '')}. ${t.waiting ? (t.waiting === 1 ? 'One more player needed.' : `${t.waiting} more players needed.`) : room ? 'Room for more.' : 'The table is full.'}</span>
      ${room ? `<button class="g-join" type="button" data-g="join" data-game="${esc(t.game)}">Join</button>` : ''}</div>`;
  }
  return `${gamesHeader(true)}
    <p class="page-info">${n} stick${n === 1 ? '' : 's'} ready. ${link === 'computer' ? 'Computer room' : 'On-stick games'} · Anyone on this Wi-Fi can join.</p>
    ${top}
    <div class="g-list">${W.games.map((g) => {
      const rec = G.records[g.id];
      return `<a class="g-game" href="${gamePath(g.id)}">${pic(g.id)}
        <span class="g-gtext"><b>${esc(g.name)}</b><span>${esc(g.line)}</span><em>${esc(g.players)} · ${g.seconds} s</em></span>
        <span class="g-rec">${rec ? `<i>RECORD</i><b>${esc(rec.text)}</b><em>${esc(rec.name)}</em>` : ''}</span></a>`;
    }).join('')}</div>`;
}

function diagram(gm, t, you) {
  const seats = t ? t.seats : [];
  const mine = you.seat;
  const who = (seat) => (seats[seat] ? (seat === mine ? 'You' : seats[seat].name) : seat === 0 ? 'You' : 'Player 2');
  const colorOf = (seat) => (seats[seat] ? hex(seats[seat].color) : seat === 0 ? hex(me.color || 'pink') : 'rgba(255,255,255,.5)');
  const laid = G.layout && G.layout.length ? G.layout : null;
  const roles = t && t.game === gm.id ? t.sticks : laid && gm.row ? laid.map((o) => ({ role: o.home === false ? 'none' : 'row', seat: -1, name: o.name })) : laid;
  const n = roles ? roles.length : G.sticks;
  // on the sticks' own games a seated player may take any stick that is on: each one is a button
  const pick = !!(t && t.pick && t.game === gm.id && mine >= 0 && G.phase !== 'ready' && G.phase !== 'round');
  let cols = '';
  for (let i = 0; i < n; i++) {
    const role = roles ? roles[i] : gm.row ? { role: 'row', seat: -1 } : laneGuess(i, n);
    const c = role.seat >= 0 ? colorOf(role.seat) : 'rgba(255,255,255,.35)';
    let inner = '', label = '';
    if (role.role === 'lane' && gm.id === 'landing') { inner = `<i style="bottom:28%;height:2%;background:#fff"></i><i style="bottom:56%;height:6%;background:${c}"></i><i style="bottom:62%;height:16%;background:linear-gradient(transparent, ${c});opacity:.5"></i>`; label = who(role.seat); }
    else if (role.role === 'lane') { inner = `<i style="bottom:42%;height:2%;background:#fff"></i><i style="bottom:66%;height:2%;background:#fff"></i><i style="bottom:50%;height:8%;background:${c}"></i>`; label = who(role.seat); }
    else if (role.role === 'meter') { inner = `<i style="bottom:0;height:44%;background:${c};opacity:.4"></i><i style="bottom:44%;height:2%;background:${c}"></i><i style="bottom:78%;height:2%;background:#ffe100"></i>`; label = role.seat === mine || (!seats[role.seat] && role.seat === 0) ? 'Your score' : `${who(role.seat)}'s score`; }
    else if (role.role === 'row') { inner = gm.id === 'bonfire' ? `<i style="bottom:0;height:${40 + (i % 2) * 8}%;background:linear-gradient(rgba(255,122,0,.9), rgba(255,122,0,.25))"></i><i style="bottom:0;height:2%;background:#fff"></i>` : `<i style="bottom:0;height:5%;background:#ffe100"></i><i style="bottom:95%;height:5%;background:#ffe100"></i>${i === 0 ? `<i style="bottom:55%;height:9%;background:${colorOf(0)}"></i>` : ''}`; label = ''; }
    const name = role.name ? `<span class="g-dname">${esc(role.name)}</span>` : '';
    const body = `<span class="g-dstick">${inner}</span><span class="g-dlab" style="color:${role.seat >= 0 ? c : ''}">${esc(label)}</span>${name}`;
    const yours = role.role === 'lane' && role.seat === mine;
    cols += pick ? `<button class="g-dcol g-dpick" type="button" data-g="pick" data-id="${i}" aria-pressed="${yours}" aria-label="Play on ${esc(role.name || `stick ${i + 1}`)}">${body}</button>` : `<span class="g-dcol">${body}</span>`;
  }
  const rowNote = gm.row ? `<p class="g-dnote">${gm.id === 'bonfire' ? 'The whole row is one fire.' : 'The light runs along the whole row.'}</p>` : '';
  return `<div class="g-diagram${n > 5 ? ' g-diagram--many' : ''}${gm.row ? ' g-diagram--row' : ''}" style="--n:${n}">${cols}</div>${pick && n > 1 ? '<p class="g-dnote">Tap a stick to play on it.</p>' : ''}${rowNote}`;
}
// before anyone sits: the middle sticks are the lanes, the outer ones the scores (as the program hands them out)
function laneGuess(i, n) {
  if (n >= 4) { const first = Math.floor((n - 2) / 2); if (i === first) return { role: 'lane', seat: 0 }; if (i === first + 1) return { role: 'lane', seat: 1 }; if (i === first - 1) return { role: 'meter', seat: 0 }; if (i === first + 2) return { role: 'meter', seat: 1 }; return { role: 'none', seat: -1 }; }
  return i === 0 ? { role: 'lane', seat: 0 } : i === n - 1 ? { role: 'lane', seat: 1 } : { role: 'none', seat: -1 };
}

function gamePage(gm) {
  const you = G.you || {}, t = G.table && G.table.game === gm.id ? G.table : null, seated = !!t && you.seat >= 0;
  const other = G.table && G.table.game !== gm.id ? G.table : null, rec = G.records[gm.id], busy = G.phase === 'ready' || G.phase === 'round';
  let table = '';
  if (seated) {
    table = `<div class="g-seg" role="group" aria-label="Mode">${gm.modes.map((m) => `<button type="button" data-g="mode" data-id="${m.id}" aria-pressed="${m.id === t.mode}">${esc(m.label)}</button>`).join('')}</div>
      <div class="g-seats">${t.seats.map((s, i) => `<div class="g-seat">${dot(s.color, 20)}<b>${esc(s.name)}${i === you.seat ? ' <em>you</em>' : ''}</b><span>${s.away ? 'away' : gm.row ? '' : esc(s.on || cap(whichStick(s.stick, G.sticks).replace(/^the /, '')))}</span></div>`).join('')}
      ${t.waiting ? `<div class="g-seat g-seat--open"><span class="g-dot g-dot--open" aria-hidden="true"></span><b>${t.waiting === 1 ? 'Waiting for one more' : `Waiting for ${t.waiting} more`}</b><span>They join from the Games tab</span></div>` : ''}</div>
      <div class="g-actions"><a class="g-btn g-btn--ghost" href="${gamePath(gm.id,true)}"><b>Tutorial</b><em>practice first</em></a>
      <button class="btn btn--yellow g-start" type="button" data-g="start" ${t.canStart ? '' : 'disabled'}>Start round</button></div>
      <button class="g-link g-link--btn" type="button" data-g="stand">Leave the table</button>`;
  } else {
    const full = t && t.seats.length >= t.max;
    const names = t ? t.seats.map((s) => s.name).join(' and ') : '';
    table = `${t ? `<div class="g-seats">${t.seats.map((s) => `<div class="g-seat">${dot(s.color, 20)}<b>${esc(s.name)}</b><span>${s.away ? 'away' : 'at the table'}</span></div>`).join('')}</div>` : ''}
      ${busy ? `<p class="g-dim">A round is being played. You can join the next one.</p>` : other ? `<p class="g-dim">${esc(other.seats.map((s) => s.name).join(' and '))} ${other.seats.length > 1 ? 'are' : 'is'} setting up ${esc((game(other.game) || {}).name || 'another game')}.</p>` : ''}
      <div class="g-actions"><a class="g-btn g-btn--ghost" href="${gamePath(gm.id,true)}"><b>Tutorial</b><em>practice first</em></a>
      <button class="btn btn--yellow g-start" type="button" data-g="sit" data-game="${gm.id}" ${busy || full ? 'disabled' : ''}>${t ? (full ? 'Table full' : `Join ${esc(names)}`) : 'Play'}</button></div>`;
  }
  return `${head('', { href: '/games', label: 'Games' })}
    <h1 class="g-title">${esc(gm.name)}</h1>
    <p class="g-how">${esc(gm.how)}</p>
    ${diagram(gm, t, you)}
    <p class="g-recline"><span aria-hidden="true"></span>${rec ? `House record: ${esc(rec.text)}, ${esc(rec.name)}` : 'No house record yet. The first round sets it.'}</p>
    ${table}`;
}

function tutorialPage(gm) {
  const you = G.you || {}, tu = you.tut && you.tut.game === gm.id ? you.tut : null, spec = gm.tutorial;
  if (!tu) return `${head('', { href: gamePath(gm.id), label: gm.name })}<p class="g-dim">${G.phase === 'ready' || G.phase === 'round' ? 'A round is being played. The tutorial opens when it ends.' : 'Starting the tutorial…'}</p>`;
  const step = tu.done ? 3 : tu.step, slide = gm.kind === 'slide';
  const t = G.table && G.table.game === gm.id && you.seat >= 0 ? G.table : null;
  const value = spec.unit === 's' ? tu.value.toFixed(1) : String(tu.value);
  const pad = tu.done
    ? (t ? `<button class="btn btn--yellow g-pad g-pad--done" type="button" data-g="start" ${t.canStart ? '' : 'disabled'}>${t.canStart ? 'Start the round' : 'Waiting for players'}</button>` : `<a class="btn btn--yellow g-pad g-pad--done" href="${gamePath(gm.id)}">Done. Back to ${esc(gm.name)}</a>`)
    : slide ? '' : `<button class="g-pad" type="button" data-pad style="background:${hex(you.color)}">${esc(gm.word)}</button>`;
  return `<div class="g-tuthead">${head('', { href: gamePath(gm.id), label: gm.name })}<span class="g-kicker">TUTORIAL · STEP ${step} OF 3</span></div>
    <h1 class="g-step">${esc(tu.done ? 'That is the whole game. You are ready.' : spec.steps[step - 1])}</h1>
    <div class="g-bars" aria-hidden="true">${[1, 2, 3].map((i) => `<span class="${i <= step ? 'on' : ''}"></span>`).join('')}</div>
    <div class="g-lab ${slide && !tu.done ? 'g-lab--slide' : ''}">
      <div class="g-labside g-labside--l"><span>Your stick is ${esc(tu.on || whichStick(tu.stick, G.sticks))}. This is what it shows.</span></div>
      <canvas class="g-live" data-live width="56" height="300" aria-hidden="true"></canvas>
      ${slide && !tu.done ? `<div class="g-track" data-track role="slider" tabindex="0" aria-label="Height of your light" aria-orientation="vertical" aria-valuemin="0" aria-valuemax="100" aria-valuenow="${Math.round(slideY * 100)}" style="background:${hex(you.color)}"><span class="g-thumb" data-thumb style="bottom:calc(${(slideY * 100).toFixed(1)}% - 30px)"></span><em>SLIDE</em></div>` : `<div class="g-labside"><span>${esc(spec.label)}</span><b>${value}</b><span>of ${spec.goal}${spec.unit ? ' ' + spec.unit : ''}</span></div>`}
    </div>
    ${slide && !tu.done ? `<p class="g-count"><span>${esc(spec.label)}</span> <b>${value}</b> <span>of ${spec.goal} ${spec.unit}</span></p>` : `<p class="g-dim g-center">Try it looking up at your stick.</p>`}
    ${pad}
    ${tu.done ? `<button class="g-link g-link--btn" type="button" data-g="again" data-game="${gm.id}">Practice again</button>` : `<a class="g-link" href="${gamePath(gm.id)}">Skip the tutorial</a>`}`;
}

function scoresPage() {
  const games = W.games, id = scoresOf && game(scoresOf) ? scoresOf : (view.game && game(view.game) ? view.game : games[0].id), gm = game(id);
  const mine = boards.filter((b) => b.game === id), wins = G.wins || [];
  const list = (rows) => (rows.length ? rows.map((e, i) => `<div class="g-row ${e.name === me.name ? 'me' : ''}"><i>${i + 1}</i><b>${esc(e.name)}${e.name === me.name ? ' <em>you</em>' : ''}</b>${i === 0 && period === 'house' ? '<span class="g-tag">RECORD</span>' : ''}<span>${esc(e.text)}</span></div>`).join('') : `<p class="g-dim">Nobody yet${period === 'tonight' ? ' tonight' : ''}.</p>`);
  return `${head('', { href: '/games', label: 'Games' })}
    <h1 class="g-h1">Scores</h1>
    <div class="g-seg" role="group" aria-label="Period"><button type="button" data-g="period" data-id="tonight" aria-pressed="${period === 'tonight'}">Tonight</button><button type="button" data-g="period" data-id="house" aria-pressed="${period === 'house'}">All time</button></div>
    ${period === 'tonight' ? (wins.length ? `<div class="g-wins">${wins.slice(0, 3).map((w, i) => `<div class="g-win ${i === 0 ? 'lead' : ''}"><span>${dot(w.color, 12)}${esc(w.name)}</span><b>${w.wins}</b><em>${i === 0 ? 'Leading' : w.wins === 1 ? 'win' : 'wins'}</em></div>`).join('')}</div>` : `<p class="g-dim">No wins yet tonight. A win is a round you won against someone.</p>`) : ''}
    <div class="g-pills">${games.map((g) => `<button type="button" data-g="board" data-id="${g.id}" aria-pressed="${g.id === id}" style="--c:${hex(g.color)}">${esc(g.name)}</button>`).join('')}</div>
    ${mine.map((b) => `${b.label ? `<h2 class="g-h2">${esc(b.label)}</h2>` : ''}<div class="g-rows">${list(period === 'tonight' ? b.tonight : b.house)}</div>`).join('')}`;
}

function whoSheet() {
  const taken = (G && G.you && G.you.taken) || {}, mine = ask.color;
  const colors = (W ? W.colors.map((c) => c.id) : Object.keys(HEX));
  const want = ask.game && game(ask.game);
  return `<div class="g-sheet" role="dialog" aria-labelledby="g-who">
    <h1 class="g-who" id="g-who">Who are you?</h1>
    <label class="g-field">Your name<input type="text" data-name maxlength="10" autocomplete="off" autocapitalize="characters" enterkeyhint="done" value="${esc(ask.name)}"></label>
    <div class="g-fieldlab">Your color</div>
    <div class="g-colors">${colors.map((c) => { const by = taken[c] && taken[c] !== me.name ? taken[c] : ''; return `<span><button type="button" data-g="color" data-id="${c}" aria-label="${COLOR_NAMES[c] || c}${by ? ', taken by ' + esc(by) : ''}" aria-pressed="${c === mine}" ${by ? 'disabled' : ''} style="background:${hex(c)}"></button><em>${esc(by)}</em></span>`; }).join('')}</div>
    <p class="g-dim">Your color is your light on the sticks. Asked once, then this phone remembers.</p>
    <button class="btn btn--yellow g-wide" type="button" data-g="whook">${want ? `Join ${esc(want.name)}` : 'Done'}</button>
    <button class="g-link g-link--btn" type="button" data-g="whono">Not now</button></div>`;
}

// ---------- over everything: get ready, the controller, the result ----------

function mineIn(r) { const i = G.you ? G.you.player : -1; return i >= 0 ? { i, p: r.players[i] } : null; }

function readyHtml(r, m) {
  const gm = game(r.game), n = G.sticks, v = r.view, count = r.phase === 'ready' ? 3 : Math.max(1, Math.ceil(v.left));
  const row = gm.row || r.players.length > 2;
  // the sticks the round is on: the group's own, and any other a player picked
  const lay = G.layout && G.layout.length === n ? G.layout : null;
  const shown = Array.from({ length: n }, (_, i) => i).filter((i) => !lay || lay[i].home !== false || (!row && r.players.some((x) => x.stick === i)));
  const sticks = shown.map((i) => {
    const p = r.players.findIndex((x) => x.stick === i), mineHere = p === m.i;
    return `<span class="g-rcol"><span class="g-rstick" style="${p >= 0 && !row ? `background:${hex(r.players[p].color)};opacity:${mineHere ? 1 : 0.45}` : row ? `background:${hex(m.p.color)};opacity:.8` : ''}"></span><em style="${mineHere ? '' : 'opacity:.75'}">${p >= 0 && !row ? (mineHere ? 'YOU' : esc(r.players[p].name)) : ''}</em></span>`;
  }).join('');
  return `<div class="g-full g-ready" style="--me:${hex(m.p.color)}">
    <div class="g-kicker">${esc(gm.name.toUpperCase())} · ${esc(r.label.toUpperCase())}</div>
    <h1>${row ? 'You play on the whole row' : `Yours is ${esc(m.p.on || whichStick(m.p.stick, n))}`}</h1>
    <div class="g-rsticks${shown.length > 5 ? ' g-rsticks--many' : ''}">${sticks}</div>
    <div class="g-count3" aria-live="assertive">${count}</div>
    <p>Look up at the sticks. ${gm.kind === 'slide' ? 'Slide your thumb up and down the track.' : `Tap anywhere on this screen${gm.id === 'landing' ? ' to stop your light' : gm.id === 'bonfire' ? ' on the beat' : ''}.`}</p></div>`;
}

function playHtml(r, m) {
  const gm = game(r.game), slide = gm.kind === 'slide';
  return `<div class="g-full g-play ${slide ? 'g-play--slide' : ''}" style="--me:${hex(m.p.color)}" data-play>
    <div class="g-time" role="progressbar" aria-label="Round progress" aria-valuemin="0" aria-valuemax="100"><div data-bar></div></div>
    <div class="g-hud"><div><div class="g-big" data-big></div><div class="g-sub" data-sub></div></div>
      <div class="g-hudr"><div class="g-opp" data-opp></div><div class="g-sub2" data-sub2></div></div></div>
    <div class="g-mid">
      <div class="g-fb" data-fb hidden></div>
      ${slide ? `<div class="g-ptrack" data-track role="slider" tabindex="0" aria-label="Height of your light" aria-orientation="vertical" aria-valuemin="0" aria-valuemax="100" aria-valuenow="50"><em>TOP</em><span class="g-pthumb" data-thumb></span><em>FLOOR</em></div><p class="g-hint">Slide your thumb up and down. Gold on the stick means you are on the note.</p>`
      : `<div class="g-drops" data-drops hidden></div><div class="g-ring" data-ringel>${esc(gm.word)}</div><p class="g-hint">Anywhere on the screen.<br>Eyes on the sticks.</p>`}
    </div>
    <div class="g-foot"><span data-left></span><button type="button" data-g="leave">Leave</button></div></div>`;
}

function updatePlay(r, m) {
  const q = (s) => full.querySelector(s), gm = game(r.game), v = r.view, me2 = m.p, i = m.i;
  const others = r.players.filter((_, k) => k !== i);
  const bar = q('[data-bar]');
  if (bar) bar.style.width = `${v.of ? Math.min(100, Math.max(0, (1 - v.left / v.of) * 100)) : 0}%`;
  let big = me2.text, sub = '', sub2 = '', opp = '';
  if (r.game === 'bonfire') {
    const h = v.heights ? v.heights[v.teams ? v.teams[i] : 0] : 0;
    big = `${Math.round(h * 100)}%`; sub = v.heights && v.heights.length > 1 ? 'your side’s fire' : r.players.length > 1 ? 'fire height, all of you' : 'fire height';
    opp = `${r.players.length} playing`; sub2 = v.hits ? `Your sparks: ${v.hits[i]}` : '';
    if (v.heights && v.heights.length > 1) sub2 = `Other fire: ${Math.round(v.heights[1 - v.teams[i]] * 100)}%`;
  } else if (others.length === 1) {
    const o = others[0];
    if (r.team) { opp = `with ${dot(o.color, 14)}${esc(o.name)}`; sub = r.game === 'upandover' && v.lives >= 0 ? `Misses left: ${Math.max(0, v.lives)}` : 'your score together'; }
    else {
      opp = `${dot(o.color, 14)}${esc(o.name)} ${esc(o.text)}`;
      const d = me2.score - o.score, unit = r.game === 'baton' ? Math.round(Math.abs(d) / 10) : Math.abs(d);
      sub = d === 0 ? 'Level' : `${d > 0 ? 'Ahead' : 'Behind'}${r.game === 'upandover' ? '' : ` by ${unit}`}`;
    }
  } else if (r.ghost) { opp = `Record: ${esc(r.ghost)}`; }
  if (r.game === 'puff' && me2.mult > 1) sub2 = `Streak ×${me2.mult}`;
  if (r.game === 'baton') sub = sub || 'on the note';
  if (r.game === 'landing') { sub = `Drop ${Math.min(5, (v.drop || 0) + 1)} of 5${sub && others.length === 1 && !r.team ? ` · ${sub}` : ''}`; }
  if (r.game === 'upandover' && v.total) { big = `${v.done ? v.done[i] : 0}/${v.total}`; sub = `ends${sub ? ` · ${sub}` : ''}`; }
  const set = (sel, html) => { const el = q(sel); if (el && el.innerHTML !== html) el.innerHTML = html; };
  set('[data-big]', esc(big)); set('[data-sub]', esc(sub)); set('[data-sub2]', esc(sub2)); set('[data-opp]', opp);
  const oppEl = q('[data-opp]'); if (oppEl) oppEl.hidden = !opp;
  set('[data-left]', v.phase === 'play' && r.game !== 'landing' && v.of ? `${clock(Math.ceil(v.left))} left` : '');
  const drops = q('[data-drops]');
  if (drops) {
    drops.hidden = r.game !== 'landing';
    if (r.game === 'landing' && v.drops) set('[data-drops]', [0, 1, 2, 3, 4].map((k) => { const d = v.drops[i] || []; return `<span class="${k < d.length ? 'done' : k === d.length ? 'now' : ''}">${k < d.length ? d[k] : ''}</span>`; }).join(''));
  }
}

function showFb(m) {
  const words = { good: 'On time, faster', close: 'Close', miss: 'Missed, it stalls', late: 'Too late', early: 'Too early', off: 'Off the beat', fast: 'Too fast', break: 'Shattered', on: 'On the note' };
  if (m.how === 'off' && G && G.round && G.round.game === 'baton') { fb = null; paintFb(); return; }
  const text = m.how === 'stop' ? `Landed: ${m.score}` : words[m.how];
  if (!text) return;
  fb = { text, good: ['good', 'on', 'stop', 'close'].includes(m.how), hold: m.how === 'on' };
  clearTimeout(fbTimer);
  if (!fb.hold) fbTimer = setTimeout(() => { fb = null; paintFb(); }, 1100);
  paintFb();
}
function paintFb() {
  const el = full && full.querySelector('[data-fb]');
  if (!el) return;
  el.hidden = !fb;
  if (fb) { el.textContent = fb.text; el.classList.toggle('bad', !fb.good); }
}

function resultHtml(res) {
  const gm = game(res.game), t = G.table, seated = G.you && G.you.seat >= 0, canStart = !!(t && seated && t.canStart);
  const bars = res.bars || [], top = Math.max(1, ...bars.map((b) => b.score), res.old ? res.old.score : 0);
  const versus = res.won !== null && res.won !== undefined;
  const title = versus || res.title === 'A tie' || res.title === 'Round ended' ? res.title : res.text;
  const kicker = versus || res.title === 'A tie' ? '' : res.title === 'Together' ? 'Your score together' : 'Your score';
  const oldY = res.old ? Math.round((res.old.score / top) * 190) : -1;
  const wins = (G.wins || []).slice(0, 4);
  const tag = res.record ? 'New house record' : res.better ? 'Your best yet' : '';
  const sub = res.record ? '' : res.old && !res.record ? `House record: ${esc(res.old.text)}, ${esc(res.old.name)}` : '';
  return `<div class="g-full g-result">
    <div class="g-kicker">${esc((gm ? gm.name : '').toUpperCase())} · ${esc((res.label || '').toUpperCase())}</div>
    ${kicker ? `<div class="g-reskick">${kicker}</div>` : ''}
    <h1 style="color:${hex(G.you ? G.you.color : 'pink')}">${esc(title)}</h1>
    ${tag ? `<div class="g-rtag">${tag}</div>` : ''}
    <div class="g-rbars">
      ${oldY >= 0 ? `<span class="g-oldline" style="bottom:${oldY + 52}px" aria-hidden="true"></span><span class="g-oldlab" style="bottom:${oldY + 56}px">${res.record ? 'Old record' : 'Record'} ${esc(res.old.text)}, ${esc(res.old.name)}</span>` : ''}
      ${bars.map((b, k) => `<span class="g-rbar ${k === res.mine ? 'mine' : ''}"><b style="color:${hex(b.colors[0])}">${esc(b.text)}</b><span style="height:${Math.max(6, Math.round((b.score / top) * 190))}px;background:${b.colors.length > 1 ? `linear-gradient(90deg, ${b.colors.map(hex).join(', ')})` : hex(b.colors[0])}"></span><em>${esc(b.name)}</em></span>`).join('')}
    </div>
    ${sub && oldY < 0 ? `<p class="g-dim">${sub}</p>` : ''}
    ${res.best && !res.record && !versus ? `<p class="g-dim">Your best before this: ${esc(res.best)}</p>` : ''}
    ${wins.length ? `<div class="g-rwins"><span>Wins tonight</span>${wins.map((w) => `<span class="g-wchip">${dot(w.color, 12)}${esc(w.name)} <em>${w.wins}</em></span>`).join('')}</div>` : ''}
    <button class="btn btn--yellow g-wide" type="button" data-g="rematch" ${canStart ? '' : 'disabled'}>${bars.length > 1 || (t && t.seats.length > 1) ? 'Rematch' : 'Play again'}</button>
    <div class="g-two"><button class="g-btn g-btn--ghost" type="button" data-g="change"><b>Change game</b></button><button class="g-btn g-btn--ghost" type="button" data-g="toscores" data-game="${esc(res.game)}"><b>Scores</b></button></div></div>`;
}

// ---------- drawing ----------

function render() {
  if (!root) return;
  renderFull();
  if (!active) return;
  let html;
  if (!link || !up || !W || !G) html = offPage();
  else if (ask) html = whoSheet();
  else if (view.page === 'scores') html = scoresPage();
  else if (view.page === 'tutorial' && game(view.game)) html = tutorialPage(game(view.game));
  else if (view.page === 'game' && game(view.game)) html = gamePage(game(view.game));
  else html = homePage();
  if (note) html = `<div class="g-note" role="status">${esc(note)}</div>` + html;
  // typing a name must not be interrupted by a state that arrives meanwhile
  const typing = document.activeElement && document.activeElement.matches && document.activeElement.matches('[data-name]');
  if (typing && ask) return;
  if (root.dataset.html !== html) {
    root.dataset.html = html;
    root.innerHTML = html;
    if (location.search) for (const a of root.querySelectorAll('a[href^="/games"]')) a.search = location.search;
    drawStick();
  }
}

function renderFull() {
  if (!full) return;
  const you = G && G.you, r = G && G.round, m = r && you && you.player >= 0 ? mineIn(r) : null;
  let want = '';
  if (!active) want = '';
  else if (up && m && (r.phase === 'ready' || (r.phase === 'round' && r.view.phase !== 'play' && r.view.phase !== 'done'))) want = 'ready';
  else if (up && m && r.phase === 'round') want = 'play';
  else if (up && you && you.result) want = 'result';
  if (want === 'ready') { const h = readyHtml(r, m); if (full.dataset.html !== h) { full.dataset.html = h; full.innerHTML = h; } }
  else if (want === 'play') {
    if (overlay !== 'play') { full.innerHTML = playHtml(r, m); full.dataset.html = ''; fb = null; setThumb(); }
    updatePlay(r, m);
  } else if (want === 'result') { const h = resultHtml(you.result); if (full.dataset.html !== h) { full.dataset.html = h; full.innerHTML = h; } }
  else if (overlay) { full.innerHTML = ''; full.dataset.html = ''; hum(null); }
  overlay = want;
  full.hidden = !want;
  document.documentElement.classList.toggle('g-in-round', !!want);
  // the result leaves the app's tabs in reach: any of them, or any other page, puts it away
  document.documentElement.classList.toggle('g-at-result', want === 'result');
}

/** The tutorial's picture of your stick, from the program's small live picture. */
function drawStick() {
  const cv = root && root.querySelector('[data-live]'), tu = G && G.you && G.you.tut;
  if (!cv || !tu) return;
  const g = cv.getContext('2d'), w = cv.width, h = cv.height;
  g.fillStyle = '#1d1d23'; g.fillRect(0, 0, w, h);
  const which = mini && mini[1] === 1 ? 0 : tu.stick;     // a stick sends the picture of your stick only
  if (!mini || mini[0] !== 1 || which >= mini[1]) return;
  const cells = mini[2], at = 3 + which * cells * 3, ch = h / cells;
  const seen = (b) => Math.round(255 * Math.pow(b / 255, 0.42));
  for (let c = 0; c < cells; c++) {
    const r = mini[at + c * 3], gr = mini[at + c * 3 + 1], b = mini[at + c * 3 + 2];
    if (r + gr + b === 0) continue;
    g.fillStyle = `rgb(${seen(r)},${seen(gr)},${seen(b)})`;
    g.fillRect(4, h - (c + 1) * ch, w - 8, ch + 0.5);
  }
}

// ---------- touches ----------

function tapNow() {
  unlock();
  send({ t: 'tap', at: Math.round(now()) });
  const r = G && G.round, id = r && G.you && G.you.player >= 0 ? r.game : G && G.you && G.you.tut ? G.you.tut.game : null, gm = id && game(id);
  if (gm && gm.sound) play(gm.sound);
}

function slideTo(el, e) {
  const box = el.getBoundingClientRect();
  const end = 30*box.height/el.clientHeight;
  slideY = Math.min(1, Math.max(0, 1 - (e.clientY - box.top - end) / Math.max(1, box.height - 2*end)));
  setThumb();
  hum(slideY);
  const t = performance.now();
  if (t - slideAt >= 30) { slideAt = t; send({ t: 'slide', y: Math.round(slideY * 1000) / 1000 }); }
}
function setThumb() {
  for (const host of [root, full]) {
    const th = host && host.querySelector('[data-thumb]'), tr = host && host.querySelector('[data-track]');
    if (th) th.style.bottom = `calc(${(slideY * 100).toFixed(1)}% - ${(slideY * 60).toFixed(0)}px)`;
    if (tr) tr.setAttribute('aria-valuenow', String(Math.round(slideY * 100)));
  }
}

function needName(then) {
  if (me.name) return false;
  ask = profileDraft(then); render();
  return true;
}

function act(el) {
  const a = el.dataset.g, id = el.dataset.id, gid = el.dataset.game;
  unlock();
  switch (a) {
    case 'who': ask = profileDraft(); render(); break;
    case 'color': {
      if (!ask) break;
      ask.name = root.querySelector('[data-name]')?.value ?? ask.name;
      ask.color = id;
      // No DOM replacement while typing, even on an iPhone that keeps the keyboard up.
      for (const button of root.querySelectorAll?.('[data-g=color]') || [])
        button.setAttribute('aria-pressed', String(button.dataset.id === id));
      root.dataset.html = '';
      render();
      root.querySelector?.('[data-g=color][aria-pressed=true]')?.focus?.({preventScroll:true});
      break;
    }
    case 'whook': {
      const input = root.querySelector('[data-name]'), name = (input ? input.value : '').trim().slice(0, 10).toUpperCase();
      if (!name) { if (input) input.focus(); break; }
      if (!ask) return;
      window.dispatchEvent?.(new Event('sticks-dismiss-keyboard'));
      me.name = name; me.color = ask.color; save(); send({ t: 'me', name, color: me.color });
      const then = ask; ask = null;
      if (document.activeElement && document.activeElement.blur) document.activeElement.blur();
      if (then && then.game) { send({ t: 'sit', game: then.game }); go(gamePath(then.game)); }
      render();
      break;
    }
    case 'whono': window.dispatchEvent?.(new Event('sticks-dismiss-keyboard')); ask = null; if (document.activeElement && document.activeElement.blur) document.activeElement.blur(); render(); break;
    case 'join': case 'sit': if (!needName({ game: gid })) { send({ t: 'sit', game: gid }); go(gamePath(gid)); } break;
    case 'stand': send({ t: 'stand' }); break;
    case 'mode': send({ t: 'mode', id }); break;
    case 'pick': send({ t: 'pick', stick: Number(id) }); break;
    case 'start': send({ t: 'start' }); break;
    case 'again': send({ t: 'tut', game: gid }); break;
    case 'leave': send({ t: 'leave' }); break;
    case 'rematch': send({ t: 'start' }); break;
    case 'change': send({ t: 'seen' }); go('/games'); break;
    case 'toscores': send({ t: 'seen' }); scoresOf = gid; go('/games/scores'); break;
    case 'period': period = id; render(); break;
    case 'board': scoresOf = id; render(); break;
  }
}

function wire(host) {
  host.addEventListener('input', e => { if (ask && e.target.matches('[data-name]')) ask.name = e.target.value; });
  host.addEventListener('click', (e) => { const el = e.target.closest('[data-g]'); if (el && host.contains(el) && !el.disabled) { e.preventDefault(); act(el); } });
  host.addEventListener('keydown', (e) => { if (e.key === 'Enter' && e.target.matches('[data-name]')) { e.preventDefault(); const ok = root.querySelector('[data-g="whook"]'); if (ok) act(ok); } });
  host.addEventListener('pointerdown', (e) => {
    const track = e.target.closest('[data-track]');
    if (track) { e.preventDefault(); unlock(); track.setPointerCapture && track.setPointerCapture(e.pointerId); track.dataset.down = '1'; slideTo(track, e); return; }
    if (e.target.closest('[data-g]')) return;
    const pad = e.target.closest('[data-pad]'), playEl = e.target.closest('[data-play]');
    if (pad || (playEl && !playEl.classList.contains('g-play--slide'))) {
      e.preventDefault();
      tapNow();
      const ring = pad || playEl.querySelector('[data-ringel]');
      if (ring) { ring.classList.remove('hit'); void ring.offsetWidth; ring.classList.add('hit'); }
    }
  });
  host.addEventListener('pointermove', (e) => { const track = e.target.closest('[data-track]'); if (track && track.dataset.down) { e.preventDefault(); slideTo(track, e); } });
  const end = (e) => { const track = e.target.closest && e.target.closest('[data-track]'); if (track) { delete track.dataset.down; hum(null); } };
  host.addEventListener('pointerup', end); host.addEventListener('pointercancel', end);
}

// ---------- what the app calls ----------

export function initGames(o) {
  root = o.root; full = o.full; go = o.go; changed = o.changed || changed;
  wire(root); wire(full);
}

/**
 * Where the games run. `next`: the address of the Sticks! Games program, from the stick ('' when
 * there is none). `stick`: the app's own connection to the stick, { send(message), up() }, used
 * when there is no program; null when the sticks cannot run a game now.
 */
export function setGamesLink(next, stick) {
  next = next || '';
  const kind = next ? 'computer' : stick ? 'stick' : '';
  pipe = stick || null;
  if (kind === 'computer' ? link === 'computer' && url === next : kind === 'stick' ? link === 'stick' || link === 'far' : !link) return;
  if (ws) { const old = ws; ws = null; try { old.close(); } catch {} }
  clearTimeout(retry); clearInterval(pingTimer);
  link = kind; url = next; up = false; G = null; W = null;
  if (kind === 'computer') open();
  else if (kind === 'stick' && pipe.up()) hail();
  render();
}

/** A game message the stick sent through the app's connection. */
export function gamesMessage(m) { if (link === 'stick' && m) onMessage(m); }
/** The app's connection to the stick opened (again). */
export function gamesOpened() { if (link === 'stick') hail(); else if (link === 'far') { wait = 400; open(); } }

/** The Games tab came to the front or left it. `args` is what follows /games/ in the address. */
export function gamesRoute(on, args = []) {
  const before = view;
  active = on;
  if (on) {
    const [a, b] = args;
    view = a === 'scores' ? { page: 'scores', game: before.game } : a && b === 'tutorial' ? { page: 'tutorial', game: a } : a ? { page: 'game', game: a } : { page: 'home', game: null };
    if (view.page !== 'scores') scoresOf = null;
    ask = null;
  }
  const inTut = on && view.page === 'tutorial';
  if (G && G.you && G.you.result && (!on || before.page !== view.page || before.game !== view.game)) send({ t: 'seen' });
  // You are at the table only while its page or its tutorial is in front. Walking away, to another
  // page or another tab, leaves the table, so the sticks go back to their lights at once.
  const you = G && G.you, atTable = on && (view.page === 'game' || view.page === 'tutorial') && G && G.table && G.table.game === view.game;
  const playing = you && you.player >= 0 && (G.phase === 'ready' || G.phase === 'round');
  if (you && you.seat >= 0 && !atTable && !playing) send({ t: 'stand' });
  if (inTut && !(before.page === 'tutorial' && before.game === view.game && G && G.you && G.you.tut)) send({ t: 'tut', game: view.game });
  if (!inTut && G && G.you && G.you.tut) send({ t: 'tutend' });
  wantMini();
  if (root) root.dataset.html = '';
  render();
}

/** True while this phone is in a round or on its result. */
export const inRound = () => !!overlay;

/** True while the games program is lighting the sticks: a table, a tutorial or a round. */
export const gamesLive = () => !!(up && G && G.live);


// Retain the activity outside the Games tab. The overlay only describes what is on screen.
export function gameStatus() {
  if (!G) return null;
  const round = G.round && ['round','ready'].includes(G.phase || G.round.phase);
  if (!round && !G.live && !G.you?.tut && !(G.you?.seat >= 0)) return null;
  const id = (round && G.round.game) || G.table?.game || view.game;
  const playing = round && G.you?.player >= 0;
  const tutorial = !round && !!G.you?.tut;
  return { id, title:game(id)?.name || 'Games',
    phase:!up ? 'Reconnecting' : round ? 'Round in progress' : tutorial ? 'Tutorial' :
      G.you?.result ? 'Round finished' : G.you?.seat >= 0 ? 'At the table' : 'Game in progress',
    canLeave:up && (round ? playing : tutorial || G.you?.seat >= 0),
    mine:playing || tutorial || G.you?.seat >= 0,
    leave:round ? 'leave' : tutorial ? 'tutend' : 'stand' };
}
export function leaveGame() {
  const state = gameStatus();
  if (!state?.canLeave) return;
  if (G.you?.result) send({t:'seen'});
  send({t:state.leave});
  // Leaving the round can return the player to a seat at the same table.
  // Leave from another tab should return the group's lights to normal as well.
  if (state.leave === 'leave') send({t:'stand'});
}
