// What the fleet page knows: the time being looked at, the sticks, and the fleet's history, read
// from the server (worker.js) or, with ?demo in the address, from a made-up fleet (demo.js).
import { el } from './charts.js';
import { byVersion, clock } from './words.js';

export const KINDS = [['fx', 'Effects', 'var(--fx)'], ['song', 'Songs', 'var(--song)'], ['game', 'Games', 'var(--game)'], ['desk', 'Lighting desk', 'var(--desk)']];
export const RANGES = [
  { key: '24h', short: '24H', words: '24 hours', hours: 24 },
  { key: '7d', short: '7D', words: '7 days', days: 7 },
  { key: '30d', short: '30D', words: '30 days', days: 30 },
  { key: '90d', short: '90D', words: '90 days', days: 90 },
  { key: '1y', short: '1Y', words: '12 months', days: 365 },
];
const saved = (() => { try { return localStorage.getItem('fleet.range'); } catch { return null; } })();

export const state = {
  demo: new URLSearchParams(location.search).has('demo'),
  range: RANGES.some((r) => r.key === saved) ? saved : '7d',
  fleet: null,          // the server's answer, as it came
  sticks: [],           // every stick as an object, with what it did in the time looked at (.r) and before it (.p)
  hours: [],            // the fleet hour by hour
  prev: null,           // the sums of the stretch just before, to compare with
  versions: [],         // each firmware version over the time looked at
  alerts: { on: false, list: [] },   // notes sent to the phone, newest first
  from: 0, now: 0, latest: null,
};
const listeners = [];
export const onLoad = (f) => listeners.push(f);

export function setRange(key) {
  state.range = key;
  try { localStorage.setItem('fleet.range', key); } catch { /* private browsing */ }
  return load();
}
// The time looked at ends now and starts on a whole hour (24 hours) or at a midnight here (the rest),
// so the charts' bars are whole.
export function period() {
  const r = RANGES.find((x) => x.key === state.range), now = Math.floor(Date.now() / 1000), d = new Date();
  const from = r.hours ? Math.floor(now / 3600) * 3600 - (r.hours - 1) * 3600 : Math.floor(new Date(d.getFullYear(), d.getMonth(), d.getDate() - (r.days - 1)).getTime() / 1000);
  return { ...r, from, now };
}

export function say(text) {
  const box = document.querySelector('#say');
  box.textContent = text;
  box.hidden = false;
  clearTimeout(say.timer);
  say.timer = setTimeout(() => { box.hidden = true; }, 3600);
}

// ---------- the server ----------
let demoApi = null;
export async function get(path) {
  if (state.demo) return demoApi(path);
  const r = await fetch(path, { cache: 'no-store' });
  if (r.status === 403 || r.redirected) throw new Error('signed out');
  if (!r.ok) throw new Error(String(r.status));
  return r.json();
}

const since = (latest, earlier) => (latest === null || earlier === null || earlier === undefined ? 0 : Math.max(0, latest - earlier));
function shape(s, f) {
  s.confirmed = !!s.confirmed; s.linked = !!s.linked_at; s.ours = s.confirmed || s.linked; s.has_key = !!s.has_key; s.release = s.release === null ? null : !!s.release;
  const bad = (s.starts_crash || 0) + (s.starts_brownout || 0) + (s.starts_other || 0);
  s.bad = bad;
  s.r = { lit: since(s.lit_s, s.then_lit_s), on: since(s.on_s, s.then_on_s), bad: since(bad, s.then_unplanned) };
  for (const [k] of KINDS) s.r[k] = since(s[`${k}_s`], s[`then_${k}_s`]);
  s.p = { lit: since(s.then_lit_s, s.before_lit_s), on: since(s.then_on_s, s.before_on_s), bad: since(s.then_unplanned, s.before_unplanned) };
  s.active = !!s.last_seen && s.last_seen >= f.from;
  s.activeBefore = s.then_at !== null && s.then_at < f.from && s.then_at >= f.before;
  return s;
}

let loading = null;
export function load() {
  const run = async () => {
    const p = period(), status = document.querySelector('#status');
    document.body.classList.add('loading');
    try {
      if (state.demo) demoApi = (await import('./demo.js')).makeDemo(p.now);
      // a day's worth is looked at with the week around it, for the chart of hours against weekdays
      const seriesFrom = p.hours ? p.from - 6 * 86400 : p.from;
      const [fleet, series] = await Promise.all([get(`/api/fleet?from=${p.from}`), get(`/api/series?from=${seriesFrom}`)]);
      const cols = fleet.sticks.cols;
      state.fleet = fleet; state.now = fleet.now; state.from = fleet.from;
      state.sticks = fleet.sticks.rows.map((row) => { const s = {}; for (let i = 0; i < cols.length; i++) s[cols[i]] = row[i]; return shape(s, fleet); });
      state.versions = fleet.versions ? fleet.versions.rows.map((row) => Object.fromEntries(fleet.versions.cols.map((c, i) => [c, row[i]]))) : [];
      state.alerts = fleet.alerts || { on: false, list: [] };
      const all = series.rows.map((row) => Object.fromEntries(series.cols.map((c, i) => [c, row[i]])));
      state.hours = all;
      if (p.hours) {
        // the server compared with the week before; the day before is in what it sent
        const sums = Object.fromEntries(series.cols.slice(1).map((c) => [c, 0]));
        for (const h of all) if (h.at < p.from && h.at >= p.from - (p.now - p.from)) for (const c of Object.keys(sums)) sums[c] = c === 'sticks' ? Math.max(sums[c], h[c]) : sums[c] + h[c];
        state.prev = sums;
      } else state.prev = series.prev;
      const released = state.sticks.filter((s) => s.fw && s.release !== false).map((s) => s.fw).sort(byVersion);
      state.latest = released.at(-1) || null;
      status.textContent = `Updated ${clock.format(new Date())}`;
      for (const f of listeners) f();
    } catch (e) {
      status.textContent = e.message === 'signed out' ? 'Signed out' : 'No connection';
      if (e.message === 'signed out') say('Signed out. Reload the page to sign in.');
      else if (e.message !== 'Failed to fetch' && !/^\d+$/.test(e.message)) console.error(e);
    }
    document.body.classList.remove('loading');
  };
  // one at a time: a second ask waits for the first, then asks afresh
  loading = (loading || Promise.resolve()).then(run);
  return loading;
}

export async function act(id, body, done) {
  if (state.demo) { say('Made-up sticks: nothing to save.'); return false; }
  try {
    const r = await fetch(`/api/stick/${id}`, { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) });
    const answer = await r.json().catch(() => ({}));
    if (!r.ok || !answer.ok) { say("That didn't save. Try again."); return false; }
    if (done) say(done);
    await load();
    return true;
  } catch {
    say('No connection.');
    return false;
  }
}

// a note to the phone, to see that it arrives
export async function testAlert() {
  try {
    const r = await fetch('/api/alerts/test', { method: 'POST' });
    say(r.ok ? 'Sent. It should be on your phone now.' : "That didn't go out. Try again.");
  } catch {
    say('No connection.');
  }
  await load();
}

// ---------- a stick, in words ----------
export const isOn = (s) => !!s.last_seen && state.now - s.last_seen <= state.fleet.every * 1.25 + 300;
export const tag = (s) => s.id.slice(-4).toUpperCase();
export const nameOf = (s) => s.name || `Stick ${tag(s)}`;
export const numberOf = (s) => s.number || (s.linked && (s.slot || s.linked_slot) ? String(s.slot || s.linked_slot).padStart(2, '0') : '');
export const short = (s) => { const n = numberOf(s); return !n ? '·' : /^[A-Za-z]?\d+$/.test(n) ? n : n[0].toUpperCase(); };
export const townOf = (s) => (s.city ? `${s.city}${s.country ? `, ${s.country}` : ''}` : '');
// the account it is linked to; failing that, who the inventory says has it
export const ownerOf = (s) => s.owner || s.keeper || 'No owner yet';
export const badge = (s) => el('span', { class: `badge num${isOn(s) ? ' on' : ''}`, text: short(s) });
