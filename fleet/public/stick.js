// One stick, opened from the dashboard: what it did in the time looked at, down to every single
// check-in, and what only its builder knows about it.
import { el, plot, rank, table, hideTip } from './charts.js';
import { ago, asHours, big, buckets, change, count, day, delta, hourOnly, hours, signal, stamp, weekday, when } from './words.js';
import { KINDS, act, badge, get, isOn, nameOf, period, state, tag } from './data.js';
import { LEVELS, RATED_H, lifeWords, wearOf } from './wear.js';

const $ = (selector, root = document) => root.querySelector(selector);
const box = $('#sheet');
let openId = null, detail = null, rowsShown = 100;

const STORY = {
  first: (d) => `First check-in, on firmware ${d}`,
  firmware: (d) => `Updated ${d}`,
  crash: (d) => (d === '1' ? 'Crashed and restarted' : `Crashed and restarted ${d} times`),
  brownout: (d) => (d === '1' ? 'Power sagged and it restarted' : `Power sagged ${d} times`),
  oddStart: () => 'Restarted, cause unknown',
  moved: (d) => `Moved: ${d}`,
  number: (d) => `Number changed ${d}`,
  wentBack: (d) => `Went back from ${d} by itself`,
  newKey: () => 'New key accepted',
  linked: () => 'Linked to an account',
  unlinked: () => 'Unlinked from its account',
};
const STARTS = { power: 'Plugged in', restart: 'Restart it was asked for', crash: 'A crash', brownout: 'A power sag', other: 'Unknown' };
const midnight = (d) => new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime();

// ---------- wear: what the stick counted about itself, and how long it may last ----------
const worn = new WeakMap();
export function wear(s) { if (!worn.has(s)) worn.set(s, wearOf(s, state.now)); return worn.get(s); }
// 0.0013 -> "0.13%": small shares keep their decimals, so a new stick does not read as nothing
export const usedWords = (u) => (u >= 0.1 ? `${Math.round(u * 100)}%` : u >= 0.01 ? `${(u * 100).toFixed(1)}%` : u >= 0.00005 ? `${(u * 100).toFixed(2)}%` : u > 0 ? '<0.01%' : '0%');
// "20+ years", "6 years", "8 months": where the word estimate is already on the page
export function lifeShort(years) {
  const w = lifeWords(years);
  return !w ? null : w === 'under a month' ? '<1 month' : w === 'about a month' ? '1 month' : w.replace(/^about /, '');
}
const PARTS = 8, partName = (z) => (z === 0 ? 'The bottom' : z === PARTS - 1 ? 'The top' : `Part ${z + 1} of ${PARTS} from the bottom`);

function wearPart(s, p, charts) {
  const w = wear(s);
  if (!w) return null;
  const life = lifeShort(w.years), [n, ...unit] = life ? life.split(' ') : ['–'];
  const pace = w.years === null ? (p.hours ? 'pick 7 days or longer' : 'too early to tell') : w.perDay >= 60 ? `at ${hours(w.perDay)} a day, as in the last ${p.words}` : `not lit in the last ${p.words}`;
  const used = usedWords(w.used), parts = [];
  parts.push(el('div', { class: 'tiles four' },
    el('div', {}, el('span', { text: 'Powered in all' }), el('b', {}, big(w.onS))),
    el('div', {}, el('span', { text: 'Lit in all' }), el('b', {}, big(w.litS))),
    el('div', {}, el('span', { text: 'Rated life used' }), el('b', {}, used.slice(0, -1), el('small', { text: '%' })), el('small', { text: `of the seller's ${count(RATED_H)} lit hours` })),
    el('div', {}, el('span', {}, 'May last', el('em', { class: 'est', text: 'estimate' })), el('b', {}, n, unit.length > 0 && el('small', { text: unit.join(' ') })), el('small', { text: pace }))));
  parts.push(el('div', { class: 'life', role: 'img', 'aria-label': `${used} of the rated ${count(RATED_H)} lit hours used` }, el('i', { style: `width:${Math.min(100, w.used * 100).toFixed(2)}%` })));

  if (w.counted) {
    const early = w.litS - w.counted > Math.max(3600, w.litS * 0.02);       // lit time from before it counted brightness
    const pct = (v) => (v > 0 && v < 0.005 ? '<1%' : `${Math.round(v * 100)}%`), strip = el('div', { class: 'chart' });
    parts.push(el('div', { class: 'wear2' },
      el('div', {},
        el('p', { class: 'kind' }, 'Time lit by intensity', el('small', { text: early ? `${hours(w.counted)} counted, earlier time has no brightness` : 'share of the most its supply allows' })),
        rank(LEVELS.map((name, i) => ({ name, value: w.levels[i] / w.counted, color: `color-mix(in oklab, var(--heat-hi) ${30 + i * 17}%, var(--heat-lo))`,
          tip: () => ({ title: `${name} of the most its supply allows`, rows: [{ color: 'var(--lit)', name: 'Lit', value: hours(w.levels[i]) }] }) })), { format: pct })),
      strip));
    charts.push(() => plot(strip, { label: `${nameOf(s)}: work by part of the strip, bottom to top`,
      buckets: w.zones.map((_, z) => ({ title: partName(z), tick: z === 0 ? 'Bottom' : z === PARTS - 1 ? 'Top' : '' })),
      panels: [{ title: 'Work along the strip', note: 'hours at full brightness', kind: 'bars', height: 118, format: (v, tick) => (tick || v >= 10 ? asHours(v, tick) : `${v.toFixed(2)} h`), series: [{ name: 'Work', color: 'var(--lit)', values: w.zones.map((z) => z / 3600) }] }] }));
    const all = w.colors.reduce((t, v) => t + v, 0), more = w.hardest ? w.hardest.times : 1;
    parts.push(el('dl', { class: 'facts' },
      el('dt', { text: 'Average drive' }), el('dd', { text: `${usedWords(w.drive)} of full white` }),
      all > 0 && [el('dt', { text: 'Work by color' }), el('dd', { text: ['Red', 'Green', 'Blue'].map((c, i) => `${c} ${pct(w.colors[i] / all)}`).join(' · ') })],
      w.hardest && [el('dt', { text: 'Hardest-worked part' }), el('dd', { text: more < 1.1 ? 'Even along the strip' : `${partName(w.hardest.zone)}, ${more < 2 ? `${Math.round((more - 1) * 100)}% more than` : `${more.toFixed(1)} times`} the average` })]));
  } else parts.push(el('p', { class: 'wait', text: `Brightness is counted from firmware 0.9.52. This stick is on ${s.fw}.` }));
  return el('section', { class: 'wear' }, el('h3', { text: 'Wear' }), parts);
}

export async function openStick(id) {
  openId = id; detail = null; rowsShown = 100;
  if (!state.sticks.some((x) => x.id === id)) return;
  sheet(false);
  if (!box.open) box.showModal();
  box.scrollTop = 0;
  await fetchDetail(id);
}
async function fetchDetail(id) {
  try {
    const p = period(), d = await get(`/api/stick/${id}?from=${Math.min(p.from, p.now - 8 * 86400)}&tz=${-new Date().getTimezoneOffset() * 60}`);
    if (openId !== id || !d) return;
    detail = d;
    sheet(true);
  } catch { /* the sheet stays as it is */ }
}
// the dashboard was read again: the open stick follows
export function redrawStick() {
  if (!openId) return;
  if (!state.sticks.some((x) => x.id === openId)) { box.close(); return; }
  sheet(true);
  fetchDetail(openId);
}

// What the stick added between one check-in and the one before it; a counter that went down means
// the stick was wiped, and starts over.
const KEYS = ['on_s', 'lit_s', 'fx_s', 'song_s', 'game_s', 'desk_s', 'starts', 'unplanned'];
function steps(rows, base) {
  let before = base;
  return rows.map((c) => {
    const d = {};
    for (const k of KEYS) d[k] = !before ? 0 : c[k] >= before[k] ? c[k] - before[k] : c[k];
    before = c;
    return { ...c, d };
  });
}

// seven days of hours: dim when the stick was on, bright when it was showing light
function week(checkins) {
  const now = new Date(), start = midnight(now) - 6 * 86400e3, cells = new Map();
  const rows = checkins.filter((c) => c.at * 1000 >= start - 3600e3).sort((a, b) => a.at - b.at);
  for (let i = 0; i < rows.length; i++) {
    const c = rows[i], before = rows[i - 1];
    const whole = before && c.at - before.at <= state.fleet.every * 2 && c.on_s >= before.on_s;
    const t = new Date((c.at - (whole ? (c.at - before.at) / 2 : 0)) * 1000);          // a check-in tells of the time just before it
    const key = `${midnight(t)}:${t.getHours()}`;
    const lit = whole ? (c.lit_s - before.lit_s) / Math.max(1, c.on_s - before.on_s) : 0;
    cells.set(key, Math.max(cells.get(key) || 0, 0.001, lit));
  }
  const grid = el('div', { class: 'week', role: 'img', 'aria-label': 'Hours on and lit, last seven days' });
  grid.append(el('small'));
  for (const h of [0, 6, 12, 18]) grid.append(el('small', { class: 'tick', text: hourOnly.format(new Date(2000, 0, 1, h)).toLowerCase().replace(/\s/g, '') }));
  for (let d = 0; d < 7; d++) {
    const at = new Date(start + d * 86400e3 + 12 * 3600e3), base = midnight(at);
    grid.append(el('small', { text: d === 6 ? 'Today' : weekday.format(at) }));
    for (let h = 0; h < 24; h++) {
      const v = cells.get(`${base}:${h}`);
      grid.append(el('i', { class: v === undefined ? '' : v >= 0.25 ? 'lit' : 'on' }));
    }
  }
  return grid;
}

function sheet(keepForm) {
  const s = state.sticks.find((x) => x.id === openId);
  if (!s) { box.close(); return; }
  const form = keepForm && $('form', box), dirty = form && form.dataset.dirty;
  const kept = dirty ? new FormData(form) : null;
  const d = detail, full = d ? d.stick : null, on = isOn(s), p = period();
  const sub = [s.kind === 'pvc' ? 'PVC' : s.kind === 'wood' ? 'Wood' : s.kind === 'board' ? 'Test board' : null, s.length_m ? `${s.length_m.toFixed(2).replace(/0$/, '')} m` : null, s.leds ? `${s.leds} LEDs` : null, s.owner || s.keeper, s.city].filter(Boolean).join(' · ');
  const parts = [], charts = [];

  parts.push(el('div', { class: 'top' }, badge(s),
    el('div', {}, el('h2', { id: 'sheet-name', text: nameOf(s) }), el('p', { text: sub })),
    el('button', { class: 'close', 'aria-label': 'Close', text: '×', onclick: () => box.close() })));

  if (s.last_seen) {
    const against = `against the ${p.words} before`, share = s.r.on ? Math.round((s.r.lit / s.r.on) * 100) : 0;
    const vs = (c) => delta(s.first_seen <= state.fleet.before ? c : null, against);      // only against a time it was already checking in
    parts.push(el('p', { class: 'state' }, on ? [el('i', { class: 'dot', 'aria-hidden': 'true' }), 'On'] : 'Off', el('span', { text: on ? ` · checked in ${ago(state.now - s.last_seen)} · running for ${hours(s.up)}` : ` · last seen ${when(s.last_seen)}` })));
    parts.push(el('div', { class: 'tiles four' },
      el('div', {}, el('span', { text: `Lit, last ${p.words}` }), el('b', {}, big(s.r.lit)), vs(change(s.r.lit, s.p.lit))),
      el('div', {}, el('span', { text: 'Powered' }), el('b', {}, big(s.r.on)), vs(change(s.r.on, s.p.on))),
      el('div', {}, el('span', { text: 'Lit while powered' }), el('b', {}, String(share), el('small', { text: '%' }))),
      el('div', {}, el('span', { text: 'Unplanned restarts' }), el('b', { text: count(s.r.bad) }), vs(change(s.r.bad, s.p.bad, { goodUp: false })))));

    parts.push(wearPart(s, p, charts));

    if (d) {
      // the time looked at, bar by bar: single check-ins where they are kept, a line a day further back
      const far = !!d.days, wide = Math.min(innerWidth, 900), step = p.hours ? 'm30' : p.days === 7 ? (wide > 700 ? 'h1' : 'h3') : p.days <= 90 ? 'd' : 'w';
      const b = buckets(p.from, p.now, step), short = step === 'm30' || step === 'h1';
      for (const x of b.list) Object.assign(x, { fx: 0, song: 0, game: 0, desk: 0, rssi: 0, n: 0, memory: null });
      const lines = far
        ? steps(d.days.map((r) => ({ ...r, at: r.day * 86400 - d.tz + 43200 })), d.base)
        : steps(d.checkins.filter((c) => c.at >= p.from).reverse(), d.checkins.find((c) => c.at < p.from) || d.base);      // newest first: the last one before the time looked at
      for (const c of lines) {
        const x = b.of(c.at);
        if (!x) continue;
        for (const [k] of KINDS) x[k] += c.d[`${k}_s`];
        if (c.rssi !== null && c.rssi !== undefined) { x.rssi += c.rssi; x.n++; }
        if (c.heap_min) x.memory = Math.min(x.memory ?? Infinity, c.heap_min);
      }
      const unit = short ? 60 : 3600, chart = el('div', { class: 'chart' });
      const numbers = () => table(['When', ...KINDS.map(([, name]) => name), 'Wi-Fi, dBm', 'Memory low, KB'],
        b.list.slice().reverse().map((x) => [x.title, ...KINDS.map(([k]) => hours(x[k])), x.n ? String(Math.round(x.rssi / x.n)) : '', x.memory ? String(Math.round(x.memory / 1000)) : '']));
      const swap = el('button', { class: 'ghost', text: sheet.numbers ? 'Chart' : 'Numbers', onclick: () => { sheet.numbers = !sheet.numbers; sheet(true); } });
      parts.push(el('section', {}, el('header', { class: 'sub' }, el('h3', { text: `Last ${p.words}, ${{ m30: 'every half hour', h1: 'each hour', h3: 'every 3 hours', d: 'each day', w: 'each week' }[step]}` }), swap),
        sheet.numbers ? numbers() : [el('ul', { class: 'legend' }, KINDS.filter(([k]) => s.r[k] >= 60).map(([k, name, color]) => el('li', {}, el('i', { style: `background:${color}` }), name, el('b', { class: 'num', text: hours(s.r[k]) })))), chart]));
      if (!sheet.numbers) {
        charts.push(() => plot(chart, { label: `${nameOf(s)}: time lit, Wi-Fi signal and memory over the last ${p.words}`, buckets: b.list, panels: [
          { title: short ? 'Minutes lit' : 'Hours lit', kind: 'bars', height: 130, ticks: step === 'm30' ? [0, 15, 30] : step === 'h1' ? [0, 30, 60] : null, format: short ? (v, tick) => (tick ? count(v) : `${Math.round(v)} min`) : asHours, series: KINDS.map(([k, name, color]) => ({ name, color, values: b.list.map((x) => x[k] / unit) })) },
          { title: 'Wi-Fi signal, dBm', kind: 'line', height: 60, ticks: [-90, -60, -30], format: (v, tick) => (tick ? String(v) : `${Math.round(v)} dBm · ${signal(v)}`), series: [{ name: 'Wi-Fi signal', color: 'var(--count)', wash: false, values: b.list.map((x) => (x.n ? x.rssi / x.n : null)) }] },
          { title: 'Memory, lowest free, KB', kind: 'line', height: 60, ticks: [30, 60, 90], ref: { value: 45, label: 'keep above 45', below: true }, format: (v, tick) => (tick ? String(v) : `${Math.round(v)} KB`), series: [{ name: 'Lowest free memory', color: 'var(--count)', wash: false, values: b.list.map((x) => (x.memory ? x.memory / 1000 : null)) }] },
        ] }));
      }
      parts.push(el('section', {}, el('h3', { text: 'Last seven days, hour by hour' }), week(d.checkins)));

      // every check-in it sent, newest first, with what it added since the one before
      const each = steps(d.checkins.slice().reverse(), null).reverse();
      parts.push(el('section', {}, el('h3', { text: `Every check-in · ${count(each.length)} in the last ${Math.round((d.now - d.single) / 86400)} days` }),
        each.length ? table(['When', 'Lit added', 'On added', 'Wi-Fi', 'Memory', 'Lowest', 'Running', 'Starts', 'Firmware'],
          each.slice(0, rowsShown).map((c) => [stamp(c.at), c.d.lit_s >= 30 ? hours(Math.max(60, c.d.lit_s)) : '', c.d.on_s >= 30 ? hours(Math.max(60, c.d.on_s)) : '', `${c.rssi}`, `${Math.round(c.heap / 1000)} KB`, `${Math.round(c.heap_min / 1000)} KB`, hours(c.up),
            c.d.starts ? `+${c.d.starts}${c.d.unplanned ? ` (${c.d.unplanned} not asked for)` : ''}` : '', c.fw])) : el('p', { class: 'wait', text: 'None in that time.' }),
        each.length > rowsShown && el('button', { class: 'ghost more', text: `Show ${count(Math.min(200, each.length - rowsShown))} more`, onclick: () => { rowsShown += 200; sheet(true); } })));
    } else parts.push(el('p', { class: 'wait', text: 'Loading' }));


    parts.push(el('section', {}, el('h3', { text: 'Health' }), el('dl', { class: 'facts' },
      el('dt', { text: 'Firmware' }), el('dd', { text: `${s.fw}${s.channel === 'beta' ? ' · test versions' : ''}${s.release === false ? ' · built on a computer' : ''}` }),
      s.rolled_back && [el('dt', { text: 'Went back from' }), el('dd', { class: 'bad', text: s.rolled_back })],
      el('dt', { text: 'Wi-Fi signal' }), el('dd', { text: `${signal(s.rssi)} · ${s.rssi} dBm` }),
      s.heap_min && [el('dt', { text: 'Memory, lowest free' }), el('dd', { class: s.heap_min < 46000 ? 'bad' : '', text: `${Math.round(s.heap_min / 1000)} KB` })],
      el('dt', { text: 'Crashes' }), el('dd', { class: s.starts_crash ? 'bad' : '', text: String(s.starts_crash || 0) }),
      el('dt', { text: 'Power sags' }), el('dd', { class: s.starts_brownout ? 'bad' : '', text: String(s.starts_brownout || 0) }),
      el('dt', { text: 'Times plugged in' }), el('dd', { text: (s.starts_power || 0).toLocaleString() }),
      el('dt', { text: 'Last start' }), el('dd', { text: STARTS[s.last_start] || 'Unknown' }),
      s.city && [el('dt', { text: 'Where' }), el('dd', { text: [s.city, s.region, s.country].filter(Boolean).join(', ') })])));

    if (d && d.events.length) {
      parts.push(el('section', {}, el('h3', { text: 'Story' }), el('ul', { class: 'story' },
        d.events.slice(0, 30).map((e) => el('li', {}, el('time', { text: when(e.at) }), el('span', { text: (STORY[e.kind] || (() => e.kind))(e.detail || '') }))))));
    }
  } else {
    parts.push(el('p', { class: 'state', text: s.linked && !s.shares ? 'Not sharing' : 'Not checking in yet' }));
  }

  if (s.linked) {
    const drop = el('button', { class: 'btn quiet', text: 'Unlink', onclick: async () => {
      // the first tap asks, the second does it
      if (!drop.dataset.sure) { drop.dataset.sure = '1'; drop.textContent = 'Unlink and erase its data?'; return; }
      drop.disabled = true;
      if (await act(s.id, { action: 'unlink' }, 'Unlinked.') && !s.confirmed) box.close(); else drop.disabled = false;
    } });
    parts.push(el('section', {}, el('h3', { text: 'Account' }), el('dl', { class: 'facts' },
      el('dt', { text: 'Owner' }), el('dd', { text: s.owner }),
      s.owner_email && s.owner_email !== s.owner && [el('dt', { text: 'Email' }), el('dd', { text: s.owner_email })],
      el('dt', { text: 'Linked' }), el('dd', { text: day(s.linked_at) }),
      el('dt', { text: 'Shares with you' }), el('dd', { text: s.shares ? 'Yes' : 'No' })),
    el('div', { class: 'acts' }, drop)));
  }

  // what only its builder knows
  if (s.confirmed && (full || !s.last_seen)) {
    const note = full ? full.note : null, history = full ? full.history : [];
    const value = (name, fallback) => (kept ? kept.get(name) : fallback) ?? '';
    const pick = (name, current, options) => el('select', { name }, options.map(([v, label]) => el('option', { value: v, text: label, selected: String(value(name, current ?? '')) === v })));
    const places = [['', 'None'], ...state.fleet.places.map((x) => [x.id, x.name])];
    const f = el('form', { onsubmit: async (e) => {
      e.preventDefault();
      const data = new FormData(f), blank = (v) => (String(v).trim() === '' ? null : String(v).trim());
      const button = $('button[type=submit]', f);
      button.disabled = true;
      const ok = await act(s.id, { action: 'edit', name: blank(data.get('name')), number: blank(data.get('number')), place: blank(data.get('place')), for: blank(data.get('for')), status: blank(data.get('status')), keeper: blank(data.get('keeper')), note: blank(data.get('note')) }, 'Saved.');
      if (ok) delete f.dataset.dirty; else button.disabled = false;
    }, oninput: () => { f.dataset.dirty = '1'; $('button[type=submit]', f).disabled = false; } },
      el('div', { class: 'two' },
        el('label', {}, 'Name', el('input', { name: 'name', maxlength: 40, value: value('name', s.name), autocomplete: 'off' })),
        el('label', {}, 'Number', el('input', { name: 'number', maxlength: 8, value: value('number', s.number), autocomplete: 'off', inputmode: 'text' }))),
      el('div', { class: 'two' },
        el('label', {}, 'Place', pick('place', s.place, places)),
        el('label', {}, 'Status', pick('status', s.status, [['', 'None'], ...state.fleet.statuses.map((x) => [x, x[0].toUpperCase() + x.slice(1)])]))),
      el('div', { class: 'two' },
        el('label', {}, 'Who has it', el('input', { name: 'keeper', maxlength: 60, value: value('keeper', s.keeper), autocomplete: 'off' })),
        el('label', {}, 'Going to', pick('for', s.for_place, places))),
      el('label', {}, 'Note', el('textarea', { name: 'note', maxlength: 400, text: value('note', note) })),
      el('div', { class: 'acts' }, el('button', { class: 'btn go', type: 'submit', text: 'Save', disabled: !dirty })));
    if (dirty) f.dataset.dirty = '1';
    parts.push(el('section', {}, el('h3', { text: 'Inventory' }), f));
    if (history.length) {
      parts.push(el('section', {}, el('h3', { text: 'Notes over time' }), el('ul', { class: 'story old' },
        history.map((line) => { const m = /^(\d{4}-\d{2}-\d{2})\s+(.*)$/.exec(String(line)); return el('li', {}, el('time', { text: m ? day(Date.parse(`${m[1]}T12:00:00`) / 1000) : '' }), el('span', { text: m ? m[2] : String(line) })); }))));
    }
  } else if (!s.ours) {
    parts.push(el('div', { class: 'acts' },
      el('button', { class: 'btn go', text: "It's mine", onclick: () => act(s.id, { action: 'confirm' }, 'Added to your sticks.') }),
      el('button', { class: 'btn', text: 'Forget it', onclick: async () => { if (await act(s.id, { action: 'forget' }, 'Forgotten.')) box.close(); } })));
  }

  parts.push(el('details', {}, el('summary', { text: 'More' }), el('dl', { class: 'facts' },
    el('dt', { text: 'Chip' }), el('dd', {}, el('code', { text: s.id })),
    full && full.built && [el('dt', { text: 'Built' }), el('dd', { text: day(Date.parse(`${full.built}T12:00:00`) / 1000) })],
    full && full.parts.length > 0 && [el('dt', { text: 'Parts' }), el('dd', { text: full.parts.join(', ') })],
    s.grp && [el('dt', { text: 'Group' }), el('dd', {}, el('code', { text: s.grp }))],
    s.first_seen && [el('dt', { text: 'First check-in' }), el('dd', { text: day(s.first_seen) })],
    s.last_seen && [el('dt', { text: 'Check-ins' }), el('dd', { text: s.checkins.toLocaleString() })],
    el('dt', { text: 'Key' }), el('dd', { text: s.conflict_at ? 'A second key is waiting' : s.has_key ? 'Set' : 'None yet' }))));

  const more = $('details', box), wasOpen = more && more.open, scroll = box.scrollTop;
  hideTip();
  box.replaceChildren(el('div', { class: 'sheet' }, parts.flat(3).filter(Boolean)));
  if (wasOpen) $('details', box).open = true;
  box.scrollTop = scroll;
  for (const drawChart of charts) drawChart();
}

box.addEventListener('close', () => { openId = null; detail = null; hideTip(); });
box.addEventListener('click', (e) => { if (e.target === e.currentTarget) e.currentTarget.close(); });   // a tap outside
void tag;
