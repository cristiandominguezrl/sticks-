// Run on Node: what the button after the three colors says, in a browser and in the iPhone app.
import assert from 'node:assert/strict';

// what store.js looks at as it loads
const noop = () => {};
globalThis.document = { addEventListener: noop, documentElement: { dataset: { build: 'dev' } } };
globalThis.window = { addEventListener: noop, matchMedia: () => ({ matches: false }) };
globalThis.localStorage = { getItem: () => null, setItem: noop };
globalThis.location = { host: 'localhost', protocol: 'http:' };
const { onward } = await import('../web/js/account.js');

assert.equal(onward({}), 'Continue on sticks.party');
assert.equal(onward({ webkit: {} }), 'Continue on sticks.party');
assert.equal(onward({ webkit: { messageHandlers: { other: {} } } }), 'Continue on sticks.party');   // another app's browser
assert.equal(onward({ webkit: { messageHandlers: { sticks: { postMessage: noop } } } }), 'Continue');
console.log('account: ok');
process.exit(0);                  // store.js leaves a timer running
