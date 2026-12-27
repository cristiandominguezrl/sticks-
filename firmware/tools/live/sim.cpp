// Plays one song three ways and writes the picture, frame by frame, for a video:
//
//   left    the music mode as it is in 0.9.14: the first listening engine (old_ear.h) and one of
//           the music effects (src/effects.h), as lights.cpp feeds it
//   middle  the music-driven show: the second engine (src/ear.h), the director (src/live.h) and
//           the show effects (src/parade.h)
//   right   the song's scored show from the firmware's baked songs, when it has one (else dark)
//
// A deterministic simulation: the same code the sticks run, fed the song's file instead of a
// microphone. A real microphone in a room hears the speaker's sound, echoes and noise as well.
//
//   sim <song.pcm: 16 kHz mono s16le> <old effect id> <baked song id or -> [log file] > frames.rgb
//
// Frames: W x H, rgb24, 50 a second. tools/live/make_video.sh turns them into a video with sound.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "effects.h"
#include "parade_data.h"
#include "old_ear.h"
#include "ear.h"
#include "room.h"
#include "live.h"

using namespace parade;

static const int STICKS = 4, LEDS = 140;
static const int W = 1280, H = 720, PANEL_W = 400, STICK_W = 12, STICK_GAP = 64, LED_H = 4, TOP = 96;
static const char* PROGS[] = {"wash", "twinkle", "pulse", "chase", "sweep", "rise", "ping", "stack", "checker", "build", "firework",
                              "helix", "rain", "towers", "snake", "shatter", "ladder", "tide", "zipper", "echo", "sunrise"};
static const char* CLASSES[] = {"still", "calm", "mid", "high"};

static std::vector<unsigned char> img((size_t)W * H * 3);

static void stick(int panel, int k, const float* led) {
  const int x0 = 40 + panel * PANEL_W + (PANEL_W - (STICKS * STICK_W + (STICKS - 1) * STICK_GAP)) / 2 + k * (STICK_W + STICK_GAP);
  for (int i = 0; i < LEDS; i++) {
    unsigned char c[3];
    for (int j = 0; j < 3; j++) { float v = led[i * 3 + j]; v = v < 0 ? 0 : (v > 1 ? 1 : v); c[j] = (unsigned char)lroundf(powf(v, 0.8f) * 255); }
    const int y0 = TOP + (LEDS - 1 - i) * LED_H;
    for (int y = y0; y < y0 + LED_H; y++) for (int x = x0; x < x0 + STICK_W; x++) memcpy(&img[((size_t)y * W + x) * 3], c, 3);
  }
}
static void mark(int panel, bool on) {        // a small square under the panel: lit for 80 ms on each beat
  const int x0 = 40 + panel * PANEL_W + PANEL_W / 2 - 5, y0 = TOP + LEDS * LED_H + 22;
  for (int y = y0; y < y0 + 10; y++) for (int x = x0; x < x0 + 10; x++) memset(&img[((size_t)y * W + x) * 3], on ? 230 : 40, 3);
}

static Room room;

int main(int argc, char** argv) {
  if (argc < 4) { fprintf(stderr, "sim song.pcm effect song-id [log]\n"); return 2; }
  FILE* in = fopen(argv[1], "rb");
  if (!in) { perror(argv[1]); return 1; }
  const fx::Effect* oldFx = fx::byId(argv[2]);
  if (!oldFx) { fprintf(stderr, "no effect %s\n", argv[2]); return 1; }
  const Song* song = nullptr;
  for (int i = 0; i < SONG_COUNT; i++) if (!strcmp(SONGS[i].id, argv[3])) song = &SONGS[i];
  FILE* log = argc > 4 ? fopen(argv[4], "w") : nullptr;
  if (log) setvbuf(log, nullptr, _IOLBF, 0);      // whoever reads the frames may stop first (ffmpeg at the end of the sound)

  static ear::Ear e;
  static live::Director dir;
  int16_t pcm[ear::BLOCK];
  float x[ear::BLOCK];
  int32_t st[ear::BLOCK * 2];
  uint32_t blocks = 0;
  // the old mode's beats, as lights.cpp keeps them
  double beatAt[4] = {0, 0, 0, 0};
  float beatLevel[4] = {0, 0, 0, 0};
  int beatsKept = 0, beatCount = 0;
  double oldBeatMs = -1e9, newBeatMs = -1e9;
  uint32_t lastSeq = 0, lastBeat = 0;
  ShowCursor sc[STICKS];
  BeatCursor bc[STICKS];
  std::vector<float> led(LEDS * 3);
  bool more = true;
  for (int frame = 0; more; frame++) {
    const double t = frame * 20.0;                           // ms
    while ((blocks + 1) * 8.0 <= t + 8.0) {
      if (fread(pcm, sizeof(int16_t), ear::BLOCK, in) != (size_t)ear::BLOCK) { more = false; break; }
      for (int i = 0; i < ear::BLOCK; i++) x[i] = pcm[i] / 32768.0f;
      room.run(x, ear::BLOCK);
      for (int i = 0; i < ear::BLOCK; i++) st[2 * i] = st[2 * i + 1] = (int32_t)lroundf(fmaxf(-1.0f, fminf(0.999f, x[i])) * 8388608.0f) << 8;
      oldear::hear(st);
      float lvl;
      if (oldear::takeBeat(&lvl)) {
        for (int i = 3; i > 0; i--) { beatAt[i] = beatAt[i - 1]; beatLevel[i] = beatLevel[i - 1]; }
        beatAt[0] = blocks * 8.0; beatLevel[0] = lvl; beatCount++;
        if (beatsKept < 4) beatsKept++;
        oldBeatMs = blocks * 8.0;
      }
      e.hear(x);
      dir.heard(e);
      blocks++;
      const live::Show& s = dir.show();
      if (log && s.beat != lastBeat && s.cur.burn && (s.beat & 7) == 0) fprintf(log, "held %.1f s  drive %d detail %d rate %d\n", blocks * 0.008, s.drive, s.detail, s.rate);
      if (s.beat != lastBeat) { lastBeat = s.beat; newBeatMs = s.beatBlock * 8.0; if (log) fprintf(log, "beat %.0f %u %.1f %d\n", s.beatBlock * 8.0, s.beat, e.bpm(), e.coasting() ? 1 : 0); }
      const live::LiveCue& c = s.hasNext ? s.next : s.cur;
      if (c.seq != lastSeq && log) {
        lastSeq = c.seq;
        fprintf(log, "cue %.1f s  %-5s bar %-3d %-8s per %-3d flags %02x len %d  bright %d  drops %u%s\n", (c.startQ / 1024.0 - s.beat) * s.period * 0.008 + s.beatBlock * 0.008,
                CLASSES[dir.cls()], dir.bar(), PROGS[c.cue.effect], c.cue.speed / 4, c.cue.set, c.lenQ >> 12, c.cue.brightness, dir.drops(), dir.building() ? "  building" : "");
      }
    }
    if (!more) break;
    memset(img.data(), 0, img.size());
    // left: the old mode
    for (int p = 0; p < STICKS; p++) {
      fx::Ctx c = {};
      c.t = (float)(t / 1000.0); c.k = p; c.gx = p / (float)(STICKS - 1); c.gn = STICKS;
      c.hasColor = false;
      c.bn = beatCount;
      for (int i = 0; i < 4; i++) { c.ba[i] = i < beatsKept ? (float)((t - beatAt[i]) / 1000.0) : 99.0f; if (c.ba[i] < 0) c.ba[i] = 0; c.bl[i] = i < beatsKept ? beatLevel[i] : 0.0f; }
      float q[fx::QN];
      if (oldFx->prep) { oldFx->prep(c, q); c.q = q; }
      for (int i = 0; i < LEDS; i++) oldFx->fn((i + 0.5f) / LEDS, i, LEDS, c, &led[i * 3]);
      stick(0, p, led.data());
    }
    mark(0, t - oldBeatMs < 80);
    // middle: the music-driven show
    for (int p = 0; p < STICKS; p++) {
      ShowFrame f;
      const float level = live::prep(dir.show(), (float)(t / 8.0), p + 1, STICKS, LEDS, f);
      const float gain = powf(level, 1.1f);
      for (int i = 0; i < LEDS; i++) { showPixel(f, i, LEDS, &led[i * 3]); for (int k = 0; k < 3; k++) led[i * 3 + k] *= gain; }
      stick(1, p, led.data());
    }
    mark(1, t - newBeatMs < 80 && t >= newBeatMs);
    // right: the scored show
    if (song) {
      for (int p = 0; p < STICKS; p++) {
        Look base;
        const Look L = resolve(*song, p + 1, STICKS, (int32_t)t, base);
        const float gain = L.off || !L.started ? 0.0f : powf(L.brightness, 1.1f);
        if (L.fx) {
          ShowFrame f;
          showPrep(*song, *L.cue, L.at, L.end, p + 1, STICKS, LEDS, (int32_t)t, sc[p], f);
          for (int i = 0; i < LEDS; i++) { showPixel(f, i, LEDS, &led[i * 3]); for (int k = 0; k < 3; k++) led[i * 3 + k] *= gain; }
        } else for (int i = 0; i < LEDS * 3; i++) led[i] = 0;
        stick(2, p, led.data());
      }
    }
    fwrite(img.data(), 1, img.size(), stdout);
  }
  if (log) fclose(log);
  return 0;
}
