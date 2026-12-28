// Parade shows on the stick: the glue between src/parade.h (pure logic), the baked songs
// (src/parade_data.h), the mesh, the strip and the app. See firmware/parade/README.md.
#pragma once
#include <ArduinoJson.h>

#include "parade.h"

namespace parade {

// --- call these with the state lock held ---

// A phone's {t:"show", song, pos, lead}: false for a song this firmware does not have.
bool phoneStart(const char* id, int32_t posMs, int32_t leadMs, uint32_t now);
void phoneStop(uint32_t now);
// A show state another stick passed on ({t:"shows"}).
void fromStick(JsonObjectConst m);
// The `show` object for the app and /api/system.
void json(JsonObject o, uint32_t now);
// The same in parts (pieces.h): everything but the list of songs, and the songs one at a time.
void jsonHead(JsonObject o, uint32_t now);
bool songJson(int i, JsonObject s);
// A song is playing and its time is inside it.
bool active(uint32_t now);
void loadSongs();          // at start-up: the stick's stored songs (songstore.h) or the firmware's
bool busy(uint32_t now);   // a song is playing (stored songs are not changed then)
int songCount();           // the songs in use

// What the strip shows at `atMs` (millis()), while active(). `look.started` false: the stick's
// own scene, with the show's beats.
struct Frame {
  Look look;
  int bn = 0;          // beats passed
  float ages[4];       // seconds since each of the last four, newest first; 99 when none
  int32_t t = 0;       // song time in ms
};
bool frame(uint32_t atMs, Frame* out);

// The show effect (an FX cue, look.fx) of the frame last asked with frame(). fxPrep works the
// picture out for effect time `tSec` (song seconds; within a frame of the one asked) on a stick of
// `pixels` LEDs; fxPixel then gives pixel i of n. Same task as frame(), no lock needed.
void fxPrep(float tSec, int pixels);
void fxPixel(int i, int n, float out[3]);
// A score2 song's picture comes whole (fxWhole): worked out once for each frame() and written to
// `out` in one go by fxFill, pixels * 3 frame values times `gain`; it returns the picture's light
// at full brightness, as compose::paintEffect does. One picture a frame: no motion blur.
bool fxWhole();
float fxFill(float tSec, int pixels, float gain, float* out);

// Heroes: effects played by hand over the show or the scene (src/parade.h, "heroes").
// A phone's {t:"hit", fx, on}: stamps the start on the shared clock and passes it on. `on` is for
// a hold (blinders): true at the press and each repeat, false at the release. False for an fx this
// firmware does not have.
bool phoneHit(const char* fx, bool on, uint32_t now);
// A hit another stick passed on ({t:"hits", k, at, on}).
void hitFromStick(JsonObjectConst m);
// What lights.cpp needs to draw them at `atMs` (millis()): false when none is running.
struct HeroView {
  HeroState state;
  uint32_t clock = 0;
  int pos = 1, n = 1;
  bool showColors = false;   // a and b are the running show effect's colours
  int32_t beat = NO_BEAT;    // where the playing song is, 1024 a beat, or NO_BEAT
  uint8_t a[3] = {0, 0, 0}, b[3] = {0, 0, 0};
};
bool heroView(uint32_t atMs, HeroView* out);

// --- from the main loop, without the lock ---
void loop();               // one-shot cues at their time, and passing the state on every 3 s
bool takeChanged();        // the state changed since last asked: tell the phones

}  // namespace parade
