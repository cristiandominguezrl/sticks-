// The fleet page's charts, drawn as SVG and plain HTML: no library, nothing fetched. Every name and
// number goes in as text. Colors come from style.css by name (var(--...)), so they live in one place.

const NS = 'http://www.w3.org/2000/svg';

export function el(tag, props = {}, ...kids) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (v === null || v === undefined || v === false) continue;
    if (k === 'class') node.className = v;
    else if (k === 'text') node.textContent = v;
    else if (k === 'style') node.style.cssText = v;
    else if (k.startsWith('on')) node.addEventListener(k.slice(2), v);
    else node.setAttribute(k, v === true ? '' : v);
  }
  for (const kid of kids.flat(3)) if (kid !== null && kid !== undefined && kid !== false) node.append(kid);
  return node;
}
function svg(tag, attrs = {}, ...kids) {
  const node = document.createElementNS(NS, tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === null || v === undefined || v === false) continue;
    if (k === 'text') node.textContent = v;
    else if (k === 'style') node.style.cssText = v;
    else node.setAttribute(k, v);
  }
  for (const kid of kids.flat(3)) if (kid) node.append(kid);
  return node;
}

// ---------- the one tooltip ----------
// Values lead, names follow; each row is keyed with a short stroke of its series' color.
let tip = null;
export function showTip(x, y, title, rows = [], foot = '') {
  if (!tip) tip = el('div', { id: 'tip', role: 'status' });
  const layer = document.querySelector('dialog[open]') || document.body;         // an open dialog sits above everything outside it
  if (tip.parentNode !== layer) layer.append(tip);
  tip.replaceChildren(
    el('b', { class: 'tip-title', text: title }),
    ...rows.map((r) => el('div', { class: 'tip-row' }, r.color ? el('i', { style: `background:${r.color}` }) : el('i', { class: 'none' }), el('span', { text: r.name }), el('b', { class: 'num', text: r.value }))),
    ...(foot ? [el('small', { text: foot })] : []));
  tip.hidden = false;
  const w = tip.offsetWidth, h = tip.offsetHeight;
  const left = x + 16 + w > innerWidth - 8 ? x - 16 - w : x + 16, top = y + 16 + h > innerHeight - 8 ? y - 12 - h : y + 16;
  tip.style.left = `${Math.max(8, left)}px`;
  tip.style.top = `${Math.max(8, top)}px`;
}
export function hideTip() { if (tip) tip.hidden = true; }
// The same details on hover and on keyboard focus.
export function tips(node, make) {
  const at = (e) => { const t = make(); if (t) showTip(e.clientX, e.clientY, t.title, t.rows, t.foot); };
  node.addEventListener('pointermove', at);
  node.addEventListener('pointerleave', hideTip);
  node.addEventListener('focus', () => { const r = node.getBoundingClientRect(), t = make(); if (t) showTip(r.left + r.width / 2, r.top + r.height / 2, t.title, t.rows, t.foot); });
  node.addEventListener('blur', hideTip);
  return node;
}

// ---------- scales ----------
// A round number at or above `max`, and the steps up to it: 0, 500, 1,000.
export function steps(max, count = 2, whole = false) {
  if (!(max > 0)) return [0, 1];
  const rough = max / count, pow = 10 ** Math.floor(Math.log10(rough));
  let unit = [1, 2, 2.5, 5, 10].find((u) => u * pow >= rough) * pow;
  if (whole) unit = Math.max(1, Math.ceil(unit));              // things that are counted have no halves
  const out = [];
  for (let v = 0; v < max + unit * 0.999; v += unit) out.push(Math.round(v * 1e6) / 1e6);
  return out;
}

// ---------- panels over time ----------
// One or more panels stacked on a shared row of buckets (hours, days, classes), each with its own
// scale: never two scales in one panel. One crosshair runs through them all, and one tooltip gives
// every series at that bucket.
//   buckets: [{ title, tick?, partial? }]   title names the bucket in the tooltip; tick labels the axis
//                                           under it; partial: not over yet, so its bars are drawn lighter
//   panels:  [{ title, note?, kind: 'bars' | 'line', height, series: [{ name, color, values }], format,
//              whole?: the scale counts things, so no halves on it,
//              ticks?: [low, ..., high] to set the scale by hand (bars start at 0; a line may not),
//              ref?: { value, label, below? } }]
export function plot(host, { buckets, panels, label }) {
  const draw = () => {
    const width = Math.max(240, Math.floor(host.clientWidth)), left = 46, right = 10, plotW = width - left - right, n = buckets.length, band = plotW / Math.max(1, n);
    const heads = 22, axis = 22, gap = 14;
    const total = panels.reduce((t, p) => t + heads + p.height + gap, 0) - gap + axis;
    const root = svg('svg', { width, height: total, viewBox: `0 0 ${width} ${total}`, role: 'img', 'aria-label': label, tabindex: 0, class: 'plot' });
    let y = 0;
    const marks = [];                                        // per panel: what to light up at a bucket
    for (const p of panels) {
      const top = y + heads, bottom = top + p.height;
      const sums = buckets.map((_, i) => (p.kind === 'bars' ? p.series.reduce((t, s) => t + (s.values[i] || 0), 0) : Math.max(...p.series.map((s) => s.values[i] ?? 0))));
      const ticks = p.ticks || steps(Math.max(p.ref ? p.ref.value : 0, ...sums), p.height >= 150 ? 4 : 2, p.whole), min = ticks[0], max = ticks.at(-1);
      const py = (v) => bottom - ((Math.max(min, Math.min(max, v)) - min) / (max - min)) * p.height;
      root.append(svg('text', { x: 0, y: y + 13, class: 'p-title', text: p.title }), p.note && svg('text', { x: width - right, y: y + 13, class: 'p-note', 'text-anchor': 'end', text: p.note }));
      for (const t of ticks) {
        root.append(svg('line', { x1: left, x2: width - right, y1: py(t), y2: py(t), class: t === min ? 'base' : 'rule' }),
          svg('text', { x: left - 8, y: py(t) + 4, class: 'tick', 'text-anchor': 'end', text: p.format(t, true) }));
      }
      if (p.kind === 'bars') {
        const w = Math.max(1, Math.min(24, band - (band > 8 ? 3 : band > 3 ? 1 : 0))), split = w >= 4 ? 2 : 0;
        for (let i = 0; i < n; i++) {
          let base = bottom;
          const x = left + i * band + (band - w) / 2, live = p.series.filter((s) => (s.values[i] || 0) > 0);
          live.forEach((s, k) => {
            const h = (s.values[i] / max) * p.height, tall = Math.max(0.75, h - (k < live.length - 1 && h > 3 ? split : 0)), yTop = base - h;
            const r = k === live.length - 1 ? Math.min(4, w / 2, tall) : 0;      // only the data end is rounded
            root.append(svg('path', { d: `M${x},${yTop + tall}V${yTop + r}q0,${-r} ${r},${-r}h${w - 2 * r}q${r},0 ${r},${r}V${yTop + tall}Z`, style: `fill:${s.color}`, opacity: buckets[i].partial ? 0.45 : null }));
            base -= h;
          });
        }
      } else {
        for (const s of p.series) {
          const runs = [];
          let run = [];
          s.values.forEach((v, i) => { if (v === null || v === undefined) { if (run.length) runs.push(run); run = []; } else run.push([left + (i + 0.5) * band, py(v)]); });
          if (run.length) runs.push(run);
          for (const pts of runs) {
            const d = pts.map(([px, pv], i) => `${i ? 'L' : 'M'}${px.toFixed(1)},${pv.toFixed(1)}`).join('');
            if (s.wash !== false) root.append(svg('path', { d: `${d}L${pts.at(-1)[0].toFixed(1)},${bottom}L${pts[0][0].toFixed(1)},${bottom}Z`, style: `fill:${s.color}`, opacity: 0.1 }));
            root.append(svg('path', { d, fill: 'none', style: `stroke:${s.color}`, 'stroke-width': 2, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' }));
          }
          const last = runs.at(-1)?.at(-1);
          if (last) root.append(svg('circle', { cx: last[0], cy: last[1], r: 4, style: `fill:${s.color}`, class: 'ring' }));
        }
      }
      if (p.ref) {
        root.append(svg('line', { x1: left, x2: width - right, y1: py(p.ref.value), y2: py(p.ref.value), class: 'ref' }),
          svg('text', { x: width - right, y: py(p.ref.value) + (p.ref.below ? 13 : -5), class: 'tick', 'text-anchor': 'end', text: p.ref.label }));
      }
      const dots = p.kind === 'line' ? p.series.map((s) => root.appendChild(svg('circle', { r: 4, style: `fill:${s.color}`, class: 'ring', visibility: 'hidden' }))) : [];
      marks.push({ p, py, dots });
      y = bottom + gap;
    }
    // the axis under the last panel: as many labels as fit, evenly thinned
    const axisY = y - gap, named = buckets.map((b, i) => [b.tick, i]).filter(([t]) => t), keep = Math.max(1, Math.ceil(named.length / Math.max(2, Math.floor(plotW / 62))));
    named.forEach(([t, i], k) => {
      if (k % keep) return;
      const x = left + (i + (panels[0].kind === 'bars' && band > 30 ? 0.5 : 0)) * band;
      root.append(svg('text', { x: Math.min(width - right - 4, Math.max(left, x)), y: axisY + 16, class: 'tick', 'text-anchor': band > 30 && panels[0].kind === 'bars' ? 'middle' : 'start', text: t }));
      if (!(band > 30 && panels[0].kind === 'bars')) root.append(svg('line', { x1: x, x2: x, y1: axisY, y2: axisY + 4, class: 'base' }));
    });

    // the crosshair finds the bucket; the reader never has to land on a mark
    const cross = svg('rect', { y: heads, width: Math.max(1, band), height: axisY - heads, class: 'cross', visibility: 'hidden' });
    root.prepend(cross);
    let at = -1;
    const show = (i, cx, cy) => {
      at = Math.max(0, Math.min(n - 1, i));
      cross.setAttribute('x', left + at * band);
      cross.setAttribute('visibility', 'visible');
      const rows = [];
      for (const m of marks) {
        m.p.series.forEach((s, k) => {
          const v = s.values[at];
          if (m.dots[k]) { m.dots[k].setAttribute('visibility', v === null || v === undefined ? 'hidden' : 'visible'); if (v !== null && v !== undefined) { m.dots[k].setAttribute('cx', left + (at + 0.5) * band); m.dots[k].setAttribute('cy', m.py(v)); } }
          if (v !== null && v !== undefined && (m.p.kind === 'line' || v > 0 || m.p.series.length === 1)) rows.push({ color: s.color, name: s.name, value: m.p.format(v) });
        });
        if (m.p.kind === 'bars' && m.p.series.length > 1) rows.push({ name: `${m.p.title}, all`, value: m.p.format(m.p.series.reduce((t, s) => t + (s.values[at] || 0), 0)) });
      }
      const box = root.getBoundingClientRect();
      showTip(cx ?? box.left + left + (at + 0.5) * band, cy ?? box.top + heads + 10, buckets[at].title, rows);
    };
    const hide = () => { at = -1; cross.setAttribute('visibility', 'hidden'); for (const m of marks) for (const d of m.dots) d.setAttribute('visibility', 'hidden'); hideTip(); };
    root.addEventListener('pointermove', (e) => { const box = root.getBoundingClientRect(), i = Math.floor((e.clientX - box.left - left) / band); if (i < 0 || i >= n) hide(); else show(i, e.clientX, e.clientY); });
    root.addEventListener('pointerleave', hide);
    root.addEventListener('blur', hide);
    root.addEventListener('focus', () => { if (root.matches(':focus-visible')) show(n - 1); });
    root.addEventListener('keydown', (e) => {
      if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') { e.preventDefault(); show((at < 0 ? n - 1 : at) + (e.key === 'ArrowLeft' ? -1 : 1)); }
      if (e.key === 'Escape') hide();
    });
    host.replaceChildren(root);
  };
  draw();
  watch(host, draw);
}

// Redraw when the space changes, and only then.
const sizes = new WeakMap();
const observer = typeof ResizeObserver === 'undefined' ? null : new ResizeObserver((entries) => {
  for (const e of entries) {
    const w = Math.floor(e.contentRect.width), known = sizes.get(e.target);
    if (known && known.w !== w && w > 0) { known.w = w; known.draw(); }
  }
});
function watch(host, draw) {
  const known = sizes.get(host);
  if (known) { known.draw = draw; known.w = Math.floor(host.clientWidth); return; }
  sizes.set(host, { w: Math.floor(host.clientWidth), draw });
  if (observer) observer.observe(host);
}

// ---------- a trend in a tile ----------
export function spark(values, { color = 'var(--ink-3)', w = 96, h = 30 } = {}) {
  const max = Math.max(...values, 0) || 1, n = values.length;
  if (n < 2) return svg('svg', { width: w, height: h, 'aria-hidden': 'true' });
  const pts = values.map((v, i) => [2 + (i / (n - 1)) * (w - 8), h - 4 - (v / max) * (h - 9)]);
  const d = pts.map(([x, y], i) => `${i ? 'L' : 'M'}${x.toFixed(1)},${y.toFixed(1)}`).join('');
  return svg('svg', { width: w, height: h, viewBox: `0 0 ${w} ${h}`, 'aria-hidden': 'true', class: 'spark' },
    svg('path', { d: `${d}L${pts.at(-1)[0]},${h}L${pts[0][0]},${h}Z`, style: `fill:${color}`, opacity: 0.12 }),
    svg('path', { d, fill: 'none', style: `stroke:${color}`, 'stroke-width': 1.75, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' }),
    svg('circle', { cx: pts.at(-1)[0], cy: pts.at(-1)[1], r: 3, style: `fill:${color}`, class: 'ring' }));
}

// ---------- ranked bars: a name, a bar and one number a row ----------
//   rows: [{ name, tag?, sub?, value, color?, end?, tip?, onclick? }]   end: a second fact after the number
export function rank(rows, { format, color = 'var(--count)', max = Math.max(...rows.map((r) => r.value), 0) || 1 } = {}) {
  return el('ol', { class: 'rank' }, rows.map((r) => {
    const inner = [
      el('span', { class: 'rk-name' }, el('span', { text: r.name }), r.tag && el('em', { text: r.tag }), r.sub && el('small', { text: r.sub })),
      el('span', { class: 'rk-bar' }, el('i', { style: `width:${Math.max(r.value > 0 ? 1.5 : 0, (r.value / max) * 100).toFixed(1)}%;background:${r.color || color}` })),
      el('b', { class: 'num', text: format(r.value) }),
      r.end !== undefined && el('span', { class: 'rk-end num' }, r.end),
    ];
    const kind = r.end !== undefined ? 'rk rk4' : 'rk';
    const row = r.onclick ? el('button', { class: kind, onclick: r.onclick }, inner) : el('div', { class: kind }, inner);
    if (r.tip) tips(row, r.tip);
    return el('li', {}, row);
  }));
}

// ---------- a grid of cells, more is brighter ----------
//   rows: row names ('' for none); cols: how many; ticks(c): the name over a column; value(r, c) from 0
//   up, or null for no data; title(r, c); format(v)
export function heat({ rows, cols, value, title, format, ticks, label, name = 'Lit' }) {
  let max = 0;
  for (let r = 0; r < rows.length; r++) for (let c = 0; c < cols; c++) max = Math.max(max, value(r, c) || 0);
  const grid = el('div', { class: 'heat', role: 'img', 'aria-label': label, style: `grid-template-columns:auto repeat(${cols}, 1fr)` });
  grid.append(el('small'));
  for (let c = 0; c < cols; c++) grid.append(el('small', { class: 'h-col', text: ticks(c) || '' }));
  rows.forEach((row, r) => {
    grid.append(el('small', { class: 'h-row', text: row }));
    for (let c = 0; c < cols; c++) {
      const v = value(r, c), share = v && max ? Math.sqrt(v / max) : 0;       // the root, so a quiet hour still shows
      const cell = el('i', { class: v === null ? 'none' : '', style: v ? `background:color-mix(in oklab, var(--heat-hi) ${(8 + share * 92).toFixed(0)}%, var(--heat-lo))` : '' });
      grid.append(tips(cell, () => ({ title: title(r, c), rows: [{ color: 'var(--lit)', name, value: v === null ? 'No data' : format(v) }] })));
    }
  });
  return el('div', {}, grid,
    el('div', { class: 'h-scale' }, el('span', { text: 'Less' }), el('i'), el('span', { text: `More · ${format(max)}` })));
}

// ---------- a chart's numbers as a table ----------
export function table(heads, rows) {
  return el('div', { class: 'tview', tabindex: 0 }, el('table', {},
    el('thead', {}, el('tr', {}, heads.map((h, i) => el('th', { class: i ? 'num' : '', text: h })))),
    el('tbody', {}, rows.map((r) => el('tr', {}, r.map((c, i) => el('td', { class: i ? 'num' : '', text: c })))))));
}
