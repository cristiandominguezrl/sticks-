// Reuse the app's upright stick, without subscribing to or controlling a stick.
import { blank } from './store.js';
import { LuminousStick } from './luminous.js';
import { drawSignal, fixed, still } from './signals.js';

export class GuidePlayer {
  constructor(root) {
    this.items = [];
    this.visible = new Set();
    this.observer = new IntersectionObserver(entries => {
      for (const e of entries) {
        if (e.isIntersecting) this.visible.add(e.target);
        else this.visible.delete(e.target);
      }
    }, {root});
    this.resize = new ResizeObserver(entries => {
      for (const e of entries) {
        const item = this.items.find(it => it.canvas === e.target);
        if (!item) continue;
        item.view.resize();
        this.paint(item);
      }
    });
  }
  reset() {
    this.observer.disconnect();
    this.resize.disconnect();
    this.items.length = 0;
    this.visible.clear();
  }
  load(root, paused) {
    this.reset();
    this.paused = paused;
    this.last = 0;
    for (const canvas of root.querySelectorAll('[data-signal]')) {
      const id = canvas.dataset.signal, st = blank('0008');
      st.online = true;
      const detail = !!canvas.closest('.signal-detail');
      // Short signals have a recognizable still in the list. Replay the full
      // sequence at controller speed in the detail view. No synchronized wall
      // of blinking lights when scanning through the guide.
      const rest = fixed.includes(id) || (!detail && ['joined','sweep','failed','identify','done'].includes(id));
      const item = {canvas,id,view:new LuminousStick(canvas,st),st,rest,t:detail && !paused ? 0 : still[id]};
      this.items.push(item);
      this.paint(item);
      this.observer.observe(canvas);
      this.resize.observe(canvas);
    }
  }
  paint(item) {
    drawSignal(item.st,item.id,item.t);
    item.view.draw();
  }
  tick(now) {
    if (this.paused || now-this.last < 1000/30) return;
    const dt = Math.min(.1,(now-this.last)/1000);
    this.last = now;
    for (const item of this.items) {
      if (item.rest || !this.visible.has(item.canvas)) continue;
      item.t += dt;
      this.paint(item);
    }
  }
}
