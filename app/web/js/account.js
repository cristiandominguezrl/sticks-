// Linking sticks to the owner's Sticks! account (docs/interface.md, "Linking a stick to an account").
// The stick shows three colors, the person says which, and the stick hands out a ticket.
// sticks.party/link/ takes the tickets to the account of whoever signs in there.
import * as store from './store.js';
import { phone, letIn } from './far.js';

const PAGE = 'https://sticks.party/link/';
const COLORS = [['Red', '#ff3b30'], ['Yellow', '#ffd60a'], ['Green', '#30d158'], ['Blue', '#2f6bff'], ['Pink', '#ff4fa3'], ['White', '#ffffff']];
// The iPhone app catches the address and links in a sheet of its own, so there it goes nowhere else.
export const onward = (page = globalThis) => (page.webkit?.messageHandlers?.sticks ? 'Continue' : 'Continue on sticks.party');
const PARTS = ['top', 'middle', 'bottom'];                  // the order they are asked in
const start = (stage = 'list', id = '') => ({ stage, id, seen: [], at: 0, until: 0, error: '', again: false, busy: false });

// Taps nobody meant: the second half of a double tap. The colors open under the finger that picked
// the stick, and the next question opens under the finger that answered the last one. A stick never
// shows one color twice side by side, so the same color again so soon is not an answer.
export const stray = (tap, last) => (last.color === null ? tap.at - last.at < 450 : tap.color === last.color && tap.at - last.at < 700);
// The stick wants its colors from the bottom up, as digits.
export const asCode = (seen) => [...seen].reverse().join('');
let last = { at: 0, color: null };

const info = new Map();        // stick id -> its last GET /api/link; null: firmware without it
const asked = new Map();       // stick id -> when
let ui = null;                 // what app.js lends: openSheet, closeSheet, esc, num2, changed
let el = null, flow = start(), tickets = new Map(), timer = 0, turn = 0;

export function setup(lent) {
  ui = lent;
  // back from sticks.party: whatever was linked there shows here
  document.addEventListener('visibilitychange', () => { if (!document.hidden && tickets.size) { asked.clear(); look(); } });
}

// ---------- what the sticks say ----------

export async function look(sticks = store.everyOnline()) {
  const now = Date.now();
  const due = sticks.filter((st) => st.online && now - (asked.get(st.id) || 0) > 20000);
  if (!due.length) return;
  for (const st of due) asked.set(st.id, now);
  let news = false;
  await Promise.all(due.map(async (st) => {
    const was = JSON.stringify(info.get(st.id)), said = await store.linkInfo(st);
    if (said) info.set(st.id, { linked: said.linked === true });
    else if (!info.get(st.id)) info.set(st.id, null);
    if (info.get(st.id)?.linked) tickets.delete(st.id);
    news = news || was !== JSON.stringify(info.get(st.id));
  }));
  if (!news) return;
  ui.changed();
  if (el && flow.stage === 'list') draw();
}
const can = (st) => st.online && !!info.get(st.id);
export const known = (st) => info.get(st.id) || null;
export const word = (st) => { const i = info.get(st.id); return !i ? '' : i.linked ? 'Linked' : 'Not linked'; };
export function summary() {
  const all = store.everyStick().filter((st) => info.get(st.id)), n = all.filter((st) => info.get(st.id).linked).length;
  return !all.length ? '' : n ? `${n} of ${all.length} linked` : 'Link your sticks';
}
// A phone on the sticks' own Wi-Fi has no internet to sign in with.
const offline = () => !!(store.S.net.away || store.S.net.hosting);

// ---------- the sheet ----------

export function open(id = '') {
  flow = start();
  tickets = new Map();
  el = ui.openSheet('<div class="linking" data-link></div>', { cls: 'sheet--full', label: 'Link sticks', kind: 'link', onClose: leave });
  draw();
  look();
  if (id && !offline()) show(id);
}
function leave() {
  clearInterval(timer);
  turn++;                                                   // an answer still on its way is not for the next sheet
  if (flow.stage === 'colors') store.linkAsk(store.anyById(flow.id), { action: 'stop' });
  el = null;
}

// `again`: they were wrong, and the stick shows new ones at once.
async function show(id, again = false) {
  const st = store.anyById(id), mine = ++turn;
  if (!st) return;
  flow = start('wait', id);
  flow.again = again;
  draw();
  const r = await store.linkAsk(st, { action: 'show' });
  if (mine !== turn || !el) return;
  if (r?.ok) { flow.stage = 'colors'; flow.until = Date.now() + r.seconds * 1000; last = { at: Date.now(), color: null }; tick(); }
  else stop(r?.error || 'silent', r?.seconds);
  draw();
}
function stop(error, seconds = 0) {
  Object.assign(flow, { stage: 'stopped', error, until: seconds ? Date.now() + seconds * 1000 : 0, busy: false });
  if (seconds) tick();
}
function tick() {
  clearInterval(timer);
  timer = setInterval(() => {
    const left = secondsLeft();
    if (left <= 0) {
      clearInterval(timer);
      if (flow.stage === 'colors' && !flow.busy) { stop('late'); draw(); return; }
      if (flow.stage === 'stopped') { flow.until = 0; draw(); return; }
    }
    const out = el?.querySelector('[data-left]');
    if (out) out.textContent = time(left);
  }, 500);
}
const secondsLeft = () => Math.max(0, Math.ceil((flow.until - Date.now()) / 1000));
const time = (s) => (s < 100 ? `${s} s` : s < 5400 ? `${Math.ceil(s / 60)} min` : `${Math.ceil(s / 3600)} h`);

async function tap(color) {
  const now = { at: Date.now(), color };
  if (flow.stage !== 'colors' || flow.busy || stray(now, last)) return;
  last = now;
  flow.seen[flow.at] = color;
  flow.at = PARTS.findIndex((_, i) => flow.seen[i] === undefined);
  if (flow.at >= 0) { draw(); return; }
  flow.busy = true;
  draw();
  const st = store.anyById(flow.id), mine = turn;
  const r = await store.linkAsk(st, { action: 'answer', code: asCode(flow.seen), ...(phone ? { far: phone } : {}) });
  if (r?.ok) letIn(st.id, r.far);                           // the iPhone app keeps it until the stick is linked
  if (mine !== turn || !el) return;
  clearInterval(timer);
  if (r?.ok && r.ticket) { tickets.set(st.id, r.ticket); flow = start('ready'); }
  else if (r?.error === 'wrongColors' && !r.seconds) { show(st.id, true); return; }
  else stop(r?.error || 'silent', r?.seconds);
  draw();
}

const WHY = {
  wrongColors: 'Those are not its colors.', locked: 'Too many tries.', late: 'Time is up.', noColors: 'Time is up.',
  busy: 'It is busy with a song, a game, a desk or an update.', failed: 'That did not work.', silent: 'It is not answering.', badRequest: 'That did not work.',
};

function draw() {
  const box = el?.querySelector('[data-link]');
  if (!box) return;
  const { esc, num2 } = ui, st = store.anyById(flow.id);
  let html = '';
  if (offline()) {
    html = `<h2 class="h1">Link sticks</h2><p class="plain">This needs a Wi-Fi with internet.</p>`;
  } else if (flow.stage === 'list') {
    const rows = store.everyOnline();
    html = `<h2 class="h1">Link sticks</h2><p class="plain">Pick one you can see.</p>
      <ol class="sig">${rows.map((s) => `<li><button class="sig-row sig-row--pick" type="button" data-act="link-pick" data-id="${esc(s.id)}" ${can(s) && !tickets.has(s.id) ? '' : 'disabled'}>
        <span class="roll-num" aria-hidden="true">${num2(s.num)}</span><span class="sig-name">${esc(s.name)}</span><span class="sig-word">${tickets.has(s.id) ? 'Ready' : info.get(s.id) === null ? 'Update it first' : info.get(s.id)?.linked ? 'Linked' : ''}</span></button></li>`).join('')}</ol>
      ${tickets.size ? '<div class="stack"><button class="btn btn--ghost" type="button" data-act="link-done">Back</button></div>' : ''}`;
  } else if (flow.stage === 'ready') {
    const list = [...tickets.keys()].map((id) => store.anyById(id)).filter(Boolean), more = store.everyOnline().some((s) => can(s) && !tickets.has(s.id) && !info.get(s.id).linked);
    html = `<h2 class="h1">Ready to link</h2>
      <ol class="sig">${list.map((s) => `<li><span class="sig-row"><span class="roll-num" aria-hidden="true">${num2(s.num)}</span><span class="sig-name">${esc(s.name)}</span></span></li>`).join('')}</ol>
      <div class="stack">
        <a class="btn btn--yellow" href="${PAGE}#t=${[...tickets.values()].join(',')}" target="_blank" rel="noopener">${onward()}</a>
        ${more ? '<button class="btn btn--ghost" type="button" data-act="link-more">Add another stick</button>' : ''}
      </div>`;
  } else if (flow.stage === 'stopped') {
    const left = secondsLeft();
    html = `<h2 class="h1">${esc(st?.name || '')}</h2><p class="plain">${WHY[flow.error] || WHY.failed}</p>
      <div class="stack">${left ? `<p class="plain">New colors in <span data-left>${time(left)}</span></p>` : `<button class="btn btn--yellow" type="button" data-act="link-pick" data-id="${esc(flow.id)}">Show new colors</button>`}</div>`;
  } else {
    const waiting = flow.stage === 'wait' || flow.busy, at = flow.at;
    // The question breaks at the same place each time, so the colors never move under a finger.
    html = `<p class="link-name">${esc(st?.name || '')}</p>
      <h2 class="h1" aria-live="polite">What color is<br>at the ${PARTS[at < 0 ? 2 : at]}?</h2>
      <p class="plain link-again">${flow.again ? 'Not its colors. Here are new ones.' : ''}</p>
      <div class="link-pad${flow.stage === 'wait' ? ' is-waiting' : ''}">
        <div class="link-stick">
          ${PARTS.map((part, i) => { const c = COLORS[flow.seen[i]]; return `<button type="button" data-act="link-part" data-part="${i}" ${i === at ? 'aria-current="step"' : ''} ${waiting || !c ? 'disabled' : ''} aria-label="${part}${c ? `: ${c[0]}. Change it` : ''}"${c ? ` style="background:${c[1]}"` : ''}></button>`; }).join('')}
          <i aria-hidden="true"></i>
        </div>
        <div class="link-colors" role="group" aria-label="Colors">${COLORS.map(([name, css], k) => `<button type="button" data-act="link-color" data-color="${k}" ${waiting ? 'disabled' : ''}><i style="background:${css}"></i>${name}</button>`).join('')}</div>
      </div>
      <p class="link-foot"><span data-left>${flow.stage === 'colors' ? time(secondsLeft()) : ''}</span></p>`;
  }
  if (box.dataset.html === html) return;                    // a redraw under a finger loses the tap
  box.dataset.html = html;
  box.innerHTML = html;
}

// The taps in the sheet, from app.js. True when it was one of these.
export function act(name, target) {
  if (name === 'link-open') open(target.dataset.id || '');
  else if (name === 'link-pick') show(target.dataset.id);
  else if (name === 'link-color') tap(Number(target.dataset.color));
  else if (name === 'link-part') { flow.at = Number(target.dataset.part); draw(); }
  else if (name === 'link-more') { flow = start(); draw(); }
  else if (name === 'link-done') { flow = start('ready'); draw(); }
  else return false;
  return true;
}
