// Align: tell each stick where its lights are, by eye. Two level lines light up at the same
// heights above the floor on every stick of the group (firmware/src/level.h); the person moves one
// stick's lines until they meet the others', and that corrects the two sizes the stick keeps: how
// high its first light is above the floor and how long the lit part is, in millimetres
// (docs/interface.md, "Where a stick's lights are" and "Level lines").
import * as store from './store.js';
import { S } from './store.js';
import { far } from './far.js';
import { STEP_MM, bodyOf, lineHeights, nudged, typed } from './align-math.js';

/** Whether Align can be offered: at home, and at least one stick here that keeps its sizes. */
export const canAlign = () => !far && S.sticks.some((st) => st.lights);

// ---------- the screen ----------

const num2 = (n) => String(n || '').padStart(2, '0');
const ARROW = { up: '<svg viewBox="0 0 18 10" aria-hidden="true"><path d="M2 8l7-6 7 6"/></svg>', down: '<svg viewBox="0 0 18 10" aria-hidden="true"><path d="M2 2l7 6 7-6"/></svg>' };
let al = null;   // the open screen

// The sizes shown for a stick: what was just set here, for a moment, so that the stick's own older
// answers on their way back do not pull a held line to and fro; else what the stick reports.
function body(st) {
  const mine = al && al.local.get(st.id);
  return mine && performance.now() - mine.at < 1500 ? mine.body : bodyOf(st);
}
const ready = (st) => st.online && !!st.lights && !store.onDesk(st);
const picked = () => S.sticks.find((st) => st.id === al.pick && ready(st)) || null;

export function openAlign({ openSheet, esc }) {
  if (far) return;
  if (store.paused()) { store.toast('Finish playback or leave the game before aligning.'); return; }
  const el = openSheet(`
    <div class="al-head">
      <h2 class="h1">Align</h2>
      <button class="btn btn--yellow btn--small" type="button" data-act="sheet-close">Done</button>
    </div>
    <p class="al-sub">Two lines light up on every stick. Move a stick's lines until they meet the others.</p>
    <div class="al-stage"><div class="al-plot" data-al-plot></div></div>
    <button class="al-switch" type="button" role="switch" aria-checked="true" data-al-lines>
      <span>Level lines</span><span class="al-track" aria-hidden="true"></span>
    </button>
    <div class="al-card" data-al-card>
      <div class="al-who">
        <button type="button" data-al-go="-1" aria-label="Stick to the left"><svg viewBox="0 0 10 18" aria-hidden="true"><path d="M8 2 2 9l6 7"/></svg></button>
        <div><b data-al-name></b><small data-al-note></small></div>
        <button type="button" data-al-go="1" aria-label="Stick to the right"><svg viewBox="0 0 10 18" aria-hidden="true"><path d="M2 2l6 7-6 7"/></svg></button>
      </div>
      <div class="al-row"><span>Top line</span>
        <button class="al-nb" type="button" data-al-line="1" data-al-d="-1" aria-label="Top line down">${ARROW.down}</button>
        <button class="al-nb" type="button" data-al-line="1" data-al-d="1" aria-label="Top line up">${ARROW.up}</button>
      </div>
      <div class="al-row"><span>Bottom line</span>
        <button class="al-nb" type="button" data-al-line="0" data-al-d="-1" aria-label="Bottom line down">${ARROW.down}</button>
        <button class="al-nb" type="button" data-al-line="0" data-al-d="1" aria-label="Bottom line up">${ARROW.up}</button>
      </div>
      <button class="al-mm" type="button" data-al-type>
        <span>Lights from <b data-al-first></b> to <b data-al-last></b> mm off the floor</span>
        <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M11.2 2.3l2.5 2.5L5.4 13.1l-3.2.7.7-3.2z"/></svg>
      </button>
    </div>
    <p class="al-none" data-al-none hidden></p>
    <div class="al-veil" data-al-veil hidden>
      <form class="al-sheet" novalidate>
        <h3 data-al-tname></h3>
        <label for="al-f1">First light, from the floor</label>
        <div class="al-field"><input id="al-f1" inputmode="numeric" autocomplete="off" enterkeyhint="next"><em>mm</em></div>
        <label for="al-f2">Last light, from the floor</label>
        <div class="al-field"><input id="al-f2" inputmode="numeric" autocomplete="off" enterkeyhint="done"><em>mm</em></div>
        <p class="al-err" role="alert"></p>
        <div class="al-two"><button class="btn btn--ghost" type="button" data-al-cancel>Cancel</button><button class="btn btn--yellow" type="submit">Save</button></div>
        <button class="al-usual" type="button" data-al-usual>Back to what this build usually is</button>
      </form>
    </div>`, { cls: 'sheet--full sheet--align', label: 'Align the sticks', onClose: close });
  const $ = (q) => el.querySelector(q);
  al = { el, $, esc, pick: '', on: true, lines: [0, 0], cols: new Map(), local: new Map(), rep: 0, sendAt: 0, sendLater: 0, off: null };
  al.pick = (S.sticks.find(ready) || {}).id || '';
  setLines();
  al.off = store.on((what) => { if (al && ['sticks', 'order', 'settings', 'groups'].includes(what)) draw(); });
  al.observer = new ResizeObserver(() => al && draw());
  al.observer.observe($('[data-al-plot]'));

  $('[data-al-lines]').onclick = () => { al.on = !al.on; if (al.on) setLines(); lease(); draw(); };
  for (const b of el.querySelectorAll('[data-al-go]')) b.onclick = () => step(Number(b.dataset.alGo));
  for (const b of el.querySelectorAll('.al-nb')) holdable(b);
  $('[data-al-type]').onclick = openTyping;
  $('[data-al-cancel]').onclick = closeTyping;
  $('[data-al-veil]').onclick = (e) => { if (e.target === $('[data-al-veil]')) closeTyping(); };
  $('[data-al-usual]').onclick = () => { const st = picked(); if (st) { flush(); al.local.delete(st.id); store.setLights(st.id, null); } closeTyping(); draw(); };
  $('.al-sheet').onsubmit = (e) => {
    e.preventDefault();
    const st = picked(), b = typed($('#al-f1').value, $('#al-f2').value);
    if (b.error) { $('.al-err').textContent = b.error; return; }
    if (st) { flush(); al.local.delete(st.id); store.setLights(st.id, b); }
    closeTyping(); draw();
  };
  lease();
  draw();
}

function close() {
  if (!al) return;
  const a = al;
  flush();
  stopHold();
  a.observer.disconnect();
  a.off();
  al = null;
  store.levelLines(false);
}

// The line heights are worked out when the lines come on and kept while they are, so that moving
// one stick's line moves no line on another stick (but see nudged() for a line at a stick's end).
function setLines() { al.lines = lineHeights(S.sticks.filter(ready).map(body)); }
function lease() { store.levelLines(al.on && !!picked(), al.lines, al.pick); }

function step(d) {
  const list = S.sticks.filter(ready);
  if (!list.length) return;
  flush();
  const i = Math.max(0, list.findIndex((st) => st.id === al.pick));
  al.pick = list[(i + d + list.length) % list.length].id;
  lease(); draw();
}

// A change is shown at once and sent at most five times a second while a button is held; the
// stick saves it two seconds after the last one.
function change(st, to) {
  al.local.set(st.id, { body: to, at: performance.now() });
  const now = performance.now();
  clearTimeout(al.sendLater);
  const send = () => { if (!al) return; al.sendAt = performance.now(); al.unsent = null; store.setLights(st.id, to, true); };
  al.unsent = send;
  if (now - al.sendAt >= 200) send(); else al.sendLater = setTimeout(send, 200 - (now - al.sendAt));
  draw();
}
function flush() { if (al && al.unsent) { clearTimeout(al.sendLater); al.unsent(); } }

function nudge(which, d) {
  const st = picked();
  if (!st || !al.on) return;
  const n = nudged(body(st), al.lines, which, d * STEP_MM);
  if (!n) return;
  if (n.lines !== al.lines) { al.lines = n.lines; lease(); }   // at the end of this stick's lights: the line moves on the others instead
  change(st, n.body);
}
function stopHold() { if (!al) return; clearTimeout(al.rep); al.rep = 0; for (const b of al.el.querySelectorAll('.al-nb.is-down')) b.classList.remove('is-down'); }
function holdable(b) {
  const go = () => nudge(Number(b.dataset.alLine), Number(b.dataset.alD));
  b.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    e.preventDefault(); stopHold(); b.classList.add('is-down'); go();
    let n = 0;
    const tick = () => { go(); if (++n > 12) go(); al.rep = setTimeout(tick, 90); };
    al.rep = setTimeout(tick, 380);
  });
  for (const ev of ['pointerup', 'pointerleave', 'pointercancel']) b.addEventListener(ev, () => { stopHold(); flush(); });
  b.addEventListener('keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); go(); flush(); } });
  b.addEventListener('contextmenu', (e) => e.preventDefault());
}

function openTyping() {
  const st = picked();
  if (!st) return;
  const b = body(st), $ = al.$;
  $('[data-al-tname]').textContent = st.name;
  $('.al-err').textContent = '';
  $('#al-f1').value = Math.round(b.first); $('#al-f2').value = Math.round(b.first + b.length);
  $('[data-al-usual]').hidden = !b.set;
  $('[data-al-veil]').hidden = false;
  $('#al-f1').focus({ preventScroll: true });
}
function closeTyping() { if (al) al.$('[data-al-veil]').hidden = true; }

function draw() {
  const $ = al.$, plot = $('[data-al-plot]');
  if (store.paused()) { store.levelLines(false); al.on = false; }
  if (!picked()) { al.pick = (S.sticks.find(ready) || {}).id || ''; lease(); }
  const st = picked(), any = !!st;
  $('[data-al-card]').hidden = !any;
  $('[data-al-lines]').hidden = !any;
  const none = $('[data-al-none]');
  none.hidden = any;
  if (!any) none.textContent = S.sticks.some((s) => s.online && !s.lights) ? 'Update the sticks to align them.' : 'No stick is on.';
  $('[data-al-lines]').setAttribute('aria-checked', String(al.on));
  $('[data-al-card]').classList.toggle('is-off', !al.on);
  al.el.querySelector('.al-stage').classList.toggle('is-off', !al.on || !any);

  // the picture: every stick's lights to scale on the floor line, left to right as they stand
  const bodies = S.sticks.map(body);
  const top = Math.max(1500, al.lines[1] + 150, ...bodies.map((b) => b.first + b.length)) * 1.04;
  const low = Math.min(0, ...bodies.map((b) => b.first));
  const h = plot.clientHeight || 120, k = h / (top - low), n = S.sticks.length;
  const ids = S.sticks.map((s) => s.id).join();
  if (al.drawn !== ids) {
    al.drawn = ids;
    plot.textContent = '';
    al.cols.clear();
    for (const s of S.sticks) {
      const c = document.createElement('button');
      c.type = 'button'; c.className = 'al-col';
      c.innerHTML = '<span class="al-bar"></span><span class="al-n"></span>';
      c.onclick = () => { if (ready(s)) { flush(); al.pick = s.id; lease(); draw(); } };
      plot.appendChild(c);
      al.cols.set(s.id, c);
    }
    for (const cls of ['is-floor', 'is-lo', 'is-hi']) { const g = document.createElement('div'); g.className = `al-gl ${cls}`; g.innerHTML = '<span></span>'; plot.appendChild(g); }
  }
  plot.classList.toggle('is-dense', n > 16);
  S.sticks.forEach((s, i) => {
    const c = al.cols.get(s.id), b = bodies[i], ok = ready(s);
    c.style.left = `${(i / n) * 100}%`; c.style.width = `${100 / n}%`;
    c.style.setProperty('--h', (i * 47 + 40) % 360);
    c.classList.toggle('is-pick', s.id === al.pick);
    c.classList.toggle('is-out', !ok);
    c.disabled = !ok;
    c.setAttribute('aria-label', ok ? s.name : `${s.name}, ${s.online ? 'cannot be aligned' : 'off'}`);
    c.setAttribute('aria-pressed', String(s.id === al.pick));
    const bar = c.firstChild;
    bar.style.bottom = `${(b.first - low) * k}px`; bar.style.height = `${Math.max(4, b.length * k)}px`;
    c.lastChild.textContent = num2(s.num);
  });
  const put = (cls, mm, text) => { const g = plot.querySelector(`.al-gl.${cls}`); g.style.bottom = `${(mm - low) * k}px`; g.firstChild.textContent = text; };
  put('is-floor', 0, 'floor'); put('is-lo', al.lines[0], al.lines[0]); put('is-hi', al.lines[1], al.lines[1]);

  if (st) {
    const b = body(st);
    $('[data-al-name]').textContent = st.name;
    $('[data-al-note]').textContent = al.on ? 'its lines are yellow' : '';
    $('[data-al-first]').textContent = Math.round(b.first);
    $('[data-al-last]').textContent = Math.round(b.first + b.length);
  }
}
