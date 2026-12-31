// Guided troubleshooting and the illustrated status guide share one screen.
import { light, lightIndex, signalSteps } from './guide.js';
export { LIGHTS } from './guide.js';

const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));

const tagOf = (id) => String(id || '').slice(-4).toUpperCase();
// A stick's setup network: "Setup Stick 5", or "Setup new stick 548C" for a stick with no number yet.
const apOf = (stick) => (stick.num ? `Setup Stick ${stick.num}` : `Setup new stick ${tagOf(stick.id)}`);
const plural = (n, one, many) => (n === 1 ? one : many);
// Actions that change what the sticks show wait while a show from the computer plays.
const WAITS = ['identify', 'sweep', 'sync-on', 'lights-on'];

// Every step returns { title, lines?, checks?, html?, acts? }.
// An act is { label, to } (go to a step), { label, run } (an action in the app) or both;
// `main: true` draws it as the main button, `pic` puts a light picture on it.
export const STEPS = {
  home({ S, store }) {
    const off = S.sticks.filter((s) => !s.online).length;
    const on = store.online().length;
    return {
      title: 'Help',
      lines: [S.net.lost ? 'The app lost its connection to the sticks.' : `${on} of ${S.expected} sticks online on ${S.net.ssid || 'this network'}.`,
        ...(S.show.on ? ['A light show from Sticks! Composer is playing, so the controls in the app that change what the sticks show are paused until it ends.'] : [])],
      topics: [
        { to: 'missing', label: 'A stick is not showing up', hint: off ? `${off} not responding` : '', bad: off > 0 },
        { to: 'app', label: 'The app cannot reach the sticks', hint: S.net.lost ? 'Lost connection' : '', bad: S.net.lost },
        { to: 'wifi', label: 'New place or new Wi-Fi', hint: `${(S.net.saved || []).length} saved` },
        { to: 'order', label: 'Out of step or in the wrong order', hint: S.sync ? '' : 'Sync is off', bad: !S.sync },
        { to: 'strip', label: 'Part of a strip is dark or wrong', hint: '' },
        { to: 'check', label: 'Check before a show', hint: '' },
        { to: 'button', label: 'The button on the stick', hint: '' },
      ],
    };
  },

  // ----- a stick is missing -----

  missing({ S }) {
    const off = S.sticks.filter((s) => !s.online);
    if (!off.length) {
      return {
        title: 'All listed sticks are online',
        lines: ['If another stick is missing, check that it’s in the selected group and on the same Wi-Fi as your phone.'],
        acts: [{ label: 'Find an unlisted stick', to: 'm-light', pick: '' , main: true }],
      };
    }
    return {
      title: 'Which stick?',
      acts: [...off.map((s) => ({ label: `${s.num} · ${s.name}`, to: 'm-light', pick: s.id, main: true })), { label: 'One that is not in the list', to: 'm-light', pick: '' }],
    };
  },
  'm-light'({ stick }) {
    if (stick && stick.online) return { title: `${stick.name} answers again`, lines: ['It is back on the Wi-Fi.'], acts: [{ label: 'Flash it', run: 'identify', main: true }, { label: 'All topics', to: 'home' }] };
    return {
      title: `What is ${stick ? stick.name : 'the stick'} showing?`,
      lines: ['Choose the closest match.'],
      acts: [
        { label: 'Dark', to: 'm-dark', pic: 'dark' },
        { label: 'Cyan pulse at the base', to: 'm-cyan', pic: 'joining' },
        { label: 'Yellow light moving up', to: 'm-setup', pic: 'setup' },
        { label: 'Two red pulses at the base', to: 'signal-failed', pic: 'failed' },
        { label: 'Its normal effect', to: 'm-effect', pic: 'effect' },
      ],
    };
  },
  'm-dark'() {
    return {
      title: 'No light at all',
      lines: ['Check that the lights are on in Effects. A stick can also go dark briefly during a restart.'],
      checks: ['Press the power button on the battery and check the charge.', 'Check that the USB cable is plugged in firmly at both ends.'],
      acts: [{ label: 'It lights now', to: 'm-light', main: true }, { label: 'Still dark', to: 'm-dead' }],
    };
  },
  'm-dead'() {
    return {
      title: 'Still dark',
      checks: ['Try a battery and cable that work on another stick', 'If it stays dark on good power, look at the three solder joints on the board: red wire to 5V, white to G, green to 32'],
      acts: [{ label: 'It lights now', to: 'm-light', main: true }, { label: 'All topics', to: 'home' }],
    };
  },
  'm-cyan'({ S }) {
    return {
      title: 'Looking for Wi-Fi',
      lines: [`Give it a moment to find ${S.net.ssid || 'a saved network'}. A cyan comet means it joined Wi-Fi or started Away Wi-Fi.`, 'If the base pulses red twice and yellow moves up the stick, it’s ready for setup.'],
      acts: [{ label: 'Look again', run: 'search', main: true }, { label: 'It turned yellow', to: 'm-setup' }, { label: 'Still cyan after a minute', to: 'm-restart' }],
    };
  },
  'm-restart'() {
    return {
      title: 'Restart it',
      checks: ['Unplug the stick', 'Wait 3 seconds', 'Plug it back in'],
      acts: [{ label: 'Done, what is it showing now?', to: 'm-light', main: true }],
    };
  },
  'm-effect'({ S }) {
    return {
      title: 'Playing on its own',
      lines: [
        `A stick can keep playing after a connection drops. At startup it can also resume its saved effect after about 90 seconds of searching. Check whether your phone joined ${S.net.ssid || 'the same Wi-Fi'} or ${S.net.own?.ssid || 'Away Wi-Fi'}.`,
        'If it stands far from the router, move it closer first and restart it.',
      ],
      acts: [{ label: 'Give it this Wi-Fi', to: 'm-setup', main: true }, { label: 'Restart it instead', to: 'm-restart' }],
    };
  },
  'm-setup'({ S, stick }) {
    const k = S.pending.length;
    const ap = stick ? apOf(stick) : 'the stick’s setup network';
    if (k && !S.net.lost) {
      return {
        title: k === 1 ? 'It is asking to join' : `${k} sticks are asking to join`,
        lines: [`${plural(k, 'A stick', 'Sticks')} without Wi-Fi ${plural(k, 'is', 'are')} calling nearby. Adding ${plural(k, 'it', 'them')} hands over the login for ${S.net.ssid || 'this network'}.`],
        acts: [{ label: k === 1 ? 'Add it' : `Add all ${k}`, run: 'adopt', main: true }, { label: 'Look again', run: 'search' }, { label: 'Nothing happens', to: 'm-hand' }],
      };
    }
    return {
      title: 'Reconnect to Wi-Fi',
      lines: [
        'If you see a yellow light moving up the stick, tap Look again. When the stick appears, tap Add to share Wi-Fi with it.',
        `If the stick doesn’t appear, connect your phone to ${ap} to set it up manually.`,
      ],
      acts: [{ label: 'Look again', run: 'search', main: true }, { label: 'Set up manually', to: 'm-hand' }],
    };
  },
  'm-hand'({ S, stick }) {
    const ap = stick ? apOf(stick) : '“Setup Stick” and its number, or “Setup new stick” and four characters';
    return {
      title: 'Set up manually',
      lines: ['Switch to Wi-Fi settings on your phone to connect directly to the stick.'],
      checks: [
        `In the phone's Wi-Fi settings, join ${ap}. It has no password`,
        'The setup page opens by itself. If not, open any web address',
        'Choose the Wi-Fi and type its password. The stick tests it and says if it is wrong',
        `Join ${S.net.ssid || 'the Wi-Fi'} again on the phone and open ${S.net.address || 'the app'}`,
      ],
      acts: [{ label: 'All topics', to: 'home' }],
    };
  },

  // ----- the app cannot reach the sticks -----

  app({ S, store }) {
    const on = store.online().length;
    return {
      title: S.net.lost ? 'Connection lost' : `${on} of ${S.expected} connected`,
      lines: [S.net.lost ? 'The app will keep trying while you check your phone.' : 'If the connection keeps dropping, check your phone’s network settings.'],
      checks: [
        `Wi-Fi is on and joined to ${S.net.ssid || 'the same network as the sticks'}`,
        'If your phone warns that the network has no internet, choose to stay on Wi-Fi.',
      ],
      acts: [{ label: 'Try again', run: 'search', main: true }, { label: 'Phone is fine, sticks show their effect', to: 'a-address' }, { label: 'Sticks show yellow or cyan', to: 'm-light', pick: '' }],
    };
  },
  'a-address'({ S }) {
    const ips = S.sticks.filter((s) => s.ip).slice(0, 6);
    return {
      title: 'Open a stick by its number address',
      lines: [`The name ${S.net.address || 'sticks.local'} does not work on every phone or router. Every stick also serves the app at its own address:`],
      html: ips.length ? `<ul class="help-ips">${ips.map((s) => `<li><span>${s.num}</span><span>http://${esc(s.ip)}</span></li>`).join('')}</ul>` : '<p class="plain dim">No addresses known yet. A router\'s device list shows them as "sticks-xxxx".</p>',
      acts: [{ label: 'None of them open', to: 'a-isolated', main: true }, { label: 'All topics', to: 'home' }],
    };
  },
  'a-isolated'() {
    return {
      title: 'The Wi-Fi may keep devices apart',
      lines: ['Guest networks often stop devices from talking to each other. Then no phone on it can reach the sticks, and the sticks cannot keep in step.', 'Use another network, or a phone hotspot. The sticks need 2.4 GHz: on an iPhone hotspot, switch on "Maximize Compatibility".'],
      acts: [{ label: 'Move the sticks to another Wi-Fi', to: 'wifi', main: true }],
    };
  },

  // ----- another Wi-Fi -----

  wifi({ S, store }) {
    const on = store.online().length, saved = S.net.saved || [];
    const reach = on > 0 && !S.net.lost;
    return {
      title: 'New place or new Wi-Fi',
      lines: [
        reach ? `The app can reach ${on} ${plural(on, 'stick', 'sticks')} now, so a new Wi-Fi can be saved on ${plural(on, 'it', 'them')} from here, before you leave.` : 'The app cannot reach the sticks right now, so a new Wi-Fi has to be given to one stick through its setup network.',
        saved.length ? `Saved on the sticks: ${saved.join(', ')}. When a stick starts it joins whichever of these is in range.` : 'No Wi-Fi is saved besides the one in use.',
      ],
      acts: reach ? [{ label: 'Add or change Wi-Fi', run: 'wifi-add', main: true }, { label: 'The sticks are already at the new place', to: 'w-there' }]
        : [{ label: 'Set up at the new place', to: 'w-there', main: true }, { label: 'Try the connection again', run: 'search' }],
    };
  },
  'w-there'() {
    return {
      title: 'At the new place',
      lines: ['If the sticks started Away Wi-Fi, join it on your phone. If you see a rising yellow light, set up one stick first. It can share the new Wi-Fi with the others.'],
      checks: [
        'In the phone\'s Wi-Fi settings, join one stick\'s network, Setup Stick and its number (such as Setup Stick 5)',
        'On the page that opens, choose the Wi-Fi and type its password. A wrong password is reported there',
        'Put the phone on that Wi-Fi and open the app',
        'The other sticks appear as new sticks. Press Add',
      ],
      acts: [{ label: 'I am back in the app: look for new sticks', to: 'm-setup', pick: '', main: true }, { label: 'The Wi-Fi does not work at all', to: 'a-isolated' }],
    };
  },

  // ----- out of step, wrong order -----

  order({ S, store }) {
    const weak = store.online().filter((s) => store.signalBars(s.rssi) === 1);
    const acts = [];
    if (!S.sync) acts.push({ label: 'Turn Sync on', run: 'sync-on', main: true });
    acts.push({ label: 'Run the order check', run: 'sweep', main: S.sync }, { label: 'Set the order', run: 'lineup' }, { label: 'Still out of step', to: 'o-restart' });
    return {
      title: 'Out of step or in the wrong order',
      lines: [
        S.sync ? 'Sync is on: the sticks share one clock.' : 'Sync is off, so each stick runs on its own clock.',
        'The order check sends one comet from stick 1 to the last. If it jumps around, the order in the app does not match how the sticks stand.',
        weak.length ? `Weak signal on ${weak.map((s) => s.name).join(', ')}: a stick with weak signal can fall behind. Move it or the router closer.` : '',
      ].filter(Boolean),
      acts,
    };
  },
  'o-restart'({ store, S }) {
    return {
      title: 'Restart this group',
      lines: ['The online sticks in this group go dark for a few seconds. They keep their settings and start together again.'],
      acts: [{ label: `Restart ${S?.groupName || 'this group'} · ${store.online().length}`, run: 'restart-all', main: true }, { label: 'All topics', to: 'home' }],
    };
  },

  // ----- the strip itself -----

  strip({ store }) {
    const on = store.online();
    return {
      title: 'Part of a strip is dark or wrong',
      lines: ['The far end stays dark, or lights past the end of the stick: the LED count is wrong. An effect that runs downward: the strip starts at the other end. Both are on the stick\'s own screen, under "LED strip".', 'Wrong colors or flicker along the whole strip usually mean a loose wire: red to 5V, white to G, green to 32.'],
      acts: on.length ? on.map((s) => ({ label: `Open ${s.num} · ${s.name}`, run: 'open-stick', pick: s.id, main: on.length === 1 })) : [{ label: 'No stick is online', to: 'missing', main: true }],
    };
  },

  // ----- before a show -----

  check({ S, store }) {
    const on = store.online().length, behind = store.behind().length, saved = S.net.saved || [];
    const b = Math.round((S.group.brightness || 0) * 100);
    const lit = store.online().filter((st) => !store.isOff(st)).length;
    const power = !lit ? 'Lights are switched off' : lit === on ? `Lights on, brightness ${b}%` : `${lit} of ${on} lights switched on`;
    const rows = [
      { ok: on === S.expected && on > 0, text: `${on} of ${S.expected} sticks online`, fix: on === S.expected ? null : { label: 'Find the missing', to: 'missing' } },
      { ok: behind === 0, text: behind ? `${behind} on older firmware` : 'All on the same firmware', fix: behind ? { label: 'Update', run: 'firmware' } : null },
      { ok: saved.length > 1, text: saved.length ? `Saved Wi-Fi: ${saved.join(', ')}` : 'No extra Wi-Fi saved', fix: { label: 'Add venue Wi-Fi', run: 'wifi-add' } },
      { ok: S.sync, text: S.sync ? 'Sync is on' : 'Sync is off', fix: S.sync ? null : { label: 'Turn on', run: 'sync-on' } },
      { ok: lit > 0 && lit === on, text: power, fix: lit < on ? { label: 'Switch all on', run: 'lights-on' } : null },
    ];
    return {
      title: 'Check before a show',
      lines: ['A stick starts with the effect and brightness it had when it was switched off.'],
      rows,
      checks: ['Batteries charged', 'Know the Wi-Fi name and password of the place, or have a phone hotspot ready (2.4 GHz)'],
      acts: [{ label: 'Run the order check', run: 'sweep', main: true }, { label: 'All topics', to: 'home' }],
    };
  },

  // ----- reference -----

  lights: lightIndex,
  ...signalSteps,
  button() {
    return {
      title: 'The button on the stick',
      lines: ['The small button marked Boot on the board.'],
      checks: ['Press briefly to advance the group effect.', 'After 1.5 seconds, a red bar starts to climb. Release it before the bar reaches the top to cancel.', 'At 10 seconds, the whole stick pulses red. Releasing now forgets the current Wi-Fi and restarts this stick.'],
      html: `<div class="help-pic">${light('hold')}</div>`,
      acts: [{ label: 'All topics', to: 'home' }],
    };
  },
};

// Draws one step. `esc` escapes text; `ctx` is { S, store, stick }.
export function render(step, ctx, esc) {
  const d = (STEPS[step] || STEPS.home)(ctx);
  const wait = (a) => (ctx.S.show.on && WAITS.includes(a.run) ? ' disabled' : '');
  const attrs = (a) => `${wait(a)}${a.to ? ` data-to="${a.to}"` : ''}${a.run ? ` data-run="${a.run}"` : ''}${a.pick != null ? ` data-pick="${esc(a.pick)}"` : ''}`;
  const top = step === 'home' || step === 'lights';
  let h = `<div class="guide-head"><h2 class="h1 help-title" tabindex="-1">${esc(d.title)}</h2></div>`;
  if (top) h += `<div class="seg2 help-switch" role="group" aria-label="Help topics">
    <button type="button" aria-pressed="${step === 'lights'}" data-act="help-act" data-to="lights">Light signals</button>
    <button type="button" aria-pressed="${step === 'home'}" data-act="help-act" data-to="home">Fix a problem</button>
  </div>`;
  for (const l of d.lines || []) h += `<p class="plain">${esc(l)}</p>`;
  if (d.topics) {
    h += `<ul class="help-topics">${d.topics.map((t) => `<li><button type="button" data-act="help-act" data-to="${t.to}">
      <span>${esc(t.label)}</span>${t.hint ? `<i class="${t.bad ? 'is-bad' : ''}">${esc(t.hint)}</i>` : ''}<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 5l7 7-7 7"/></svg></button></li>`).join('')}</ul>`;
  }
  if (d.rows) {
    h += `<ul class="help-rows">${d.rows.map((r) => `<li class="${r.ok ? 'is-ok' : 'is-no'}"><span class="mark" aria-hidden="true">${r.ok ? '✓' : '!'}</span><span class="txt">${esc(r.text)}</span>${r.fix ? `<button class="btn btn--ghost btn--small" type="button" data-act="help-act"${attrs(r.fix)}>${esc(r.fix.label)}</button>` : ''}</li>`).join('')}</ul>`;
  }
  if (d.checks) h += `<ol class="help-steps">${d.checks.map((c) => `<li>${esc(c)}</li>`).join('')}</ol>`;
  if (d.html) h += d.html;
  if (d.acts) {
    h += `<div class="help-acts">${d.acts.map((a) => `<button class="btn ${a.main ? 'btn--yellow' : 'btn--ghost'}${a.pic ? ' help-pick' : ''}" type="button" data-act="help-act"${attrs(a)}>${a.pic ? light(a.pic) : ''}<span>${esc(a.label)}</span></button>`).join('')}</div>`;
  }
  return h;
}
