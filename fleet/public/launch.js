// The launch page: visits to sticks.party, the short links, taps on the App Store button and new
// accounts and app downloads, day by day (go.js on the server). Days are Pacific, wherever this is read.
import { el, plot, rank } from './charts.js';
import { clock, count, dayMonth, month, weekday } from './words.js';
import { RANGES as ALL, say } from './data.js';

const $ = (selector) => document.querySelector(selector);
const RANGES = ALL.filter((r) => r.days);
let range = RANGES[0], data = null;
try { range = RANGES.find((r) => r.key === localStorage.getItem('launch.range')) || range; } catch { /* private browsing */ }

const DAY = 86400e3, noon = (day) => Date.parse(`${day}T12:00:00Z`);
const country = (code) => { try { return new Intl.DisplayNames(undefined, { type: 'region' }).of(code) || code; } catch { return code || 'Unknown'; } };
const empty = (text) => el('p', { class: 'empty', text });
const NEEDS = { off: 'Needs a key', failed: 'No answer just now' };

function card(title, note, body, wide = 4) {
  return el('article', { class: `card c${wide}` }, el('header', {}, el('div', {}, el('h2', { text: title }), note && el('p', { text: note }))), body);
}
const tile = (label, value, note) => el('div', { class: 'tile' }, el('span', { class: 'tile-label', text: label }), el('b', { class: 'tile-value', text: value }),
  el('div', { class: 'tile-foot' }, el('span', { class: 'delta flat', text: note || '' })));

function draw() {
  const { places, counted, visits, accounts, downloads } = data, sum = (rows, k = 'n') => rows.reduce((t, r) => t + r[k], 0);
  const days = [];
  for (let t = noon(data.first); t <= noon(data.today); t += DAY) days.push(new Date(t).toISOString().slice(0, 10));
  const step = days.length > 100 ? 7 : 1, bars = [];
  for (let i = 0; i < days.length; i += step) {
    const list = days.slice(i, i + step), d = new Date(`${list[0]}T12:00:00`), today = list.includes(data.today);
    bars.push({ list, partial: today, title: `${step > 1 ? 'Week from ' : `${weekday.format(d)} `}${dayMonth.format(d)}${today ? ' · so far' : ''}`,
      tick: days.length <= 7 ? weekday.format(d) : days.length <= 31 ? (d.getDay() === 1 ? dayMonth.format(d) : '') : d.getDate() <= step ? month.format(d) : '' });
  }
  const spread = (rows, k = 'n') => { const by = new Map(); for (const r of rows) by.set(r.day, (by.get(r.day) || 0) + r[k]); return bars.map((b) => b.list.reduce((t, day) => t + (by.get(day) || 0), 0)); };
  const kind = (k) => counted.filter((r) => r.kind === k), taps = kind('tap'), direct = kind('store'), home = kind('home');
  const made = accounts.state === 'on' ? accounts.days : [], fresh = made.filter((r) => r.day >= data.first);
  const on = visits.state === 'on', since = on && visits.since > data.from ? `since ${dayMonth.format(new Date(visits.since * 1000))}` : `last ${range.words}`;

  const apple = downloads.state === 'on', got = apple ? downloads.days : [];
  const through = apple && downloads.through ? `through ${dayMonth.format(new Date(`${downloads.through}T12:00:00`))}` : "Apple's first report is on its way";
  const kpis = el('section', { class: 'kpis five', 'aria-label': 'Key numbers' },
    tile('Visits', on ? count(sum(visits.days, 'visits')) : '–', on ? `${count(sum(visits.days, 'views'))} pages seen, ${since}` : NEEDS[visits.state]),
    tile('Came by a short link', count(sum(home) + sum(direct)), direct.length ? `${count(sum(direct))} straight to the App Store` : `last ${range.words}`),
    tile('App Store button taps', count(sum(taps)), `last ${range.words}`),
    tile('App downloads', apple && downloads.through ? count(sum(got)) : '–', apple ? through : NEEDS[downloads.state]),
    tile('New accounts', accounts.state === 'on' ? count(sum(fresh)) : '–', accounts.state === 'on' ? `${count(sum(made))} in all` : NEEDS[accounts.state]));

  const chart = el('div', { class: 'chart' });
  const label = new Map(places.map((p) => [p.place, p.label]));
  const of = (rows, place) => sum(rows.filter((r) => r.place === place));
  const copy = (text) => el('button', { class: 'ghost', text: 'Copy', 'aria-label': `Copy ${text}`, onclick: async () => { try { await navigator.clipboard.writeText(`https://${text}`); say('Copied.'); } catch { say("That didn't copy."); } } });
  const name = el('input', { type: 'text', maxlength: 40, placeholder: 'Reddit, a flyer, a friend', 'aria-label': 'Name of the place', autocomplete: 'off' });
  const addIt = async () => {
    if (!name.value.trim()) return name.focus();
    try {
      const r = await fetch('/api/launch', { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify({ label: name.value }) });
      const a = await r.json().catch(() => ({}));
      if (a.ok) { say('Link added.'); await load(); } else say(a.error === 'taken' ? 'That one is already there.' : 'Use 2 to 24 letters or numbers.');
    } catch { say('No connection.'); }
  };
  name.addEventListener('keydown', (e) => { if (e.key === 'Enter') addIt(); });
  const links = card('Short links', `last ${range.words}`, [
    el('div', { class: 'tview golinks', tabindex: 0 }, el('table', {},
      el('thead', {}, el('tr', {}, ['Place', 'Link', '', 'To the site', 'To the App Store', 'Button taps'].map((h, i) => el('th', { class: i > 2 ? 'num' : '', text: h })))),
      el('tbody', {}, places.map((p) => el('tr', {}, el('td', { class: 'strong', text: p.label }), el('td', { text: `sticks.party/go/${p.place}` }), el('td', {}, copy(`sticks.party/go/${p.place}`)),
        el('td', { class: 'num', text: count(of(home, p.place)) }), el('td', { class: 'num', text: count(of(direct, p.place)) }), el('td', { class: 'num', text: count(of(taps, p.place)) }))),
      el('tr', {}, el('td', { class: 'strong', text: 'No short link' }), el('td', { text: 'sticks.party' }), el('td', {}), el('td', { class: 'num', text: '' }), el('td', { class: 'num', text: '' }), el('td', { class: 'num', text: count(of(taps, 'site')) }))))),
    el('p', { class: 'dim', text: 'Add /app to a link to go straight to the App Store.' }),
    el('div', { class: 'addplace' }, name, el('button', { class: 'btn', text: 'Add a place', onclick: addIt }))], 8);

  const ranked = (rows, say2) => (on ? rows.length ? rank(rows.slice(0, 8).map((r) => ({ name: say2(r.name), value: r.n })), { format: count }) : empty('Nothing yet.') : empty(NEEDS[visits.state]));
  $('#board').replaceChildren(kpis, el('div', { class: 'grid' }, ...[
    card('Day by day', step > 1 ? 'each week' : 'days in Pacific time', chart, 12),
    links,
    card('Where visits come from', since, ranked(on ? visits.sources : [], (n) => n || 'Direct or not said')),
    card('Pages', since, ranked(on ? visits.pages : [], (n) => (n === '/' ? 'Home' : n))),
    card('Countries', since, ranked(on ? visits.countries : [], country)),
    !apple && card('App downloads', NEEDS[downloads.state], [el('p', { text: 'Apple has them, one to two days late.' }), el('p', {}, el('a', { class: 'btn', href: 'https://appstoreconnect.apple.com/analytics/app/d30/6851363504/metrics', target: '_blank', rel: 'noopener', text: 'Open App Store Connect' }))]),
    card('Your own visits', '', [el('p', { text: 'Open this once in each browser you use, and it is no longer counted.' }), el('p', {}, el('a', { class: 'btn', href: 'https://sticks.party/?count=off', target: '_blank', rel: 'noopener', text: "Don't count this browser" }))])].filter(Boolean)));

  const whole = (word) => (v, tick) => (tick ? count(v) : `${count(v)} ${v === 1 ? word : `${word}s`}`);
  const panel = (title, color, values, word) => ({ title, kind: 'bars', height: 110, whole: true, format: whole(word), series: [{ name: title, color, values }] });
  plot(chart, { label: `Visits, App Store taps, app downloads and new accounts over the last ${range.words}`, buckets: bars, panels: [
    ...(on ? [panel('Visits', 'var(--lit)', spread(visits.days, 'visits'), 'visit')] : []),
    panel('Came by a short link', 'var(--count)', spread([...home, ...direct]), 'arrival'),
    panel('App Store button taps', 'var(--game)', spread(taps), 'tap'),
    ...(apple && downloads.through ? [panel('App downloads', 'var(--desk)', spread(got), 'download')] : []),
    ...(accounts.state === 'on' ? [panel('New accounts', 'var(--song)', spread(fresh), 'account')] : []),
  ] });
  for (const b of document.querySelectorAll('#ranges button')) b.setAttribute('aria-pressed', String(b.dataset.key === range.key));
}

async function load() {
  document.body.classList.add('loading');
  try {
    const d = new Date(), from = Math.floor(new Date(d.getFullYear(), d.getMonth(), d.getDate() - (range.days - 1)).getTime() / 1000);
    const r = await fetch(`/api/launch?from=${from}`, { cache: 'no-store' });
    if (r.status === 403 || r.redirected) { $('#status').textContent = 'Signed out'; say('Signed out. Reload the page to sign in.'); return; }
    if (!r.ok) throw new Error(String(r.status));
    data = await r.json();
    $('#status').textContent = `Updated ${clock.format(new Date())}`;
    draw();
  } catch (e) {
    $('#status').textContent = 'No connection';
    if (!/^\d+$|Failed to fetch/.test(e.message)) console.error(e);
  } finally { document.body.classList.remove('loading'); }
}

$('#ranges').replaceChildren(...RANGES.map((r) => el('button', { 'data-key': r.key, text: r.short, title: `The last ${r.words}`, onclick: () => { range = r; try { localStorage.setItem('launch.range', r.key); } catch { /* private browsing */ } load(); } })));
document.addEventListener('visibilitychange', () => { if (!document.hidden && !document.activeElement?.value) load(); });
let resized = 0;
addEventListener('resize', () => { clearTimeout(resized); resized = setTimeout(() => { if (data && !document.activeElement?.value) draw(); }, 250); });
load();
