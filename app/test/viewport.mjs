import assert from 'node:assert/strict';
import { followViewport } from '../web/js/viewport.js';

function viewport(visual = true) {
  const win = new EventTarget(), doc = new EventTarget();
  let height, count = 0;
  const frames = [];
  win.innerHeight = 797;
  win.screen = { width: 390, height: 844 };
  win.navigator = { standalone: true };
  if (visual) win.visualViewport = Object.assign(new EventTarget(), {height: 785.8, scale: 1});
  win.requestAnimationFrame = callback => frames.push(callback);
  doc.documentElement = {style: {
    setProperty(key, value) { assert.equal(key, '--visible-h'); height = value; },
    getPropertyValue() { return height; }
  }};
  followViewport(win, doc, () => count++);
  return {win, doc, size: () => height, flush() {
    for (const f of frames.splice(0)) f();
    return count;
  }};
}

const {win, doc, size, flush} = viewport();
assert.equal(size(), '785px');
win.visualViewport.height = 844;
win.visualViewport.dispatchEvent(new Event('resize'));
win.dispatchEvent(new Event('resize'));
assert.equal(flush(), 1);
assert.equal(size(), '797px');
win.innerHeight = 844;
win.dispatchEvent(new Event('pageshow'));
flush();
assert.equal(size(), '844px');
win.visualViewport.scale = 2;
win.visualViewport.height = 422;
win.visualViewport.dispatchEvent(new Event('resize'));
flush();
assert.equal(size(), '844px');
doc.hidden = true;
win.visualViewport.scale = 1;
win.visualViewport.height = win.innerHeight = 0;
doc.dispatchEvent(new Event('visibilitychange'));
win.dispatchEvent(new Event('resize'));
flush();
assert.equal(size(), '844px');
doc.hidden = false;
win.visualViewport.height = win.innerHeight = 770;
doc.dispatchEvent(new Event('visibilitychange'));
flush();
assert.equal(size(), '770px');
win.innerHeight = 390;
win.dispatchEvent(new Event('orientationchange'));
flush();
assert.equal(size(), '390px');
const plain = viewport(false);
assert.equal(plain.size(), '797px');
plain.win.innerHeight = 667;
plain.win.dispatchEvent(new Event('resize'));
plain.flush();
assert.equal(plain.size(), '667px');
console.log('Viewport fits the visible window on launch, resize, resume, zoom and rotation.');
