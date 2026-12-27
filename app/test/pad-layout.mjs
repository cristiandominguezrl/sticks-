// Pure Node fixtures. No hardware, networking, browser or real saved preferences.
import assert from 'node:assert/strict';

const key = 'sticks.live.padOrder';
const data = new Map();
let full = false;
globalThis.localStorage = {
  getItem: name => data.get(name) ?? null,
  setItem: (name, value) => {
    assert.equal(name, key);
    if (full) throw Error('Quota');
    data.set(name, value);
  }
};
const load = name => import('../web/js/pad-layout.js?' + name);
const all = ['charge', 'fire', 'storm', 'comet', 'black', 'sides', 'blind', 'kick'];
const hits = [...all, 'run', 'wave', 'burst', 'pop']
  .map(id => ({id, title:id, hold:['charge','storm','black','sides','blind'].includes(id)}));
const ids = (module, list=hits) => module.chosenPads(list).map(h=>h.id);

const layout = await load('initial');
assert.deepEqual(ids(layout), all, 'every pad shows');
assert.deepEqual(ids(layout, hits.toReversed()), all);
assert.deepEqual(ids(layout, hits.slice(0,4)), all.slice(0,4));
assert.deepEqual(ids(layout, null), []);
assert.deepEqual(ids(layout, [hits[0],hits[0]]), ['charge']);
data.set(key, JSON.stringify(['kick','charge']));
assert.deepEqual(ids(await load('saved')), all, 'an order saved by the old arranging screen is not used');
data.set(key, 'invalid');
assert.deepEqual(ids(await load('broken')), all);
console.log('PASS · All eight pads in one order, whatever was saved before.');
