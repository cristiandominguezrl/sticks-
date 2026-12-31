// The Sticks! fleet page: a dashboard of every stick that checks in. One row of filters scopes all of
// it; every name and number a stick or a person wrote goes in as text, never as markup.
import { el, plot, spark, rank, heat, table, hideTip } from './charts.js';
import { ago, asHours, big, buckets, byVersion, change, count, delta, hourOnly, hours, share, signal, weekday, when } from './words.js';
import { KINDS, RANGES, act, isOn, load, nameOf, numberOf, onLoad, ownerOf, period, setRange, state, tag, testAlert, townOf, badge } from './data.js';
import { lifeShort, openStick, redrawStick, usedWords, wear } from './stick.js';
import { FAR_YEARS, RATED_H } from './wear.js';

const $ = (selector, root = document) => root.querySelector(selector);
const LOW_MEMORY = 46000, WEAK = -75, WEEK = 7 * 86400;
const view = { q: '', filter: 'all', sort: 'lit', down: true, page: 0, per: 50, numbers: false };

// what can be wrong with a stick: [key, how bad, words, test]
const ISSUES = [
  ['conflict', 'critical', "Key doesn't match", (s) => !!s.conflict_at],
  ['unplanned', 'serious', 'Restarted without being asked', (s) => s.r.bad > 0],
  ['back', 'serious', 'Went back after an update', (s) => !!s.rolled_back],
  ['memory', 'warning', 'Low on memory', (s) => s.heap_min !== null && s.heap_min < LOW_MEMORY],
  ['signal', 'warning', 'Weak Wi-Fi', (s) => !!s.last_seen && s.rssi !== null && s.rssi < WEAK],
  ['silent', 'warning', 'Silent for a week or more', (s) => !!s.last_seen && state.now - s.last_seen > WEEK],
  ['old', 'note', 'Behind on firmware', (s) => !!s.fw && !!state.latest && s.release !== false && byVersion(s.fw, state.latest) < 0],
  ['test', 'note', 'On a test build', (s) => s.release === false],
  ['never', 'note', 'Never checked in', (s) => !s.last_seen && (!s.linked || !!s.shares)],
  ['quiet', 'note', 'Linked, not sharing', (s) => s.linked && !s.shares],
];
const SIGNS = { critical: '●', serious: '▲', warning: '◆', note: '○', good: '✓' };

// How a firmware version is doing, from the powered hours its sticks reported: [how bad, word].
// Crash-free: the share of those hours that passed without a restart nobody asked for.
const EARLY = 24 * 3600, HEALTHY = 0.995, WATCH = 0.98;
function verdict(v, sticks) {
  // sticks that tried it and went back to the one before: a few of many is a warning, more is the verdict
  const back = v.went_back ? `${count(v.went_back)} went back` : '';
  if (v.went_back && (!v.on_s || v.went_back >= 0.05 * (sticks + v.went_back))) return ['critical', `Did not stay up · ${back}`];
  if (v.on_s < EARLY) return back ? ['warning', `Watch · ${back}`] : ['note', 'Too early to say'];
  const free = v.steady_s / v.on_s;
  if (free < WATCH) return ['serious', back ? `Unsteady · ${back}` : 'Unsteady'];
  return free < HEALTHY || back ? ['warning', back ? `Watch · ${back}` : 'Watch'] : ['good', 'Healthy'];
}
const mark = (level, word) => el('span', { class: 'verdict' }, el('i', { class: `sign ${level}`, text: SIGNS[level], 'aria-hidden': 'true' }), word);

// ---------- filters ----------
const FILTERS = {
  all: ['All', () => true],
  on: ['On now', isOn],
  look: ['Needs a look', (s) => ISSUES.slice(0, 6).some(([, , , test]) => test(s))],
  linked: ['Linked', (s) => s.linked],
  loose: ['Not linked', (s) => !s.linked],
  new: ['Not confirmed', (s) => !s.ours],
};
function filterOf(key) {
  if (FILTERS[key]) return FILTERS[key];
  const issue = ISSUES.find(([k]) => k === key);
  if (issue) return [issue[2], issue[3]];
  const [kind, ...rest] = key.split(':'), value = rest.join(':');
  if (kind === 'fw') return [`Firmware ${value}`, (s) => s.fw === value];
  if (kind === 'town') return [value, (s) => townOf(s) === value];
  if (kind === 'owner') return [value, (s) => ownerOf(s) === value];
  if (kind === 'place') return [placeName(value), (s) => s.place === value];
  if (kind === 'life' && LIVES[value]) return [`May last ${LIVES[value][0].toLowerCase()}`, (s) => s.ours && lifeIn(s, LIVES[value])];
  return FILTERS.all;
}
function show(key) {
  view.filter = key; view.page = 0;
  drawTable();
  $('#sticks').scrollIntoView({ behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth', block: 'start' });
}
// how long a stick may last, in classes: [words, from, under] in years
const LIVES = [['Under 5 years', 0, 5], ['5 to 10 years', 5, 10], [`10 to ${FAR_YEARS} years`, 10, FAR_YEARS], [`${FAR_YEARS}+ years`, FAR_YEARS, Infinity]];
const lifeIn = (s, [, from, under]) => { const w = wear(s); return !!w && w.years !== null && w.years >= from && (w.years < under || under === Infinity); };
const placeName = (id) => (state.fleet.places.find((p) => p.id === id) || {}).name || '';

// ---------- the pieces ----------
function card(id, title, note, body, { wide = 4, tools } = {}) {
  return el('article', { class: `card c${wide}`, id },
    el('header', {}, el('div', {}, el('h2', { text: title }), note && el('p', { text: note })), tools),
    body);
}
function tile(label, value, { note, vs, trend, color } = {}) {
  return el('div', { class: 'tile' },
    el('span', { class: 'tile-label', text: label }),
    el('b', { class: 'tile-value' }, value),
    el('div', { class: 'tile-foot' }, vs || el('span', { class: 'delta flat', text: note || '' }), trend && spark(trend, { color })),
    vs && note && el('small', { text: note }));
}
const empty = (text) => el('p', { class: 'empty', text });

// The fleet's hours, cut to the chart's bars: sums, and for sticks the busiest hour of the bar.
function cut(p, step) {
  const b = buckets(p.from, p.now, step);
  for (const x of b.list) Object.assign(x, { sticks: 0, lit: 0, on: 0, fx: 0, song: 0, game: 0, desk: 0, bad: 0, fresh: 0, checkins: 0 });
  for (const h of state.hours) {
    if (h.at < p.from - 3599) continue;
    const x = b.of(Math.max(h.at, p.from));
    if (!x) continue;
    x.sticks = Math.max(x.sticks, h.sticks); x.lit += h.lit_s; x.on += h.on_s; x.fx += h.fx_s; x.song += h.song_s; x.game += h.game_s; x.desk += h.desk_s;
    x.bad += h.crash + h.brownout + h.other; x.fresh += h.fresh; x.checkins += h.checkins;
  }
  return b.list;
}

// ---------- the whole page ----------
function draw() {
  const p = period(), all = state.sticks, mine = all.filter((s) => s.ours), main = $('#board');
  document.title = state.demo ? 'Sticks! Dashboard (made-up)' : 'Sticks! Dashboard';
  $('#demo').hidden = !state.demo;
  for (const b of document.querySelectorAll('#ranges button')) b.setAttribute('aria-pressed', String(b.dataset.key === state.range));
  drawAsks(all);

  const seen = mine.filter((s) => s.last_seen), on = mine.filter(isOn), active = mine.filter((s) => s.active), activeBefore = mine.filter((s) => s.activeBefore);
  if (!seen.length) {
    main.replaceChildren(el('p', { class: 'empty first', text: mine.length ? `${count(mine.length)} sticks. None is checking in yet.` : 'No sticks yet.' }));
    drawTable();
    return;
  }
  const against = `against the ${p.words} before`, days = (p.now - p.from) / 86400;
  // a change is only said when the fleet was already checking in through all of the time before
  const whole = seen.some((s) => s.first_seen <= state.fleet.before), vs = (c) => delta(whole ? c : null, against);
  // the chart's bars: by the hour for a day, by the day for a month, by the week for a year
  const wide = main.clientWidth || innerWidth, step = p.hours ? 'h1' : p.days === 7 ? (wide > 1000 ? 'h3' : 'h6') : p.days <= 90 ? 'd' : 'w';
  const bars = cut(p, step), few = cut(p, p.hours ? 'h1' : p.days === 7 ? 'h6' : p.days === 30 ? 'd' : 'w');
  const sum = (k) => bars.reduce((t, b) => t + b[k], 0), prev = state.prev || {};
  const lit = sum('lit'), bad = sum('bad'), fresh = sum('fresh'), prevBad = (prev.crash || 0) + (prev.brownout || 0) + (prev.other || 0);
  const perStick = active.length ? lit / active.length / days : 0, perStickBefore = activeBefore.length ? (prev.lit_s || 0) / activeBefore.length / days : 0;

  const kpis = el('section', { class: 'kpis', 'aria-label': 'Key numbers' },
    tile('On now', [count(on.length), el('small', { text: `of ${count(mine.length)}` })], { trend: few.map((b) => b.sticks), color: 'var(--count)' }),
    tile('Sticks used', count(active.length), { vs: vs(change(active.length, activeBefore.length)) }),
    tile('Hours lit', big(lit), { vs: vs(change(lit, prev.lit_s)), trend: few.map((b) => b.lit), color: 'var(--lit)' }),
    tile('Lit per stick, per day', big(perStick), { vs: vs(change(perStick, perStickBefore)) }),
    tile('Unplanned restarts', count(bad), { vs: vs(change(bad, prevBad, { goodUp: false })), trend: few.map((b) => b.bad), color: 'var(--count)' }),
    tile('New sticks', count(fresh), { vs: vs(change(fresh, prev.fresh)), trend: few.map((b) => b.fresh), color: 'var(--count)' }));

  // lit hours over time, by what was showing, under how many sticks were on
  const stepWords = { h1: 'each hour', h3: 'every 3 hours', h6: 'every 6 hours', d: 'each day', w: 'each week' }[step];
  const chart = el('div', { class: 'chart' });
  const legend = el('ul', { class: 'legend' }, KINDS.map(([k, name, color]) => el('li', {}, el('i', { style: `background:${color}` }), name, el('b', { class: 'num', text: hours(sum(k)) }))));
  const numbers = () => table(['When', 'Sticks on', ...KINDS.map(([, name]) => name), 'Lit in all'],
    bars.slice().reverse().map((b) => [b.title, count(b.sticks), ...KINDS.map(([k]) => hours(b[k])), hours(b.lit)]));
  const swap = el('button', { class: 'ghost', text: view.numbers ? 'Chart' : 'Numbers', onclick: () => { view.numbers = !view.numbers; draw(); } });
  const mainCard = card('over-time', 'Hours lit', `${stepWords}, last ${p.words}`, view.numbers ? numbers() : [legend, chart], { wide: 8, tools: swap });

  // which hours of the week the lights are on
  const slots = Array.from({ length: 7 }, () => new Array(24).fill(0)), times = Array.from({ length: 7 }, () => new Array(24).fill(0));
  const heatFrom = p.hours ? p.from - 6 * 86400 : p.from;
  for (let t = Math.floor(heatFrom / 3600) * 3600; t < p.now; t += 3600) { const d = new Date(t * 1000); times[(d.getDay() + 6) % 7][d.getHours()]++; }
  for (const h of state.hours) { if (h.at < heatFrom - 3599) continue; const d = new Date(h.at * 1000); slots[(d.getDay() + 6) % 7][d.getHours()] += h.lit_s; }
  const names = [1, 2, 3, 4, 5, 6, 7].map((n) => weekday.format(new Date(2024, 0, n)));      // 1 Jan 2024 was a Monday
  const hourName = (h) => hourOnly.format(new Date(2000, 0, 1, h));
  // laid out like a week in a calendar: days across, hours down
  const when2 = card('when', 'When they are lit', `hours lit in each hour of the week, on average · last ${p.hours ? '7 days' : p.words}`,
    heat({ rows: Array.from({ length: 24 }, (_, h) => (h % 3 ? '' : hourName(h))), cols: 7, label: 'Hours lit by weekday and hour of the day', name: 'Lit, on average',
      value: (h, d) => (times[d][h] ? slots[d][h] / times[d][h] / 3600 : null), ticks: (d) => names[d],
      title: (h, d) => `${names[d]}, ${hourName(h)} to ${hourName((h + 1) % 24)}`, format: (v) => asHours(v) }));

  // firmware: how each version is holding up, newest first
  const onIt = new Map();
  for (const s of seen) if (s.fw) onIt.set(s.fw, (onIt.get(s.fw) || 0) + 1);
  const known = new Map(state.versions.map((v) => [v.fw, v]));
  for (const fw of onIt.keys()) if (!known.has(fw)) known.set(fw, { fw, checkins: 0, on_s: 0, steady_s: 0, crash: 0, brownout: 0, other: 0, went_back: 0, heap_low: null });
  const versions = [...known.values()].filter((v) => v.on_s || v.went_back || onIt.has(v.fw)).sort((x, y) => byVersion(y.fw, x.fw));
  const versionRow = (v) => {
    const n = onIt.get(v.fw) || 0, [level, word] = verdict(v, n), low = v.heap_low !== null && v.heap_low < LOW_MEMORY;
    return el('tr', {},
      el('td', {}, el('button', { class: 'vname', text: v.fw, title: `Show the sticks on ${v.fw}`, onclick: () => show(`fw:${v.fw}`) }), v.fw === state.latest && el('em', { text: 'newest' })),
      el('td', {}, mark(level, word)),
      el('td', { class: 'num strong', text: v.on_s ? share(v.steady_s / v.on_s) : '–' }),
      el('td', { class: 'num', text: v.on_s ? hours(v.on_s) : '–' }),
      el('td', { class: 'num', text: v.on_s ? count(v.crash + v.other) : '–' }),
      el('td', { class: 'num', text: v.on_s ? count(v.brownout) : '–' }),
      el('td', { class: 'num' }, v.heap_low === null ? '–' : [low && el('i', { class: 'sign warning', text: SIGNS.warning, title: 'Low on memory' }), ` ${Math.floor(v.heap_low / 1000)} KB`]),
      el('td', { class: 'num', text: count(n) }));
  };
  const firmware = card('firmware', 'Firmware health', `${state.latest ? `${count(seen.filter((s) => s.fw === state.latest).length)} of ${count(seen.length)} on the newest · ` : ''}last ${p.words}`,
    el('div', { class: 'tview versions', tabindex: 0 }, el('table', {},
      el('thead', {}, el('tr', {}, ['Version', 'Health', 'Crash-free', 'Powered', 'Restarts', 'Power dips', 'Lowest memory', 'Sticks'].map((h, i) => el('th', { class: i > 1 ? 'num' : '', text: h })))),
      el('tbody', {}, versions.map(versionRow)))), { wide: 8 });

  // notes sent to the phone, newest first
  const notes = state.alerts.list.slice(0, 6), levelOf = { high: 'serious', normal: 'warning', low: 'note' };
  const tryIt = !state.demo && state.alerts.on && el('button', { class: 'ghost', text: 'Send a test', onclick: async (e) => { e.target.disabled = true; await testAlert(); } });
  const alertsCard = card('alerts', 'Alerts', state.alerts.on ? 'sent to your phone' : 'not sent to a phone yet', notes.length ? el('ul', { class: 'notes' }, notes.map((n) => {
    const level = n.kind === 'test' ? 'note' : levelOf[n.level] || 'note', known2 = n.stick && state.sticks.some((s) => s.id === n.stick);
    return el('li', {}, el('button', { class: 'note', onclick: () => openStick(n.stick), disabled: !known2 },
      el('i', { class: `sign ${level}`, text: SIGNS[level], 'aria-hidden': 'true' }),
      el('span', {}, el('b', { text: n.title }), el('small', { text: `${when(n.at)}${n.sent || !state.alerts.on ? '' : ' · not delivered yet'}` }))));
  })) : empty('Nothing to report.'), { tools: tryIt });

  // health: what needs a look, worst first
  const health = card('health', 'Health', `over the last ${p.words}`, el('ul', { class: 'issues' }, ISSUES.map(([key, level, words, test]) => {
    const n = mine.filter(test).length;
    return el('li', {}, el('button', { class: `issue ${n ? level : 'clear'}`, onclick: () => show(key), disabled: !n },
      el('i', { text: n ? SIGNS[level] : '✓', 'aria-hidden': 'true' }), el('span', { text: words }), el('b', { class: 'num', text: count(n) })));
  })));

  // Wi-Fi and memory: how the fleet is spread
  const spread = (values, low, size, n) => { const out = new Array(n).fill(0); for (const v of values) out[Math.max(0, Math.min(n - 1, Math.floor((v - low) / size)))]++; return out; };
  const rssi = spread(seen.filter((s) => s.rssi !== null).map((s) => s.rssi), -90, 5, 10), memory = spread(seen.filter((s) => s.heap_min).map((s) => s.heap_min / 1000), 40, 2, 12);
  const wifi = el('div', { class: 'chart' }), mem = el('div', { class: 'chart' });
  const spreads = card('spread', 'Wi-Fi and memory', 'sticks by their latest check-in', [wifi, mem]);

  // towns, owners, and who moved most
  const group = (key) => { const m = new Map(); for (const s of mine) { const k = key(s); if (!k) continue; const g = m.get(k) || { n: 0, lit: 0, used: 0 }; g.n++; g.lit += s.r.lit; g.used += s.active ? 1 : 0; m.set(k, g); } return [...m]; };
  const towns = group(townOf).sort((a, b) => b[1].n - a[1].n);
  const townCard = card('towns', 'Towns', `${count(towns.length)} in all, to the nearest town`, towns.length ? rank(towns.slice(0, 8).map(([name, g]) => ({ name, value: g.n, onclick: () => show(`town:${name}`),
    tip: () => ({ title: name, rows: [{ name: 'Sticks', value: count(g.n) }, { color: 'var(--lit)', name: `Lit, last ${p.words}`, value: hours(g.lit) }] }) })), { format: count }) : empty('No stick has said where it is yet.'));
  const owners = group(ownerOf).sort((a, b) => b[1].lit - a[1].lit || b[1].n - a[1].n);
  const ownerCard = card('owners', 'Owners', `${count(owners.length)} in all · ${count(owners.filter(([, g]) => g.used).length)} used a stick`, rank(owners.slice(0, 8).map(([name, g]) => ({ name, sub: g.n === 1 ? '1 stick' : `${count(g.n)} sticks`, value: g.lit, onclick: () => show(`owner:${name}`),
    tip: () => ({ title: name, rows: [{ name: 'Sticks', value: count(g.n) }, { color: 'var(--lit)', name: `Lit, last ${p.words}`, value: hours(g.lit) }] }) })), { format: hours, color: 'var(--lit)' }));
  const moved = mine.filter((s) => s.last_seen).map((s) => [s, s.r.lit - s.p.lit]);
  const mover = ([s, d]) => el('li', {}, el('button', { class: 'mover', onclick: () => openStick(s.id) }, badge(s), el('span', {}, el('b', { text: nameOf(s) }), el('small', { text: ownerOf(s) })),
    el('span', { class: `delta ${d > 0 ? 'good' : 'bad'}` }, el('i', { text: d > 0 ? '▲' : '▼', 'aria-hidden': 'true' }), `${d > 0 ? 'up' : 'down'} ${hours(Math.abs(d))}`)));
  const up = moved.filter(([, d]) => d >= 60).sort((a, b) => b[1] - a[1]).slice(0, 4), down = moved.filter(([, d]) => d <= -60).sort((a, b) => a[1] - b[1]).slice(0, 4);
  const movers = card('movers', 'Biggest changes', `hours lit, ${against}`, up.length || down.length
    ? el('div', { class: 'movers2' }, up.length ? el('ul', { class: 'movers', 'aria-label': 'Up' }, up.map(mover)) : '', down.length ? el('ul', { class: 'movers', 'aria-label': 'Down' }, down.map(mover)) : '')
    : empty('Nothing has changed yet.'), { wide: 8 });

  // wear: the most worn, and how long the sticks may last at the pace of the time looked at
  const worn = mine.map((s) => [s, wear(s)]).filter(([, w]) => w).sort((a, b) => b[1].used - a[1].used), paced = p.hours ? [] : worn.filter(([, w]) => w.years !== null);      // a day is too short for a pace
  const soon = (w) => w.years !== null && w.years < 1;
  const wearCard = card('wear', 'Wear', `share of the rated ${count(RATED_H)} lit hours`, worn.length ? el('div', { class: 'wear2' }, el('div', {},
    el('div', { class: 'rk rk4 rk-head', 'aria-hidden': 'true' }, el('span', { text: 'Most worn' }), el('span'), el('span', { text: 'Used' }), el('span', { text: 'May last' })),
    rank(worn.slice(0, 5).map(([s, w]) => ({ name: nameOf(s), value: w.used, onclick: () => openStick(s.id),
      end: w.years === null ? '–' : [soon(w) && el('i', { class: 'sign warning', text: SIGNS.warning, 'aria-hidden': 'true' }), lifeShort(w.years)],
      tip: () => ({ title: nameOf(s), rows: [{ color: 'var(--lit)', name: 'Lit in all', value: hours(w.litS) }, ...(w.perDay === null ? [] : [{ name: `Lit a day, last ${p.words}`, value: hours(w.perDay) }])] }) })), { format: usedWords, color: 'var(--lit)' })), el('div', {},
    el('p', { class: 'kind' }, 'How long they may last', el('em', { class: 'est', text: 'estimate' }), el('small', { text: paced.length ? `at the pace of the last ${p.words}` : '' })),
    paced.length ? rank(LIVES.map((life, i) => ({ name: life[0], value: paced.filter(([s]) => lifeIn(s, life)).length, onclick: () => show(`life:${i}`) })), { format: count }) : empty(p.hours ? 'Pick 7 days or longer.' : 'Too early to tell.')))
    : empty('No stick has counted its hours yet.'), { wide: 12, tools: worn.length > 5 && el('button', { class: 'ghost', text: 'All sticks', onclick: () => { view.sort = 'wear'; view.down = true; show('all'); } }) });

  hideTip();
  main.replaceChildren(kpis, el('div', { class: 'grid' }, mainCard, when2, health, firmware, alertsCard, spreads, townCard, ownerCard, movers, wearCard));

  // the charts are drawn once their cards have a width
  if (!view.numbers) {
    plot(chart, { label: `Sticks on and hours lit, ${stepWords}, over the last ${p.words}`, buckets: bars, panels: [
      { title: 'Sticks on', note: step === 'h1' ? '' : 'at the busiest hour', kind: 'line', height: 72, whole: true, format: (v, tick) => (tick ? count(v) : `${count(v)} sticks`), series: [{ name: 'Sticks on', color: 'var(--count)', values: bars.map((b) => b.sticks) }] },
      { title: 'Hours lit', kind: 'bars', height: 236, format: asHours, series: KINDS.map(([k, name, color]) => ({ name, color, values: bars.map((b) => b[k] / 3600) })) },
    ] });
  }
  const classes = (low, size, n, unit) => Array.from({ length: n }, (_, i) => ({ title: `${i ? low + i * size : 'Under ' + (low + size)}${i && i < n - 1 ? ` to ${low + (i + 1) * size}` : i ? ' and up' : ''} ${unit}`, tick: i % 3 === 0 ? String(low + i * size) : '' }));
  const sticksWords = (v, tick) => (tick ? count(v) : `${count(v)} sticks`);
  plot(wifi, { label: 'Sticks by Wi-Fi signal', buckets: classes(-90, 5, 10, 'dBm').map((b, i) => ({ ...b, title: `${b.title} · ${signal(-90 + i * 5 + 2)}` })),
    panels: [{ title: 'Wi-Fi signal, dBm', note: `weak under ${WEAK}`, kind: 'bars', height: 84, whole: true, format: sticksWords, series: [{ name: 'Sticks', color: 'var(--count)', values: rssi }] }] });
  plot(mem, { label: 'Sticks by lowest free memory', buckets: classes(40, 2, 12, 'KB'),
    panels: [{ title: 'Memory, lowest free, KB', note: `low under ${LOW_MEMORY / 1000}`, kind: 'bars', height: 84, whole: true, format: sticksWords, series: [{ name: 'Sticks', color: 'var(--count)', values: memory }] }] });

  drawTable();
  redrawStick();
}

// needs an answer: a stick nobody has listed, or a second key for a stick
function drawAsks(all) {
  const asks = [];
  for (const s of all) {
    if (!s.ours && s.last_seen) {
      asks.push(el('div', { class: 'ask' },
        el('p', {}, el('b', { text: `New stick ${tag(s)}` }), ` · firmware ${s.fw || '?'}${s.city ? ` · ${s.city}` : ''} · checked in ${when(s.last_seen || s.first_seen)}`),
        el('div', { class: 'acts' },
          el('button', { class: 'btn', text: "It's mine", onclick: () => act(s.id, { action: 'confirm' }, 'Added to your sticks.') }),
          el('button', { class: 'btn quiet', text: 'Forget it', onclick: () => act(s.id, { action: 'forget' }, 'Forgotten.') }))));
    }
    if (s.conflict_at) {
      asks.push(el('div', { class: 'ask' },
        el('p', {}, el('b', { text: `${nameOf(s)} doesn't match` }), ` · Something checked in as ${nameOf(s)} ${when(s.conflict_at)}, signed with another key. Normal if the stick was wiped and set up again.`),
        el('div', { class: 'acts' },
          el('button', { class: 'btn', text: 'It was wiped: accept', onclick: () => act(s.id, { action: 'trustNewKey' }, 'New key accepted.') }),
          el('button', { class: 'btn quiet', text: 'Ignore', onclick: () => act(s.id, { action: 'keepKey' }) }))));
    }
  }
  const more = asks.length - 3;
  $('#asks').replaceChildren(...asks.slice(0, 3), more > 0 ? el('div', { class: 'ask' }, el('button', { class: 'btn quiet', text: `${count(more)} more`, onclick: () => show('new') })) : '');
  $('#asks').hidden = !asks.length;
}

// ---------- every stick, in a table ----------
const text = (a, b) => String(a || '').localeCompare(String(b || ''), undefined, { numeric: true });
const COLUMNS = [
  ['n', '#', (a, b) => text(numberOf(a) || '~', numberOf(b) || '~')],
  ['name', 'Stick', (a, b) => text(nameOf(a), nameOf(b))],
  ['owner', 'Owner', (a, b) => text(ownerOf(a), ownerOf(b))],
  ['town', 'Town', (a, b) => text(townOf(a) || '~', townOf(b) || '~')],
  ['seen', 'Last seen', (a, b) => (a.last_seen || 0) - (b.last_seen || 0)],
  ['lit', 'Lit', (a, b) => a.r.lit - b.r.lit],
  ['delta', 'Change', (a, b) => (a.r.lit - a.p.lit) - (b.r.lit - b.p.lit)],
  ['on', 'Powered', (a, b) => a.r.on - b.r.on],
  ['all', 'Lit in all', (a, b) => (a.lit_s || 0) - (b.lit_s || 0)],
  ['wear', 'Wear', (a, b) => (wear(a)?.used ?? -1) - (wear(b)?.used ?? -1)],
  ['rssi', 'Wi-Fi', (a, b) => (a.rssi ?? -999) - (b.rssi ?? -999)],
  ['memory', 'Memory', (a, b) => (a.heap_min ?? 1e9) - (b.heap_min ?? 1e9)],
  ['bad', 'Restarts', (a, b) => a.r.bad - b.r.bad || a.bad - b.bad],
  ['fw', 'Firmware', (a, b) => byVersion(a.fw || '0', b.fw || '0')],
];
const NUMBERS = new Set(['lit', 'delta', 'on', 'all', 'wear', 'rssi', 'memory', 'bad']);

function chosen() {
  const [, test] = filterOf(view.filter), q = view.q.trim().toLowerCase();
  const rows = state.sticks.filter((s) => test(s) && (!q || [nameOf(s), numberOf(s), s.id, s.owner, s.owner_email, s.keeper, s.city, s.country, s.fw, s.status].some((v) => v && String(v).toLowerCase().includes(q))));
  const by = COLUMNS.find(([k]) => k === view.sort)[2];
  return rows.sort((a, b) => (view.down ? by(b, a) : by(a, b)) || text(a.id, b.id));
}

function drawTable() {
  const host = $('#sticks'), p = period();
  if (!state.fleet) return;
  const rows = chosen(), pages = Math.max(1, Math.ceil(rows.length / view.per));
  view.page = Math.min(view.page, pages - 1);
  const shown = rows.slice(view.page * view.per, (view.page + 1) * view.per), top = Math.max(...rows.map((s) => s.r.lit), 1);
  const chips = ['all', 'on', 'look', ...(state.sticks.some((s) => s.linked) ? ['linked', 'loose'] : []), ...(state.sticks.some((s) => !s.ours) ? ['new'] : []), ...(FILTERS[view.filter] ? [] : [view.filter])];
  $('.chips', host).replaceChildren(...chips.map((key) => {
    const [label, test] = filterOf(key);
    return el('button', { class: 'chip', 'aria-pressed': String(view.filter === key), onclick: () => { view.filter = key; view.page = 0; drawTable(); } }, label, el('b', { class: 'num', text: count(state.sticks.filter(test).length) }));
  }));
  const head = el('tr', {}, COLUMNS.map(([key, label]) => el('th', { class: NUMBERS.has(key) ? 'num' : '', title: key === 'wear' ? `Share of the rated ${count(RATED_H)} lit hours used, and how long it may last` : null, 'aria-sort': view.sort === key ? (view.down ? 'descending' : 'ascending') : null },
    el('button', { onclick: () => { if (view.sort === key) view.down = !view.down; else { view.sort = key; view.down = NUMBERS.has(key) || key === 'seen'; } view.page = 0; drawTable(); } },
      key === 'lit' ? `Lit, ${p.short.toLowerCase()}` : label, view.sort === key && el('i', { text: view.down ? '▼' : '▲', 'aria-hidden': 'true' })))));
  const line = (s) => {
    const on = isOn(s), d = s.r.lit - s.p.lit, w = wear(s), worst = ISSUES.slice(0, 6).find(([, , , test]) => test(s));
    return el('tr', { tabindex: 0, onclick: () => openStick(s.id), onkeydown: (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); openStick(s.id); } } },
      el('td', {}, badge(s)),
      el('td', { class: 'who' }, el('b', { text: nameOf(s) }), worst && el('i', { class: `sign ${worst[1]}`, text: SIGNS[worst[1]], title: worst[2] }), !s.ours && el('em', { text: 'new' })),
      el('td', { title: s.owner_email || null, text: s.owner || s.keeper || '' }),
      el('td', { text: townOf(s) }),
      el('td', { class: on ? 'live' : '' }, s.linked && !s.shares ? el('span', { class: 'dim', text: 'Not shared' }) : !s.last_seen ? el('span', { class: 'dim', text: 'Never' }) : on ? [el('i', { class: 'dot', 'aria-hidden': 'true' }), 'On'] : ago(state.now - s.last_seen)),
      el('td', { class: 'num lit' }, s.r.lit >= 60 ? hours(s.r.lit) : el('span', { class: 'dim', text: s.last_seen ? '0' : '–' }), el('i', { style: `width:${((s.r.lit / top) * 100).toFixed(1)}%` })),
      el('td', { class: 'num' }, Math.abs(d) >= 60 ? el('span', { class: `delta ${d > 0 ? 'good' : 'bad'}` }, el('i', { text: d > 0 ? '▲' : '▼', 'aria-hidden': 'true' }), hours(Math.abs(d))) : el('span', { class: 'dim', text: '–' })),
      el('td', { class: 'num', text: s.r.on >= 60 ? hours(s.r.on) : '' }),
      el('td', { class: 'num', text: s.lit_s ? hours(s.lit_s) : '' }),
      el('td', { class: 'num wear' }, w && [usedWords(w.used), w.years !== null && el('span', { class: 'dim', text: ` · ${lifeShort(w.years)}` })]),
      el('td', { class: `num${s.rssi !== null && s.rssi < WEAK ? ' warn' : ''}`, text: s.rssi === null ? '' : `${s.rssi}`, title: s.rssi === null ? null : `${signal(s.rssi)}, ${s.rssi} dBm` }),
      el('td', { class: `num${s.heap_min && s.heap_min < LOW_MEMORY ? ' warn' : ''}`, text: s.heap_min ? `${Math.round(s.heap_min / 1000)} KB` : '' }),
      el('td', { class: `num${s.r.bad ? ' warn' : ''}`, text: s.last_seen ? `${count(s.r.bad)}` : '', title: s.last_seen ? `${count(s.bad)} in all` : null }),
      el('td', {}, s.fw || '', s.release === false && el('em', { text: 'test' })));
  };
  $('.scroll', host).replaceChildren(el('table', {}, el('thead', {}, head), el('tbody', {}, shown.length ? shown.map(line) : el('tr', {}, el('td', { colspan: COLUMNS.length, class: 'dim none', text: 'No stick matches.' })))));
  $('.pager', host).replaceChildren(
    el('span', { class: 'num', text: rows.length ? `${count(view.page * view.per + 1)} to ${count(view.page * view.per + shown.length)} of ${count(rows.length)}` : '0 sticks' }),
    el('button', { class: 'ghost', text: 'Earlier', disabled: view.page === 0, onclick: () => { view.page--; drawTable(); } }),
    el('button', { class: 'ghost', text: 'Next', disabled: view.page >= pages - 1, onclick: () => { view.page++; drawTable(); } }),
    el('button', { class: 'ghost', text: 'Save as a spreadsheet', onclick: () => save(rows) }));
}

// the table as a file a spreadsheet opens
function save(rows) {
  const cell = (v) => { const t = v === null || v === undefined ? '' : String(v); const risky = /^[=+\-@]/.test(t) && !/^-?\d+(\.\d+)?$/.test(t); return /[",\n]/.test(t) || risky ? `"${(risky ? "'" : '') + t.replace(/"/g, '""')}"` : t; };
  const p = period(), h = (seconds) => (seconds / 3600).toFixed(2);
  const lines = [['chip', 'number', 'name', 'owner', 'account', 'linked', 'town', 'last seen', `lit hours (${p.words})`, `lit hours (${p.words} before)`, `powered hours (${p.words})`, 'lit hours in all', 'rated life used %', 'average drive %', 'estimated years', 'wifi dBm', 'lowest free memory', `unplanned restarts (${p.words})`, 'unplanned restarts in all', 'firmware'],
    ...rows.map((s) => [s, wear(s)]).map(([s, w]) => [s.id, numberOf(s), nameOf(s), s.owner || s.keeper, s.owner_email, s.linked ? new Date(s.linked_at * 1000).toISOString() : '', townOf(s), s.last_seen ? new Date(s.last_seen * 1000).toISOString() : '', h(s.r.lit), h(s.p.lit), h(s.r.on), h(s.lit_s || 0), w ? (w.used * 100).toFixed(3) : '', w && w.drive !== null ? (w.drive * 100).toFixed(1) : '', !w || w.years === null ? '' : w.years >= FAR_YEARS ? `${FAR_YEARS}+` : w.years.toFixed(1), s.rssi, s.heap_min, s.r.bad, s.bad, s.fw])];
  const link = el('a', { href: URL.createObjectURL(new Blob([lines.map((l) => l.map(cell).join(',')).join('\n')], { type: 'text/csv' })), download: `sticks-dashboard-${new Date().toISOString().slice(0, 10)}.csv` });
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 5000);
}

// ---------- start ----------
$('#ranges').replaceChildren(...RANGES.map((r) => el('button', { 'data-key': r.key, text: r.short, title: `The last ${r.words}`, 'aria-pressed': String(r.key === state.range), onclick: () => setRange(r.key) })));
$('#sticks').replaceChildren(
  el('header', {}, el('div', {}, el('h2', { text: 'Sticks' })),
    el('input', { type: 'search', placeholder: 'Find a stick, owner, town or firmware', 'aria-label': 'Find a stick', autocomplete: 'off', oninput: (e) => { view.q = e.target.value; view.page = 0; drawTable(); } })),
  el('div', { class: 'chips', role: 'group', 'aria-label': 'Which sticks' }),
  el('div', { class: 'scroll', tabindex: -1 }),
  el('div', { class: 'pager' }));
$('#demo-switch').replaceChildren(state.demo
  ? el('a', { href: '/', text: 'Back to my sticks' })
  : el('a', { href: '/?demo', text: 'See it with 1,000 made-up sticks' }));

// a note on the phone opens its stick: the address ends in #<the stick's id>
let opened = false;
onLoad(() => {
  draw();
  const id = /^#([0-9a-f]{12})$/.exec(location.hash);
  if (id && !opened && state.sticks.some((s) => s.id === id[1])) openStick(id[1]);
  opened = true;
});
document.addEventListener('visibilitychange', () => { if (!document.hidden) load(); });
setInterval(() => { if (!document.hidden && !$('#sheet').open && document.activeElement?.type !== 'search') load(); }, 120000);
let resized = 0;
addEventListener('resize', () => { clearTimeout(resized); resized = setTimeout(() => { if (state.fleet) draw(); }, 250); });
load();
