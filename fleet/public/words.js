// How the fleet page says things: times, durations, counts, and the buckets its charts are cut into.
import { el } from './charts.js';

export const clock = new Intl.DateTimeFormat(undefined, { hour: 'numeric', minute: '2-digit' });
export const hourOnly = new Intl.DateTimeFormat(undefined, { hour: 'numeric' });
export const weekday = new Intl.DateTimeFormat(undefined, { weekday: 'short' });
export const dayMonth = new Intl.DateTimeFormat(undefined, { day: 'numeric', month: 'short' });
export const month = new Intl.DateTimeFormat(undefined, { month: 'short' });
const dayMonthYear = new Intl.DateTimeFormat(undefined, { day: 'numeric', month: 'short', year: 'numeric' });
const midnight = (d) => new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime();

export const count = (n) => Math.round(n).toLocaleString();
// 5400 -> ["1.5", "h"]: a number and its unit, so the unit can be set smaller
export function span(seconds) {
  if (!seconds || seconds < 60) return ['0', 'h'];
  if (seconds < 3600) return [String(Math.round(seconds / 60)), 'min'];
  if (seconds < 360000) return [(seconds / 3600).toFixed(1).replace(/\.0$/, ''), 'h'];
  if (seconds < 36e6) return [Math.round(seconds / 3600).toLocaleString(), 'h'];
  return [`${(seconds / 3.6e6).toFixed(1)}K`, 'h'];
}
export const hours = (seconds) => span(seconds).join(' ');
export const big = (seconds) => { const [n, unit] = span(seconds); return [n, el('small', { text: unit })]; };
// hours on an axis or in a tooltip, where the unit is already said
export const asHours = (h, tick) => (tick ? (h >= 10 || Number.isInteger(h) ? count(h) : String(Math.round(h * 100) / 100)) : `${h >= 100 ? count(h) : h.toFixed(1).replace(/\.0$/, '')} h`);
export function ago(seconds) {
  if (seconds < 90) return 'just now';
  if (seconds < 3600) return `${Math.round(seconds / 60)} min ago`;
  if (seconds < 86400) return `${Math.round(seconds / 3600)} h ago`;
  const days = Math.round(seconds / 86400);
  return days === 1 ? 'yesterday' : `${days} days ago`;
}
export function when(at) {
  const d = new Date(at * 1000), days = Math.round((midnight(new Date()) - midnight(d)) / 86400e3);
  if (days === 0) return clock.format(d);
  if (days === 1) return `yesterday ${clock.format(d)}`;
  if (days < 7) return `${weekday.format(d)} ${clock.format(d)}`;
  return (d.getFullYear() === new Date().getFullYear() ? dayMonth : dayMonthYear).format(d);
}
export const day = (at) => { const d = new Date(at * 1000); return (d.getFullYear() === new Date().getFullYear() ? dayMonth : dayMonthYear).format(d); };
export const stamp = (at) => { const d = new Date(at * 1000); return `${weekday.format(d)} ${dayMonth.format(d)}, ${clock.format(d)}`; };
// 0.9962 -> "99.6%": a share close to all of it, never rounded up to 100% while something is missing
export const share = (part) => (part >= 1 ? '100%' : part >= 0.9995 ? '99.9%' : `${(Math.floor(part * 1000) / 10).toFixed(1)}%`);
export const signal = (rssi) => (rssi >= -60 ? 'Strong' : rssi >= -72 ? 'Good' : rssi >= -82 ? 'Weak' : 'Very weak');

// 0.9.42 against 0.9.5: by its numbers, not its letters
export function byVersion(a, b) {
  const x = String(a).split(/[.+_-]/), y = String(b).split(/[.+_-]/);
  for (let i = 0; i < Math.max(x.length, y.length); i++) {
    const p = Number(x[i] ?? 0), q = Number(y[i] ?? 0);
    if (Number.isNaN(p) || Number.isNaN(q)) { const c = String(x[i] ?? '').localeCompare(String(y[i] ?? '')); if (c) return c; } else if (p !== q) return p - q;
  }
  return 0;
}

// +12% against the stretch before, and whether that is good news
export function change(now, before, { goodUp = true } = {}) {
  if (!before && !now) return null;
  if (!before) return { text: 'new', dir: 'up', good: goodUp };
  const share = (now - before) / before, pct = Math.round(Math.abs(share) * 100);
  if (pct === 0) return { text: 'no change', dir: 'flat', good: null };
  return { text: `${pct > 999 ? '999+' : pct}%`, dir: share > 0 ? 'up' : 'down', good: share > 0 === goodUp };
}
export function delta(c, against) {
  if (!c) return el('span', { class: 'delta flat', text: '–' });
  const arrow = c.dir === 'up' ? '▲' : c.dir === 'down' ? '▼' : '';
  return el('span', { class: `delta ${c.good === null ? 'flat' : c.good ? 'good' : 'bad'}`, title: against }, arrow && el('i', { text: arrow, 'aria-hidden': 'true' }), c.text === 'new' ? 'new' : `${c.dir === 'up' ? 'up ' : c.dir === 'down' ? 'down ' : ''}${c.text}`);
}

// ---------- buckets: the stretches of time a chart is cut into ----------
// step: 'm30', 'h1', 'h3', 'h6', 'd' or 'w', by the viewer's own clock (days start at their midnight,
// weeks on their Monday).
export function buckets(from, to, step) {
  const size = Number(step.slice(1));
  const key = (ms) => {
    const d = new Date(ms), y = d.getFullYear(), m = d.getMonth(), date = d.getDate();
    if (step === 'w') return new Date(y, m, date - ((d.getDay() + 6) % 7)).getTime();
    if (step === 'd') return new Date(y, m, date).getTime();
    if (step[0] === 'm') return Math.floor(ms / (size * 60e3)) * size * 60e3;
    return new Date(y, m, date, Math.floor(d.getHours() / size) * size).getTime();
  };
  const next = (ms) => {
    const d = new Date(ms);
    if (step === 'w') d.setDate(d.getDate() + 7); else if (step === 'd') d.setDate(d.getDate() + 1);
    else if (step[0] === 'm') return ms + size * 60e3; else d.setHours(d.getHours() + size);
    return d.getTime();
  };
  const list = [], index = new Map(), days = (to - from) / 86400;
  for (let t = key(from * 1000); t < to * 1000 && list.length < 2000; t = next(t)) {
    const d = new Date(t), end = next(t), h = d.getHours();
    const title = step === 'w' ? `Week of ${dayMonth.format(d)}` : step === 'd' ? `${weekday.format(d)} ${dayMonth.format(d)}`
      : `${weekday.format(d)} ${dayMonth.format(d)}, ${clock.format(d)} to ${clock.format(new Date(end))}`;
    const tick = step === 'w' ? (d.getDate() <= 7 ? month.format(d) : '')
      : step === 'd' ? (days <= 31 ? (d.getDay() === 1 ? dayMonth.format(d) : '') : d.getDate() === 1 ? month.format(d) : '')
        : d.getMinutes() ? '' : days <= 1.5 ? (h % 3 ? '' : h === 0 ? weekday.format(d) : hourOnly.format(d)) : h === 0 ? weekday.format(d) : '';
    index.set(t, list.length);
    list.push({ t, end, title: end > to * 1000 ? `${title} · so far` : title, tick, partial: end > to * 1000 });
  }
  return { list, of: (seconds) => list[index.get(key(seconds * 1000))] };
}
