// Control from afar (AIL-371).
//
// The iPhone app can run this page when the phone is not on the sticks' Wi-Fi: what the page
// sends then travels through the relay on sticks.party to a linked stick, and the stick's
// answers come back the same way. A stick takes less from afar than at home (docs/interface.md,
// "Control from afar"): on and off, effect, color, brightness, speed and the other settings of
// the light, "same as the others", a saved look, and stopping a song. Everything else needs the phone at home, and the page says
// so instead of offering it (the rules that hide things are in css/ios.css, under "From afar").
const native = (typeof window !== 'undefined' && window.SticksNative) || {};
/** This page runs from afar now. */
export const far = native.far === true;
if (typeof document !== 'undefined') {
  if (far) document.documentElement.dataset.far = '';
}

const TAKEN = new Set(['set', 'global', 'match', 'useGroup', 'recall', 'hello', 'pong']);
// sent by the page itself and not by a tap: nothing to say when they are held back
const QUIET = new Set(['count', 'sweep', 'test', 'sync-check', 'seen', 'ping']);
export const NEEDS_HOME = "That isn't available during Remote Control. Join the same Wi-Fi as your sticks.";
/** Whether a stick takes this message from afar. */
export const farTakes = (m) => TAKEN.has(m.t) || (m.t === 'show' && m.stop === true && m.song == null);
/** Whether to say nothing when a message is held back. */
export const farQuiet = (m) => QUIET.has(m.t);
/** This phone's public keys and its label, from the iPhone app; null in a browser. They go with the answer
 *  to a stick's three colors, and the stick then lets this phone in from anywhere. */
export const phone = native.phone || null;
/** Hands what the stick answered to the app: `answer` is {id, sign, agree, phone}, or {error}. */
export function letIn(stick, answer) {
  if (!phone || !answer) return;
  try { window.webkit.messageHandlers.sticks.postMessage({ letIn: answer, stick }); } catch (e) { /* not in the app */ }
}
