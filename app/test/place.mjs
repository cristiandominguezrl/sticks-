// Run on Node: a screen keeps its place while it is redrawn (js/place.js), on a made-up page.
import assert from 'node:assert/strict';
import { keepPlace } from '../web/js/place.js';

// A screen 600 tall: a note (hidden at first), ten rows of 60 and a last block of 300.
function page(scrollTop) {
  const el = { hidden: false, clientHeight: 600, scrollTop, getBoundingClientRect: () => ({ top: 50 }) };
  const part = (height, id, roll) => {
    const p = { height, dataset: id ? { id } : {}, isConnected: true, children: [], matches: () => !!roll, get offsetHeight() { return tall(p); } };
    p.getBoundingClientRect = () => { const top = 50 + where(p) - el.scrollTop; return { top, height: tall(p), bottom: top + tall(p) }; };
    return p;
  };
  const tall = (p) => (p.children.length ? p.children.reduce((n, c) => n + c.height, 0) : p.height);
  const flat = () => el.children.flatMap((c) => (c.children.length ? c.children : [c]));
  const where = (p) => { let y = 0; for (const c of flat()) { if (c === p || p.children.includes(c)) return y; y += c.height; } return y; };
  const note = part(0), roll = part(0, '', true), end = part(300);
  roll.children = Array.from({ length: 10 }, (_, i) => part(60, `s${i}`));
  el.children = [note, roll, end];
  el.querySelector = (q) => roll.children.find((c) => q.includes(`"${c.dataset.id}"`)) || null;
  Object.defineProperty(el, 'scrollHeight', { get: () => flat().reduce((n, c) => n + c.height, 0) });
  return { el, note, roll, part };
}
const seen = (r, el) => r.getBoundingClientRect().top - el.getBoundingClientRect().top;

{ // at the end, a note above and a row that wraps: the end stays in view
  const { el, note, roll } = page(300);
  keepPlace(el, () => { note.height = 204; roll.children[6].height = 75; });
  assert.equal(el.scrollTop, 300 + 219);
}
{ // in the middle: the first row in view stays where it is, also when the note goes again
  const { el, note, roll } = page(130), row = roll.children[2], was = seen(row, el);
  keepPlace(el, () => { note.height = 204; });
  assert.equal(seen(row, el), was);
  keepPlace(el, () => { note.height = 0; });
  assert.equal(el.scrollTop, 130);
}
{ // and when the list is made anew
  const { el, note, roll, part } = page(130), was = seen(roll.children[2], el);
  keepPlace(el, () => { note.height = 100; for (const r of roll.children) r.isConnected = false; roll.children = roll.children.map((r) => part(60, r.dataset.id)); });
  assert.equal(seen(roll.children[2], el), was);
}
{ // at the top the note is meant to be seen, and a screen that is not shown is left alone
  const { el, note } = page(0);
  assert.equal(keepPlace(el, () => { note.height = 204; return 'drawn'; }), 'drawn');
  assert.equal(el.scrollTop, 0);
  const other = page(130);
  other.el.hidden = true;
  keepPlace(other.el, () => { other.note.height = 204; });
  assert.equal(other.el.scrollTop, 130);
}
console.log('place: ok');
