// Drawing. A StickView paints one stick into a small canvas: dark pipe, printed caps, one cell
// per LED wound round it. A Light is a low-resolution canvas behind a row of sticks that carries
// the light they throw.
import { TAU, clamp } from './effects.js';
import { exposure } from './luminous.js';
import { sprite, drawRGB } from './sprites.js';
import { N, LEDS_PER_TURN, SEG } from './store.js';

const CAP = 0.04;

export class StickView {
  constructor(canvas, stick, opts = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.stick = stick;
    this.rOpt = opts.r || 0;
    this.w = 0; this.h = 0;
    this.resize();
  }

  resize() {
    const w = this.canvas.clientWidth, h = this.canvas.clientHeight;
    if (!w || !h) return;
    const dpr = Math.min(3, window.devicePixelRatio || 1);
    this.w = w; this.h = h; this.dpr = dpr;
    this.canvas.width = Math.round(w * dpr);
    this.canvas.height = Math.round(h * dpr);
    this.r = this.rOpt || clamp(w * 0.2, 4, 16);
    const g = this.ctx.createLinearGradient(w / 2 - this.r, 0, w / 2 + this.r, 0);
    g.addColorStop(0, '#08080a'); g.addColorStop(0.35, '#1a1a1f'); g.addColorStop(0.7, '#111115'); g.addColorStop(1, '#060608');
    this.pipe = g;
  }

  draw() {
    if (!this.w) { this.resize(); if (!this.w) return; }
    const { ctx, w, h, r, stick: st } = this;
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    const cx = w / 2, bottom = h - 1.5, L = (h - 3) * (st.len || 1);   // shorter sticks are drawn shorter
    ctx.save();
    // y runs up from the foot of the stick; the stick leans from its foot when it wobbles
    ctx.translate(cx, bottom); ctx.rotate(st.wob * 0.5); ctx.translate(-cx, 0);
    ctx.globalCompositeOperation = 'source-over';
    ctx.fillStyle = this.pipe;
    ctx.fillRect(cx - r, -L, r * 2, L);
    const capH = Math.max(4, L * CAP);
    ctx.fillStyle = '#17171b';
    rr(ctx, cx - r * 1.24, -capH * 1.25, r * 2.48, capH * 1.25, r * 0.35);
    rr(ctx, cx - r * 1.12, -L, r * 2.24, capH * 0.95, r * 0.4);
    ctx.fillStyle = 'rgba(255,255,255,0.07)';
    ctx.fillRect(cx - r * 1.24, -capH * 1.25, r * 2.48, 1);

    const len = L * (1 - 2 * CAP), off = L * CAP, ru = r * 0.92;
    const ch = Math.max(1.5, (len / N) * LEDS_PER_TURN * 0.84);
    const cw = Math.max(1.5, ((ru * TAU) / LEDS_PER_TURN) * 0.9);
    const { s, sinT, cosT, col } = st;

    ctx.fillStyle = st.online ? 'rgba(232,228,214,0.085)' : 'rgba(232,228,214,0.05)';
    for (let i = 0; i < N; i++) {
      const z = cosT[i];
      if (z < 0.05) continue;
      const cwz = cw * (0.3 + 0.7 * z);
      ctx.fillRect(cx + ru * sinT[i] - cwz / 2, -(off + s[i] * len) - ch / 2, cwz, ch);
    }
    ctx.globalCompositeOperation = 'lighter';
    for (let i = 0; i < N; i++) {
      const z = cosT[i];
      if (z < 0.02) continue;
      const j = i * 3, f = 0.3 + 0.7 * Math.sqrt(z);
      const R = col[j] * f, G = col[j + 1] * f, B = col[j + 2] * f;
      const m = Math.max(R, G, B);
      if (m < 0.02) continue;
      const hot = m * 0.5;
      ctx.fillStyle = `rgb(${Math.min(255, (R * 1.1 + hot) * 255) | 0},${Math.min(255, (G * 1.1 + hot) * 255) | 0},${Math.min(255, (B * 1.1 + hot) * 255) | 0})`;
      const cwz = cw * (0.3 + 0.7 * z);
      ctx.fillRect(cx + ru * sinT[i] - cwz / 2, -(off + s[i] * len) - ch / 2, cwz, ch);
    }
    ctx.restore();
  }
}

function rr(ctx, x, y, w, h, r) {
  ctx.beginPath();
  if (ctx.roundRect) ctx.roundRect(x, y, w, h, r); else ctx.rect(x, y, w, h);
  ctx.fill();
}

export class Light {
  constructor(canvas, scale = 0.45) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.scale = scale;
    this.views = [];
    this.soft = sprite('soft');
    this.halo = sprite('halo');
    this.gain = 1;
  }

  draw() {
    const cv = this.canvas;
    const box = cv.getBoundingClientRect();
    if (!box.width) return;
    const W = Math.max(2, Math.round(cv.clientWidth * this.scale)), H = Math.max(2, Math.round(cv.clientHeight * this.scale));
    if (cv.width !== W || cv.height !== H) { cv.width = W; cv.height = H; }
    const ctx = this.ctx, k = W / box.width;
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.globalCompositeOperation = 'source-over';
    ctx.globalAlpha = 1;
    ctx.clearRect(0, 0, W, H);
    ctx.globalCompositeOperation = 'lighter';
    for (const v of this.views) {
      const b = v.canvas.getBoundingClientRect();
      if (!b.width) continue;
      const full = b.height * k, L = full * (v.stick.len || 1);
      const x = (b.left + b.width / 2 - box.left) * k, top = (b.top - box.top) * k + (full - L);
      const seg = v.stick.seg;
      const radius = v.r * this.scale, slice = L / SEG;
      for (let q = 0; q < SEG; q++) {
        const y = top + L - ((q + 0.5) / SEG) * L;
        const r = seg[q * 3], g = seg[q * 3 + 1], bl = seg[q * 3 + 2];
        if (r + g + bl < 0.003) continue;
        const gain = this.gain * exposure(Math.max(r, g, bl));
        drawRGB(ctx, this.soft, x, y, radius*10, slice*5.5, r, g, bl, 0.097*gain);
        drawRGB(ctx, this.soft, x, y, radius*5, slice*3.3, r, g, bl, 0.34*gain);
      }
    }
    ctx.globalAlpha = 1;
  }
}
