// The games' sounds (the Games tab), in the style of an early-80s arcade cabinet: pulse waves, a
// triangle for the low end, crunchy stepped noise, fast arpeggios and pitch slides. Every sound is
// made in the page, in one scale, with no audio files.
// Sound starts only after a touch: call unlock() from inside a tap.

// C major pentatonic over two octaves from middle C. Height 0 is the lowest note, 1 the highest.
const STEPS = [0, 2, 4, 7, 9, 12, 14, 16, 19, 21, 24];
function noteAt(height) {
  const h = height < 0 ? 0 : height > 1 ? 1 : height;
  const i = Math.min(STEPS.length - 1, Math.floor(h * STEPS.length));
  return 261.63 * Math.pow(2, STEPS[i] / 12);
}

let ctx = null, master = null, noise = null, waves = {};

export function unlock() {
  try {
    if (!ctx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) return false;
      ctx = new AC();
      // everything goes through one gentle limiter, so two sounds at once never crackle on a phone speaker
      const limit = ctx.createDynamicsCompressor();
      limit.threshold.value = -14; limit.knee.value = 10; limit.ratio.value = 6; limit.attack.value = 0.003; limit.release.value = 0.12;
      limit.connect(ctx.destination);
      master = ctx.createGain(); master.gain.value = 0.6; master.connect(limit);
      // noise the way an old sound chip made it: each random value is held for a few samples
      const len = ctx.sampleRate, buf = ctx.createBuffer(1, len, ctx.sampleRate), d = buf.getChannelData(0);
      const hold = Math.max(1, Math.round(ctx.sampleRate / 11000));
      for (let i = 0, v = 0; i < len; i++) { if (i % hold === 0) v = Math.random() < 0.5 ? -1 : 1; d[i] = v; }
      noise = buf;
      // pulse waves: a thin one (1/8), the classic one (1/4) and a square (1/2)
      for (const duty of [0.125, 0.25, 0.5]) {
        const n = 32, real = new Float32Array(n), imag = new Float32Array(n);
        for (let k = 1; k < n; k++) real[k] = (2 / (k * Math.PI)) * Math.sin(k * Math.PI * duty);
        waves[duty] = ctx.createPeriodicWave(real, imag);
      }
      // iPhone: play although the ring switch is off, where the browser lets a page ask
      if (navigator.audioSession) { try { navigator.audioSession.type = 'playback'; } catch {} }
    }
    if (ctx.state !== 'running') ctx.resume();
    return true;
  } catch { return false; }
}
export const ready = () => !!ctx && ctx.state === 'running';

/** A short vibration, on phones that have one. iPhones do not. */
export function buzz(ms) { try { if (navigator.vibrate) navigator.vibrate(ms); } catch {} }

function tone(f, t, dur, vol, type = 'triangle', f2 = 0, out = null) {
  const o = ctx.createOscillator(), g = ctx.createGain();
  o.type = type; o.frequency.setValueAtTime(f, t);
  if (f2) o.frequency.exponentialRampToValueAtTime(f2, t + dur);
  g.gain.setValueAtTime(0.0001, t);
  g.gain.exponentialRampToValueAtTime(vol, t + 0.012);
  g.gain.exponentialRampToValueAtTime(0.0001, t + dur);
  o.connect(g); g.connect(out || master);
  o.start(t); o.stop(t + dur + 0.02);
}

// One chip note: a pulse wave that starts at once, holds, and is cut short. f2: slide to this pitch.
// vib: a fast wobble in semitones.
function pulse(f, t, dur, vol, duty = 0.25, f2 = 0, vib = 0) {
  const o = ctx.createOscillator(), g = ctx.createGain();
  o.setPeriodicWave(waves[duty] || waves[0.25]);
  o.frequency.setValueAtTime(f, t);
  if (f2) o.frequency.exponentialRampToValueAtTime(f2, t + dur);
  if (vib) {
    const l = ctx.createOscillator(), lg = ctx.createGain();
    l.type = 'square'; l.frequency.value = 14; lg.gain.value = f * (Math.pow(2, vib / 12) - 1);
    l.connect(lg); lg.connect(o.frequency); l.start(t); l.stop(t + dur + 0.02);
  }
  const v = vol * 0.55;                        // a pulse is louder to the ear than a triangle
  g.gain.setValueAtTime(v, t);
  g.gain.setValueAtTime(v * 0.6, t + Math.min(0.03, dur * 0.3));
  g.gain.linearRampToValueAtTime(0.0001, t + dur);
  o.connect(g); g.connect(master);
  o.start(t); o.stop(t + dur + 0.02);
}

// Notes one after another, fast: how a one-voice chip plays a chord. `semis` are steps above C.
function arp(semis, t, each, vol, duty = 0.25, last = 0) {
  semis.forEach((n, i) => pulse(semi(n), t + i * each, i === semis.length - 1 && last ? last : each * 1.05, vol, duty));
}

// A struck note: the classic quarter pulse with a quiet echo of itself, as cabinets did for depth.
function mallet(f, t, dur, vol) {
  const d = Math.min(dur, 0.22);
  pulse(f, t, d, vol, 0.25);
  pulse(f, t + 0.09, d * 0.7, vol * 0.28, 0.125);
}

// A bright blip: the thin pulse, an octave clear of the notes.
function bell(f, t, dur, vol) { pulse(f, t, Math.min(dur, 0.16), vol * 1.2, 0.125); }

// A low hit: a triangle dropping fast with a crunch of noise on the front.
function thump(f1, f2, t, dur, vol) {
  tone(f1, t, dur, vol, 'triangle', f2);
  hiss(t, 0.04, vol * 0.35, 900, 300, 0.6);
}

// a sound that moves across the room, left to right or back (where the browser can pan)
function panned(from, to, t, dur) {
  if (!ctx.createStereoPanner) return null;
  const p = ctx.createStereoPanner();
  p.pan.setValueAtTime(from, t); p.pan.linearRampToValueAtTime(to, t + dur);
  p.connect(master);
  return p;
}

// Baton: the phone hums the note at its light's height, held to the scale, while a thumb is down
let humOsc = null, humGain = null;
export function hum(y) {
  if (!ready()) return;
  const t = ctx.currentTime;
  if (!humOsc) {
    humOsc = ctx.createOscillator(); humGain = ctx.createGain();
    humOsc.type = 'triangle'; humGain.gain.value = 0.0001;
    humOsc.connect(humGain); humGain.connect(master); humOsc.start();
  }
  if (y == null) { humGain.gain.setTargetAtTime(0.0001, t, 0.05); return; }
  humOsc.frequency.setTargetAtTime(noteAt(y), t, 0.02);
  humGain.gain.setTargetAtTime(0.16, t, 0.03);
}

// one short figure per game, for the game pick
const MOTIF = { puff: [0, 7, 12], landing: [16, 12, 7, 0], upandover: [0, 4, 7, 12, 7], baton: [7, 9, 7, 4], bonfire: [0, 0, 7, 12] };
const CHORD = [0, 4, 7, 12, 16, 19, 24, 28];

function hiss(t, dur, vol, f1, f2, q = 1.2) {
  const s = ctx.createBufferSource(), bp = ctx.createBiquadFilter(), g = ctx.createGain();
  s.buffer = noise; s.loop = true;
  bp.type = 'bandpass'; bp.Q.value = q;
  bp.frequency.setValueAtTime(f1, t); bp.frequency.exponentialRampToValueAtTime(f2, t + dur);
  g.gain.setValueAtTime(0.0001, t);
  g.gain.exponentialRampToValueAtTime(vol, t + dur * 0.25);
  g.gain.exponentialRampToValueAtTime(0.0001, t + dur);
  s.connect(bp); bp.connect(g); g.connect(master);
  s.start(t, Math.random()); s.stop(t + dur + 0.02);
}

const C = 261.63, semi = (n) => C * Math.pow(2, n / 12);

/**
 * Plays one voice. o: { y: a height for 'note' and 'toy', f: a pitch for 'land', n, delay in seconds,
 * quiet: a shared sound played by a phone because there is no board }.
 */
export function play(voice, o = {}) {
  if (!ready()) return;
  const t = ctx.currentTime + Math.max(0, o.delay || 0) + 0.005, k = o.quiet ? 0.5 : 1;
  switch (voice) {
    case 'click': pulse(semi(31), t, 0.03, 0.22, 0.125, semi(24)); break;                                           // a blip under the thumb
    case 'step': pulse(noteAt(o.y || 0), t, o.n === 2 ? 0.07 : 0.05, (o.n === 2 ? 0.22 : 0.1) * k, 0.125); break;       // the falling light's tone; louder on the dark drop
    case 'stop': pulse(noteAt(o.y || 0), t, 0.06, 0.3, 0.25); pulse(noteAt(o.y || 0) * 2, t + 0.06, 0.14, 0.3, 0.25); thump(160, 60, t, 0.1, 0.3); break;
    case 'shatter': pulse(semi(24), t, 0.3, 0.22 * k, 0.5, semi(-7), 1); hiss(t, 0.28, 0.35 * k, 3000, 300, 0.5); break;       // a falling buzz that breaks up
    case 'let': pulse(semi(31), t, 0.12, 0.12 * k, 0.125, semi(19)); break;                                          // the light is let go
    case 'stall': tone(110, t, 0.3, 0.3, 'sawtooth', 70); break;
    case 'over': { const out = panned((o.pan || [0, 0])[0], (o.pan || [0, 0])[1], t, o.dur || 0.4); hiss(t, o.dur || 0.4, 0.22 * k, o.n ? 2400 : 600, o.n ? 2400 : 600, 2.5); if (out) tone(semi(o.n ? 24 : 0), t, o.dur || 0.4, 0.08 * k, 'sine', 0, out); break; }
    case 'tune': tone(noteAt(o.y || 0), t, 0.5, 0.12 * k, 'sine'); break;
    case 'beat': tone(o.n ? 80 : 65, t, 0.14, (o.n ? 0.5 : 0.38) * k, 'sine', 40); hiss(t, 0.05, 0.12 * k, 4000, 6000, 1); break;
    case 'spark': tone(semi(CHORD[(o.n || 0) % CHORD.length] + 12), t, 0.22, 0.22, 'triangle'); break;
    case 'rain': hiss(t, 1.2, 0.18 * k, 6000, 2500, 0.6); break;
    case 'hiss': hiss(t, 0.5, 0.3 * k, 1500, 400, 0.8); break;
    case 'motif': (MOTIF[o.game] || MOTIF.puff).forEach((n, i) => pulse(semi(n + 12), t + i * 0.1, 0.11, 0.2 * k, 0.25)); break;
    case 'chirp': pulse(semi(7), t, 0.12, 0.24, 0.25, semi(19)); break;
    case 'whoosh': hiss(t, 0.42, 0.5, 500, 5200, 0.9); break;                       // a throw leaving the hand: rises and thins
    case 'puff': pulse(semi(0), t, 0.09, 0.2, 0.25, semi(19)); hiss(t, 0.05, 0.1, 2500, 5000, 0.7); break;              // pew: a quick slide up
    case 'dull': pulse(150, t, 0.08, 0.2, 0.5, 95); break;
    case 'note': mallet(noteAt(o.y || 0), t, 0.2, 0.26 * k); break;
    case 'toy': pulse(noteAt(o.y || 0), t, 0.08, 0.12, 0.125); break;
    case 'thud': pulse(semi(0), t, 0.32, 0.3, 0.5, semi(-24)); thump(120, 40, t, 0.3, 0.4); break;                    // the light went out
    case 'tick': pulse(semi(19), t, 0.07, 0.24 * k, 0.5); break;
    case 'chord': arp([0, 4, 7, 12, 16, 19, 24], t, 0.045, 0.24 * k, 0.25, 0.3); break;                              // go
    case 'chime': arp([12, 16, 19, 24].slice(0, Math.max(2, o.n || 2) + 1).map((n) => n + 12), t, 0.055, 0.2, 0.125, 0.14); break;
    case 'knock': pulse(semi(7), t, 0.1, 0.26, 0.5, semi(-5)); hiss(t, 0.05, 0.25, 1200, 400, 1); break;
    case 'ring': tone(semi(28), t, 0.5, 0.14 * k, 'sine', semi(16)); break;
    case 'land': {
      // from the room: the guest's own note, with a small bounce. From the phone alone: lower and quieter
      const f = (o.f || C) * (o.own ? 0.5 : 1), v = (o.own ? 0.16 : 0.34) * k;
      tone(f, t, 0.3, v); tone(f, t + 0.16, 0.2, v * 0.4);
      break;
    }
    case 'called': arp([7, 12, 7, 12, 19], t, 0.07, 0.24 * k, 0.25, 0.22); break;
    case 'fanfare': arp([12, 16, 19, 24, 19, 24, 28], t, 0.085, 0.24 * k, 0.25, 0.12); arp([24, 28, 31, 36, 31, 28, 31, 36], t + 0.7, 0.04, 0.2 * k, 0.125, 0.35); tone(semi(-12), t, 0.6, 0.3 * k, 'triangle'); tone(semi(0), t + 0.7, 0.5, 0.3 * k, 'triangle'); break;
    case 'fall': [12, 11, 10, 9].forEach((n, i) => pulse(semi(n), t + i * 0.17, i === 3 ? 0.5 : 0.15, 0.22, 0.5, semi(n - (i === 3 ? 12 : 1)), i === 3 ? 0.5 : 0)); break;   // the round went to the other player
    case 'record': for (let i = 0; i < 4; i++) arp([0, 4, 7, 12].map((n) => n + i * 5), t + i * 0.22, 0.05, 0.22 * k, 0.25); arp([24, 28, 31, 36, 31, 28, 31, 36, 40], t + 0.9, 0.05, 0.22 * k, 0.125, 0.5); tone(semi(0), t + 0.9, 0.9, 0.3 * k, 'triangle'); break;
  }
}
