// A Home Screen window can be shorter than the display even in standalone
// mode. Cap the CSS viewport at the usable window, without subtracting the
// safe area here. The tab bar and header own those insets.
export function followViewport(win, doc, resized) {
  const visual = win.visualViewport;
  let pending = false;
  function measure() {
    if (doc.hidden || (visual && visual.scale > 1.01)) return;
    const heights = [win.innerHeight, visual?.height].filter(n => Number.isFinite(n) && n > 0);
    if (!heights.length) return;
    const size = Math.floor(Math.min(...heights)) + 'px';
    const style = doc.documentElement.style;
    if (style.getPropertyValue('--visible-h') !== size) style.setProperty('--visible-h', size);
  }
  function schedule() {
    if (pending || doc.hidden) return;
    pending = true;
    win.requestAnimationFrame(() => {
      pending = false;
      if (doc.hidden) return;
      measure();
      resized();
    });
  }
  measure();
  for (const type of ['resize', 'pageshow', 'orientationchange']) win.addEventListener(type, schedule);
  visual?.addEventListener('resize', schedule);
  doc.addEventListener('visibilitychange', schedule);
}
