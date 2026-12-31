// Sticks! control app: screens, controls and the single animation loop.
// State and the connection to the sticks live in js/store.js.
import { EFFECTS, EFFECT_BY_ID, LIVE_EFFECT, PALETTE, SHOW_EFFECTS } from './effects.js';
import * as store from './store.js';
import { followViewport } from './viewport.js';
import { watchUpdates, firmwareOffer } from './update-watch.js';
import { S } from './store.js';
import { Light } from './views.js';
import { LuminousStick as StickView, exposure } from './luminous.js';
import * as help from './help.js';
import { GuidePlayer } from './guide-player.js';
import * as livePlayer from './live.js';
import { currentPage, pageFor, gamePath, stickPath, libraryPath } from './routes.js';
import { initGames, setGamesLink, gamesMessage, gamesOpened, gamesRoute, gamesLive, gameStatus, leaveGame } from './games.js';
import { qrImg, wifiCode } from './qr.js';
import * as account from './account.js';
import { keepPlace } from './place.js';
import { openAlign, canAlign } from './align.js';

const $ = (s, r = document) => r.querySelector(s);
const $$ = (s, r = document) => [...r.querySelectorAll(s)];
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const css = (r, g, b) => `rgb(${Math.min(255, r * 255) | 0},${Math.min(255, g * 255) | 0},${Math.min(255, b * 255) | 0})`;
const app = $('#app');
// The iPhone app's look (css/ios.css, js/ios.js). Its Effects page scrolls as one page, and a
// stick's number is always two digits there.
const iosLook = document.documentElement.classList.contains('ios');
const num2 = (n) => (iosLook && n !== '' && n != null ? String(n).padStart(2, '0') : n);
const reduced = () => store.reducedMotion.matches;

// ---------- stages: a row of stick canvases plus the light they throw ----------

const stages = {};
for (const el of $$('[data-stage]')) stages[el.dataset.stage] = { el, light: new Light($('.light', el)), views: [] };

// ---------- away from home: the sticks on their own Wi-Fi (AIL-376) ----------
// S.net.away: the sticks run on their away Wi-Fi (S.net.own), hosted by one of them. The sticks
// that did not come along are not missing: they are at home, on the home Wi-Fi.

const isAway = () => !!(S.net.away && S.net.reachable);
const homeName = () => S.net.home || (S.net.saved || [])[0] || 'home';
const AWAY_DEFAULT = 'Sticks! Away';
const AWAY_RULE = 'Two words and a number. All small letters, no spaces.';
function hostStick() {
  return (S.net.hostId && S.sticks.find((s) => s.id === S.net.hostId)) || (S.net.hostIp && S.sticks.find((s) => s.ip === S.net.hostIp)) || null;
}
const selfName = () => { const me = S.sticks.find((s) => s.id === S.self); return me ? me.name : ''; };
// "This phone has joined it": remembered on the phone, as the name it joined
const JOINED_KEY = 'sticks.awayJoined';
function phoneJoined() {
  if (!S.net.own) return false;
  try { return localStorage.getItem(JOINED_KEY) === S.net.own.ssid; } catch (err) { return false; }
}
function markJoined() {
  if (!S.net.own || phoneJoined()) return;
  try { localStorage.setItem(JOINED_KEY, S.net.own.ssid); } catch (err) { /* private mode */ }
}
// "Stick 2, 6 and 7" for sticks with plain names, else the names in a list
function stickNames(sts) {
  const nums = sts.map((s) => /^Stick (\d+)$/.exec(s.name));
  if (sts.length > 1 && nums.every(Boolean)) return `Stick ${list(nums.map((m) => m[1]))}`;
  return list(sts.map((s) => esc(s.name)));
}

function stickLabel(st) {
  const state = st.online ? (st.stream ? 'in the show' : store.onDesk(st) ? 'on the desk' : store.hasOwn(st) ? 'set differently' : 'online') : st.checking ? 'looking' : isAway() ? `on ${homeName()}` : 'not responding';
  return `${st.name}, position ${store.position(st)}, ${state}`;
}

// More sticks than this in a row: their numbers take two lines, every other one lower (AIL-232).
const DENSE = 16;

function buildRow(kind) {
  const ul = $(`[data-row="${kind}"]`);
  const stage = stages[kind];
  ul.textContent = '';
  const shown = isAway() ? S.sticks.filter((s) => s.online) : S.sticks;
  ul.classList.toggle('is-dense', Math.max(shown.length, isAway() ? 0 : S.expected) > DENSE);
  ul.dataset.away = isAway() ? '1' : '';
  stage.views = [];
  shown.forEach((st) => {
    const li = document.createElement('li');
    li.innerHTML = `<button class="stk" type="button" data-id="${esc(st.id)}"><canvas aria-hidden="true"></canvas><span class="stk-num" aria-hidden="true">${num2(st.num)}</span><span class="stk-tag" aria-hidden="true"></span></button>`;
    ul.appendChild(li);
  });
  for (let k = S.sticks.length; !isAway() && k < S.expected; k++) {
    const li = document.createElement('li');
    li.className = 'stk stk--empty';
    li.setAttribute('aria-hidden', 'true');
    li.innerHTML = '<span class="ghost"></span><span class="stk-num">?</span>';
    ul.appendChild(li);
  }
  // views are made once the whole row is laid out, so each canvas knows its real width
  $$('.stk[data-id] canvas', ul).forEach((cv, k) => stage.views.push(new StickView(cv, shown[k])));
  stage.light.views = stage.views;
  refreshRow(kind);
}

function refreshRow(kind) {
  const some = S.target.size > 0;
  for (const b of $$(`[data-row="${kind}"] .stk[data-id]`)) {
    const st = store.byId(b.dataset.id);
    if (!st) continue;
    const looking = st.checking || st.lastSeen == null;
    b.classList.toggle('is-off', !st.online && !looking);
    b.classList.toggle('is-checking', !st.online && looking);
    b.classList.toggle('is-own', st.online && store.hasOwn(st));
    $('.stk-tag', b).textContent = !st.online && !looking ? 'offline' : '';
    b.classList.toggle('in-show', st.online && st.stream);
    b.disabled = (store.lightsHeld() || S.syncTest) && st.online;   // choosing a stick, or flashing it, waits until the show ends
    // the same on both screens: a tap picks the stick
    const picked = some && S.target.has(st.id);
    b.classList.toggle('is-picked', picked);
    b.classList.toggle('is-dim', !S.syncTest && some && !picked && st.online);
    b.setAttribute('aria-pressed', String(some ? picked : false));
    b.setAttribute('aria-label', st.online ? stickLabel(st) : `${stickLabel(st)}. Open details`);
  }
}

function drawStage(kind) {
  const stage = stages[kind];
  for (const v of stage.views) v.draw();
  stage.light.draw();
}

// ---------- routing ----------

let wasInSetup=false;
let screen = 'manage', stickId = null, activePage;

// Keep the active effect visible when changing collections.
function revealLibrary() {
  setZoom(false);
  if (screen === 'effects') $('#s-effects').scrollTop = 0;
}
function dismissFilterKeyboard() {
  window.dispatchEvent(new Event('sticks-dismiss-keyboard'));
  filter.blur();
}
const zoom = $('.zoom-stick');
const preview = $('#effect-preview'), rosterPreview = $('#manager-preview');
const previewToggles = $$('.preview-toggle');
const previewKey = 'sticks.effects.showLEDs';
function showPreview(show) {
  setZoom(false);
  preview.hidden = rosterPreview.hidden = zoom.hidden = !show;
  for (const toggle of previewToggles) {
    toggle.setAttribute('aria-expanded', String(show));
    $('span', toggle).textContent = show ? 'Hide preview' : 'Show preview';
  }
  refreshViewport();
}
for (const toggle of previewToggles) toggle.onclick = () => {
  showPreview(preview.hidden);
  try { localStorage.setItem(previewKey, String(!preview.hidden)); } catch {}
};
function setZoom(on) {
  $('.deck').classList.toggle('is-zoom', on);
  zoom.setAttribute('aria-expanded', String(on));
  zoom.setAttribute('aria-label', on ? 'Collapse preview' : 'Expand preview');
  if (on) $('#s-effects').scrollTop = 0;
}
zoom.onclick = () => setZoom(zoom.getAttribute('aria-expanded') !== 'true');
window.addEventListener('keydown', e => {
  if (e.key === 'Escape' && !document.querySelector('.sheet-layer:not([hidden])')) setZoom(false);
});

function replaceAddress(page) {
  activePage = page;
  // Returning to Effects keeps the same collection, including when opening the link in another tab.
  if (page.collection) {
    for (const a of $$('a[data-tab="effects"]', app)) a.pathname = page.path;
  }
  if (location.pathname !== page.path || location.hash) {
    history.replaceState(history.state, '', page.path + location.search);
  }
  document.title = page.title + ' · Sticks!';
}

function route() {
  const page = currentPage(location);
  replaceAddress(page);
  let next = page.screen;
  // A stick waiting for Wi-Fi has one thing to show: its setup. The Sticks tab and Network both lead to it.
  if (['network', 'manage'].includes(next) && (S.mode === 'setup' || setupHeld())) {
    next = 'setup';
    document.title = 'Setup · Sticks!';
  }
  if (next === 'stick') {
    stickId = page.id;
    $('[data-return-label]').textContent = page.parent === '/settings/network' ? 'Network' : 'Sticks';
    if (S.ready && !store.byId(stickId)) { go(page.parent, true); return; }
  }
  if (S.syncTest && next !== 'effects') stopSyncCheck();
  if (next === 'firmware' && screen !== 'firmware') fwCheck();   // look for a newer build on the way in
  const same = screen === next && (next === 'games'||next==='effects');      // moving inside the Games tab: no new entrance
  if (screen==='live' && next!=='live') livePlayer.leaveLive();
  screen = next;
  setZoom(false);
  const wanted = page.collection === 'heroes' ? 'all' : page.collection;   // the plain Effects address is the whole list
  if (wanted && library !== wanted) { library = wanted; searchMode(false); }
  gamesRoute(screen === 'games', page.gameArgs || []);
  app.dataset.screen = screen;
  for (const sec of $$('.screen')) {
    const on = sec.id === `s-${screen}`;
    sec.hidden = !on;
    if (on) sec.scrollTop = 0;
  }
  for (const a of $$('.tabs a')) {
    const on = a.dataset.tab === page.tab;
    if (on) a.setAttribute('aria-current', 'page'); else a.removeAttribute('aria-current');
  }
  for (const k in stages) for (const v of stages[k].views) v.resize();
  renderAll();
  if (screen === 'effects') {
    sizeTiles();
    if (page.collection !== 'heroes' && !same) revealLibrary();
  }
}

// Keep the current document, audio and game session alive while switching tabs.
function go(path, replace = false) {
  const page = pageFor(path);
  if (!page) return;
  if (location.pathname !== page.path || location.hash) {
    history[replace ? 'replaceState' : 'pushState'](null, '', page.path + location.search);
  }
  closeSheet(false);
  route();
}
function historyChanged() {
  if (!location.hash && activePage?.path === location.pathname) return;
  closeSheet(false);
  route();
}
window.addEventListener('popstate', historyChanged);
window.addEventListener('hashchange', historyChanged);
app.addEventListener('click', e => {
  const a = e.target.closest('a[href]');
  if (!a || a.origin !== location.origin ||
      a.target || a.hasAttribute('download') || e.defaultPrevented || e.button !== 0 ||
      e.metaKey || e.ctrlKey || e.shiftKey || e.altKey || !pageFor(a.pathname)) return;
  e.preventDefault();
  window.dispatchEvent(new Event('sticks-dismiss-keyboard'));
  go(a.pathname);
});

// ---------- header ----------

function renderHeader() {
  renderShow();
}

// ---------- a show is playing ----------
// While any stick shows live frames from the computer, the notice at the top says so and the
// controls that change what the sticks show are paused: disabled (so not by touch, keyboard or
// screen reader) and dimmed. The store does not send those commands either.

function showWords() {
  const { n, of } = S.show;
  return `The sticks are busy with a light show from Sticks! Composer${n < of ? ` on ${n} of ${of} sticks` : ''}. The controls come back when it ends.`;
}
// Across tab changes, name the program driving the lights and give it a way back.
// Keep the navigation in its own row so the strip cannot cover a tab or the player.
let previousOwner = '';
const activeLive = () => livePlayer.liveStatus();
const activity = $('[data-owner]');
function renderOwner() {
  const game = gameStatus(), live = activeLive();
  const owner = game ? 'Games' : live ? 'Live' : '';
  const visible = owner && (game ? screen !== 'games' : screen !== 'live');
  activity.hidden = !visible;
  if (visible) {
    const title = (game || live).title;
    const group = game ? 'On-stick' :
      live?.groupName || S.groupName || store.groupName(S.groupId);
    const detail = game ? game.phase : live.lightsOnly ? 'Lights only' : 'Playing';
    const back = $('[data-owner-go]'), end = $('[data-owner-end]');
    $('[data-owner-tag]').textContent = owner;
    $('[data-owner-name]').textContent = title;
    $('[data-owner-detail]').textContent = game ? detail : detail + ' · ' + group;
    back.setAttribute('aria-label', 'Return to ' + owner + ' · ' + title + ' · ' + group);
    end.textContent = game ? 'Leave' : 'Stop Live';
    end.hidden = !!game && !game.canLeave;
  }
  // Started on another phone, it is named in the strip and nothing here is taken away.
  const mine = game ? game.mine : !!live?.local;
  const key = owner ? owner + (mine ? '' : ' elsewhere') : '';
  if (key !== previousOwner) {
    previousOwner = key;
    app.dataset.driver = mine ? owner : '';
    store.setProgram(owner, mine);
    if (owner && S.syncTest) stopSyncCheck();
    if (owner && lu.open) closeSheet(false);
    if (game) livePlayer.leaveLive();
    if (game && live) livePlayer.stopLive();
    // A program can finish while another tab is visible, without any navigation event.
    queueMicrotask(() => {
      if (screen === 'effects') renderEffects();
      if (screen === 'manage') inPlace(renderManageSticks);
      if (screen === 'stick') renderStick();
    });
  }
  return owner;
}
window.addEventListener('livechange', renderShow);
window.addEventListener('beforelive', e => {
  const reason = gameStatus() ? 'Leave the game' : S.show.on ? 'End the Composer show' : '';
  if (reason) { e.preventDefault(); store.toast(reason + ' before using Live.'); }
});
window.addEventListener('beforegame', e => {
  if (activeLive() || (S.show.on && !gameStatus())) {
    e.preventDefault();
    store.toast(activeLive() ? 'Stop Live before starting a game.' : 'End the Composer show first.');
  }
});
$('[data-owner-go]').onclick = () => {
  const game = gameStatus();
  go(game ? gamePath(game.id) : '/live');
};
$('[data-owner-end]').onclick = async () => {
  const game = gameStatus();
  if (!game) { livePlayer.stopLive(); renderShow(); return; }
  if (game.leave !== 'leave' || await confirmNote({title:'Leave the round?', text:'You’ll give up this round. If too few players remain, the round ends for everyone.', yes:'Leave round'})) {
    const current = gameStatus();
    if (current?.id === game.id && current.leave === game.leave) leaveGame();
  }
};

let wasShow = false;
function renderShow() {
  const on = S.show.on && S.mode !== 'setup' && !setupHeld();
  // a game is not a show: in the Games tab nothing is said about it; elsewhere it is called a game
  const owner = renderOwner();
  const game = owner === 'Games';
  $('[data-show]').hidden = !on || game;
  $('[data-far-song]').hidden = !S.farSong;      // from afar: a song is playing on the sticks
  app.classList.toggle('show-on', on || !!owner);
  if (on && !game) {
    const title = $('#show-title'), head = 'A show is playing';
    if (title.textContent !== head) title.textContent = head;
    const text = showWords(), line = $('[data-show-line]');
    if (line.textContent !== text) line.textContent = text;
  }
  if (on && !wasShow && sheet && sheet.kind === 'live') closeSheet(false);   // a sheet that sends commands to the sticks
  wasShow = on;
  const test = $('[data-act="lu-check"]');
  if (test) test.disabled = store.paused();
  renderFwMark();
}

// ---------- Sticks screen (roll call) ----------

const list = (items) => items.length < 3 ? items.join(' and ') : `${items.slice(0, -1).join(', ')} and ${items[items.length - 1]}`;
let lastN = -1;

function noteHTML({ title, lines = [], checks = [], buttons = '', tape = '#ffe100', tilt = -1.6, extra = '' }) {
  return `<div class="note" style="--tape:${tape};--tilt:${tilt}deg">
    <h3>${title}</h3>
    ${lines.map((l) => `<p>${l}</p>`).join('')}${extra}
    ${checks.length ? `<ul class="checks">${checks.map((c) => `<li>${c}</li>`).join('')}</ul>` : ''}
    ${buttons ? `<div class="note-actions">${buttons}</div>` : ''}
  </div>`;
}

function renderManageSticks() {
  const sec = $('#s-manage');
  const away = isAway();
  const n = store.online().length, of = away ? n : S.expected;
  // away, the sticks that did not come along are at home, not missing
  const missing = away ? [] : S.sticks.filter((s) => !s.online);
  const unreachable = !S.net.reachable;
  sec.classList.toggle('is-unreachable', unreachable);
  sec.classList.toggle('is-searching', S.search.active);

  $('[data-manage-n]').textContent = n;
  $('[data-manage-of]').textContent = of;
  if (n !== lastN) {
    const el = $('.hero-count');
    if (lastN >= 0 && n > lastN) { el.classList.remove('bump'); void el.offsetWidth; el.classList.add('bump'); }
    lastN = n;
  }

  const tape = $('[data-manage-tape]');
  tape.classList.toggle('in', S.search.active);
  $('[data-away-tape]').classList.toggle('in', away && !S.search.active && !unreachable);
  const hostLine = $('[data-manage-host]'), host = hostStick();
  const hl = away && S.net.own ? `${esc(host ? host.name : 'A stick')} is hosting ${esc(S.net.own.ssid)}` : '';
  hostLine.hidden = !hl;
  if (hostLine.innerHTML !== hl) hostLine.innerHTML = hl;
  const elapsed = (performance.now() - S.search.t0) / 1000;

  // status line
  const status = $('[data-manage-status]');
  let st = '';
  if (unreachable) st = '';
  else if (S.search.active && missing.length && elapsed > 3.4) st = `Still looking for ${list(missing.map((s) => esc(s.name)))}`;
  else if (!S.search.active && missing.length && n > 0) st = `<span class="marker marker--in">Missing: ${list(missing.map((s) => esc(s.name)))}</span>`;
  status.innerHTML = st;

  // buttons and notes
  const actions = $('[data-manage-actions]'), note = $('[data-manage-note]');
  let a = '', nt = '';
  if (unreachable) {
    nt = noteHTML({
      title: "Can't reach your sticks",
      lines: ['Check this phone is on the Sticks Wi-Fi, then come back.'],
      checks: ['Phone joined to the Sticks Wi-Fi', 'Router plugged in and started (about a minute)', 'Android: choose “Stay connected” if it says the network has no internet'],
      buttons: '<button class="btn" type="button" data-act="search-again">Try again</button>',
      tape: '#ff2d95', tilt: 1.4,
    });
  } else if (!S.ready) {
    a = '';
  } else if (n === 0 && !S.search.active) {
    nt = noteHTML({
      title: 'No sticks answered',
      checks: ['Sticks are plugged in', 'Router is on (it takes about a minute to start)', 'Sticks are close enough to the router'],
      buttons: '<button class="btn" type="button" data-act="search-again">Search again</button>',
      tape: '#ff2d95', tilt: -1.4,
    });
  } else if (n > 0) {
    if (missing.length && !S.search.active) {
      a = `<button class="btn" type="button" data-act="to-effects">Control the other ${n}</button><button class="btn btn--ghost" type="button" data-act="search-again">Search again</button>`;
      const m = missing[0];
      nt = noteHTML({
        title: missing.length === 1 ? `${esc(m.name)} is missing` : `${missing.length} sticks are missing`,
        lines: [...missing.map((s) => `${esc(s.name)} was last seen ${store.ago(s.lastSeen)}.`), 'Check:'],
        checks: ['It is plugged in', 'It is close enough to the router', 'Press its Reset button to restart it'],
        tilt: -1.6,
      });
    } else {
      a = '';   // nothing is wrong, so nothing to press: Effects is one tap away in the tab bar
    }
  }
  // sticks that are powered on nearby but have no Wi-Fi yet
  if (S.ready && !unreachable && S.pending.length) nt = pendingNote() + nt;
  if (S.ready && !unreachable && S.full.length) nt = fullNote() + nt;
  if (actions.dataset.html !== a) { actions.innerHTML = a; actions.dataset.html = a; }
  if (note.dataset.html !== nt) { note.innerHTML = nt; note.dataset.html = nt; }

  renderRoll();
}

// sticks the others hear but have no room for (AIL-232)
function fullNote() {
  const k = S.full.length, names = S.full.map((s) => esc(s.name || `Stick ${s.slot || '?'}`));
  return noteHTML({
    title: k === 1 ? `${names[0]} can't join` : `${k} sticks can't join`,
    lines: [`${k === 1 ? '' : `${list(names)}. `}One network holds ${S.limit} sticks. Switch one off and ${k === 1 ? 'it' : 'one of these'} takes its place.`],
    tape: '#ff2d95', tilt: -1.2,
  });
}

function pendingNote() {
  const k = S.pending.length;
  return noteHTML({
    title: k === 1 ? '1 new stick nearby' : `${k} new sticks nearby`,
    lines: [`${k === 1 ? 'It has' : 'They have'} no Wi-Fi yet. Adding ${k === 1 ? 'it' : 'them'} shares the login for ${esc(S.net.ssid || 'this network')}.`],
    buttons: `<button class="btn btn--dark" type="button" data-act="adopt-all">Add ${k === 1 ? 'it' : `all ${k}`}</button>`,
    tape: '#7dff1a', tilt: 1.2,
  });
}

function rollSub(st) {
  if (st.blink > 0) return 'Blinking';
  if (st.online && st.stream) return 'In the show';
  if (store.onDesk(st)) return 'On the desk';
  if (st.online && isAway() && hostStick() === st) return `Hosting · ${store.signalWord(st.rssi)} signal`;
  if (st.online) return `${store.lentFrom(st) ? `From ${store.groupName(store.lentFrom(st).id)} · ` : ''}${store.isOff(st) ? 'Switched off · ' : ''}${store.signalWord(st.rssi)} signal${store.hasOwn(st) ? ' · Set differently' : ''}${store.cmpVer(st.fw, store.newestFw()) < 0 ? ' · Older firmware' : ''}`;
  if (st.lastSeen == null) return 'Joining…';
  if (st.checking) return 'Looking…';
  if (!S.net.reachable) return `Last seen ${store.ago(st.lastSeen)}`;
  if (isAway()) return `On ${homeName()}`;
  return `Not responding · last seen ${store.ago(st.lastSeen)}`;
}

// ---------- groups ----------
// Every command goes to one group: the group of the stick the phone talks to. The bar picks it;
// it shows only when there is more than one group.

// A group's sticks that are in another group for now, and the button that sends them back.
function awayHTML(g) {
  const away = store.awayFrom(g.id);
  if (!away.length) return '';
  const where = [...new Set(away.map((st) => st.group || S.groupId))];
  return `<div class="away-row">
      <span class="other-name">${esc(who(away))} ${away.length === 1 ? 'is' : 'are'} in ${where.length === 1 ? esc(store.groupName(where[0])) : 'other groups'}</span>
      <button class="btn btn--yellow btn--small" type="button" data-act="send-back" data-group="${esc(g.id)}">Send back</button>
      ${g.sticks ? '' : `<button class="btn btn--ghost btn--small" type="button" data-act="keep-here" data-group="${esc(g.id)}">Remove group</button>`}
    </div>`;
}
const count = (n) => n === 1 ? '1 stick' : `${n} sticks`;

// Which group the phone controls: one line with its name, and every group in a sheet behind it.
// The same for two groups or ten.
const openGroups = new Set();   // other groups unfolded on the Sticks tab
function renderGroups() {
  const groups = store.allGroups(), many = groups.length > 1;
  const mine = groups.find((g) => g.id === S.groupId) || { id: S.groupId, name: S.groupName, sticks: S.sticks.length };
  const html = `<button class="gswitch" type="button" data-act="groups-sheet" title="${esc(store.shownName(mine))}" aria-haspopup="dialog">
      <span class="gswitch-name${store.shownName(mine).length>7?" long-group":""}">${esc(store.shownName(mine))}</span>
      <span class="gswitch-n">${store.online().length}/${S.sticks.length} online</span>
      <span class="gswitch-all">${groups.length} groups<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M6 9l6 6 6-6"/></svg></span>
    </button>`;
  for (const bar of $$('[data-groupbar]')) {
    bar.hidden = !many;
    if (bar.dataset.drawn !== html) { bar.innerHTML = html; bar.dataset.drawn = html; }
  }
  if (sheet && sheet.kind === 'groups') drawGroupsSheet();
  // with one group the app does not mention groups
  const title = $('[data-group-title]');
  const head = many ? `${esc(store.shownName(mine))} <span class="h2-n">${count(S.sticks.length)}</span>` : isAway() ? 'Out with you' : 'Your sticks';
  if (title.dataset.drawn !== head) { title.innerHTML = head; title.dataset.drawn = head; }
  $('[data-act="group-rename"]').hidden = !many;
  $('.list-head [data-act="lineup"]').textContent = many ? 'Order' : 'Set the order';
  $('.list-head [data-act="align"]').hidden = !canAlign();
  $('.list-head').classList.toggle('is-many', many);
  const awayBox = $('.away[data-away]'), away = many ? awayHTML(mine) : '';   // not the row of sticks, which carries data-away too
  if (awayBox.dataset.drawn !== away) { awayBox.innerHTML = away; awayBox.dataset.drawn = away; }
  // the other groups, folded: a line each, their sticks one tap away
  const box = $('[data-other-groups]');
  const rest = groups.filter((g) => g.id !== S.groupId);
  const others = rest.length ? `<div class="group-head"><h2 class="h2">Other groups <span class="h2-n">${rest.length}</span></h2></div>
    <ol class="ogroups">${rest.map((g) => {
    const sticks = S.others.filter((st) => st.group === g.id), on = sticks.filter((st) => st.online).length;
    const open = openGroups.has(g.id);
    return `<li class="ogroup${open ? ' is-open' : ''}">
      <button class="ogroup-head" type="button" data-act="fold-group" data-group="${esc(g.id)}" aria-expanded="${open}">
        <span class="ogroup-name">${esc(store.shownName(g))}</span>
        <span class="ogroup-n">${sticks.length && on < sticks.length ? `${on} of ${sticks.length} online` : count(sticks.length)}</span>
        <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M6 9l6 6 6-6"/></svg>
      </button>
      ${open ? `<div class="ogroup-body">
        <ol class="roll roll--other">${sticks.map((st) => `<li class="other-stick${st.online ? '' : ' is-off'}">
          <span class="roll-num" aria-hidden="true">${num2(st.num || '')}</span>
          <span class="roll-main">
            <span class="other-stick-name">${esc(st.name)}</span>
            <span class="roll-sub">${store.lentFrom(st) ? `From ${esc(store.groupName(store.lentFrom(st).id))}` : !st.online ? 'Not responding' : st.own && store.isOff(st) ? 'Switched off' : `${store.signalWord(st.rssi)} signal`}</span>
          </span>
          <button class="btn btn--ghost btn--small btn--move" type="button" data-act="bring" data-stick="${esc(st.id)}" aria-label="Move ${esc(st.name)} to ${esc(store.shownName(mine))}">Move here</button>
        </li>`).join('')}</ol>${awayHTML(g)}
        ${sticks.length ? `<button class="btn btn--ghost btn--small ogroup-go" type="button" data-act="pick-group" data-group="${esc(g.id)}">Control ${esc(store.shownName(g))}</button>` : ''}
      </div>` : ''}
    </li>`;
  }).join('')}</ol>` : '';
  if (box.dataset.drawn !== others) { box.innerHTML = others; box.dataset.drawn = others; }
  // one control that reaches every group
  const every = $('[data-every]'), live = S.groups.length > 1;
  every.hidden = !live;
  if (live) {
    const inp = $('[data-every-brightness]');
    if (document.activeElement !== inp) inp.value = Math.round(S.group.brightness * 100);
    fill(inp);
    $('[data-out="every-brightness"]').textContent = `${inp.value}%`;
  }
}

// The sheet behind the group line: every group, the one this phone controls ticked.
function groupsSheetHTML() {
  const groups = store.allGroups();
  return `<h2 class="h1">Groups</h2>
    <ol class="sig gsheet">${groups.map((g) => {
      const cur = g.id === S.groupId;
      const n = !g.sticks ? 'No sticks' : g.online != null && g.online < g.sticks ? `${g.online} of ${g.sticks} online` : count(g.sticks);
      return `<li><button class="sig-row sig-row--pick" type="button" data-act="pick-group" data-group="${esc(g.id)}" aria-pressed="${cur}" ${g.sticks ? '' : 'disabled'}>
        <span class="gsheet-tick" aria-hidden="true">${cur ? '<svg viewBox="0 0 24 24"><path d="M5 12.5l4.5 4.5L19 7.5"/></svg>' : ''}</span>
        <span class="sig-name">${esc(store.shownName(g))}</span><span class="sig-word">${n}</span></button></li>`;
    }).join('')}</ol>`;
}
function drawGroupsSheet() {
  const html = groupsSheetHTML();
  if (sheet.el.dataset.drawn !== html) { sheet.el.querySelector('.gsheet-body').innerHTML = html; sheet.el.dataset.drawn = html; }
}
function groupsSheet() {
  const html = groupsSheetHTML();
  const el = openSheet(`<div class="gsheet-body">${html}</div>`, { cls: 'sheet--full', label: 'Groups', kind: 'groups' });
  el.dataset.drawn = html;
}

// The sheet behind Move to group: the other groups, or a new one. `ids` are sticks of this group.
let moving = [];
function moveSheet(ids) {
  moving = ids;
  const sticks = ids.map(store.byId).filter(Boolean);
  if (!sticks.length) return;
  const title = `Move ${sticks.length === 1 ? sticks[0].name : `${sticks.length} sticks`} to`;
  const groups = store.allGroups().filter((g) => g.id !== S.groupId);
  openSheet(`<h2 class="h1">${esc(title)}</h2>
    ${groups.length ? `<ol class="sig">${groups.map((g) => `<li><button class="sig-row sig-row--pick sig-row--group" type="button" data-act="move-to" data-group="${esc(g.id)}">
      <span class="sig-name">${esc(store.shownName(g))}</span><span class="sig-word">${g.sticks ? count(g.sticks) : 'No sticks'}</span></button></li>`).join('')}</ol>` : ''}
    <label class="lab" for="new-group">New group</label>
    <div class="field"><input id="new-group" class="one-name" type="text" maxlength="20" value="${esc(store.nextGroupName())}" enterkeyhint="done" autocomplete="off" autocapitalize="words" spellcheck="false"></div>
    <div class="stack setup-actions">
      <button class="btn" type="button" data-act="move-new">Make the group</button>
      <button class="btn btn--ghost" type="button" data-act="sheet-close">Cancel</button>
    </div>`, { cls: 'sheet--full', label: title });
}

function renameGroupSheet() {
  openSheet(`<h2 class="h1">Rename group</h2>
    <label class="lab" for="group-name">Group name</label>
    <div class="field"><input id="group-name" class="one-name" type="text" maxlength="20" value="${esc(store.groupName(S.groupId))}" enterkeyhint="done" autocomplete="off" autocapitalize="words" spellcheck="false"></div>
    <div class="stack setup-actions">
      <button class="btn" type="button" data-act="group-name-save">Save</button>
      <button class="btn btn--ghost" type="button" data-act="sheet-close">Cancel</button>
    </div>`, { cls: 'sheet--full', label: 'Rename group' });
}

function renderRoll() {
  const ol = $('[data-roll]');
  const ids = S.sticks.map((s) => `${s.id}:${s.num}`).join(',');
  if (ol.dataset.ids !== ids && !(ol.contains(document.activeElement) && document.activeElement.matches('input'))) {
    ol.dataset.ids = ids;
    ol.innerHTML = S.sticks.map((st) => `<li class="roll-row" data-id="${esc(st.id)}">
      <button class="pick" type="button" role="checkbox" aria-checked="false" data-act="pick" aria-label="Pick ${esc(st.name)}"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M5 12.5l4.5 4.5L19 7.5"/></svg></button>
      <span class="roll-bar" aria-hidden="true"></span>
      <span class="roll-num" aria-hidden="true">${num2(st.num)}</span>
      <button class="roll-main" type="button" data-act="open">
        <span class="roll-name">${esc(st.name)}</span>
        <span class="roll-sub"></span>
      </button>
      <button class="round round--small" type="button" data-act="open" tabindex="-1" aria-hidden="true"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 5l7 7-7 7"/></svg></button>
    </li>`).join('');
  }
  for (const li of $$('.roll-row', ol)) {
    const st = store.byId(li.dataset.id);
    if (!st) continue;
    li.classList.toggle('is-off', !st.online);
    li.hidden = isAway() && !st.online;
    li.classList.toggle('is-blink', st.blink > 0);
    li.classList.toggle('in-show', st.online && st.stream);
    $('.roll-sub', li).textContent = rollSub(st);
    const name = $('.roll-name', li);
    if (name.textContent !== st.name) name.textContent = st.name;
    const pick = $('.pick', li);
    pick.setAttribute('aria-checked', String(S.target.has(st.id)));
    pick.disabled = !st.online || store.paused();
  }
  $('.list-head').hidden = !S.sticks.length;
  // away: the sticks that stayed behind, in one dim line
  const box = $('[data-at-home]'), home = isAway() ? S.sticks.filter((st) => !st.online) : [];
  const hh = home.length ? `<h2 class="h2 at-home-h">At home</h2>
    <ol class="roll"><li class="other-row is-off"><span class="other-name">${stickNames(home)}</span><span class="sig-db">On ${esc(homeName())}</span></li></ol>` : '';
  if (box.dataset.drawn !== hh) { box.innerHTML = hh; box.dataset.drawn = hh; }
}

// the yellow tape that runs while the app is looking
$('[data-manage-tape] .tape-track').innerHTML = Array.from({ length: 12 }, () => '<span>Finding sticks</span>').join('');
// the cyan tape while the sticks are away from home
$('[data-away-tape] .tape-track').innerHTML = Array.from({ length: 16 }, () => '<span>Away</span>').join('');

// ---------- Effects screen ----------

const tiles = [];
const isMusic = (id) => !!(EFFECT_BY_ID[id] && EFFECT_BY_ID[id].group === 'audio');
// The effects in the grid. The music effects are not among them: they have their own row of
// tiles under the Audio reactive switch, shown only while Audio is on.
const gridEffects = () => EFFECTS.filter((fx) => fx.group !== 'audio' && fx.group !== 'sync');
const musicEffects = () => [LIVE_EFFECT, ...EFFECTS.filter((fx) => fx.group === 'audio')];
// The show effects (a song's own looks) have a section of their own at the end of the grid.
const listEffects = () => [...gridEffects(), ...SHOW_EFFECTS];
// Collection shortcuts are local navigation, separate from Live performance pads.
// No view change issues a light command, changes the target or restarts an effect.
const heroPicks = [
  'confetti', 'celebrate', 's-firework',
  'orrery', 'locksmith', 'murmur',
  'relay', 'pingpong', 'stack',
  'aurora', 'rain', 'breathe',
].map((id) => EFFECT_BY_ID[id]);
let library = 'all', tilesAudio = null;
const scroller = $('#s-effects');
const filter=$('[data-filter-fx]'), openFilter=$('[data-search-fx]');
const pages = $('[data-fx-grid]'), pager = $('[data-pager]');
const pageSize = 6;
let picks = [], pageIndex = 0, nextPage = null;
// All shows every effect in one list that scrolls up and down, a heading for each family.
// Heroes and Home keep their pages of six.
let listing = false;
const jump = $('[data-fx-jump]');
// Favorites repeat a dozen effects at the top. The music family listens when one of its effects is picked.
// Home is Living Day, the one effect that follows the clock: it keeps its own card with the hours it runs to.
const FAMILIES = [['hero', 'Favorites'], ['classic', 'Classics'], ['kinetic', 'Kinetic'], ['dark', 'Dark Room'], ['holiday', 'Holidays'], ['show', 'Show'], ['home', 'Home'], ['music', 'Follows the music']];
const family = (fx) => (fx.id === 'livingday' ? 'home' : fx.group !== 'hero' && fx.group !== 'music' && fx.group !== 'home' && FAMILIES.some(([key]) => key === fx.group) ? fx.group : 'classic');
// A heading sticks to the top of the list, so its family's tiles say where the family starts.
const families = () => $$('.fx-grid[data-family]', pages);
const HEAD = 34;
// In the iPhone look the list is as tall as its effects and the page scrolls: where the pinned
// part of the page ends (the sticks, the effect's name, the families).
const pinnedEnd = () => scroller.getBoundingClientRect().top + (parseFloat(getComputedStyle(jump).top) || 0) + jump.offsetHeight;
function markFamily() {
  if (!listing) return;
  let now = null;
  if (iosLook) {
    const line = pinnedEnd() + 60;
    for (const g of families()) if (g.getBoundingClientRect().top <= line) now = g.dataset.family;
    if (!now) now = families()[0]?.dataset.family;
    if (scroller.scrollTop > 0 && scroller.scrollTop + scroller.clientHeight >= scroller.scrollHeight - 2) now = families().at(-1)?.dataset.family;
    for (const b of $$('[data-family]', jump)) b.setAttribute('aria-current', String(b.dataset.family === now));
    return;
  }
  const line = pages.scrollTop + 40;
  for (const g of families()) if (g.offsetTop - HEAD <= line) now = g.dataset.family;
  if (pages.scrollTop > 0 && pages.scrollTop + pages.clientHeight >= pages.scrollHeight - 2) now = families().at(-1)?.dataset.family;
  for (const b of $$('[data-family]', jump)) b.setAttribute('aria-current', String(b.dataset.family === now));
}
// The list takes the room from where it starts down to the tabs. Past its last row the screen
// itself scrolls on to brightness, speed and color.
function fitList() {
  if (!listing || iosLook) { pages.style.height = ''; return; }
  if (screen !== 'effects' || !pages.clientWidth) return;
  const top = pages.getBoundingClientRect().top - scroller.getBoundingClientRect().top + scroller.scrollTop;
  const tune = $('[data-tune]');
  const room = Math.max(190, Math.round(scroller.clientHeight - top - 12 - (tune ? tune.offsetHeight + 12 : 0)));
  if (pages.style.height !== room + 'px') { pages.style.height = room + 'px'; markFamily(); }
  // The estimate above ignores what sits around the bar on a given phone. Measure where the bar
  // really ends and give or take the difference, so it always rests just above the tabs.
  if (tune && scroller.scrollTop === 0) {
    const floor = Math.min(scroller.getBoundingClientRect().bottom, $('.tabs').getBoundingClientRect().top);
    const off = Math.round(tune.getBoundingClientRect().bottom + 8 - floor);
    const exact = Math.max(150, pages.clientHeight - off);
    if (off && pages.style.height !== exact + 'px') { pages.style.height = exact + 'px'; markFamily(); }
  }
}
function showActiveTile(id) {
  if (iosLook) { markFamily(); return; }   // the page opens at its top: the name above the list says what plays
  const on = id ? $(`.fx[data-fx="${id}"]`, pages) : null;
  pages.scrollTop = on ? Math.max(0, on.offsetTop - pages.clientHeight / 2 + on.offsetHeight / 2) : 0;
  markFamily();
}
jump.onclick = (e) => {
  const b = e.target.closest('button');
  if (!b) return;
  if (b.dataset.jumpSearch !== undefined) { searchMode(true); return; }
  const g = families().find((x) => x.dataset.family === b.dataset.family);
  if (g && iosLook) {
    const head = g.previousElementSibling || g;
    const top = Math.max(0, scroller.scrollTop + head.getBoundingClientRect().top - pinnedEnd() - 4);
    scroller.scrollTo({ top, behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth' });
    return;
  }
  if (g) pages.scrollTo({ top: g.offsetTop - HEAD, behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth' });
};
function showResults(reset = false) {
  buildTiles(reset);
  renderEffects();
}
function searchMode(on) {
  const closing = !on && !$('#fx-search').hidden;
  if (closing) dismissFilterKeyboard();
  $('#fx-search').hidden=!on;
  // the iPhone look: the search field goes to the top of the screen, and the results get the room
  if (iosLook && on) requestAnimationFrame(() => $('#fx-search').scrollIntoView({ block: 'start' }));
  openFilter.setAttribute('aria-expanded',String(on));
  openFilter.hidden=on;
  filter.value='';
  if (on) { library='all'; replaceAddress(pageFor(libraryPath(library))); }
  showResults(true);
  if (on) filter.focus();
  if (closing) revealLibrary();
}
openFilter.onclick=()=>searchMode(true);
$('[data-search-done]').onclick=()=>searchMode(false);
filter.oninput=()=>showResults(true);
filter.onkeydown=e=>{
  if (e.key==='Escape') { e.preventDefault(); searchMode(false); openFilter.focus(); }
  if (e.key==='Enter') dismissFilterKeyboard();
};
function showPageLabel(page) {
  if (listing) { pager.hidden = true; return; }
  pageIndex = Math.max(0, Math.min(page, Math.ceil(picks.length/pageSize)-1));
  const start=pageIndex*pageSize, end=Math.min(start+pageSize,picks.length);
  pager.hidden=picks.length<=pageSize;
  $('[data-page-prev]').disabled=pageIndex===0;
  $('[data-page-next]').disabled=end===picks.length;
  const labels={kinetic:'Kinetic',dark:'Dark Room',holiday:'Holidays',show:'Show'};
  const group=labels[picks[start]?.group];
  const prefix=library==='all' && group && group===labels[picks[end-1]?.group] ? group+' · ' : '';
  $('[data-page-count]').textContent=prefix+(start+1)+'–'+end+' of '+picks.length;
}
function toPage(page) {
  showPageLabel(page);
  if (listing) return;
  if (!pages.clientWidth) { nextPage=pageIndex; return; }
  nextPage=null;
  pages.scrollLeft=pageIndex*pages.clientWidth;
  refreshViewport();
}
$('[data-page-prev]').onclick=()=>{ toPage(pageIndex-1); revealLibrary(); };
$('[data-page-next]').onclick=()=>{ toPage(pageIndex+1); revealLibrary(); };
pages.addEventListener('scroll',()=>{
  refreshViewport();
  if (listing) { markFamily(); return; }
  if (!pages.clientWidth || nextPage!==null) return;
  const index=Math.round(pages.scrollLeft/pages.clientWidth);
  if(index!==pageIndex)showPageLabel(index);
},{passive:true});
// Cache the visible strip of tiles in phone coordinates. A viewport resize
// can change the frame's transform without producing intersection events.
let inView = null;
function refreshViewport() { inView = null; }
scroller.addEventListener('scroll', refreshViewport, {passive:true});
if (iosLook) scroller.addEventListener('scroll', markFamily, {passive:true});
new ResizeObserver(refreshViewport).observe($('.panel'));
// Refit on the next frame, once for however many things changed size: refitting inside the
// observer makes the browser report a resize loop.
let refitQueued = 0;
const refitSoon = () => { if (!refitQueued) refitQueued = requestAnimationFrame(() => { refitQueued = 0; fitList(); }); };
new ResizeObserver(refitSoon).observe($('.deck'));
{
  // Whatever sits above the list can change height after it is drawn: the preview, the name row, the chips.
  const refit = new ResizeObserver(refitSoon);
  for (const el of [$('[data-tune]'), scroller, $('#effect-preview'), $('.current-effect', scroller), jump]) if (el) refit.observe(el);
}
function visibleTiles() {
  if (inView) return inView;
  const bounds = scroller.getBoundingClientRect();
  inView = tiles.filter(t => {
    const rect = t.btn.getBoundingClientRect();
    return rect.width && rect.bottom > bounds.top && rect.top < bounds.bottom && rect.right > bounds.left && rect.left < bounds.right;
  });
  return inView;
}

function buildTiles(reset = false) {
  const grid = $('[data-fx-grid]');
  grid.textContent = ''; tiles.length = 0;
  tilesAudio = S.audio;
  const all = listEffects();
  $('[data-fx-count]').textContent = all.length;
  for (const b of $$('[data-library]')) b.setAttribute('aria-pressed', String(library === b.dataset.library));
  const tile = (fx, into) => {
    const b = document.createElement('button');
    b.type = 'button'; b.className = fx.name.length > 10 ? 'fx fx--long' : 'fx'; b.dataset.fx = fx.id;
    b.setAttribute('aria-pressed', 'false');
    b.innerHTML = `<canvas aria-hidden="true"></canvas><span>${fx.name}</span>`;
    if (fx.flash) b.dataset.flash = '';   // quick flashes: the tile says so
    if (fx.id === 'livingday' && (library === 'home' || into.dataset.family === 'home')) {
      b.classList.add('fx-day');
      $('span', b).insertAdjacentHTML('beforeend', '<small>First Light at wake</small><small data-day-hours></small>');
    }
    into.appendChild(b);
    const cv = $('canvas', b);
    tiles.push({ fx, btn: b, cv, ctx: cv.getContext('2d'), w: 0, h: 0 });
  };
  picks = library === 'heroes' ? heroPicks : library === 'home' ? [EFFECT_BY_ID.livingday] : all;
  const searching=!$('#fx-search').hidden;
  const empty=$('[data-empty-fx]');
  if(searching){
    const term=filter.value.toLowerCase().trim();
    picks=picks.filter(fx=>fx.name.toLowerCase().includes(term));
  }
  empty.hidden = picks.length > 0;
  grid.hidden = !picks.length;
  listing = library === 'all';
  grid.classList.toggle('effect-list', listing);
  scroller.classList.toggle('is-listing', listing);
  jump.hidden = !listing || searching;
  $('[data-fx-footer]').hidden = listing || (searching && picks.length <= pageSize);
  if (listing) {
    const shown = [];
    for (const [key, name] of FAMILIES) {
      const term = searching ? filter.value.toLowerCase().trim() : '';
      const mine = key === 'hero' ? (searching ? [] : heroPicks.filter((fx) => picks.includes(fx)))
        : key === 'music' ? musicEffects().filter((fx) => fx.name.toLowerCase().includes(term))
        : picks.filter((fx) => family(fx) === key);
      if (!mine.length) continue;
      shown.push([key, name]);
      const head = document.createElement('h3');
      head.className = 'fx-head'; head.dataset.family = key;
      head.innerHTML = `<b>${name}</b><span>${mine.length}</span>`;
      const section = document.createElement('div');
      section.className = 'fx-grid'; section.dataset.family = key;
      section.setAttribute('role', 'group'); section.setAttribute('aria-label', name);
      grid.append(head, section);
      for (const fx of mine) tile(fx, section);
    }
    jump.replaceChildren($('[data-jump-search]', jump), ...shown.map(([key, name]) => {
      const b = document.createElement('button');
      b.type = 'button'; b.dataset.family = key; b.textContent = name;
      return b;
    }));
  }
  else for (let i=0; i<picks.length; i+=pageSize) {
    const page=document.createElement('div');
    page.className='fx-grid effect-page';
    page.setAttribute('role','group');
    page.setAttribute('aria-label','Effects '+(i+1)+' to '+Math.min(i+pageSize,picks.length));
    grid.appendChild(page);
    for(const fx of picks.slice(i,i+pageSize)) tile(fx,page);
  }
  const selected=store.readSetting('effect');
  const index=selected.mixed || searching ? -1 : picks.findIndex(f=>f.id===selected.value);
  const keep = pages.scrollTop;
  toPage(reset ? Math.max(0,Math.floor(index/pageSize)) : pageIndex);
  if (listing) {
    fitList();
    if (reset) showActiveTile(selected.mixed || searching ? null : selected.value); else { pages.scrollTop = keep; markFamily(); }
  } else pages.style.height = '';
  const music = $('[data-fx-music]');
  music.textContent = '';
  music.hidden = true;   // the music effects are a family in the list now
  sizeTiles();
  pauseControls();
}
function sizeTiles() {
  refreshViewport();
  fitList();
  if (nextPage!==null && pages.clientWidth) toPage(nextPage);
  const dpr = 2;
  const resized = [];
  for (const t of tiles) {
    const w = t.cv.clientWidth, h = t.cv.clientHeight;
    if (w && h && (t.w !== w || t.h !== h)) resized.push({ t, w, h });
  }
  for (const {t,w,h} of resized) {
    t.w = w; t.h = h; t.dpr = dpr;
    t.cv.width = Math.round(w * dpr); t.cv.height = Math.round(h * dpr);
  }
}

const tmp = [0, 0, 0];
function drawTiles() {
  const line = store.previewTargets(), count = Math.max(1, line.length);
  const tint = store.readSetting('color');
  const colors = line.map((st) => store.colorRGB(tint.mixed ? store.eff(st).color : tint.value));
  const current = store.readSetting('effect');
  for (const t of visibleTiles()) {
    if (!t.w) continue;
    const { ctx, w, h, fx } = t;
    const active = !current.mixed && current.value === fx.id;
    // For large installations, sample evenly across the line in the small tiles.
    // Always pass the full number of participants to the renderer.
    const columns = Math.min(count, active ? Math.floor(w / 3) : 6);
    const stride = Math.min(21, (w - 4) / columns), width = Math.min(5.5, stride * 0.55);
    const rows = Math.floor(h / 2), dy = h / rows;
    const gain = S.audio && fx.group !== 'audio' && fx.group !== 'show' ? 0.55 + 0.45 * store.beatLevel : 1;
    ctx.setTransform(t.dpr, 0, 0, t.dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    for (let j = 0; j < columns; j++) {
      const index = columns === 1 ? 0 : Math.round(j * (count - 1) / (columns - 1));
      const st = line[index], n = st?.leds || store.N;
      const c = store.previewStrip(st, index, count, colors[index] || null);
      const x = (w - width) / 2 + (j - (columns - 1) / 2) * stride;
      ctx.fillStyle = '#292832';
      ctx.fillRect(x, 0, width, h);
      for (let row = 0; row < rows; row++) {
        // Keep highlights narrower than one preview row, including tumbling foil.
        let r = 0, g = 0, b = 0, peak = 0;
        const samples = active ? 5 : 3;
        for (let a = 0; a < samples; a++) {
          const p = (row + (a + 0.5) / samples) / rows;
          const i = Math.floor(p * n);
          tmp[0] = tmp[1] = tmp[2] = 0;
          fx.fn((i + 0.5) / n, i, n, c, tmp);
          const m = Math.max(...tmp);
          if (m > peak) { peak = m; [r, g, b] = tmp; }
        }
        if (peak < 0.008) continue;
        const y = h - (row + 1) * dy;
        const f = exposure(peak * gain) * gain * 1.13;
        ctx.fillStyle = css(r*f, g*f, b*f);
        ctx.fillRect(x, y, width, dy * .84);
        ctx.globalAlpha = .12;
        ctx.fillRect(x - width*.4, y-.45, width*1.8, dy+.9);
        ctx.globalAlpha = .046;
        ctx.fillRect(x - width, y-1.1, width*3, dy+2.2);
        ctx.globalAlpha = 1;
      }
    }
  }
}

// A pointer, keyboard or color-picker interaction belongs to the original
// selection, even if an offline stick returns before the gesture ends.
function guardGesture(input) {
  let revision;
  const begin = e => { if (!e.repeat) revision = store.targetRevision; };
  input.addEventListener('pointerdown', begin);
  input.addEventListener('keydown', begin);
  input.addEventListener('input', e => {
    if (!store.canEditLights() || (revision !== undefined && revision !== store.targetRevision)) {
      e.stopImmediatePropagation();
      renderEffects();
    }
  }, true);
}
// colour swatches
(function buildSwatches() {
  const box = $('[data-swatches]');
  const opts = [{ id: 'auto', name: 'Auto, cycles through six colors', css: '' }, ...PALETTE, { id: 'white', name: 'White', css: '#fff1d6' }];
  const tilt = [-4, 3, -2, 5, -5, 2, -3, 4];
  box.innerHTML = opts.map((p, k) => `<label class="swatch${p.id === 'auto' ? ' swatch--auto' : ''}" style="--c:${p.css};--t:${tilt[k % 8]}deg">
      <input type="radio" name="stick-color" value="${p.id}" aria-label="${p.name}"><span></span></label>`).join('') +
    `<label class="swatch swatch--custom" style="--t:3deg"><input type="color" value="#ff5a36" aria-label="Custom color" data-custom><span><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 5v14M5 12h14"/></svg></span></label>`;
  box.addEventListener('change', (e) => {
    if (e.target.matches('input[type="radio"]')) store.setSetting('color', e.target.value);
  });
  guardGesture($('[data-custom]'));
  $('[data-custom]').addEventListener('input', (e) => store.setSetting('color', e.target.value));
})();

// sliders
const bri = $('[data-bind="brightness"]'), spd = $('[data-bind="speed"]');
const fill = (inp) => inp.parentElement.style.setProperty('--p', `${((inp.value - inp.min) / (inp.max - inp.min)) * 100}%`);
guardGesture(bri);
guardGesture(spd);
bri.addEventListener('input', () => { fill(bri); store.setSetting('brightness', bri.value / 100); });
spd.addEventListener('input', () => { fill(spd); store.setSetting('speed', parseFloat(spd.value)); });
const everyBri = $('[data-every-brightness]');
guardGesture(everyBri);
everyBri.addEventListener('input', () => { fill(everyBri); $('[data-out="every-brightness"]').textContent = `${everyBri.value}%`; store.everyGroupBrightness(everyBri.value / 100); });

for (const b of $$('[data-switch]')) b.addEventListener('click', () => {
  if (!store.canEditLights()) return;
  const key = b.dataset.switch, value = !S[key];
  store.setGlobal(key, value);
  if (key === 'audio') { setAutoAudio(false); if (!value) leaveMusic(); }
});

// A music effect needs the listening, so picking one switches it on by itself. That is remembered,
// so the next ordinary effect switches it off again, unless the owner turned "To the beat" on.
const AUTO_AUDIO = 'sticks.audio.auto';
function autoAudio() { try { return localStorage.getItem(AUTO_AUDIO) === '1'; } catch { return false; } }
function setAutoAudio(on) { try { if (on) localStorage.setItem(AUTO_AUDIO, '1'); else localStorage.removeItem(AUTO_AUDIO); } catch {} }

// The effect that was on before a music effect, to go back to when Audio is switched off.
let plainEffect = 'rainbow';
function notePlainEffect() { if (!isMusic(S.group.effect) && S.group.effect !== 'insync' && EFFECT_BY_ID[S.group.effect]) plainEffect = S.group.effect; }
// Sync comet is a reversible preview, not a replacement for the saved look.
// Show the preview only for the duration of the test if it was collapsed.
let syncOpenedPreview = false;
function stopSyncCheck() {
  if (!S.syncTest) return;
  if (syncOpenedPreview) showPreview(false);
  syncOpenedPreview = false;
  store.syncTest(false);
}
document.addEventListener('visibilitychange', () => { if (document.hidden) stopSyncCheck(); });
function syncCheck() {
  if (S.syncTest) return stopSyncCheck();
  if (!store.syncTest(true)) {
    store.toast('Stop the current activity before testing sync.');
    return;
  }
  syncOpenedPreview = preview.hidden;
  if (syncOpenedPreview) showPreview(true);
  $('#s-effects').scrollTop = 0;
}
function leaveMusic() {
  if (!isMusic(S.group.effect)) return;
  // a change for every stick, whichever sticks are picked as the target
  const picked = Array.from(S.target);
  S.target.clear();
  store.setSetting('effect', plainEffect);
  for (const id of picked) S.target.add(id);
}

// The controls that change what the sticks show, paused while a show plays. The Audio source
// button is paused in renderEffects, with its other conditions.
const PAUSABLE = '[data-fx-grid] .fx, [data-fx-music] .fx, .swatch input, [data-bind], [data-switch], [data-act="fx-prev"], [data-act="fx-next"], [data-act="sync-check"], [data-act="all-off"], [data-act="target-all"], [data-act="pick-power"], [data-act="every-off"], [data-act="every-on"], [data-every-brightness], [data-act="match"]';
function pauseControls() {
  const paused = !store.canEditLights();
  for (const el of $$(PAUSABLE)) {
    if (el.dataset.act === 'target-all') el.disabled = store.lightsHeld() || S.syncTest;
    else if (el.dataset.act === 'sync-check' && S.syncTest) el.disabled = false;
    else el.disabled = paused;
  }
}
$('[data-target="effects"] .target-acts').insertAdjacentHTML('beforeend',
  '<button class="btn btn--small btn--yellow" type="button" data-act="sync-done" hidden>Stop test</button>');
document.addEventListener('visibilitychange', () => { if (document.hidden) stopSyncCheck(); });
window.addEventListener('pagehide', stopSyncCheck);

// The line under the row of sticks, in Effects and Manage sticks: which sticks the controls change, and
// what can be done with them. Nothing picked: all of them, and All off. Some picked: Switch off or
// on, Move to group, Done.
const pickedDark = (t) => t.length > 0 && t.every(store.isOff);
const who = (sticks) => sticks.length === 1 ? sticks[0].name : `Sticks ${list(sticks.map((s) => s.num || s.name))}`;
function renderTarget() {
  // Only the controller knows the current scene. Keep local navigation usable.
  app.toggleAttribute('data-awaiting-state', !S.ready);
  const on = store.online(), t = store.targets();
  const some = S.target.size > 0;
  const missing = store.missingTargets();
  const blocked = missing.length > 0;
  let html;
  if (!S.ready) html = S.net.reachable && !S.net.lost ? 'Connecting…' : 'Offline';
  else if (!on.length && S.search.active) html = 'Searching…';
  else if (S.syncTest) html = `Sync test · ${on.length} ${on.length === 1 ? 'stick' : 'sticks'}`;
  else if (blocked) html = `<strong>Paused</strong> · ${missing.length === 1 ? esc(missing[0]) : missing.length+' sticks'} offline`;
  else if (!on.length) html = 'No sticks';
  else if (!some && on.length < S.sticks.length) html = `${on.length} online`;
  else if (!some) html = on.length === 1 ? esc(on[0].name) : on.length === 2 ? 'Both sticks' : `All ${on.length} sticks`;
  else if (t.length === 1) html = `<button class="link" type="button" data-act="open" data-id="${t[0].id}">${esc(t[0].name)}<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 5l7 7-7 7"/></svg></button>`;
  else html = `${t.length} sticks: <span class="dim">${t.map((s) => num2(s.num)).join(', ')}</span>`;
  refreshRow('manage'); refreshRow('effects');
  const allDark = pickedDark(on);
  const dark = !S.allOff && on.some(store.isOff);
  for (const box of $$('[data-target]')) {
    box.classList.toggle('is-some', some && !S.syncTest);
    box.classList.toggle('is-missing', blocked);
    box.classList.toggle('is-testing', S.syncTest);
    box.hidden = box.dataset.target === 'manage' && (!S.ready || !S.net.reachable || !on.length);
    const line = $('[data-target-line]', box);
    if (line.dataset.html !== html) { line.innerHTML = html; line.dataset.html = html; }
    const power = $('[data-act="pick-power"]', box), move = $('[data-act="pick-move"]', box), off = $('[data-act="all-off"]', box);
    const all = $('[data-act="target-all"]', box);
    all.hidden = !some || S.syncTest;
    all.textContent = blocked ? 'Use all sticks' : 'Done';
    all.classList.toggle('btn--yellow', blocked);
    all.classList.toggle('btn--ghost', !blocked);
    power.hidden = move.hidden = !some || blocked || S.syncTest;
    power.textContent = pickedDark(t) ? 'Switch on' : 'Switch off';
    off.hidden = some || S.syncTest;
    const stop = $('[data-act="sync-done"]', box);
    if (stop) stop.hidden = !S.syncTest;
    off.setAttribute('aria-pressed', String(allDark));
    off.textContent = allDark || dark ? 'All on' : 'All off';
  }
  pauseControls();
}

function renderEffects() {
  const on = store.online();
  const some = S.target.size > 0;

  const allDark = !S.syncTest && pickedDark(on);
  $('[data-panel]').classList.toggle('is-off', allDark);
  $('[data-off-tape]').hidden = !allDark;
  $('[data-switch-scope]').hidden = !some;
  const hours = $('[data-day-hours]');
  if (hours) {
    const hhmm = (m) => String(Math.floor(m / 60)).padStart(2, '0') + ':' + String(m % 60).padStart(2, '0');
    hours.textContent = S.clock?.known ? `Wake ${hhmm(S.clock.wake ?? 420)} · Bed ${hhmm(S.clock.bed ?? 1350)}` : 'Daytime preview · Clock unavailable';
  }

  // "own settings" note, with all sticks as the target
  const own = store.withOwn(), note = $('[data-own-note]');
  note.hidden = some || !own.length;
  if (!note.hidden) {
    const text = own.length === 1 ? `${esc(own[0].name)} is set differently` : `${own.length} sticks are set differently`;
    const h = `<span>${text}</span><button class="btn btn--small btn--dark" type="button" data-act="match">Make all the same</button>`;
    if (note.dataset.html !== h) { note.innerHTML = h; note.dataset.html = h; }
  }

  // effect
  const fx = store.readSetting('effect');
  const name = $('[data-fx-name]');
  const label = fx.mixed ? 'Mixed' : (EFFECT_BY_ID[fx.value] || EFFECT_BY_ID.rainbow).name;
  const playing = fx.mixed ? null : EFFECT_BY_ID[fx.value];
  name.parentElement.dataset.family = !playing ? '' : playing.group === 'audio' ? 'Follows the music'
    : (FAMILIES.find(([key]) => key === family(playing)) || [])[1] || '';
  if (name.textContent !== label) {
    name.textContent = label;
    name.toggleAttribute('data-wide',label.length>9);
    name.parentElement.classList.toggle('is-long', label.length >= 11);
    name.classList.remove('swipe'); void name.offsetWidth; name.classList.add('swipe');
  }
  for (const tl of tiles) tl.btn.setAttribute('aria-pressed', String(!fx.mixed && tl.fx.id === fx.value));
  // colour
  const col = store.readSetting('color');
  $$('input[name="stick-color"]').forEach((i) => { i.checked = !col.mixed && i.value === col.value; });
  $('.swatch--custom').classList.toggle('is-on', !col.mixed && col.value[0] === '#');
  if (col.value[0] === '#') $('.swatch--custom').style.setProperty('--c', col.value);
  $('[data-color-name]').textContent = col.mixed ? 'Mixed' : store.colorName(col.value);

  // sliders
  const b = store.readSetting('brightness'), sp = store.readSetting('speed');
  if (document.activeElement !== bri || Math.round(bri.value) !== Math.round(b.value * 100)) bri.value = Math.round(b.value * 100);
  if (Math.abs(parseFloat(spd.value) - sp.value) > 0.001) spd.value = sp.value;
  fill(bri); fill(spd);
  $('[data-out="brightness"]').textContent = b.mixed ? 'Mixed' : `${Math.round(b.value * 100)}%`;
  $('[data-out="speed"]').textContent = sp.mixed ? 'Mixed' : `${sp.value.toFixed(1)}×`;

  // switches
  for (const s of $$('[data-switch]')) s.setAttribute('aria-checked', String(!!S[s.dataset.switch]));
  $('[data-sync-text]').textContent = S.syncTest ? 'Testing every online stick' : S.sync ? 'All sticks move together' : 'Each stick runs on its own';
  const sc = $('[data-act="sync-check"]'), checking = S.syncTest;
  sc.classList.toggle('btn--yellow', checking); sc.classList.toggle('btn--ghost', !checking);
  sc.setAttribute('aria-pressed', String(checking));
  sc.textContent = checking ? 'Stop the sync comet' : 'Sync comet';
  const src = store.byId(S.audioSource), at = $('[data-audio-text]');
  at.textContent = !S.audio ? 'When effects follow the music' : src ? `${src.name} is listening` : 'Every stick listens';
  at.closest('button').disabled = !store.canEditLights() || !S.audio || on.length < 2;
  pauseControls();

  // nothing to control, or the connection is gone
  const dead = !on.length || S.net.lost || !S.net.reachable || store.missingTargets().length > 0;
  $('[data-panel]').classList.toggle('is-dead', dead);
  $('[data-panel]').inert = dead;
  // Keep Manage sticks, selection recovery and the preview accessible offline.
  $('.deck').inert = false;
}

// ---------- One stick ----------

let oneView = null;
function settingsList(st) {
  const e = store.eff(st);
  const names = { effect: 'Effect', color: 'Color', brightness: 'Brightness', speed: 'Speed' };
  const val = { effect: (EFFECT_BY_ID[e.effect] || EFFECT_BY_ID.rainbow).name, color: store.colorName(e.color), brightness: `${Math.round(e.brightness * 100)}%`, speed: `${e.speed.toFixed(1)}×` };
  return Object.keys(st.own).filter((k) => k in names).map((k) => `<div><dt>${names[k]}</dt><dd>${val[k]}</dd></div>`).join('');
}

// The stick page keeps its setup in rows that open: place, strip, desk, reset. Which ones are
// open is remembered here, so a redraw does not close what the owner is working in.
const openFolds = new Set();
const FOLD_ICON = {
  group: '<path d="M4 7h16M4 12h16M4 17h10"/>',
  place: '<path d="M6 20V9M12 20V4M18 20v-8"/>',
  strip: '<path d="M12 3v18"/><circle cx="12" cy="6" r="1.4"/><circle cx="12" cy="12" r="1.4"/><circle cx="12" cy="18" r="1.4"/>',
  desk: '<path d="M5 20V10M12 20V4M19 20v-7"/><path d="M3 10h4M10 14h4M17 8h4"/>',
  account: '<circle cx="12" cy="8" r="4"/><path d="M4 20.5a8 8 0 0 1 16 0"/>',
  reset: '<path d="M5 12a7 7 0 1 0 2.3-5.2"/><path d="M5 4v4h4"/>',
};
function fold(key, title, sum, inner) {
  return `
    <details class="fold" data-fold="${key}">
      <summary><svg viewBox="0 0 24 24" aria-hidden="true">${FOLD_ICON[key]}</svg><span>${title}<small>${sum}</small></span></summary>
      <div class="fold-body">${inner}</div>
    </details>`;
}

function renderStick() {
  const st = store.byId(stickId);
  const body = $('[data-one-body]');
  if (!st) { if (screen === 'stick' && S.ready) go(activePage.parent, true); return; }   // before the first state the stick is not known yet
  if (body.contains(document.activeElement) && document.activeElement.matches('input, select')) return;
  if (!oneView || oneView.stick !== st) {
    oneView = new StickView($('[data-one-canvas]'), st, { r: 13 });
    openFolds.clear();
    stages.one.views = [oneView]; stages.one.light.views = stages.one.views;
  }
  account.look([st]);
  const pos = store.position(st), own = store.hasOwn(st), from = store.lentFrom(st);
  const older = store.cmpVer(st.fw, store.newestFw()) < 0;
  const top = Math.max(S.sticks.length, st.num);
  const live = st.online && !store.lightsHeld();   // the controls that change what the stick shows wait for the show to end
  const state = st.online && st.stream ? '<span class="slip">In the show</span>' : store.onDesk(st) ? '<span class="slip slip--cyan">On the desk</span>' : st.online && store.isOff(st) ? '<span class="slip">Switched off</span>' : st.online ? '<span class="slip slip--lime">Online</span>' : st.lastSeen == null ? '<span class="slip">Joining…</span>' : st.checking ? '<span class="slip">Looking…</span>' : isAway() ? `<span class="slip">On ${esc(homeName())}</span>` : '<span class="slip slip--pink">Not responding</span>';
  const facts = st.online ? `
      <div><dt>Signal</dt><dd>${bars(st.rssi)} ${store.signalWord(st.rssi)} <span class="dim">${st.rssi} dBm</span></dd></div>
      <div><dt>Firmware</dt><dd>${esc(st.fw)}${older ? ' <span class="slip slip--small">Older</span>' : ''}</dd></div>
      <div><dt>On for</dt><dd>${store.upFor(st.upSince)}${st.restarts ? ` <span class="dim">· restarted ${st.restarts}×</span>` : ''}</dd></div>
      <div><dt>Address</dt><dd>${esc(st.ip)}</dd></div>
      <div><dt>ID</dt><dd class="mono">${esc(st.id)}</dd></div>` : `
      <div><dt>Last seen</dt><dd>${store.ago(st.lastSeen)}</dd></div>
      <div><dt>Last signal</dt><dd>${store.signalWord(st.rssi)} <span class="dim">${st.rssi} dBm</span></dd></div>
      <div><dt>Firmware</dt><dd>${esc(st.fw)}</dd></div>
      <div><dt>ID</dt><dd class="mono">${esc(st.id)}</dd></div>`;
  const html = `
    <p class="one-num" aria-hidden="true">${num2(st.num)}</p>
    <div class="field one-title">
      <h2 class="one-name">${esc(st.name)}</h2>
      <button class="one-pen" type="button" data-act="rename-stick" aria-label="Rename ${esc(st.name)}"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M10.6 2.6l2.8 2.8M2.5 13.5l.7-3.3 8-8a1.4 1.4 0 0 1 2 0l.6.6a1.4 1.4 0 0 1 0 2l-8 8z"/></svg></button>
    </div>
    <p class="one-state">${state}<span class="dim">Position ${pos} of ${S.sticks.length}</span></p>
    <div class="one-actions">
      <button class="btn btn--yellow" type="button" data-act="identify" data-id="${esc(st.id)}" ${live ? '' : 'disabled'}>Flash it</button>
      <button class="btn btn--ghost" type="button" data-act="stick-power" ${live && !store.onDesk(st) ? '' : 'disabled'}>${store.isOff(st) ? 'Switch on' : 'Switch off'}</button>
    </div>
    ${st.online || isAway() ? '' : noteHTML({ title: 'This stick is not answering', checks: ['It is plugged in', 'It is close enough to the router', 'Press its Reset button to restart it'], lines: ['It comes back by itself, with the same settings as the others. Check:'], tilt: 1.2, tape: '#ff2d95' })}
    <dl class="facts">${facts}</dl>

    <h2 class="h2">Effect and color</h2>
    ${own ? `<dl class="facts facts--own">${settingsList(st)}</dl>
      <p class="plain">Only this stick has these. Everything else matches the others.</p>`
    : '<p class="plain">Same as the others.</p>'}
    <div class="one-actions one-actions--fx">
      <button class="btn btn--ghost btn--small" type="button" data-act="edit-stick-effects" ${live && !store.onDesk(st) ? '' : 'disabled'}>Edit effects</button>
      ${own ? `<button class="btn btn--ghost btn--small" type="button" data-act="use-group" ${store.lightsHeld() ? 'disabled' : ''}>Same as the others</button>` : ''}
    </div>

    <div class="folds">
    ${store.manyGroups() ? fold('group', 'Group', esc(store.groupName(S.groupId)), `
      <div class="group-row">
        ${from ? `<button class="btn btn--yellow btn--small" type="button" data-act="send-back-one">Send back to ${esc(store.groupName(from.id))}</button>` : ''}
        <button class="btn btn--ghost btn--small" type="button" data-act="move-group">Move to group</button>
      </div>`) : ''}
    ${fold('place', 'Place and number', `Place ${pos} of ${S.sticks.length} · Number ${num2(st.num)}`, `
      <div class="hw">
        <div class="hw-row">
          <span class="lab">Place in the line</span>
          <div class="pos">
            <button class="round" type="button" data-act="pos-left" aria-label="Move left" ${pos === 1 ? 'disabled' : ''}><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M15 5l-7 7 7 7"/></svg></button>
            <span class="pos-n">${pos} <span class="dim">of ${S.sticks.length}</span></span>
            <button class="round" type="button" data-act="pos-right" aria-label="Move right" ${pos === S.sticks.length ? 'disabled' : ''}><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 5l7 7-7 7"/></svg></button>
          </div>
        </div>
        <div class="hw-row">
          <label class="lab" for="one-num">The number written on the stick</label>
          <select id="one-num" class="sel" data-num>${Array.from({ length: top }, (_, k) => `<option value="${k + 1}"${k + 1 === st.num ? ' selected' : ''}>${k + 1}</option>`).join('')}</select>
          <p class="plain hw-help">Picking one that is taken swaps the two.</p>
        </div>
      </div>`)}
    ${fold('strip', 'LED strip', `${st.leds ? `${st.leds} LEDs` : 'Not counted yet'} · from the ${st.direction === 'down' ? 'top' : 'bottom'}`, `
      <div class="hw">
        <div class="hw-row">
          <label class="lab" for="one-leds">Number of LEDs</label>
          <div class="hw-ctl">
            <input id="one-leds" class="num-in" type="number" inputmode="numeric" min="1" max="1200" step="1" value="${st.leds || ''}" ${live ? '' : 'disabled'}>
            <button class="btn btn--ghost btn--small" type="button" data-act="count-open" ${live ? '' : 'disabled'}>Count them</button>
          </div>
        </div>
        <div class="hw-row">
          <span class="lab" id="lbl-dir">The strip starts at the</span>
          <div class="seg2" role="group" aria-labelledby="lbl-dir">
            <button type="button" data-act="dir" data-dir="up" aria-pressed="${st.direction !== 'down'}" ${live ? '' : 'disabled'}>Bottom</button>
            <button type="button" data-act="dir" data-dir="down" aria-pressed="${st.direction === 'down'}" ${live ? '' : 'disabled'}>Top</button>
          </div>
        </div>
      </div>`)}
    ${st.dmx ? fold('desk', 'Lighting desk', { off: 'Off', auto: 'Auto', desk: 'On the desk' }[st.dmx.desk] || 'Off', deskHTML(st)) : ''}
    ${account.known(st) ? fold('account', 'Account', account.word(st), `
      <div class="stack"><button class="btn ${account.known(st).linked ? 'btn--ghost' : 'btn--yellow'} btn--small" type="button" data-act="link-open" data-id="${esc(st.id)}" ${st.online ? '' : 'disabled'}>${account.known(st).linked ? 'Link it again' : 'Link this stick'}</button></div>`) : ''}
    ${fold('reset', 'Restart or reset', st.online ? 'Restart, reset, forget Wi-Fi' : 'Take it off the list', `
      <div class="stack">
        <button class="btn btn--ghost btn--small" type="button" data-act="restart" ${st.online ? '' : 'disabled'}>Restart</button>
        <button class="btn btn--ghost btn--small" type="button" data-act="reset-settings" ${st.online ? '' : 'disabled'}>Reset name and settings</button>
        <button class="btn btn--ghost btn--small" type="button" data-act="forget-wifi" ${st.online ? '' : 'disabled'}>Forget Wi-Fi</button>
        ${st.online ? '' : '<button class="btn btn--ghost btn--small" type="button" data-act="remove">Remove from the list</button>'}
      </div>`)}
    </div>`;
  // The sticks report in every few seconds. Redraw only when something on this screen changed,
  // and keep the place the owner has scrolled to: replacing the content used to jump to the top.
  // Signal and time on change all the time: when they are all that changed, only that list is redrawn.
  const rest = html.replace(facts, '');
  const list = $('.facts', body);
  if (rest === body.dataset.drawn && list) { if (facts !== body.dataset.facts) { list.innerHTML = facts; body.dataset.facts = facts; } return; }
  const scroller = body.closest('.screen'), y = scroller ? scroller.scrollTop : 0;
  body.innerHTML = html;
  body.dataset.drawn = rest; body.dataset.facts = facts;
  for (const d of $$('details[data-fold]', body)) {
    d.open = openFolds.has(d.dataset.fold);
    d.addEventListener('toggle', () => { if (d.open) openFolds.add(d.dataset.fold); else openFolds.delete(d.dataset.fold); });
  }
  if (scroller && scroller.scrollTop !== y) scroller.scrollTop = y;
}

// The stick as a lighting desk sees it. Shown for firmware that has desk mode (it reports dmx).
const DESK_STATE = { waiting: 'Waiting for the desk', live: 'The desk is sending', holding: 'Signal lost: holding the last look', idle: '', off: '' };
function deskHTML(st) {
  const d = st.dmx;
  if (!d) return '';
  const on = st.online && !store.paused();
  const dis = on ? '' : 'disabled';
  const max = d.mode === 'extended' ? 500 : 502;
  const status = st.online && DESK_STATE[d.state] ? `<p class="plain" role="status">${DESK_STATE[d.state]}</p>` : '';
  return `
    <div class="hw">
      <div class="hw-row">
        <span class="lab" id="lbl-desk">Desk mode</span>
        <div class="seg2" role="group" aria-labelledby="lbl-desk">
          ${['off', 'auto', 'desk'].map((v) => `<button type="button" data-act="desk" data-desk="${v}" aria-pressed="${d.desk === v}" ${dis}>${{ off: 'Off', auto: 'Auto', desk: 'Desk' }[v]}</button>`).join('')}
        </div>
      </div>
      ${status}
      <div class="hw-row">
        <label class="lab" for="one-dmx-mode">Mode</label>
        <select id="one-dmx-mode" class="sel" ${dis}>
          <option value="standard"${d.mode !== 'extended' ? ' selected' : ''}>Standard, 11 ch</option>
          <option value="extended"${d.mode === 'extended' ? ' selected' : ''}>Extended, 13 ch</option>
        </select>
      </div>
      <div class="hw-row">
        <label class="lab" for="one-dmx-uni">Universe</label>
        <div class="hw-ctl"><input id="one-dmx-uni" class="num-in" type="number" inputmode="numeric" min="1" max="63999" step="1" value="${d.universe}" ${dis}></div>
      </div>
      <div class="hw-row">
        <label class="lab" for="one-dmx-addr">First channel</label>
        <div class="hw-ctl">
          <input id="one-dmx-addr" class="num-in" type="number" inputmode="numeric" min="1" max="${max}" step="1" value="${d.address}" ${dis}>
          ${d.auto ? '' : `<button class="btn btn--ghost btn--small" type="button" data-act="desk-default" ${dis}>Back to ${store.deskDefault(st)}</button>`}
        </div>
      </div>
    </div>`;
}

function bars(rssi) {
  const n = store.signalBars(rssi);
  return `<span class="bars" role="img" aria-label="${n} of 4 bars">${[1, 2, 3, 4].map((k) => `<i class="${k <= n ? 'on' : ''}"></i>`).join('')}</span>`;
}

// ---------- Network ----------


// ---------- Update ----------
// New firmware in one tap. S.fw (from the store) says what is new and how it would arrive: the
// sticks fetch it themselves, or this phone sends the copy it saved. S.ota says how an update is
// going. Until the store has S.fw only the file route is offered.

// Show the exact scope before any setting that can affect several groups.
// Re-read the target IDs just before sending in case membership changed.
const isLinked = () => S.ready && store.connected() && S.net.reachable && !S.net.lost;
const groupLabel = id => S.groups.find(g => g.id === id)?.name || (id === S.groupId ? S.groupName : '') || 'This group';
const scopeKey = (members, targets) => JSON.stringify([
  members.map(s => [s.id, s.name, s.group, s.online]).sort(),
  targets.map(s => s.id).sort()
]);
function scopeHTML(members, targets) {
  const groups = new Map();
  for (const st of targets) {
    const id = st.group || S.groupId;
    if (!groups.has(id)) groups.set(id, []);
    groups.get(id).push(esc(st.name));
  }
  const off = members.filter(st => !st.online);
  const rows = [...groups].map(([id, names]) =>
    `<li><b>${esc(groupLabel(id))} · ${names.length}</b><span>${names.join(', ')}</span></li>`).join('');
  return `<p class="review-count">${count(targets.length)}${groups.size > 1 ? ' in ' + groups.size + ' groups' : ''}</p>
    <ul class="review-groups">${rows}</ul>
    ${off.length ? `<p class="review-off">Offline · ${off.map(s => esc(s.name)).join(', ')}. We’ll check again when ${off.length === 1 ? 'it reconnects' : 'they reconnect'}.</p>` : ''}`;
}
function reviewTargets({ title, text, yes, members = store.everyStick, targets = store.everyOnline, run, after, back }) {
  const roster = members(), selected = targets(), snapshot = scopeKey(roster, selected);
  const html = `<h2 class="h1">${esc(title)}</h2>
    <p class="plain">${esc(text)}</p>
    <div data-review-list>${scopeHTML(roster, selected)}</div>
    <p class="review-error" data-review-error role="alert" hidden></p>
    <div class="stack setup-actions">
      <button class="btn" type="button" data-act="scope-apply">${esc(yes)}</button>
      <button class="btn btn--ghost" type="button" data-act="sheet-close">Cancel</button>
    </div>`;
  openSheet(html, { cls: 'sheet--full sheet--review', label: title });
  const owner = sheet, button = $('[data-act="scope-apply"]', owner.el), error = $('[data-review-error]', owner.el);
  let signature = snapshot, sending = false;
  if (back) {
    $('.sheet-back', owner.el).dataset.act = 'scope-back';
    owner.previous = back;
  }
  const fail = (message, action = 'Retry') => {
    button.textContent = action;
    sending = false;
    for (const el of $$('button', owner.el)) el.disabled = false;
    error.textContent = message;
    error.hidden = false;
  };
  const disconnect = () => {
    $('[data-review-list]', owner.el).hidden = true;
    signature = null;
    fail('Connection lost. Reconnect to check the list and try again.');
  };
  if (!isLinked()) disconnect();
  owner.connectionChanged = () => { if (!sending && !isLinked()) disconnect(); };
  owner.apply = async () => {
    if (sending) return;
    if (!isLinked()) { disconnect(); return; }
    const all = members(), active = targets(), key = scopeKey(all, active);
    if (signature !== key || !active.length) {
      const el = $('[data-review-list]', owner.el);
      el.innerHTML = scopeHTML(all, active);
      el.hidden = false;
      signature = key;
      fail(active.length ? 'Check the updated list before continuing.' : 'No eligible sticks are online.', active.length ? yes : 'Retry');
      return;
    }
    sending = true;
    for (const el of $$('button', owner.el)) el.disabled = true;
    button.textContent = 'Waiting for confirmation…';
    error.hidden = true;
    let ok;
    try { ok = await run(active); } catch { ok = false; }
    if (owner !== sheet) return;
    if (!ok) {
      if (!isLinked()) disconnect();
      else fail('No confirmation came back. Check the connection and try again.');
      return;
    }
    closeSheet(true);
    after?.();
  };
}
function reviewRestart() {
  const group = S.groupId;
  reviewTargets({
    title: `Restart ${groupLabel(group)}?`, text: 'Only the connected sticks in this group go dark for a few seconds. Each keeps its settings.',
    yes: 'Restart group', members: () => S.sticks, targets: () => group === S.groupId ? store.online() : [],
    run: () => store.restartAll()
  });
}
function reviewUpdate(action) {
  const o = S.ota, file = action !== 'fw-update' && !!o?.file, resume = action === 'fw-resume';
  const version = action === 'fw-update' ? fwLatest()?.version : o?.version || fwLatest()?.version;
  const targets = () => {
    if (store.paused() || S.live.playing || S.ota !== o || S.fw.checking || !store.firmwareLinked()) return [];
    if (resume) return store.resumable().map(store.anyById);
    if (action === 'fw-retry') return (file ? store.everyOnline() : fwTodo()).filter(st => o.failed.includes(st.id));
    if (file) return action === 'ota-all' ? store.everyOnline() : store.behindAll().filter(st => st.online);
    return fwLatest()?.version === version && fwReady() && fw().source ? fwTodo() : [];
  };
  if (!targets().length) {
    if (action === 'fw-retry') store.toast('Reconnect the sticks and check for updates again.');
    else go('/settings/firmware');
    return;
  }
  const label = resume ? 'Resume' : action === 'fw-retry' ? 'Retry' : 'Update';
  reviewTargets({
    title: `${label} firmware?`, text: `The listed sticks will restart one at a time${version ? ' to install ' + version : ''}. Keep this screen open until ${targets().length > 1 ? 'every stick' : 'it'} is done.`,
    yes: label, targets, run: selected => {
      if (resume) store.resumeBatch();
      else if (file) store.startUpdate(selected.map(s => s.id));
      else store.updateSticks(selected.map(s => s.id));
      return store.updating();
    },
    after: () => go('/settings/firmware')
  });
}

const fw = () => S.fw || null;
const fwLatest = () => (fw() && fw().latest && fw().latest.version ? fw().latest : null);
const fwReady = () => !!(isLinked() && fwLatest() && fwTodo().length);
const fwBusy = () => !!(S.ota && S.ota.stage !== 'picked');
const fwCan = (fn) => typeof store[fn] === 'function';
const fwTodo = () => (store.behindLatest ? store.behindLatest() : []);   // only the sticks on the update's channel
const fwRolled = () => ((fw() && fw().rolledBack) || []).filter((r) => store.anyById(r.id));
const MONTHS = ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September', 'October', 'November', 'December'];
const fwDay = (d) => { const m = /^(\d{4})-(\d\d)-(\d\d)/.exec(d || ''); return m && MONTHS[m[2] - 1] ? `${Number(m[3])} ${MONTHS[m[2] - 1]}` : ''; };

// Keep the offer visible until the user acts. Never cover a performance or
// put a second call to action on top of the Firmware page.
let dismissedOffer = '';
function renderFwMark() {
  const offer = firmwareOffer(store);
  const tab = $('.tabs a[data-tab="settings"]');
  tab.classList.toggle('has-news', !!offer);
  if (offer) tab.setAttribute('aria-label', 'Sticks: update ready');
  else tab.removeAttribute('aria-label');
  const banner = $('[data-fw-offer]');
  banner.hidden = !offer || offer.key === dismissedOffer || store.paused() || S.live.playing ||
    S.lineup || S.syncTest || S.mode === 'setup' || screen === 'setup' || screen === 'firmware' || gamesLive();
  if (banner.hidden) return;
  const {targets,version,resume} = offer;
  const who = targets.length === 1 ? targets[0].name : count(targets.length);
  const action = $('[data-fw-install]');
  const detail = who + ' · v' + version;
  if (banner.dataset.offer !== offer.key || $('[data-fw-summary]').textContent !== detail) {
    banner.dataset.offer = offer.key;
    $('[data-fw-title]').textContent = resume ? 'Update paused' : 'Update available';
    $('[data-fw-summary]').textContent = detail;
    action.dataset.act = resume ? 'fw-resume' : 'fw-update';
    action.textContent = resume ? 'Resume' : 'Update';
    action.setAttribute('aria-label', action.textContent + ' ' + who + ' to ' + version);
  }
  action.disabled = !!S.fw.checking;
}

let fwChecking = false;
function fwCheck(manual = false) {
  if (S.fw.checking || !store.firmwareLinked() || !store.everyOnline().length) return;
  store.checkUpdates({manual});
}

// The rows keep the order the update started in, whatever happens to each stick.
const otaOrder = new WeakMap();
function otaRows(o) {
  const ids = otaOrder.get(o) || [...(o.ids || [])];
  for (const id of [...o.done, ...o.failed, ...(o.current ? [o.current] : []), ...o.queue]) if (!ids.includes(id)) ids.push(id);
  otaOrder.set(o, ids);
  return ids;
}
const OTA_STAGE = { downloading: 'Downloading', uploading: 'Sending', installing: 'Installing', restarting: 'Restarting' };
const otaDark = store.isOff;

function progressHTML(o) {
  const rolled = fwRolled(), fin = o.stage === 'finished';
  const back = (id) => rolled.some((r) => r.id === id);
  const counted = o.stage === 'downloading' || o.stage === 'uploading';
  const rows = otaRows(o).map((id) => {
    const st = store.anyById(id) || {name:o.names?.[id] || id, online:false, own:{}};
    const done = o.done.includes(id), bad = o.failed.includes(id), cur = !fin && o.current === id;
    const text = bad ? ((o.cut || []).includes(id) ? 'Download stopped' : back(id) && st.fw ? `Went back to ${esc(st.fw)}` : 'Did not update') : done ? `Done${otaDark(st) ? ' · Switched off' : ''}`
      : cur ? (counted ? `${OTA_STAGE[o.stage]} <span data-ota-pct data-stage="${o.stage}" data-current="${esc(o.current)}">${Math.round(o.pct)}%</span>` : OTA_STAGE[o.stage] || 'Starting') : st.online ? 'Waiting' : 'Offline';
    return `<li class="${bad ? 'is-bad' : done ? 'is-done' : cur ? `is-cur${counted ? '' : ' is-busy'}` : ''}"><span class="ota-name">${esc(st.name)}</span><span class="ota-state">${text}</span>
      <span class="strip" style="--p:${done ? 100 : cur ? (counted ? o.pct : 100) : 0}%" ${cur ? 'data-ota-strip' : ''}></span></li>`;
  }).join('');
  const failed = o.failed.map(id => store.anyById(id) || {id,name:o.names?.[id] || id});
  if (o.stage === 'waiting') {
    const eligible = store.resumable().length;
    const missing = o.queue.filter(id => !store.anyById(id)?.online).length;
    const file = o.name && !o.file;
    return `<h1 class="h1">Update paused</h1>
      <p class="upd-when" role="status">${o.done.length} complete · ${o.queue.length} waiting${missing ? ' · ' + missing + ' offline' : ''}${failed.length ? ' · ' + failed.length + ' failed' : ''}</p>
      <p class="upd-line">${file ? 'Select ' + esc(o.name) + ' again to continue.' : eligible ? 'Resume the remaining online sticks when you’re ready.' : 'Reconnect the waiting sticks and check again.'}</p>
      <div class="upd-go">
        ${file ? '<button class="btn" type="button" data-act="ota-pick">Choose the same file</button>'
          : eligible ? `<button class="btn" type="button" data-act="fw-resume">Resume · ${count(eligible)}</button>` : ''}
        <button class="btn btn--ghost" type="button" data-act="fw-check"${fwChecking ? ' disabled' : ''}>${fwChecking ? 'Checking…' : 'Check again'}</button>
        <button class="upd-file" type="button" data-act="fw-clear">Clear waiting list</button>
      </div><ol class="ota-list">${rows}</ol>`;
  }
  const head = `<h1 class="h1">${!fin ? 'Updating' : o.done.length || !failed.length ? 'Updated' : 'Not updated'}</h1>
    ${o.version ? `<p class="upd-ver"><span class="marker ${fin && !failed.length ? 'marker--lime' : 'marker--cyan'}">${esc(o.version)}</span></p>` : ''}`;
  const rowsHTML = `<ol class="ota-list">${rows}</ol>`;
  if (!fin) {
    const at = o.done.length + o.failed.length + 1, of = otaRows(o).length;
    const place = of > 1 && at ? `<p class="upd-when" role="status">${Math.min(at, of)} of ${of}</p>` : '';
    return `${head}${place}${noteHTML({
      title: of > 1 ? 'Keep this screen open until every stick is done' : 'Keep this screen open until the stick is done',
      lines: [`${of > 1 ? 'If you leave or your phone locks, the rest wait until you come back.' : 'It takes about half a minute.'}${o.volatile ? ' The waiting list can’t be saved on this phone.' : ''}`],
    })}${rowsHTML}`;
  }
  // finished: what happened and the way out come first, the list after
  const n = o.done.length, of = n + failed.length;
  const sum = `<p class="upd-when" role="status">${n === of ? (n === 1 ? esc(store.anyById(o.done[0])?.name || o.names?.[o.done[0]] || '1 stick') : count(n)) : `${n} of ${count(of)}`}</p>`;
  if (!failed.length) return `${head}${sum}<div class="upd-go"><button class="btn btn--ghost" type="button" data-act="ota-cancel">Done</button></div>${rowsHTML}`;
  const all = failed.every((s) => back(s.id)), one = failed.length === 1;
  const cutAll = failed.every((s) => (o.cut || []).includes(s.id));
  return head + sum + noteHTML({
    title: `${one ? esc(failed[0].name) : count(failed.length)} did not update`,
    lines: [`${cutAll ? 'The download stopped. ' : all ? `${one ? 'It' : 'They'} went back to the old version by ${one ? 'itself' : 'themselves'}. ` : ''}${one ? 'It still works' : 'They still work'}.`],
    buttons: '<button class="btn btn--dark" type="button" data-act="fw-retry">Try again</button><button class="btn btn--paper" type="button" data-act="ota-cancel">Done</button>',
    tape: '#ff2d95', tilt: 1.2,
  }) + rowsHTML;
}

function updateHTML() {
  const o = S.ota, f = fw(), l = fwLatest(), on = store.everyOnline();
  const hold = store.paused() || S.live.playing;
  if (!isLinked() && (!o || o.stage === 'picked')) return '<h1 class="h1">Firmware</h1><p class="upd-when" role="status">Reconnect to check installed versions.</p>';
  const holdLine = `<p class="upd-line" role="status">${S.show.on ? 'Stop the show in Sticks! Composer before updating.' : 'End the current game or stop Live before updating.'}</p>`;
  const fileLink = '<button class="upd-file" type="button" data-act="ota-pick">Choose an update file</button>';
  const notes = (n) => (n && n.length ? `<ul class="upd-notes">${n.map((x) => `<li>${esc(x)}</li>`).join('')}</ul>` : '');
  if (o && o.stage !== 'picked') return progressHTML(o);
  const held = store.songsHeld ? store.songsHeld() : [];
  const heldLines = held.map((s) => `<p class="upd-line" role="status">${esc(s.name)} has songs in its firmware. Store them on the stick first.</p>`).join('');

  // the last resort: a file picked on this phone
  if (o) {
    const behind = store.behindAll().filter((s) => s.online), stop = hold ? ' disabled' : '';
    return `<h1 class="h1">Update</h1>
      <p class="file"><span class="slip slip--cyan">${esc(o.name)}</span><span class="dim">${o.version ? `version ${esc(o.version)}` : 'version not readable'}</span></p>
      ${hold ? holdLine : '<p class="upd-line">Keep this screen open until every stick is done.</p>'}
      <div class="upd-go">
        ${behind.length && behind.length < on.length ? `<button class="btn" type="button" data-act="ota-behind"${stop}>Update ${behind.length > 3 ? `the ${behind.length} older sticks` : list(behind.map((s) => esc(s.name)))}</button>` : ''}
        <button class="btn${behind.length && behind.length < on.length ? ' btn--ghost' : ''}" type="button" data-act="ota-all"${stop}>Update all ${on.length}, one at a time</button>
        <button class="btn btn--ghost" type="button" data-act="ota-cancel">Cancel</button>
      </div>`;
  }

  if (fwReady()) {
    const todo = fwTodo(), rolled = fwRolled().filter((r) => r.version === l.version);
    const off = store.everyStick().filter(s => !s.online);
    const late = on.filter(s => f.unverified?.includes(s.id) && store.cmpVer(s.fw, l.version) < 0);   // online, but not in this update
    const can = fwCan('updateAll') && !!f.source && !hold && !fwChecking && todo.length;
    const what = todo.length ? count(todo.length) : '';
    return `<h1 class="h1">Update ready</h1>
      <p class="upd-ver"><span class="marker marker--cyan">${esc(l.version)}</span></p>
      ${fwDay(l.date) ? `<p class="upd-when">${fwDay(l.date)}</p>` : ''}
      <div class="upd-go"><button class="btn" type="button" data-act="fw-update"${can ? '' : ' disabled'}>Update${what ? ` ${what}` : ''}</button></div>
      ${hold ? holdLine : !f.source ? '<p class="upd-line" role="status">The sticks have no internet here.</p>'
      : `<p class="upd-line">${f.source === 'phone' ? 'Sent from this phone. ' : ''}Keep this screen open until every stick is done.</p>`}
      ${late.length ? `<p class="upd-line">${list(late.map((s) => esc(s.name)))} didn’t answer yet. The app keeps checking.</p>` : ''}
      ${rolled.length ? `<p class="upd-line">${list(rolled.map((r) => esc(store.anyById(r.id).name)))} went back to the old version by ${rolled.length === 1 ? 'itself' : 'themselves'} last time.</p>` : ''}
      ${off.length ? `<p class="upd-line">${list(off.map((s) => esc(s.name)))} ${off.length === 1 ? 'is' : 'are'} not answering. Update ${off.length === 1 ? 'it' : 'them'} later.</p>` : ''}
      ${heldLines}
      ${notes(l.notes)}
      ${fileLink}`;
  }

  // nothing to do: up to date, or nothing is known about a newer build
  const off = store.everyStick().filter(st => !st.online);
  const have = on.reduce((v,s) => store.cmpVer(s.fw, v) > 0 ? s.fw : v, '0'), same = on.length > 0 && on.every((s) => s.fw === have);
  const known = !!l && !fwChecking && !held.length && !off.length && !f.unverified?.length && on.length && on.every(s => store.cmpVer(s.fw, l.version) >= 0);   // a stick kept back for its songs is not up to date
  const who = !on.length ? '' : same ? (on.length === 1 ? esc(on[0].name) : `All ${on.length} sticks`) : `${on.filter((s) => s.fw === have).length} of ${on.length} sticks`;
  const when = l && l.version === have ? fwDay(l.date) : '';
  return `<h1 class="h1">${known ? 'Up to date' : off.length || f.unverified?.length ? 'Check remaining sticks' : 'Update'}</h1>
    ${have !== '0' ? `<p class="upd-ver"><span class="marker ${known ? 'marker--lime' : 'marker--cyan'}">${esc(have)}</span></p>` : ''}
    <p class="upd-when" role="status">${fwChecking ? 'Checking…' : [who, when].filter(Boolean).join(' · ')}</p>
    ${off.length ? `<p class="upd-line">${list(off.map(st => esc(st.name)))} offline. Reconnect to check ${off.length === 1 ? 'its version' : 'their versions'}.</p>` : ''}
    ${f.unverified?.length ? '<p class="upd-line">Some versions could not be verified. Check again.</p>' : ''}
    ${l && l.version === have ? notes(l.notes) : ''}
    ${heldLines}
    ${fwCan('checkUpdates') ? `<div class="upd-go"><button class="btn btn--ghost" type="button" data-act="fw-check"${fwChecking ? ' disabled' : ''}>${l ? 'Check again' : 'Check for an update'}</button></div>` : ''}
    ${fileLink}`;
}

function renderFirmware() {
  const versions = $('[data-versions]');
  const info = S.ota ? '' : versionSummary();
  if (info !== versions.dataset.html) { versions.innerHTML = info; versions.dataset.html = info; }
  const body = $('[data-upd-body]'), html = updateHTML();
  if (body.dataset.html === html) return;
  body.dataset.html = html;
  body.innerHTML = html;
}

function versionSummary() {
  const devices = store.everyStick();
  const versions = [...new Set(devices.map(st => st.fw).filter(Boolean))].sort(store.cmpVer).reverse();
  if (!versions.length) return '';
  return `<h2 class="h2">Installed versions</h2><dl class="facts">${versions.map(version => {
    const same = devices.filter(st => st.fw === version);
    const who = isLinked() && same.length === devices.length && same.every(st => st.online) ? count(same.length) : list(same.map(st => esc(st.name) + (!isLinked() || !st.online ? ' (last seen)' : '')));
    return `<div><dt>${esc(version)}</dt><dd>${who}</dd></div>`;
  }).join('')}</dl>`;
}

function renderSettings() {
  const n = store.online().length;
  const finished = S.ota?.stage === 'finished';
  const offline = store.everyStick().filter(s => !s.online).length;
  const fwStatus = !isLinked() ? 'Reconnect to check'
    : fwChecking ? 'Checking for updates…'
    : S.ota?.stage === 'waiting' ? `${S.ota.done.length} complete · ${S.ota.queue.length} waiting`
    : finished && !fwReady() ? (S.ota.failed.length ? 'Check update results' : `${S.ota.done.length} updated${offline ? ' · ' + offline + ' offline' : ''}`)
    : fwBusy() && !finished ? 'Updating…'
    : fwReady() ? 'Update ready · ' + fwLatest().version
    : offline ? `${offline} offline · Check versions`
    : store.behindAll().length ? 'Mixed versions' : store.newestFwAll() === '0' ? 'Check for updates' : store.newestFwAll();
  const info = {
    ssid: isLinked() ? `${S.net.ssid || 'Wi-Fi'} · ${store.everyOnline().length} of ${store.everyStick().length} online` : 'Disconnected · Last seen only',
    firmware: fwStatus,
    group: [S.groupName, count(S.sticks.length)].filter(Boolean).join(' · '),
    account: account.summary()
  };
  $('[data-tool="account"]').hidden = !info.account;
  account.look();
  for (const key in info) {
    const item = $(`[data-summary="${key}"]`);
    if (item && item.textContent !== info[key]) item.textContent = info[key];
  }
  $('[data-summary="firmware"]').classList.toggle('available', fwReady() && !fwBusy());
  const restart = $('#s-settings [data-act="restart-all"]');
  restart.disabled = !isLinked() || !n || (fwBusy() && !finished);
  const label = `Restart ${groupLabel(S.groupId)}${isLinked() ? ' · ' + count(n) : ''}`;
  if (restart.textContent !== label) restart.textContent = label;
}

function renderNetwork() {
  const body = $('[data-net-body]');
  const on = store.everyOnline(), linked = isLinked();
  const html = `
    <dl class="facts">
      <div><dt>Wi-Fi</dt><dd>${linked ? esc(S.net.ssid) : 'Disconnected'}</dd></div>
      <div><dt>All groups</dt><dd>${linked ? `${on.length} of ${store.everyStick().length} online` : 'Status unknown'}</dd></div>
      <div><dt>App address</dt><dd>${esc(S.net.address)}</dd></div>
      ${S.net.channel ? `<div><dt>Channel</dt><dd>${S.net.channel}</dd></div>` : ''}
    </dl>

    <h2 class="h2">Saved Wi-Fi${linked ? '' : ' · Last seen'}</h2>
    ${(S.net.saved || []).length ? `<ol class="saved">${S.net.saved.map((n) => `<li>
      <span class="sig-name">${esc(n)}</span>
      ${n === S.net.ssid ? `<span class="sig-db">${linked ? 'In use' : 'Last used'}</span>` : `<button class="btn btn--ghost btn--small" type="button" data-act="wifi-use-saved" data-ssid="${esc(n)}">Use</button>`}
      <button class="btn btn--ghost btn--small" type="button" data-act="wifi-forget-saved" data-ssid="${esc(n)}">Forget</button></li>`).join('')}</ol>` : '<p class="plain dim">None saved.</p>'}
    <div class="stack"><button class="btn btn--ghost btn--small" type="button" data-act="wifi-add">Add or change Wi-Fi</button></div>

    <h2 class="h2">Away Wi-Fi</h2>
    ${awayWifiHTML()}

    <h2 class="h2">Signal · ${esc(groupLabel(S.groupId))}${linked ? '' : ' (last seen)'}</h2>
    <ol class="sig">${S.sticks.map((st) => `<li class="${st.online ? '' : 'is-off'}">
      <button class="sig-row" type="button" data-act="open" data-id="${esc(st.id)}">
        <span class="roll-num" aria-hidden="true">${num2(st.num)}</span>
        <span class="sig-name">${esc(st.name)}</span>
        ${st.online ? `${bars(st.rssi)}<span class="sig-word${store.signalBars(st.rssi) === 1 ? ' is-weak' : ''}">${store.signalWord(st.rssi)}</span><span class="sig-db">${st.rssi} dBm</span>`
        : isAway() && st.lastSeen != null && !st.checking ? `<span class="sig-word">On ${esc(homeName())}</span><span class="sig-db"></span>`
        : `<span class="sig-word is-weak">${st.lastSeen == null ? 'Joining…' : st.checking ? 'Looking…' : 'Not responding'}</span><span class="sig-db">${store.ago(st.lastSeen)}</span>`}
      </button></li>`).join('')}</ol>`;
  if (body.dataset.html === html) return;   // a redraw under a finger loses the tap
  body.dataset.html = html;
  body.innerHTML = html;
}

// The away Wi-Fi (AIL-236, AIL-376): the sticks make it on their own away from home, one of them
// hosts it. Made by the sticks once they have joined a Wi-Fi; saved on every stick.
function awayWifiHTML() {
  const own = S.net.own;
  if (!own) return `<p class="plain">Made by the sticks a minute after they join a Wi-Fi.</p>
    <div class="stack away-acts"><button class="btn btn--ghost btn--small" type="button" data-act="setnet-make">Make it now</button></div>`;
  const joined = phoneJoined();
  return `<p class="plain away-intro">Away from ${esc(homeName())} the sticks make this Wi-Fi on their own. The effect keeps playing.</p>
    <dl class="facts away-facts">
      <div><dt>Name</dt><dd>${esc(own.ssid)}</dd></div>
      <div><dt>Password</dt><dd class="pass-shown">${esc(own.pass)}</dd></div>
      <div><dt>This phone</dt><dd${joined ? '' : ' class="is-pink"'}>${joined ? 'Has joined it' : 'Has not joined it yet'}</dd></div>
    </dl>
    <div class="stack away-acts">
      ${joined ? '' : '<button class="btn btn--yellow btn--small" type="button" data-act="away-ready">Get this phone ready</button>'}
      <button class="btn btn--ghost btn--small" type="button" data-act="away-change">Change</button>
    </div>
    <div class="stack away-off"><button class="btn btn--ghost btn--small" type="button" data-act="setnet-forget">Switch off</button></div>`;
}

// Change the away Wi-Fi: "Sticks! " and a word, and a password. In Settings it goes to every stick;
// on a new stick's setup page it changes what Start will use.
const AWAY_WORD = /^[A-Za-z0-9 -]{1,24}$/;
let changeFor = 'set';
function changeSheet(forWhat, draft) {
  changeFor = forWhat;
  const own = draft || (forWhat === 'setup' ? setup.own : S.net.own);
  const cur = own ? own.ssid : AWAY_DEFAULT;
  const word = cur.startsWith('Sticks! ') ? cur.slice(8) : AWAY_DEFAULT.slice(8);
  openSheet(`<div class="aw-sheet"><h2 class="h1">Away Wi-Fi</h2>
    <label class="lab" for="aw-name">Name</label>
    <div class="field aw-name"><span class="aw-prefix" aria-hidden="true">Sticks!</span><input id="aw-name" class="one-name" type="text" maxlength="24" value="${esc(word)}" aria-label="Name after Sticks!" enterkeyhint="next" autocomplete="off" autocapitalize="words" spellcheck="false"></div>
    <label class="lab" for="aw-pass">Password</label>
    <div class="field"><input id="aw-pass" class="one-name pass-in" type="text" maxlength="63" value="${esc(own ? own.pass : '')}" enterkeyhint="done" autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false"></div>
    <p class="plain aw-rule">${AWAY_RULE}</p>
    <p class="setup-err" role="alert" data-aw-err hidden></p>
    ${forWhat === 'setup' ? '' : '<p class="plain aw-once">Every phone has to join the new name once.</p>'}
    <div class="stack setup-actions">
      <button class="btn" type="button" data-act="away-save">Save</button>
      <button class="btn btn--ghost" type="button" data-act="sheet-close">Cancel</button>
    </div></div>`, { cls: 'sheet--full', label: 'Change the away Wi-Fi' });
}
function changeSave() {
  const word = $('#aw-name').value.replace(/^\s+/, ''), pass = $('#aw-pass').value;
  const err = $('[data-aw-err]');
  const bad = !AWAY_WORD.test(word) || /\s$/.test(word) ? 'The name takes 1 to 24 letters, numbers, spaces or hyphens, and cannot end in a space.'
    : !/^[\x20-\x7e]{8,63}$/.test(pass) ? 'The password takes 8 to 63 characters.' : '';
  if (bad) { err.textContent = bad; err.hidden = false; return; }
  const ssid = `Sticks! ${word}`;
  if (changeFor === 'setup') { setup.own = { ssid, pass }; closeSheet(); renderSetup(); return; }
  reviewTargets({
    title:'Change away Wi-Fi?', text:`All groups will use ${ssid} away from home. Join it once on each phone.`,
    yes:'Save Wi-Fi', run:() => store.setNetName(ssid, pass),
    back:() => changeSheet('set', {ssid, pass}),
    after:() => store.toast(`${ssid} saved`)
  });
}

// "Get this phone ready": a stick switches the away Wi-Fi on for two minutes, here at home, so the
// phone can join it once and know it from then on. The join code works for a friend's phone too.
const ready = { end: 0, timer: 0 };
function readyLeft() { return Math.max(0, Math.ceil((ready.end - performance.now()) / 1000)); }
function readyTick() {
  if (!sheet || !sheet.ready) { clearInterval(ready.timer); return; }
  // the stick's own count wins when it sends one
  if (S.net.readyLeft > 0 && Math.abs(S.net.readyLeft - readyLeft()) > 2) ready.end = performance.now() + S.net.readyLeft * 1000;
  const left = readyLeft(), el = $('[data-ready-left]', sheet.el);
  if (el) el.textContent = left ? `On for ${Math.floor(left / 60)}:${String(left % 60).padStart(2, '0')}` : 'Off again';
}
async function readySheet() {
  const own = S.net.own, origin = screen;
  if (!own) return;
  if (!await store.awayReady()) { store.toast('No confirmation. Reconnect and try again.'); return; }
  if (origin !== screen || sheet || own.ssid !== S.net.own?.ssid) return;
  ready.end = performance.now() + (S.net.readyLeft > 0 ? S.net.readyLeft : 120) * 1000;
  const who = selfName() || 'A stick';
  const code = `<div class="ready-code">
      ${qrImg(wifiCode(own.ssid, own.pass), { label: `Join code for ${own.ssid}`, bg: '#f2eee2' })}
      <div class="ready-words">
        <p class="ready-lab">Wi-Fi</p><p class="ready-name">${esc(own.ssid)}</p>
        <p class="ready-lab">Password</p><p class="ready-pass pass-shown">${esc(own.pass)}</p>
      </div>
    </div>`;
  openSheet(`<h2 class="h2 ready-h">Get this phone ready</h2>
    ${noteHTML({
      title: 'Join it once, here at home',
      lines: [`${esc(who)} has switched on ${esc(own.ssid)} for two minutes. Join it once and this phone knows it for good.`],
      extra: code,
      checks: ['Press and hold the code, then tap Join', `Or pick ${esc(own.ssid)} in Wi-Fi settings and type the password`],
      buttons: '<button class="btn btn--dark" type="button" data-act="away-ready-done">Done</button>',
      tape: '#ffe100', tilt: -1.6,
    })}
    <p class="ready-left"><span class="slip slip--lime" data-ready-left></span><span>then the phone goes back to ${esc(homeName())}</span></p>
    <p class="plain ready-friend">A friend points their camera at the code and joins the same way.</p>`, { cls: 'sheet--full', label: 'Get this phone ready' });
  if (sheet) sheet.ready = true;
  readyTick();
  clearInterval(ready.timer);
  ready.timer = setInterval(readyTick, 500);
}

// ---------- Wi-Fi for sticks that are running: add a network, or move the sticks to another ----------

// Drafts live only for this Wi-Fi sheet. Each picker option has a separate
// password so a draft for one network never leaks into a different one.
const wf = { stage:'list', nets:null, ssid:'', lock:true, typed:false, drafts:new Map(), scan:0 };
function wfStart() {
  wf.drafts.clear();
  Object.assign(wf, { stage:'list', ssid:'', typed:false });
  wfScan();
}
function wfDraft() {
  return wf.drafts.get(wf.typed ? null : wf.ssid);
}
function wfRemember() {
  wf.drafts.set(wf.typed ? null : wf.ssid, { name:$('#wf-ssid')?.value || wf.ssid, pass:$('#wf-pass')?.value || '' });
}
function wfSave(use, savedName) {
  const w = savedName == null ? wfEntry() : { ssid:savedName, pass:null };
  if (!w) return;
  if (savedName == null) wfRemember();
  reviewTargets({
    title: use ? `Move to ${w.ssid}?` : `Save ${w.ssid}?`,
    text: use ? 'The sticks will restart and change Wi-Fi. Join the same network on this phone.' :
      'Save this Wi-Fi across all groups. The current network stays connected.',
    yes: use ? 'Move now' : 'Save Wi-Fi',
    run: () => store.wifiSave(w.ssid, w.pass, use),
    back: savedName == null ? wifiSheet : null,
    after: () => {
      wf.drafts.clear();
      if (use) { wf.ssid = w.ssid; wf.stage = 'moved'; wifiSheet(); }
      else store.toast(`${w.ssid} saved`);
    }
  });
}

async function wfScan() {
  const ticket = ++wf.scan;
  wf.nets = null; wifiSheet();
  let nets;
  try { nets = await store.wifiScan(); } catch (e) { nets = []; }
  if (ticket !== wf.scan) return;
  wf.nets = nets;
  if (wf.stage === 'list' && sheet && sheet.wifi) wifiSheet();
}
function wifiSheet() {
  const saved = !wf.typed && (S.net.saved || []).includes(wf.ssid);
  let h = '<h2 class="h2">Add or change Wi-Fi</h2>';
  if (wf.stage === 'moved') {
    h += noteHTML({
      title: `Moving to ${esc(wf.ssid)}`,
      lines: ['Every stick restarts and joins it. Two steps on this phone:'],
      checks: [`Join ${esc(wf.ssid)} in Wi-Fi settings`, `Open ${esc(S.net.address)}`],
      buttons: '<button class="btn btn--dark" type="button" data-act="sheet-close">Done</button>',
      tape: '#7dff1a', tilt: -1.2,
    }) + '<p class="plain setup-after">A stick that cannot join it goes back to a saved network that is in range.</p>';
  } else if (wf.stage === 'form') {
    h += wf.typed ? `<label class="lab" for="wf-ssid">Network name</label>
        <div class="field"><input id="wf-ssid" class="one-name pass-in" type="text" maxlength="32" autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false"></div>`
      : `<p class="plain">Network <span class="marker marker--in marker--cyan">${esc(wf.ssid)}</span></p>`;
    h += saved ? '<p class="plain dim">The password is saved on the sticks.</p>'
      : wf.lock ? `<label class="lab" for="wf-pass">Password</label>
        <div class="field passrow">
          <input id="wf-pass" class="one-name pass-in" type="password" autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false">
          <button class="btn btn--ghost btn--small" type="button" data-act="wf-show">Show</button>
        </div>` : '<p class="plain dim">This network has no password.</p>';
    h += `<p class="plain">The sticks cannot test a password while they are running. Check it before you move them.</p>
      <div class="stack setup-actions">
        <button class="btn" type="button" data-act="wf-use">Move the sticks to it now</button>
        ${saved ? '' : '<button class="btn btn--ghost" type="button" data-act="wf-save">Save it for later</button>'}
        <button class="btn btn--ghost" type="button" data-act="sheet-close">Cancel</button>
      </div>`;
  } else {
    const nets = wf.nets;
    h += `
      ${nets === null ? '<p class="plain dim" role="status">Looking for networks…</p>'
      : nets.length ? `<ol class="sig wifi">${nets.map((n) => `<li><button class="sig-row" type="button" data-act="wf-pick" data-ssid="${esc(n.ssid)}" data-lock="${n.lock ? 1 : 0}">
          <span class="sig-name">${esc(n.ssid)}</span>${bars(n.rssi)}<span class="sig-db">${n.ssid === S.net.ssid ? 'In use' : (S.net.saved || []).includes(n.ssid) ? 'Saved' : n.lock ? 'Password' : 'Open'}</span></button></li>`).join('')}</ol>`
        : '<p class="plain">No networks found. The router has to be on and on 2.4 GHz.</p>'}
      <div class="stack setup-actions">
        <button class="btn btn--ghost btn--small" type="button" data-act="wf-typed">Type a network name</button>
        <button class="btn btn--ghost btn--small" type="button" data-act="wf-rescan">Search again</button>
      </div>`;
  }
  openSheet(h, { cls:'sheet--full sheet--wifi', label:'Add or change Wi-Fi' });
  sheet.wifi = true;
  if (wf.stage === 'form') {
    $('.sheet-back', sheet.el).dataset.act = 'wf-back';
    const name = $('#wf-ssid'), password = $('#wf-pass'), draft = wfDraft();
    if (draft && name) name.value = draft.name;
    if (draft && password) password.value = draft.pass;
    (name || password)?.focus({preventScroll:true});
  }
}
// What the form holds, or null with a toast if the name is missing.
function wfEntry() {
  const name = wf.typed ? $('#wf-ssid').value.trim() : wf.ssid;
  if (!name) { store.toast('Type the network name'); return null; }
  const p = $('#wf-pass');
  return { ssid: name, pass: p ? p.value : ((S.net.saved || []).includes(name) ? null : '') };
}

// ---------- Wi-Fi setup: a new stick serving its own network ----------

const setup = { stage: 'list', nets: null, ssid: '', lock: true, error: '', joined: '', own: null, pick: false, offer: null, offering: false };
// A stick that has been set up but is in setup mode: it found neither its home Wi-Fi nor the away one.
const setupLost = () => S.mode === 'setup' && ((S.net.saved || []).length > 0 || !!S.net.own);
// The setup screen stays up while the stick moves and until the owner has read what to do next.
function setupHeld() { return setup.stage === 'done' || setup.stage === 'joining'; }
// No router: the stick offers a network of its own; "Start" makes it host that network.
async function offerOwn() {
  setup.error = '';
  let r;
  try { r = await store.setNetOffer(); } catch (e) { r = null; }
  if (r && r.ok) { setup.own = { ssid: r.ssid, pass: r.pass }; setup.stage = 'own'; } else setup.error = 'The stick did not answer. Try again.';
  renderSetup();
}
// A lost stick: the away Wi-Fi it knows, or the one it would make, for "Start ... here".
async function lostOffer() {
  setup.offering = true;
  let r;
  try { r = await store.setNetOffer(); } catch (e) { r = null; }
  setup.offering = false;
  setup.offer = r && r.ok ? { ssid: r.ssid, pass: r.pass } : { failed: true };
  renderSetup();
}
async function startOwn() {
  const own = setup.own;
  if (!own) return;
  setup.ssid = own.ssid; setup.stage = 'joining'; renderSetup();
  let r;
  try { r = await store.setNetStart(own.ssid, own.pass); } catch (e) { r = null; }
  if (r && r.ok) { setup.stage = 'done'; setup.joined = own.ssid; setup.address = r.address || 'http://sticks.local'; } else { setup.stage = 'own'; setup.error = 'The stick did not answer. Try again.'; }
  renderSetup();
}
async function loadNetworks() {
  setup.nets = null; renderSetup();
  try { setup.nets = await store.wifiScan(); } catch (e) { setup.nets = []; }
  renderSetup();
}
async function joinWifi(pass) {
  setup.stage = 'joining'; setup.error = ''; renderSetup();
  let r;
  try { r = await store.wifiJoin(setup.ssid, pass); } catch (e) { r = { ok: false, error: 'noAnswer' }; }
  if (r && r.ok) { setup.stage = 'done'; setup.joined = r.ssid || setup.ssid; setup.address = r.address || 'http://sticks.local'; } else {
    setup.stage = setup.lock ? 'pass' : 'list';
    setup.error = r && r.error === 'wrongPassword' ? 'That password did not work.' : 'The stick could not join. Try again.';
  }
  renderSetup();
}
// The away Wi-Fi a new stick would make, shown big before Start (and after, until the page goes).
function ownHTML(done) {
  const own = setup.own, where = esc(String(setup.address || S.net.address || 'http://sticks.local').replace(/^https?:\/\//, ''));
  return `${setup.error ? `<p class="setup-err" role="alert">${setup.error}</p>` : ''}
    ${done ? '' : '<p class="plain">No router here? This stick makes the Wi-Fi for your whole set.</p>'}
    <p class="lab own-lab">Wi-Fi</p>
    <p class="own-name">${esc(own.ssid)}</p>
    <p class="lab own-lab">Password</p>
    <p class="own-pass pass-shown">${esc(own.pass)}</p>
    ${/^[a-z]+[0-9]+$/.test(own.pass) ? `<p class="plain dim own-rule">${AWAY_RULE}</p>` : ''}
    ${noteHTML({
      title: done ? `${esc(own.ssid)} is on` : 'Read this first',
      lines: [done ? 'This stick has switched over. Now, on this phone:' : 'Start closes this page. Then, on this phone:'],
      checks: [`Join ${esc(own.ssid)} in Wi-Fi settings`, 'Type the password above', `Open ${where}`],
      buttons: done ? '<button class="btn btn--dark" type="button" data-act="wifi-done">Open the app</button>' : '',
      tape: '#7dff1a', tilt: -1.2,
    })}
    ${done ? '' : `<div class="stack setup-actions"><button class="btn" type="button" data-act="own-start">Start</button><button class="btn btn--ghost" type="button" data-act="own-change">Change</button><button class="btn btn--ghost" type="button" data-act="wifi-back">Back</button></div>`}`;
}

// A stick that was set up, on its own: what it cannot find, and one button that fixes it.
function lostHTML(name) {
  const own = S.net.own || (setup.offer && !setup.offer.failed ? setup.offer : null);
  const home = esc(homeName()), n = esc(name);
  const away = own ? esc(own.ssid) : '';
  return `<p class="lost-slip"><span class="slip slip--pink">On its own</span></p>
    ${setup.error ? `<p class="setup-err" role="alert">${setup.error}</p>` : ''}
    ${noteHTML({
      title: S.net.own ? `${n} can't find ${home} or ${away}` : `${n} can't find ${home}`,
      lines: ['Its effect is still playing and nothing is lost. It keeps looking and joins as soon as either one shows up.'],
      buttons: own ? `<button class="btn btn--dark" type="button" data-act="lost-start">Start ${away} here</button>` : '',
      tape: '#ff2d95', tilt: 1.4,
    })}
    ${own ? `<p class="plain lost-after">${n} becomes the host and the other sticks join it within a minute. ${S.net.own ? 'Same password as always' : 'Password'}: <span class="pass-shown lost-pass">${esc(own.pass)}</span></p>` : ''}
    <div class="stack lost-acts"><button class="btn btn--ghost btn--small" type="button" data-act="lost-pick">Give it a different Wi-Fi</button></div>`;
}

function renderSetup() {
  const body = $('[data-setup-body]');
  if (!body) return;
  if (body.contains(document.activeElement) && document.activeElement.matches('input') && setup.stage === 'pass' && !setup.error) return;
  const lost = setupLost() || (setup.lostName && setupHeld());
  if (setupLost()) setup.lostName = selfName() || 'This stick';
  const name = lost ? setup.lostName || 'This stick' : 'New stick';
  const title = $('#setup-title');
  if (title.textContent !== name) title.textContent = name;
  let h = '';
  if (setup.stage === 'done' && setup.own) {
    h = ownHTML(true);
  } else if (setup.stage === 'own' && setup.own) {
    h = ownHTML(false);
  } else if (setup.stage === 'done') {
    h = noteHTML({
      title: `Joined ${esc(setup.joined)}`,
      lines: ['This stick has left its setup Wi-Fi. Two steps on this phone:'],
      checks: [`Join ${esc(setup.joined)} in Wi-Fi settings`, `Open ${esc(setup.address)}`],
      buttons: '<button class="btn btn--dark" type="button" data-act="wifi-done">Open the app</button>',
      tape: '#7dff1a', tilt: -1.2,
    }) + '<p class="plain setup-after">Sticks that were with this one before get the login from it by radio, usually within a minute. A stick it has never met is listed in the app with one button to add it.</p>';
  } else if (setup.stage === 'joining') {
    h = `<p class="tape in setup-tape" aria-hidden="true"><span class="tape-track">${Array.from({ length: 12 }, () => '<span>Joining</span>').join('')}</span></p><p class="plain" role="status">${setup.own ? 'Starting' : 'Joining'} ${esc(setup.ssid)}…</p>`;
  } else if (setup.stage === 'pass') {
    h = `<p class="plain">Password for <span class="marker marker--in marker--cyan">${esc(setup.ssid)}</span></p>
      ${setup.error ? `<p class="setup-err" role="alert">${setup.error}</p>` : ''}
      <div class="field passrow">
        <input id="wifi-pass" class="one-name pass-in" type="password" aria-label="Wi-Fi password" autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false" enterkeyhint="go">
        <button class="btn btn--ghost btn--small" type="button" data-act="wifi-show">Show</button>
      </div>
      <div class="stack setup-actions"><button class="btn" type="button" data-act="wifi-join">Join</button><button class="btn btn--ghost" type="button" data-act="wifi-back">Back</button></div>`;
  } else if (lost && !setup.pick) {
    h = lostHTML(name);
    if (!S.net.own && !setup.offer && !setup.offering) lostOffer();
  } else {
    const nets = setup.nets;
    h = `<p class="plain">Pick the Wi-Fi your sticks will use.</p>
      ${setup.error ? `<p class="setup-err" role="alert">${setup.error}</p>` : ''}
      ${nets === null ? '<p class="plain dim" role="status">Looking for networks…</p>'
      : nets.length ? `<ol class="sig wifi">${nets.map((n) => `<li><button class="sig-row" type="button" data-act="wifi-pick" data-ssid="${esc(n.ssid)}" data-lock="${n.lock ? 1 : 0}">
          <span class="sig-name">${esc(n.ssid)}</span>${bars(n.rssi)}<span class="sig-db">${(S.net.saved || []).includes(n.ssid) ? 'Saved' : n.lock ? 'Password' : 'Open'}</span></button></li>`).join('')}</ol>`
        : '<p class="plain">No networks found. The router has to be on and on 2.4 GHz.</p>'}
      <div class="stack setup-actions"><button class="btn btn--ghost btn--small" type="button" data-act="wifi-scan">Search again</button><button class="btn btn--ghost btn--small" type="button" data-act="own-offer">No router</button></div>`;
  }
  if (body.dataset.html !== h) { body.innerHTML = h; body.dataset.html = h; if (setup.stage === 'pass') { const i = $('#wifi-pass'); if (i) i.focus({ preventScroll: true }); } }
  if (setup.stage === 'list' && (!lost || setup.pick) && setup.nets === null && !setup.loading) { setup.loading = true; loadNetworks().finally(() => { setup.loading = false; }); }
}

// which stick listens for the music
function pickAudioSource() {
  const on = store.online();
  openSheet(`<h2 class="h1">Listening stick</h2>
    <p class="plain">Pick the stick nearest the music.</p>
    <ol class="sig">${on.map((st) => `<li><button class="sig-row sig-row--pick" type="button" data-act="audio-pick" data-id="${esc(st.id)}" aria-pressed="${st.id === S.audioSource}">
      <span class="roll-num" aria-hidden="true">${num2(st.num)}</span><span class="sig-name">${esc(st.name)}</span><span class="sig-word">${st.id === S.audioSource ? 'Listening' : ''}</span></button></li>`).join('')}</ol>
    <div class="stack"><button class="btn" type="button" data-act="sheet-close">Done</button></div>`, { cls: 'sheet--full', label: 'Listening stick', kind: 'live' });
}

// ---------- banner, toasts, sheets ----------

function renderBanner() {
  const b = $('[data-banner]');
  // a short drop says so; one that lasts is most often the phone having left the sticks' Wi-Fi
  const long = S.net.lost && performance.now() - (S.net.lostAt || 0) > 8000;
  const text = !S.net.lost ? '' : long && S.net.ssid ? `Is this phone on ${esc(S.net.ssid)}?` : 'Lost connection. Trying again…';
  b.hidden = !text;
  const html = text ? `${text} <button class="banner-help" type="button" data-act="help" data-to="app">Help</button>` : '';
  if (b.dataset.html !== html) { b.dataset.html = html; b.innerHTML = html; }
  app.classList.toggle('is-lost', S.net.lost);
}

function showToast({ text, stick, tone, to }) {
  const box = $('[data-toasts]');
  const el = document.createElement(stick || to ? 'button' : 'div');
  if (stick || to) { el.type = 'button'; el.addEventListener('click', () => { go(to || stickPath(stick)); el.remove(); }); }
  el.className = `toast${tone === 'bad' ? ' toast--bad' : tone === 'good' ? ' toast--good' : ''}`;
  el.style.setProperty('--tilt', `${(Math.random() * 1.6 - 0.8).toFixed(1)}deg`);
  el.textContent = text;
  box.appendChild(el);
  while (box.children.length > 2) box.firstChild.remove();
  setTimeout(() => { el.classList.add('out'); setTimeout(() => el.remove(), 400); }, to ? 7000 : 4200);
}

// ---------- counting the LEDs on a stick ----------
// The stick lights its first n LEDs with a green light on the last one. The owner drags a scale,
// the green light moves along the strip as they drag, and they stop when it sits on the last LED.
const PX_PER_LED = 8, COUNT_MAX = 1200;
let cnt = null;   // { id, n, pos, was, sentAt, pending, alive, repeat }
function countSend() {
  if (!cnt) return;
  const wait = 70 - (performance.now() - cnt.sentAt);
  if (wait > 0) { if (!cnt.pending) cnt.pending = setTimeout(() => { if (cnt) { cnt.pending = 0; countSend(); } }, wait); return; }
  cnt.sentAt = performance.now();
  store.countLeds(cnt.id, cnt.n);
}
function countMove(pos) {
  if (!cnt) return;
  cnt.pos = Math.max(1, Math.min(COUNT_MAX, pos));
  const n = Math.round(cnt.pos);
  if (n !== cnt.n) { cnt.n = n; countSend(); }
  countDraw();
}
function countDraw() {
  const el = sheet && sheet.el;
  if (!el || !cnt) return;
  $('[data-count-n]', el).textContent = cnt.n;
  $('[data-count-save]', el).textContent = `Save ${cnt.n} LEDs`;
  const rule = $('[data-count-rule]', el);
  rule.setAttribute('aria-valuenow', cnt.n);
  rule.style.setProperty('--off', `${(cnt.pos * PX_PER_LED).toFixed(1)}px`);
  let h = '';
  for (let v = Math.floor((cnt.pos - 25) / 10) * 10; v <= cnt.pos + 25; v += 10) {
    if (v >= 10 && v <= COUNT_MAX) h += `<span style="top:calc(50% + ${((cnt.pos - v) * PX_PER_LED).toFixed(1)}px)">${v}</span>`;
  }
  $('[data-count-labels]', el).innerHTML = h;
}
function countOpen(st) {
  const start = st.leds || 60;
  cnt = { id: st.id, n: start, pos: start, was: st.leds || 0, sentAt: 0, pending: 0, alive: 0, repeat: 0 };
  const el = openSheet(`
    <h2 class="h2">Count the LEDs</h2>
    <p class="plain">Drag until the green light sits on the last LED of ${esc(st.name)}.</p>
    <div class="count">
      <div class="count-read">
        <b data-count-n>${start}</b>
        <span>LEDs</span>
        ${cnt.was ? `<small>Saved now: ${cnt.was}</small>` : ''}
      </div>
      <div class="count-rule" data-count-rule role="slider" tabindex="0" aria-orientation="vertical" aria-label="Number of LEDs" aria-valuemin="1" aria-valuemax="${COUNT_MAX}" aria-valuenow="${start}">
        <div class="count-ticks" aria-hidden="true"></div>
        <div class="count-labels" data-count-labels aria-hidden="true"></div>
        <div class="count-mark" aria-hidden="true"></div>
      </div>
    </div>
    <div class="count-steps" role="group" aria-label="Change by">
      <button class="btn btn--ghost" type="button" data-count-step="-10">−10</button>
      <button class="btn btn--ghost" type="button" data-count-step="-1">−1</button>
      <button class="btn btn--ghost" type="button" data-count-step="1">+1</button>
      <button class="btn btn--ghost" type="button" data-count-step="10">+10</button>
    </div>
    <button class="btn btn--yellow count-save" type="button" data-act="count-save" data-count-save>Save ${start} LEDs</button>`,
  { cls: 'sheet--full', label: 'Count the LEDs', onClose: countClose, kind: 'live' });
  countDraw();
  store.countLeds(cnt.id, cnt.n);
  cnt.sentAt = performance.now();
  cnt.alive = setInterval(() => { if (cnt) store.countLeds(cnt.id, cnt.n); }, 3000);   // the stick stops after 10 s of silence

  // the scale: one LED for every 8 px, more when the finger moves fast
  const rule = $('[data-count-rule]', el);
  let drag = null;
  rule.addEventListener('pointerdown', (e) => {
    drag = { y: e.clientY, t: e.timeStamp };
    rule.setPointerCapture(e.pointerId); rule.classList.add('is-held');
    e.preventDefault();
  });
  rule.addEventListener('pointermove', (e) => {
    if (!drag || !cnt) return;
    const dy = drag.y - e.clientY, dt = Math.max(1, e.timeStamp - drag.t);
    const speed = Math.abs(dy) / dt;                       // px per ms
    const gain = speed > 1.6 ? 5 : speed > 0.8 ? 2.5 : 1;
    drag.y = e.clientY; drag.t = e.timeStamp;
    countMove(cnt.pos + (dy / PX_PER_LED) * gain);
  });
  const drop = () => { if (!drag) return; drag = null; rule.classList.remove('is-held'); if (cnt) countMove(cnt.n); };
  rule.addEventListener('pointerup', drop);
  rule.addEventListener('pointercancel', drop);
  rule.addEventListener('keydown', (e) => {
    const by = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[e.key];
    if (by && cnt) { e.preventDefault(); countMove(cnt.n + by); }
  });
  // the step buttons repeat while held
  const stop = () => { if (cnt) { clearTimeout(cnt.repeat); clearInterval(cnt.repeat); cnt.repeat = 0; } };
  for (const b of $$('[data-count-step]', el)) {
    const by = Number(b.dataset.countStep);
    b.addEventListener('pointerdown', () => {
      if (!cnt) return;
      stop(); countMove(cnt.n + by);
      cnt.repeat = setTimeout(() => { if (cnt) cnt.repeat = setInterval(() => { if (cnt) countMove(cnt.n + by); }, 90); }, 420);
    });
    for (const ev of ['pointerup', 'pointerleave', 'pointercancel']) b.addEventListener(ev, stop);
    b.addEventListener('keydown', (e) => { if ((e.key === 'Enter' || e.key === ' ') && cnt) { e.preventDefault(); countMove(cnt.n + by); } });
  }
}
function countClose() {
  if (!cnt) return;
  clearTimeout(cnt.pending); clearInterval(cnt.alive); clearTimeout(cnt.repeat); clearInterval(cnt.repeat);
  store.countLeds(cnt.id, 0);
  cnt = null;
}

let sheet = null;
function openSheet(html, { cls = '', label = '', onClose, kind = '' } = {}) {
  closeSheet();
  const layer = $('[data-sheets]');
  const opener = document.activeElement;
  window.dispatchEvent(new Event('sticks-dismiss-keyboard'));
  if(screen==='live')livePlayer.leaveLive();
  // Full sheets keep Back as well as the persistent tabs.
  const back = cls.includes('sheet--full') ? '<button class="back sheet-back" type="button" data-act="sheet-close"><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M15 5l-7 7 7 7"/></svg>Back</button>' : '';
  layer.innerHTML = `<div class="scrim" data-act="sheet-close"></div><div class="sheet ${cls}" role="dialog" aria-label="${esc(label)}" tabindex="-1">${back}${html}</div>`;
  for (const el of [$('.top'), $('[data-show]'), activity, $('.screens')]) if (el) el.inert = true;
  sheet = { el: $('.sheet', layer), back: opener, onClose, kind };
  layer.classList.add('open');
  const first = $('[autofocus], button:not([disabled]):not(.sheet-back), input', sheet.el) || sheet.el;
  first.focus({ preventScroll: true });
  return sheet.el;
}
function closeSheet(result) {
  if (!sheet) return;
  // The phone frame needs a dismissal even when the tapped button took focus first.
  window.dispatchEvent(new Event('sticks-dismiss-keyboard'));
  const s = sheet; sheet = null;
  if ((s.wifi || s.previous) && result === false) wf.drafts.clear();
  const layer = $('[data-sheets]');
  layer.classList.remove('open'); layer.textContent = '';
  for (const el of [$('.top'), $('[data-show]'), activity, $('.screens')]) if (el) el.inert = false;
  if (s.onClose) s.onClose(result);
  if (s.back && document.contains(s.back) && result!==false && !s.back.matches('input, textarea')) s.back.focus({ preventScroll: true });
}
document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && sheet) closeSheet(false); });

// ---------- Help ----------
// The steps are in js/help.js. Here: which step is open, the way back, and the actions a step
// can run. An open step is drawn again when the sticks change, so its answers stay current.

const hp = { step: 'home', trail: [], stick: '', paused:false };
function helpDraw(fresh) {
  const ctx = { S, store, stick:hp.stick ? store.byId(hp.stick) : null };
  const html = help.render(hp.step, ctx, esc);
  if (fresh || !sheet?.help) {
    let player;
    const motion = '<button type="button" class="guide-motion" data-act="help-motion" hidden></button>';
    const el = openSheet(`${motion}<div data-help>${html}</div>`, { cls:'sheet--full sheet--help', label:'Help', onClose:()=>player?.reset() });
    player = new GuidePlayer(el);
    sheet.help = player;
  } else {
    if (sheet.el.dataset.html === html) return;
    $('[data-help]', sheet.el).innerHTML = html;
  }
  sheet.el.dataset.html = html;
  $('.sheet-back',sheet.el).dataset.act = hp.trail.length ? 'help-back' : 'sheet-close';
  sheet.help.load($('[data-help]',sheet.el), hp.paused);
  renderMotionButton();
}
function helpOpen(step) {
  Object.assign(hp, { step:step && help.STEPS[step] ? step : 'home', trail:[], stick:'', paused:reduced() });
  helpDraw(true);
  $('.help-title',sheet.el).focus({preventScroll:true});
}
function helpGo(step) {
  if (step === hp.step && (step === 'home' || step === 'lights')) return;
  if (step === 'home' || step === 'lights') { hp.trail = []; hp.stick = ''; }
  else hp.trail.push({ step:hp.step, top:$('[data-help]',sheet.el).scrollTop, to:step, stick:hp.stick });
  hp.step = step;
  helpDraw();
  $('[data-help]',sheet.el).scrollTop = 0;
  $('.help-title',sheet.el).focus({preventScroll:true});
}
function helpPrevious() {
  const entry=hp.trail.pop();
  if (!entry) { closeSheet(); return; }
  hp.step=entry.step;
  hp.stick=entry.stick;
  helpDraw();
  $('[data-help]',sheet.el).scrollTop = entry.top;
  const previous=$$('[data-to]',sheet.el).find(el => el.dataset.to===entry.to && (!el.dataset.pick || el.dataset.pick===entry.stick));
  (previous || $('.help-title',sheet.el)).focus({preventScroll:true});
}
function renderMotionButton() {
  const button = $('[data-act="help-motion"]',sheet.el);
  button.hidden = !sheet.help.items.some(it=>!it.rest);
  const word = hp.paused ? 'Play' : 'Pause';
  button.setAttribute('aria-label',word+' examples');
  const icon = hp.paused ? 'M5 3l11 7-11 7z' : 'M4 3h4v14H4zM12 3h4v14h-4z';
  button.innerHTML = `<svg viewBox="0 0 20 20" aria-hidden="true"><path d="${icon}"/></svg>${word}`;
}
function helpMotion() {
  hp.paused = !hp.paused;
  sheet.help.paused = hp.paused;
  renderMotionButton();
}

async function helpDo(run, pick) {
  if (store.paused() && ['identify', 'sweep', 'sync-on', 'lights-on'].includes(run)) return;
  switch (run) {
    case 'search': store.searchAgain(); store.toast('Looking for the sticks'); break;
    case 'adopt': store.adopt('all'); store.toast('Sharing the Wi-Fi login'); break;
    case 'identify': if (hp.stick) store.identify(hp.stick); break;
    case 'sweep': store.checkSweep(); store.toast('One comet, stick 1 to the last'); break;
    case 'sync-on': store.setGlobal('sync', true); break;
    case 'lights-on': store.setAllOff(false); break;
    case 'wifi-add': wfStart(); break;
    case 'lineup': closeSheet(false); openLineup(); break;
    case 'firmware': closeSheet(false); go('/settings/firmware'); break;
    case 'network': closeSheet(false); go('/settings/network'); break;
    case 'manage': closeSheet(false); go('/effects/sticks'); break;
    case 'open-stick': closeSheet(false); go(stickPath(pick)); break;
    case 'restart-all': reviewRestart(); break;
    default:
  }
}

// A paper note asking for a yes or no. Destructive actions name the stick and say what is lost.
function confirmNote({ title, text, yes, tape = '#ff2d95' }) {
  return new Promise((resolve) => {
    openSheet(noteHTML({
      title: esc(title), lines: [text], tape, tilt: -1.2,
      buttons: `<button class="btn btn--dark" type="button" data-act="sheet-yes">${yes}</button><button class="btn btn--paper" type="button" data-act="sheet-close" autofocus>Cancel</button>`,
    }), { cls: 'sheet--note', label: title, onClose: (r) => resolve(r === true) });
  });
}

// ---------- Line-up sheet ----------
// Every stick of the group is on the screen at once, in up to three rows, so there is nothing to
// scroll. A stick moves only after a press of LU_HOLD ms: a swipe or a brush across the row moves
// nothing. A tap flashes the stick and picks it for the two Move buttons.

const LU_HOLD = 230, LU_PER_ROW = 12, LU_UNDO = 30;
const lu = { open: false, items: [], slot: 0, rowH: 0, per: 1, rows: 1, drag: null, undo: [], selected: null };
const luAt = (i) => ({ x: (i % lu.per) * lu.slot, y: Math.floor(i / lu.per) * lu.rowH });
const luOrder = () => S.sticks.map((st) => st.id);
// Keep the order as it was before a change, for Undo.
function luKeep(before) {
  if (before.join() === luOrder().join()) return;
  lu.undo.push(before);
  if (lu.undo.length > LU_UNDO) lu.undo.shift();
  if (lu.open) lineupSelection();
}
function luStep(id, delta) {
  const i = S.sticks.findIndex((st) => st.id === id);
  if (i < 0) return;
  const before = luOrder();
  lu.selected = id;
  store.move(id, i + delta);
  luKeep(before);
  placeLineup();
}
function openLineup() {
  if (store.paused()) { store.toast('Finish playback or leave the game before changing the order.'); return; }
  store.setLineup(true);
  const el = openSheet(`
    <div class="lu-head">
      <h2 class="h1" id="lu-title">Set the order</h2>
      <span class="lu-head-acts">
        <button class="lu-undo" type="button" data-lu-undo hidden>Undo</button>
        <button class="btn btn--yellow btn--small" type="button" data-act="sheet-close">Done</button>
      </span>
    </div>
    <p class="lu-sub">Press and hold a stick to pick it up, then drag it to its place.</p>
    <div class="stage stage--lineup" data-stage="lineup">
      <canvas class="light" aria-hidden="true"></canvas>
      <div class="lu-row" data-lu-row role="group" aria-label="Sticks, left to right"></div>
    </div>
    <p class="plain lu-hint" role="status"></p>
    <div class="lu-nudge">
      <button class="btn btn--ghost btn--small" type="button" data-lu-step="-1">‹ Move left</button>
      <button class="btn btn--ghost btn--small" type="button" data-lu-step="1">Move right ›</button>
    </div>
    <div class="lu-actions">
      <button class="btn btn--yellow btn--small" type="button" data-act="lu-check">Test order</button>
      <button class="btn btn--ghost btn--small" type="button" data-act="lu-reverse">Reverse order</button>
      <button class="btn btn--ghost btn--small" type="button" data-act="lu-number">Renumber from the left</button>
    </div>`, { cls: 'sheet--full sheet--order', label: 'Order of the sticks', onClose: () => {
      lu.open = false;
      lu.observer.disconnect();
      if (lu.drag) clearTimeout(lu.drag.timer);
      lu.drag = lu.row = lu.el = null;
      lu.items = [];
      lu.undo = [];
      delete stages.lineup;
      store.setLineup(false);
    } });
  $('[data-act="lu-check"]', el).disabled = store.paused();
  stages.lineup = { el: $('.stage--lineup', el), light: new Light($('.light', el)), views: [] };
  lu.el = el;
  lu.row = $('[data-lu-row]', el);
  lu.open = true;
  lu.slot = 0;
  lu.undo = [];
  lu.selected = null;
  lu.observer = new ResizeObserver(() => { if (lu.open) { sizeLineup(); placeLineup(); } });
  lu.window = $('.stage--lineup',el);
  lu.observer.observe(lu.window);
  for (const b of $$('[data-lu-step]', el)) b.onclick = () => { if (lu.selected) luStep(lu.selected, Number(b.dataset.luStep)); };
  $('[data-lu-undo]', el).onclick = () => {
    const before = lu.undo.pop();
    if (before) store.setOrder(before);
    placeLineup();
  };
  placeLineup();
}

function lineupButton(st) {
  const b = document.createElement('button');
  b.type = 'button'; b.className = 'lu-stk'; b.dataset.id = st.id;
  b.innerHTML = '<canvas aria-hidden="true"></canvas><span class="lu-label" aria-hidden="true"><b></b><span></span></span>';
  lu.row.appendChild(b);
  const identify = () => chooseStick(st.id, true);
  // The lifted stick follows the finger, and the others make room.
  const follow = (d) => {
    const box = lu.row.getBoundingClientRect();
    const x = Math.max(0, Math.min((lu.per - 1) * lu.slot, (d.x - box.left) * d.scale - d.ox));
    const y = Math.max(0, Math.min((lu.rows - 1) * lu.rowH, (d.y - box.top) * d.scale - d.oy));
    b.style.transform = `translate(${x}px,${y}px)`;
    const idx = Math.min(S.sticks.length - 1, Math.round(y / lu.rowH) * lu.per + Math.round(x / lu.slot));
    if (idx !== S.sticks.indexOf(st)) store.move(st.id, idx);
  };
  b.addEventListener('pointerdown', e => {
    if (lu.drag || e.button !== 0 || !e.isPrimary) return;
    try { b.setPointerCapture(e.pointerId); } catch (err) { /* a pointer that is already gone */ }
    const box = lu.row.getBoundingClientRect(), scale = lu.row.clientWidth / box.width || 1, at = luAt(S.sticks.indexOf(st));
    const d = lu.drag = { el:b, pointer:e.pointerId, x0:e.clientX, y0:e.clientY, x:e.clientX, y:e.clientY, scale,
      ox:(e.clientX - box.left) * scale - at.x, oy:(e.clientY - box.top) * scale - at.y, before:luOrder(), lifted:false, swiped:false };
    d.timer = setTimeout(() => {
      if (lu.drag !== d || d.swiped) return;
      d.lifted = true;
      lu.selected = st.id;
      b.classList.add('is-drag');
      if (st.online && !store.paused() && S.lineup) store.identify(st.id);
      follow(d);
      placeLineup();
    }, LU_HOLD);
  });
  b.addEventListener('pointermove', e => {
    const d = lu.drag;
    if (!d || d.el !== b || e.pointerId !== d.pointer) return;
    d.x = e.clientX; d.y = e.clientY;
    if (d.lifted) follow(d);
    else if (Math.hypot(e.clientX - d.x0, e.clientY - d.y0) * d.scale > 10) { d.swiped = true; clearTimeout(d.timer); }
  });
  function end(e) {
    const d = lu.drag;
    if (!d || d.el !== b || d.pointer !== e.pointerId) return;
    clearTimeout(d.timer);
    lu.drag = null;
    if (d.lifted) { b.classList.remove('is-drag'); luKeep(d.before); placeLineup(); return; }
    if (e.type !== 'pointerup') return;
    if (d.swiped) {          // a swipe moves nothing: point at the line that says how
      const sub = $('.lu-sub', lu.el);
      sub.classList.add('is-pulse');
      setTimeout(() => sub.classList.remove('is-pulse'), 1200);
    } else identify();
  }
  for (const event of ['pointerup','pointercancel','lostpointercapture']) b.addEventListener(event,end);
  b.addEventListener('contextmenu', e => e.preventDefault());
  // Native button activation from a keyboard or assistive technology.
  b.addEventListener('click', e => { if (e.detail === 0) identify(); });
  b.addEventListener('keydown', e => {
    if (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') return;
    e.preventDefault();
    luStep(st.id, e.key === 'ArrowLeft' ? -1 : 1);
    b.focus({preventScroll:true});
  });
  return {st, el:b, view:new StickView($('canvas',b),st)};
}

function chooseStick(id, locate) {
  const st = S.sticks.find(x => x.id === id);
  if (!st) return;
  lu.selected = id;
  placeLineup();
  if (!locate) return;
  if (!st.online) { store.toast(st.name + ' is offline'); return; }
  if (!store.paused() && S.lineup) store.identify(id);
}
function lineupSelection() {
  const all = S.sticks, n = all.length;
  if (!all.some(st=>st.id === lu.selected)) lu.selected = null;
  const at = all.findIndex(st=>st.id===lu.selected);
  for (const b of $$('[data-lu-step]', lu.el)) b.disabled = at < 0 || (Number(b.dataset.luStep) < 0 ? at === 0 : at === n - 1);
  $('[data-lu-undo]', lu.el).hidden = !lu.undo.length;
  for (const {st,el} of lu.items) el.setAttribute('aria-pressed', String(st.id === lu.selected));
}
// Up to twelve sticks stand in one row. More than that share two or three rows evenly.
function sizeLineup() {
  const n = lu.items.length;
  lu.rows = Math.max(1, Math.ceil(n / LU_PER_ROW));
  lu.per = Math.max(1, Math.ceil(n / lu.rows));
  lu.window.style.height = lu.rows > 1 ? (lu.rows * 136) + 'px' : '';
  lu.slot = lu.row.clientWidth / lu.per;
  lu.rowH = lu.row.clientHeight / lu.rows;
  lu.row.classList.toggle('is-narrow', lu.slot < 56);
  for (const {el,view} of lu.items) {
    el.style.width = lu.slot + 'px';
    el.style.height = lu.rowH + 'px';
    view.resize();
  }
}

function lineupHint() {
  const lit = S.sticks.find(st => st.blink > 0 && st.online);
  const picked = S.sticks.find(st => st.id === lu.selected);
  const hint = $('.lu-hint', lu.el);
  const text = store.paused() ? 'Identification is paused during a show.'
    : lit ? `Identifying ${lit.name} · ${lit.lineupMark.name}`
    : picked ? `${picked.name} · place ${S.sticks.indexOf(picked) + 1} of ${S.sticks.length}`
    : 'Tap a stick to flash it white.';
  if (hint.textContent !== text) hint.textContent = text;
  for (const it of lu.items) it.el.classList.toggle('is-blinking', it.st === lit);
}

function placeLineup() {
  // Reconcile only when membership changes. Replacing a button mid-drag
  // loses pointer capture when the stick echoes the new order.
  if (lu.items.length !== S.sticks.length || lu.items.some(it => !S.sticks.includes(it.st))) {
    if (lu.drag) clearTimeout(lu.drag.timer);
    lu.drag = null;
    lu.row.replaceChildren();
    lu.items = S.sticks.map(lineupButton);
    const stage = stages.lineup;
    stage.light.views = stage.views = lu.items.map(it => it.view);
    sizeLineup();
  }
  if (!lu.slot) sizeLineup();
  lineupSelection();
  for (const it of lu.items) {
    const st = it.st, i = S.sticks.indexOf(st);
    const label = !st.online ? 'Offline' : S.lineup && !store.paused() ? st.lineupMark.name : '';
    const color = label && st.online ? st.lineupMark.ink : 'var(--ink-2)';
    it.el.style.setProperty('--id-color', color);
    it.el.classList.toggle('is-off', !st.online);
    it.el.setAttribute('aria-label', [st.name, label, `position ${i+1} of ${S.sticks.length}`].filter(Boolean).join(', '));
    it.el.setAttribute('aria-keyshortcuts','ArrowLeft ArrowRight');
    $('.lu-label b',it.el).textContent = num2(st.num);
    $('.lu-label span',it.el).textContent = label;
    if (lu.drag && lu.drag.el === it.el && lu.drag.lifted) continue;
    const at = luAt(i);
    it.el.style.transform = `translate(${at.x}px,${at.y}px)`;
  }
  lineupHint();
}

// ---------- actions ----------


// A stick leaves out an effect its firmware does not know. When no stick here knows it, nothing is sent.
function knownEffect(id) {
  const since = EFFECT_BY_ID[id]?.since, on = S.sticks.filter((st) => st.online && st.fw);
  return !since || !on.length || on.some((st) => store.cmpVer(st.fw, since) >= 0);
}
// A music effect starts the listening. An ordinary effect ends it only if the music effect started it:
// with "To the beat" switched on by hand, ordinary effects keep moving with the music.
function chooseEffect(id) {
  if (!knownEffect(id)) { store.toast(`${EFFECT_BY_ID[id].name} needs firmware ${EFFECT_BY_ID[id].since}. Update the sticks first.`); return; }
  const listens = musicEffects().some((fx) => fx.id === id);
  if (store.canEditLights()) {
    if (listens && !S.audio) { notePlainEffect(); setAutoAudio(true); store.setGlobal('audio', true); }
    else if (!listens && S.audio && autoAudio()) { setAutoAudio(false); store.setGlobal('audio', false); }
  }
  store.setSetting('effect', id);
}
// The arrows walk the list as it reads: favorites first, then every other effect once.
function stepEffect(dir) {
  const cur = store.readSetting('effect').value;
  if (listing) {
    const ids = [...new Set($$('.fx', pages).map((b) => b.dataset.fx))].filter(knownEffect);
    if (!ids.length) return;
    let i = ids.indexOf(cur);
    if (i < 0 && dir < 0) i = 0;
    const id = ids[(i + dir + ids.length) % ids.length];
    chooseEffect(id);
    showActiveTile(id);
    return;
  }
  const order = (picks.length ? picks : listEffects()).filter((e) => knownEffect(e.id));
  if (!order.length) return;
  let i = order.findIndex((e) => e.id === cur);
  if (i < 0 && dir < 0) i = 0;
  const next=(i + dir + order.length) % order.length;
  store.setSetting('effect', order[next].id);
  if (picks.length) toPage(Math.floor(picks.indexOf(order[next])/pageSize));
}

app.addEventListener('click', async (e) => {
  const fxBtn = e.target.closest('.fx');
  if (fxBtn) {
    chooseEffect(fxBtn.dataset.fx);
    pop(fxBtn);
    if (document.activeElement === filter) {
      dismissFilterKeyboard();
      revealLibrary();
    }
    return;
  }

  const stk = e.target.closest('.stk[data-id]');
  if (stk) {
    const st = store.byId(stk.dataset.id);
    if (!st) return;
    // in Effects and Manage sticks alike: a stick that answers is picked, one that does not opens its page
    if (!st.online) { go(stickPath(st.id)); return; }
    store.toggleTarget(st.id);
    pop(stk);
    return;
  }

  const el = e.target.closest('[data-act]');
  if (!el) return;
  const act = el.dataset.act;
  if (previousOwner && ['pick-group','move-to','move-new','pick-move','move-group','lineup','send-back','keep-here','bring'].includes(act)) {
    store.toast(previousOwner.startsWith('Live') ? 'Stop Live before changing the group or order.' : 'Leave the game before changing the group or order.');
    return;
  }
  const rowId = el.dataset.id || (el.closest('[data-id]') && el.closest('[data-id]').dataset.id);
  const cur = screen === 'stick' ? store.byId(stickId) : null;

  switch (act) {
    case 'to-effects': go('/effects'); break;
    case 'search-again': store.searchAgain(); break;
    case 'adopt-all': store.adopt('all'); break;
    case 'audio-source': pickAudioSource(); break;
    case 'tune': {
      const open = $('[data-tune]').classList.toggle('is-open');
      el.setAttribute('aria-expanded', String(open));
      $('[data-tune-label]').textContent = open && !iosLook ? 'Less' : 'Speed and color';
      break;
    }
    case 'sync-check': syncCheck(); break;
    case 'sync-done': stopSyncCheck(); break;
    case 'audio-pick': store.setAudioSource(el.dataset.id); closeSheet(); break;
    case 'dir': if (cur) store.setHardware(stickId, cur.leds, el.dataset.dir); break;
    case 'desk': if (cur) store.setDesk(stickId, { desk: el.dataset.desk }); break;
    case 'desk-default': if (cur) store.setDesk(stickId, { address: 0 }); break;
    case 'lu-number': store.renumber(); break;
    case 'wifi-pick': setup.ssid = el.dataset.ssid; setup.lock = el.dataset.lock === '1'; setup.error = '';
      // a saved network is joined with the password the stick already has
      if ((S.net.saved || []).includes(setup.ssid)) joinWifi(undefined); else if (setup.lock) { setup.stage = 'pass'; renderSetup(); } else joinWifi('');
      break;
    case 'wifi-add': wfStart(); break;
    case 'wf-rescan': wfScan(); break;
    case 'wf-pick': Object.assign(wf, { stage: 'form', ssid: el.dataset.ssid, lock: el.dataset.lock === '1', typed: false }); wifiSheet(); break;
    case 'wf-typed': Object.assign(wf, { stage: 'form', ssid: '', lock: true, typed: true }); wifiSheet(); break;
    case 'wf-back': wfRemember(); wf.stage = 'list'; wifiSheet(); break;
    case 'wf-show': { const i = $('#wf-pass'); i.type = i.type === 'password' ? 'text' : 'password'; el.textContent = i.type === 'password' ? 'Show' : 'Hide'; break; }
    case 'wf-save': wfSave(false); break;
    case 'wf-use': wfSave(true); break;
    case 'wifi-use-saved': wfSave(true, el.dataset.ssid); break;
    case 'scope-apply': await sheet?.apply?.(); break;
    case 'scope-back': sheet?.previous?.(); break;
    case 'setnet-make':
      reviewTargets({title:'Make away Wi-Fi?', text:'All groups will share this Wi-Fi away from home.', yes:'Make Wi-Fi', run:() => store.setNet(true)});
      break;
    case 'setnet-forget':
      reviewTargets({title:'Switch off away Wi-Fi?', text:`All groups will forget ${S.net.own?.ssid || 'the away Wi-Fi'}. Without ${homeName()}, each stick will open its own setup network.`, yes:'Switch off', run:() => store.setNet(false)});
      break;
    case 'wifi-forget-saved': {
      const n = el.dataset.ssid, inUse = n === S.net.ssid;
      reviewTargets({title:`Forget ${n}?`, text:inUse ? 'All groups will restart and join another saved network in range. Otherwise each stick opens its own setup network.' : 'All groups will forget this network and its password.', yes:'Forget', run:() => store.wifiForget(n)});
      break;
    }
    case 'wifi-back': setup.stage = 'list'; setup.error = ''; setup.own = null; renderSetup(); break;
    case 'own-offer': offerOwn(); break;
    case 'own-start': startOwn(); break;
    case 'own-change': changeSheet('setup'); break;
    case 'lost-start': { const own = S.net.own || setup.offer; if (own && own.ssid) { setup.own = { ssid: own.ssid, pass: own.pass }; startOwn(); } break; }
    case 'lost-pick': setup.pick = true; setup.stage = 'list'; renderSetup(); break;
    case 'away-ready': readySheet(); break;
    case 'away-ready-done': markJoined(); closeSheet(); renderAll(); break;
    case 'away-change': changeSheet('set'); break;
    case 'away-save': changeSave(); break;
    case 'wifi-scan': loadNetworks(); break;
    case 'wifi-join': joinWifi($('#wifi-pass').value); break;
    case 'wifi-show': { const i = $('#wifi-pass'); i.type = i.type === 'password' ? 'text' : 'password'; el.textContent = i.type === 'password' ? 'Show' : 'Hide'; break; }
    case 'wifi-done': setup.stage = 'list'; setup.own = null; setup.pick = false; setup.offer = null; setup.lostName = ''; go('/effects/sticks'); break;
    case 'lineup': openLineup(); break;
    case 'align': openAlign({ openSheet, esc }); break;
    case 'identify': store.identify(rowId || stickId); break;
    case 'open': go(stickPath(rowId, screen === 'network')); break;
    // The name is plain text until the pencil is tapped: a touch on the name changes nothing.
    case 'rename-stick': {
      const st = store.byId(stickId), field = el.closest('.field');
      if (!st || !field) break;
      field.innerHTML = `<label class="lab" for="one-name">Name</label>
        <input id="one-name" class="one-name" value="${esc(st.name)}" maxlength="20" enterkeyhint="done" autocomplete="off" autocapitalize="words" spellcheck="false">
        <button class="one-pen one-pen--done" type="button" data-act="rename-done">Done</button>`;
      const inp = $('#one-name', field);
      inp.focus(); inp.select();
      break;
    }
    case 'rename-done': {
      const inp = $('#one-name');
      if (inp) inp.blur();
      delete $('[data-one-body]').dataset.drawn;
      renderStick();
      break;
    }
    case 'back': go(activePage.parent); break;
    case 'link-open': case 'link-pick': case 'link-color': case 'link-part': case 'link-more': case 'link-done': account.act(act, el); break;
    case 'to-network': go('/settings/network'); break;
    case 'target-all': store.targetAll(); if(screen==='effects') $('#s-effects').scrollTop=0; break;
    case 'all-off': store.setAllOff(S.allOff ? !pickedDark(store.online()) : !store.online().some(store.isOff)); break;
    case 'match': store.makeAllMatch(); break;
    case 'library':
      library = el.dataset.library;
      replaceAddress(pageFor(libraryPath(library)));
      if (!$('#fx-search').hidden) searchMode(false);
      else {
        showResults(true);
        revealLibrary();
      }
      break;
    case 'fx-prev': stepEffect(-1); break;
    case 'fx-next': stepEffect(1); break;
    case 'edit-stick-effects': store.targetOnly(stickId); go('/effects'); break;
    case 'use-group': store.useGroup(stickId); break;
    case 'pick-group': store.pickGroup(el.dataset.group); if (sheet && sheet.kind === 'groups') closeSheet(); break;
    case 'groups-sheet': groupsSheet(); break;
    case 'fold-group': { const id = el.dataset.group; if (openGroups.has(id)) openGroups.delete(id); else openGroups.add(id); renderGroups(); break; }
    case 'group-rename': renameGroupSheet(); break;
    case 'group-name-save': store.renameGroup($('#group-name').value); closeSheet(); break;
    case 'move-group': if (cur) moveSheet([cur.id]); break;
    case 'move-to': case 'move-new': {
      const name = act === 'move-to' ? store.groupName(el.dataset.group) : $('#new-group').value.trim();
      if (!name) { $('#new-group').focus(); break; }
      const moved = moving.map(store.byId).filter(Boolean);
      store.moveSticks(moving, act === 'move-to' ? el.dataset.group : '', name);
      closeSheet(); store.targetAll();
      if (moved.length) store.toast(`${who(moved)} ${moved.length === 1 ? 'is' : 'are'} in ${name} now`);
      break;
    }
    case 'bring': store.moveSticks([el.dataset.stick], S.groupId); break;
    case 'pick': store.toggleTarget(rowId); break;
    case 'pick-power': { const t = store.targets(); store.setSticksOn(t.map((s) => s.id), pickedDark(t)); break; }
    case 'pick-move': moveSheet(store.targets().map((s) => s.id)); break;
    case 'send-back': {
      const back = store.awayFrom(el.dataset.group);
      store.sendBack(back.map((s) => s.id));
      if (back.length) store.toast(`${who(back)} ${back.length === 1 ? 'is' : 'are'} back in ${store.groupName(el.dataset.group)}`);
      break;
    }
    case 'send-back-one': if (cur && store.lentFrom(cur)) { const to = store.groupName(store.lentFrom(cur).id); store.sendBack([stickId]); store.toast(`${cur.name} is back in ${to}`); } break;
    case 'keep-here': store.keepHere(store.awayFrom(el.dataset.group).map((s) => s.id)); break;
    case 'every-off': store.everyGroupOn(false); break;
    case 'every-on': store.everyGroupOn(true); break;
    case 'stick-power': { const st = store.byId(stickId); if (st) store.setSticksOn([stickId], store.isOff(st)); break; }
    case 'pos-left': store.move(stickId, store.position(cur) - 2); break;
    case 'pos-right': store.move(stickId, store.position(cur)); break;
    case 'restart': if (!await store.restart(stickId)) store.toast('Restart not confirmed. Reconnect and try again.'); break;
    case 'restart-all': reviewRestart(); break;
    case 'reset-settings':
      if (await confirmNote({ title: `Reset ${cur.name}?`, text: 'Its name goes back to the default and it takes the same settings as the others. It stays on the Wi-Fi.', yes: 'Reset' })) store.resetSettings(stickId);
      break;
    case 'forget-wifi':
      if (await confirmNote({ title: `Forget Wi-Fi on ${cur.name}?`, text: 'You will not be able to reach this stick from the app afterwards. It has to be set up again.', yes: 'Forget Wi-Fi' })) {
        const n = cur.name;
        if (await store.forgetWifi(stickId)) { go('/effects/sticks'); store.toast(`${n} forgot its Wi-Fi`); }
        else store.toast('Reset not confirmed. Reconnect and try again.');
      }
      break;
    case 'remove':
      if (await confirmNote({ title: `Remove ${cur.name} from my set?`, text: 'It stops being counted as missing. If it joins again it shows up as a new stick.', yes: 'Remove' })) { store.removeStick(stickId); go('/effects/sticks'); }
      break;
    case 'ota-pick': $('[data-ota-file]').click(); break;
    case 'ota-cancel': store.clearOta(); fwCheck(); break;
    case 'to-settings': go('/settings'); break;
    case 'to-firmware': go('/settings/firmware'); break;
    case 'fw-later': dismissedOffer = firmwareOffer(store)?.key || ''; renderFwMark(); break;
    case 'fw-check': fwCheck(true); break;
    case 'fw-clear':
      if (await confirmNote({title:'Clear the waiting list?', text:'Completed installations stay in place. The remaining sticks can be updated later.', yes:'Clear list'})) {
        store.clearOta();
        fwCheck();
      }
      break;
    case 'fw-update': case 'fw-retry': case 'fw-resume': case 'ota-behind': case 'ota-all':
      reviewUpdate(act);
      break;
    case 'lu-check': store.checkSweep(); break;
    case 'lu-reverse': { const before = luOrder(); store.reverse(); luKeep(before); break; }
    case 'help': helpOpen(el.dataset.to); break;
    case 'far-stop-song': store.stopFarSong(); break;
    case 'help-back': helpPrevious(); break;
    case 'help-motion': helpMotion(); break;
    case 'help-act':
      if (el.dataset.pick != null && el.dataset.to) hp.stick = el.dataset.pick;
      if (el.dataset.run) await helpDo(el.dataset.run, el.dataset.pick);
      if (el.dataset.to && sheet && sheet.help) helpGo(el.dataset.to);
      break;
    case 'sheet-yes': closeSheet(true); break;
    case 'sheet-close': closeSheet(false); break;
    case 'count-open': { const st = store.byId(stickId); if (st && st.online) countOpen(st); break; }
    case 'count-save': {
      const st = cnt && store.byId(cnt.id), n = cnt ? cnt.n : 0;
      closeSheet(true);                                   // ends the counting light first
      if (st && n) { store.setHardware(st.id, n, st.direction); showToast({ text: `${st.name}: ${n} LEDs saved` }); }
      break;
    }
    default:
  }
});
// renaming: on the stick's own screen, after its pencil
app.addEventListener('change', (e) => {
  if (e.target.id === 'one-name') store.rename(stickId, e.target.value);
  if (e.target.matches('[data-num]')) { store.setSlot(stickId, Number(e.target.value)); e.target.blur(); }
  if (e.target.matches('#one-dmx-mode')) { store.setDesk(stickId, { mode: e.target.value }); e.target.blur(); }
  if (e.target.matches('#one-dmx-uni')) { const v = Math.round(Number(e.target.value)); if (v >= 1 && v <= 63999) store.setDesk(stickId, { universe: v }); e.target.blur(); }
  if (e.target.matches('#one-dmx-addr')) { const st = store.byId(stickId), v = Math.round(Number(e.target.value)), max = st && st.dmx && st.dmx.mode === 'extended' ? 500 : 502; if (st && v >= 1 && v <= max) store.setDesk(stickId, { address: v }); e.target.blur(); }
  if (e.target.matches('#one-leds')) { const st = store.byId(stickId), v = Math.round(Number(e.target.value)); if (st && v >= 1 && v <= 1200) store.setHardware(stickId, v, st.direction); e.target.blur(); }
  if (e.target.matches('[data-ota-file]') && e.target.files[0]) { store.pickFile(e.target.files[0]); e.target.value = ''; }
});
app.addEventListener('keydown', (e) => {
  if (e.key === 'Enter' && e.target.matches('#one-name, #one-leds, #one-dmx-uni, #one-dmx-addr')) e.target.blur();
  if (e.key === 'Enter' && e.target.matches('#wifi-pass')) joinWifi(e.target.value);
});
app.addEventListener('focusout', (e) => { if (e.target.matches('#one-name, #one-leds, #one-dmx-uni, #one-dmx-addr, [data-num]')) setTimeout(() => { delete $('[data-one-body]').dataset.drawn; renderStick(); }, 0); });   // put a refused value back


function pop(el) {
  if (reduced()) return;
  el.classList.remove('pop'); void el.offsetWidth; el.classList.add('pop');
}

// ---------- wiring store events to the screens ----------

// the Games tab talks to the Sticks! Games program at the address the stick passes on (js/games.js)
const gamesPipe = { send: store.sendGame, up: store.connected };
// The on-stick host works on the home network and away from a router.
function renderGames() { setGamesLink('', S.mode === 'setup' ? null : gamesPipe); }

// Redraws what is on screen. The Sticks tab keeps its place when what is above it grows or shrinks.
const inPlace = (draw) => (screen === 'manage' ? keepPlace($('#s-manage'), draw) : draw());
function renderAll() { inPlace(drawAll); }
function drawAll() {
  renderGames(); renderHeader(); renderBanner(); renderGroups(); renderTarget();
  if (screen === 'setup') renderSetup();
  if (screen === 'manage') renderManageSticks();
  if (screen === 'effects') renderEffects();
  if (screen === 'stick') renderStick();
  if (screen === 'manage') renderSettings();
  if (screen === 'pad-settings') renderPadSettings($('[data-pad-settings]'), S.live.hits);
  if (screen === 'network') renderNetwork();
  if (screen === 'firmware') renderFirmware();
  if (screen === 'live') livePlayer.render(activePage.path === '/live/demo');
}

store.on((what, data) => {
  if (what === 'pads-reset') return;
  if (what === 'toast') { showToast(data); return; }
  if (what === 'game') { gamesMessage(data); return; }
  if (what === 'open') gamesOpened();
  if (S.syncTest && (what === 'group' || !store.connected() || S.net.lost || S.lineup ||
      S.live.playing || store.paused() || !store.online().length || store.missingTargets().length)) stopSyncCheck();
  notePlainEffect();
  if (tilesAudio !== null && tilesAudio !== S.audio) buildTiles();
  if (what === 'fw') fwChecking = S.fw.checking;
  if (what === 'net') sheet?.connectionChanged?.();
  if (what === 'ota' && screen === 'firmware') {
    // while the numbers run only the number and the strip change
    const o = S.ota, pct = $('[data-ota-pct]'), strip = $('[data-ota-strip]');
    if (o && pct && strip && pct.dataset.stage === o.stage && pct.dataset.current === o.current) { pct.textContent = `${Math.round(o.pct)}%`; strip.style.setProperty('--p', `${o.pct}%`); return; }
  }
  // the app open on the away Wi-Fi: this phone has joined it
  if (S.net.away && S.net.own) markJoined();
  const awayRows = $('[data-row="manage"]').dataset.away === '1';
  if (what === 'sticks' || what === 'order' || awayRows !== isAway()) {
    inPlace(() => { buildRow('manage'); buildRow('effects'); });
    if (lu.open) placeLineup();
  }
  if (lu.open && what === 'settings') placeLineup();
  if (sheet && sheet.help) helpDraw();
  if (what === 'blink') { if (lu.open) lineupHint(); refreshRow('manage'); if (screen === 'manage') inPlace(renderRoll); return; }
  // Open setup once when a new stick arrives. Settings always returns to it.
  if ((S.mode==='setup')!==wasInSetup) {
    wasInSetup=S.mode==='setup';
    if(wasInSetup){closeSheet(false);go('/effects/sticks');return;}
    if(screen==='setup'&&!setupHeld()){route();return;}
  }
  renderAll();
});

watchUpdates(store, () => { dismissedOffer = ''; });

// ---------- the loop ----------

let last = performance.now(), accBars = 0, accTiles = 1/20, accManage = 0;
function frame(now) {
  requestAnimationFrame(frame);   // first, so one failed draw does not stop the loop
  const dt = Math.min(0.05, Math.max(0, (now - last) / 1000));
  last = now;
  store.step(dt);
  if (sheet?.help) sheet.help.tick(now);
  else if (lu.open) drawStage('lineup');
  else if (screen === 'manage' && !rosterPreview.hidden) drawStage('manage');
  else if (screen === 'effects' && !preview.hidden && previousOwner !== 'Games') drawStage('effects');
  else if (screen === 'stick' && oneView) drawStage('one');

  if (screen === 'manage') {
    accBars += dt; accManage += dt;
    if (accBars > 0.1) {
      accBars = 0;
      for (const li of $$('.roll-row')) {
        const st = store.byId(li.dataset.id);
        if (!st) continue;
        const stops = [1, 4, 6].map((q) => css(st.seg[q * 3] + 0.05, st.seg[q * 3 + 1] + 0.05, st.seg[q * 3 + 2] + 0.06));
        $('.roll-bar', li).style.background = `linear-gradient(to top, ${stops.join(',')})`;
      }
    }
    if (accManage > 0.5 && S.search.active) { accManage = 0; inPlace(renderManageSticks); }
  }
  if (screen === 'effects') {
    accTiles += dt;
    if (accTiles > 1 / 20) { accTiles = 0; drawTiles(); }
  }
}

// Re-measure the canvases after the usable window changes.
followViewport(window, document, () => {
  for (const k in stages) for (const v of stages[k].views) v.resize();
  sizeTiles();
});

// ---------- start ----------

// Start the connection before laying out the first grid.
account.setup({ openSheet, esc, num2, changed: () => { if (screen === 'manage') inPlace(renderSettings); else if (screen === 'stick') renderStick(); } });
store.start();

try {if (localStorage.getItem(previewKey) === 'false') showPreview(false);} catch {}
buildTiles();
new ResizeObserver(refreshViewport).observe($('.deck'));
const stageResize = new ResizeObserver(entries => {
  for (const {target} of entries) {
    if (!target.hidden) for (const v of stages[target.dataset.stage].views) v.resize();
  }
});
stageResize.observe(preview);
stageResize.observe(rosterPreview);
initGames({ root: $('[data-games-root]'), full: $('[data-games-full]'), go, changed: () => renderShow() });
route();
app.removeAttribute('data-starting');
document.getElementById('load-error').hidden = true;
requestAnimationFrame(frame);

// The bar above the screens in the iPhone look. Loaded from here so the stick's one packed script carries it.
import('./ios.js');

// for looking at the app's state from the console
window.sticks = { store, go };
