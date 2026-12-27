// Draw the same LED samples as the controller. The optical treatment belongs
// only to this local preview. No command or setting uses these display values.
import { clamp, TAU } from './effects.js';
import { sprite, drawRGB } from './sprites.js';
import { N, LEDS_PER_TURN } from './store.js';

// Preserve the original RGB ratios through the shoulder of the display curve.
// This keeps strong single-colour effects from turning into white bars.
export function exposure(peak) {
  return peak > 0 ? (Math.pow(1 - Math.exp(-peak * 9.5), .8)) / peak : 0;
}

function finish(ctx, radius, stops) {
  const g = ctx.createLinearGradient(-radius, 0, radius, 0);
  stops.forEach((color, i) => g.addColorStop(i / (stops.length - 1), color));
  return g;
}

export class LuminousStick {
  constructor(canvas, stick, opts = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.stick = stick;
    this.halo = sprite('halo');
    this.radius = opts.r;
    this.resize();
  }

  resize() {
    const w = this.canvas.clientWidth, h = this.canvas.clientHeight;
    if (!w || !h) return;
    const dpr = clamp(window.devicePixelRatio || 1, 2, 3);
    const length = (h - 4) * (this.stick.len || 1);
    if (w === this.w && h === this.h && dpr === this.dpr && length === this.length) return;
    Object.assign(this, { w, h, dpr, length });
    this.canvas.width = Math.round(w * dpr);
    this.canvas.height = Math.round(h * dpr);
    const r = this.r = this.radius || clamp(Math.min(w * .23, length * .089), 3, 22);
    const cap = clamp(length * .027, 2, 8);
    const run = length - 2 * cap;
    const step = run / N, pitch = LEDS_PER_TURN * step;
    this.body = finish(this.ctx, r, ['#111117','#201f27','#16151d','#101018','#08080b']);
    this.trim = finish(this.ctx, r * 1.06, ['#18171e','#44424a','#24232a','#18171d','#0f0e14']);
    this.shaft = new Path2D();
    this.shaft.roundRect(-r, -length, 2*r, length, cap*.48);
    this.ends = new Path2D();
    this.ends.roundRect(-r*1.06, -length, 2.12*r, cap, cap*.48);
    this.ends.roundRect(-r*1.06, -cap, 2.12*r, cap, cap*.48);

    // Cache the perspective and masks once per size. Each package follows the
    // tangent to the winding. Foreshorten the ones curving around the sides.
    this.cells = [];
    this.unlit = new Path2D();
    const { sinT, cosT, s } = this.stick;
    for (let i=0; i<N; i++) {
      const z = cosT[i];
      if (z <= .025) continue;
      const x = sinT[i] * r * .91, y = -(cap + s[i] * run);
      const width = Math.min(2 * (r - Math.abs(x)), r * 2 * Math.sin(Math.PI / LEDS_PER_TURN) * (.09 + .77*z));
      const height = Math.min(pitch * .77, (run * Math.min(s[i],1-s[i]) + .6)*2);
      const matrix = new DOMMatrix([1,-Math.min(.23, pitch/(TAU*r*z)),0,1,x,y]);
      const shape = new Path2D(), cell = new Path2D();
      shape.roundRect(-width/2, -height/2, width, height, Math.min(height*.18, width*.31));
      cell.addPath(shape, matrix);
      this.unlit.addPath(cell);
      this.cells.push({cell, x, y, width, height, j: i*3, light: .56+.58*Math.sqrt(z)});
    }
  }

  draw() {
    if (!this.w || (this.h-4)*(this.stick.len||1) !== this.length) this.resize();
    if (!this.w) return;
    const {ctx,w,h,dpr,stick:st} = this;
    ctx.setTransform(dpr,0,0,dpr,0,0);
    ctx.globalCompositeOperation = 'source-over';
    ctx.globalAlpha = 1;
    ctx.clearRect(0,0,w,h);
    ctx.translate(w/2,h-2);
    ctx.rotate(st.wob*.5);
    ctx.fillStyle = this.body;
    ctx.fill(this.shaft);
    ctx.fillStyle = st.online ? '#101012' : '#09090c';
    ctx.fill(this.unlit);
    ctx.fillStyle = this.trim;
    ctx.fill(this.ends);
    const c = st.col;
    // Add a short, colour-matched halo across the dark gaps. The stage paints
    // the longer-distance light from all LEDs, including those facing away.
    ctx.globalCompositeOperation = 'lighter';
    for (const {cell,x,y,width,height,j,light} of this.cells) {
      const r = c[j], g = c[j+1], b = c[j+2], peak = Math.max(r,g,b);
      if (peak < .003) continue;
      const energy = light * exposure(peak);
      const gain = energy * 227;
      ctx.globalAlpha = 1;
      const hot = peak * .036 * light;
      ctx.fillStyle = 'rgb('+(((r+hot)*gain)|0)+','+(((g+hot)*gain)|0)+','+(((b+hot)*gain)|0)+')';
      ctx.fill(cell);
      drawRGB(ctx, this.halo, x,y, width*3.1,height*3.8, r,g,b, energy*.46);
    }
  }
}
