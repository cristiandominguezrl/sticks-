// Keeps the place somebody has scrolled to while a screen is redrawn. A note that appears above the
// list would otherwise push everything they are looking at down; Safari does not make up for that.
// At the end of the screen the end stays in view, anywhere else the first row they can see stays put.
export function keepPlace(el, draw) {
  if (el.hidden || !(el.scrollTop > 0)) return draw();
  const left = el.scrollHeight - el.clientHeight - el.scrollTop, row = left > 2 ? firstSeen(el) : null;
  const at = row && row.getBoundingClientRect().top;
  const done = draw();
  if (el.hidden) return done;
  const now = row && (row.isConnected ? row : row.dataset.id && el.querySelector(`.roll > [data-id="${row.dataset.id}"]`));
  const by = left <= 2 ? el.scrollHeight - el.clientHeight - left - el.scrollTop : now && now.offsetHeight ? now.getBoundingClientRect().top - at : 0;
  if (Math.abs(by) >= 1) el.scrollTop += by;
  return done;
}

function firstSeen(el) {
  const top = el.getBoundingClientRect().top;
  for (const part of el.children) {
    for (const row of part.matches('.roll') ? part.children : [part]) {
      const r = row.getBoundingClientRect();
      if (r.height && r.bottom > top) return row;
    }
  }
  return null;
}
