// Minimal PNG writer (RGB, 8-bit), no dependencies.
import { deflateSync } from 'node:zlib';
import { writeFileSync } from 'node:fs';

const CRC = new Uint32Array(256);
for (let n = 0; n < 256; n++) {
  let c = n;
  for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
  CRC[n] = c >>> 0;
}
function crc32(buf) {
  let c = 0xffffffff;
  for (let i = 0; i < buf.length; i++) c = CRC[(c ^ buf[i]) & 255] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
function chunk(type, data) {
  const len = Buffer.alloc(4); len.writeUInt32BE(data.length);
  const td = Buffer.concat([Buffer.from(type, 'ascii'), data]);
  const crc = Buffer.alloc(4); crc.writeUInt32BE(crc32(td));
  return Buffer.concat([len, td, crc]);
}
// img: { w, h, data: Uint8Array of w*h*3 }
export function encodePNG(img) {
  const { w, h, data } = img;
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) {
    raw[y * (w * 3 + 1)] = 0;
    Buffer.from(data.buffer, data.byteOffset + y * w * 3, w * 3).copy(raw, y * (w * 3 + 1) + 1);
  }
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4);
  ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
  return Buffer.concat([
    Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]),
    chunk('IHDR', ihdr),
    chunk('IDAT', deflateSync(raw, { level: 6 })),
    chunk('IEND', Buffer.alloc(0)),
  ]);
}
export function writePNG(path, img) { writeFileSync(path, encodePNG(img)); }

// A float RGB canvas (linear light) with additive splats, converted to sRGB-ish bytes on output.
export class Canvas {
  constructor(w, h) { this.w = w; this.h = h; this.f = new Float32Array(w * h * 3); }
  add(x, y, r, g, b) {
    x |= 0; y |= 0;
    if (x < 0 || y < 0 || x >= this.w || y >= this.h) return;
    const k = (y * this.w + x) * 3;
    this.f[k] += r; this.f[k + 1] += g; this.f[k + 2] += b;
  }
  fillRect(x0, y0, x1, y1, r, g, b) {
    for (let y = Math.max(0, y0 | 0); y < Math.min(this.h, y1 | 0); y++)
      for (let x = Math.max(0, x0 | 0); x < Math.min(this.w, x1 | 0); x++) {
        const k = (y * this.w + x) * 3; this.f[k] = r; this.f[k + 1] = g; this.f[k + 2] = b;
      }
  }
  // Separable gaussian blur of the whole canvas, returns a new Float32Array.
  blurred(sigma) {
    const { w, h } = this;
    const rad = Math.max(1, Math.ceil(sigma * 3));
    const ker = new Float32Array(rad * 2 + 1);
    let s = 0;
    for (let i = -rad; i <= rad; i++) { ker[i + rad] = Math.exp(-(i * i) / (2 * sigma * sigma)); s += ker[i + rad]; }
    for (let i = 0; i < ker.length; i++) ker[i] /= s;
    const tmp = new Float32Array(w * h * 3), out = new Float32Array(w * h * 3);
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      let r = 0, g = 0, b = 0;
      for (let i = -rad; i <= rad; i++) {
        const xx = x + i; if (xx < 0 || xx >= w) continue;
        const k = (y * w + xx) * 3, kw = ker[i + rad];
        r += this.f[k] * kw; g += this.f[k + 1] * kw; b += this.f[k + 2] * kw;
      }
      const o = (y * w + x) * 3; tmp[o] = r; tmp[o + 1] = g; tmp[o + 2] = b;
    }
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      let r = 0, g = 0, b = 0;
      for (let i = -rad; i <= rad; i++) {
        const yy = y + i; if (yy < 0 || yy >= h) continue;
        const k = (yy * w + x) * 3, kw = ker[i + rad];
        r += tmp[k] * kw; g += tmp[k + 1] * kw; b += tmp[k + 2] * kw;
      }
      const o = (y * w + x) * 3; out[o] = r; out[o + 1] = g; out[o + 2] = b;
    }
    return out;
  }
  // Linear light -> display bytes with a soft shoulder (filmic-ish), gamma 1/2.2.
  toImage(extra) {
    const { w, h } = this;
    const data = new Uint8Array(w * h * 3);
    for (let k = 0; k < w * h * 3; k++) {
      let v = this.f[k] + (extra ? extra[k] : 0);
      v = v / (1 + v * 0.35);                 // soft shoulder so hot cores don't clip harshly
      v = Math.pow(Math.max(0, v), 1 / 2.2);
      data[k] = v >= 1 ? 255 : (v * 255 + 0.5) | 0;
    }
    return { w, h, data };
  }
}

// Paste img into dst at (x, y).
export function blit(dst, img, x0, y0) {
  for (let y = 0; y < img.h; y++) {
    const yy = y0 + y; if (yy < 0 || yy >= dst.h) continue;
    for (let x = 0; x < img.w; x++) {
      const xx = x0 + x; if (xx < 0 || xx >= dst.w) continue;
      const s = (y * img.w + x) * 3, d = (yy * dst.w + xx) * 3;
      dst.data[d] = img.data[s]; dst.data[d + 1] = img.data[s + 1]; dst.data[d + 2] = img.data[s + 2];
    }
  }
}
export function blank(w, h, v = 0) { const data = new Uint8Array(w * h * 3); data.fill(v); return { w, h, data }; }
