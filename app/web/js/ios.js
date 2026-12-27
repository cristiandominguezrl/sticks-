// The iPhone app's bar above the screens: the way back on the left, the screen's name once its
// large title has scrolled away, and one action on the right. Only in the iPhone look, which
// index.html turns on (html.ios). The screens themselves are restyled in css/ios.css.
import { S, on } from './store.js';

if (document.documentElement.classList.contains('ios')) start();

function start() {
  const $ = (s, r = document) => r.querySelector(s);
  const app = $('#app'), top = $('.top');
  top.removeAttribute('aria-hidden');
  top.innerHTML = `<div class="ios-bar">
    <button class="ios-back" type="button"><svg viewBox="0 0 11 19" aria-hidden="true"><path d="M9.2 1.6 1.6 9.5l7.6 7.9"/></svg><span></span></button>
    <p class="ios-title" aria-hidden="true"></p>
    <div class="ios-acts"><button class="ios-pill" type="button" data-act="all-off" hidden></button></div>
  </div>`;
  const bar = $('.ios-bar', top), back = $('.ios-back', bar), title = $('.ios-title', bar), pill = $('.ios-pill', bar);

  // The tab bar's pictures: the brand's own line icons (brand/graphic-design/V2/05-icon-packs/line),
  // one pack for the whole row. Every stick is a line on a solid dot.
  const ICONS = {
    effects: '<path d="M11 5.5c.7 4.6 2.9 6.8 7.5 7.5-4.6.7-6.8 2.9-7.5 7.5-.7-4.6-2.9-6.8-7.5-7.5 4.6-.7 6.8-2.9 7.5-7.5z"/><circle cx="18.8" cy="5.2" r="1.5" fill="currentColor" stroke="none"/>',
    live: '<path d="M13.5 2.8L5.5 13.4h5.6l-.6 7.8 8-10.6h-5.6z"/>',
    games: '<rect x="2.5" y="6.8" width="19" height="10.6" rx="5.3"/><path d="M8 10v4.2M5.9 12.1h4.2"/><circle cx="15" cy="13.4" r="1.15" fill="currentColor" stroke="none"/><circle cx="18" cy="10.8" r="1.15" fill="currentColor" stroke="none"/>',
    settings: '<path d="M6 9.5v5.5M12 4v11M18 12v3"/><circle cx="6" cy="19.6" r="1.4" fill="currentColor" stroke="none"/><circle cx="12" cy="19.6" r="1.4" fill="currentColor" stroke="none"/><circle cx="18" cy="19.6" r="1.4" fill="currentColor" stroke="none"/>',
  };
  for (const [tab, art] of Object.entries(ICONS)) { const svg = $(`.tabs [data-tab="${tab}"] svg`); if (svg) svg.innerHTML = art; }

  const TITLES = { effects: 'Effects', live: 'Live', games: 'Games', manage: 'Sticks', network: 'Network', firmware: 'Firmware', setup: 'New stick', stick: 'Stick' };
  const screenEl = () => $(`#s-${app.dataset.screen}`);
  // A page inside a tab has its own way back, one level up. The bar's button takes that job, so
  // there is one back button and it is always in the same place.
  const inner = () => {
    const el = screenEl();
    if (!el) return null;
    return el.querySelector(':scope > .back, :scope .g > .g-back, :scope .g-back');
  };
  const native = () => window.webkit?.messageHandlers?.sticks;

  // On iOS 26 the app draws the bar and the tab bar itself, in the system's glass, over the page.
  // The page's own stay where they are, unseen, so the layout does not move, and this tells the
  // app what they would show. The app's buttons call back in through window.SticksChrome.
  const ownChrome = !!window.SticksNative?.chrome;
  if (ownChrome) document.documentElement.classList.add('native-chrome');
  let told = '', due = 0;
  function tell() {
    due = 0;
    const tabs = $('.tabs'), current = $('.tabs a[aria-current]');
    const state = {
      tab: current ? current.dataset.tab : '',
      tabs: getComputedStyle(tabs).display !== 'none',
      back: $('span', back).textContent,
      backHint: back.getAttribute('aria-label') || '',
      title: title.textContent,
      scrolled: bar.classList.contains('is-scrolled'),
      pill: pill.hidden ? null : { label: pill.textContent.trim(), on: pill.getAttribute('aria-pressed') === 'true', disabled: pill.disabled },
      covered: $('[data-sheets]').classList.contains('open') || !!$('.deck.is-zoom'),
      news: !!$('.tabs a.has-news'),
      lost: app.classList.contains('is-lost'),
      bare: document.documentElement.classList.contains('g-in-round'),   // a round fills the screen and has its own way out
      round: document.documentElement.classList.contains('g-in-round') && !document.documentElement.classList.contains('g-at-result'),   // the player's colour fills the screen
    };
    const text = JSON.stringify(state);
    if (text === told) return;
    told = text;
    native()?.postMessage({ chrome: state });
  }
  const report = () => { if (ownChrome && !due) due = requestAnimationFrame(tell); };
  if (ownChrome) {
    window.SticksChrome = {
      back: () => back.click(),
      pill: () => pill.click(),
      tab: (name) => $(`.tabs [data-tab="${name}"]`)?.click(),
    };
    new MutationObserver(report).observe(document.documentElement, { attributes: true, subtree: true, attributeFilter: ['class', 'aria-current', 'hidden'] });
    new MutationObserver(report).observe($('[data-sheets]'), { childList: true });
  }

  back.addEventListener('click', () => {
    const own = inner();
    if (own) { own.click(); return; }
    native()?.postMessage({ leave: true });
  });

  // "All off" lives in the page, where the app keeps it up to date. The bar shows a copy of it.
  let source = null;
  const watch = new MutationObserver(() => copy());
  function copy() {
    if (!source) { pill.hidden = true; report(); return; }
    pill.hidden = source.hidden;
    pill.textContent = source.textContent;
    pill.disabled = source.disabled;
    pill.setAttribute('aria-pressed', source.getAttribute('aria-pressed') || 'false');
    report();
  }
  function bind() {
    watch.disconnect();
    const el = screenEl();
    source = el && ['effects', 'manage'].includes(app.dataset.screen) ? el.querySelector('[data-target] [data-act="all-off"]') : null;
    if (source) watch.observe(source, { attributes: true, childList: true, characterData: true, subtree: true });
    copy();
  }

  function draw() {
    const own = inner();
    const label = own ? own.textContent.replace(/^[\s‹<]+/, '').trim() : (S.groupName || '').trim();
    $('span', back).textContent = label || 'Sticks';
    back.hidden = !own && !native();   // in a browser there is no list of sticks to go back to
    back.setAttribute('aria-label', own ? `Back to ${label}` : 'All your sticks');
    title.textContent = TITLES[app.dataset.screen] || '';
    bar.dataset.screen = app.dataset.screen || '';
    report();
  }

  // the screen's name fades into the bar once its large title has gone under it
  function scrolled() {
    const el = screenEl();
    bar.classList.toggle('is-scrolled', !!el && el.scrollTop > 34);
    report();
  }
  $('.screens').addEventListener('scroll', scrolled, { capture: true, passive: true });

  new MutationObserver(() => { bind(); draw(); scrolled(); }).observe(app, { attributes: true, attributeFilter: ['data-screen'] });
  // Games draws its own pages inside one screen, so its back link comes and goes without a screen change.
  new MutationObserver(draw).observe($('#s-games'), { childList: true, subtree: true });
  on(() => draw());
  bind(); draw();
}
