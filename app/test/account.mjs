// Run on Node: the answer about the three colors, taps nobody meant, and what the button after them
// says in a browser and in the iPhone app.
import assert from 'node:assert/strict';

// what store.js looks at as it loads
const noop = () => {};
globalThis.document = { addEventListener: noop, documentElement: { dataset: { build: 'dev' } } };
globalThis.window = { addEventListener: noop, matchMedia: () => ({ matches: false }) };
globalThis.localStorage = { getItem: () => null, setItem: noop };
globalThis.location = { host: 'localhost', protocol: 'http:' };
const { onward, asCode, stray } = await import('../web/js/account.js');

assert.equal(onward({}), 'Continue on sticks.party');
assert.equal(onward({ webkit: {} }), 'Continue on sticks.party');
assert.equal(onward({ webkit: { messageHandlers: { other: {} } } }), 'Continue on sticks.party');   // another app's browser
assert.equal(onward({ webkit: { messageHandlers: { sticks: { postMessage: noop } } } }), 'Continue');

assert.equal(asCode([5, 1, 2]), '215');                          // asked from the top, sent from the bottom
const opened = { at: 1000, color: null }, red = { at: 1000, color: 0 };
assert.equal(stray({ at: 1200, color: 3 }, opened), true);       // the tap that picked the stick, twice
assert.equal(stray({ at: 1600, color: 3 }, opened), false);
assert.equal(stray({ at: 1200, color: 0 }, red), true);          // one color, twice
assert.equal(stray({ at: 1200, color: 3 }, red), false);         // two colors, fast
assert.equal(stray({ at: 1800, color: 0 }, red), false);         // the same color again, meant
console.log('account: ok');
process.exit(0);                  // store.js leaves a timer running
