// The plain data a stick holds. No hardware here, so the same code runs in the tests on a computer.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dmxpacket.h"

namespace model {

const int MAX_LEDS = 1200;

// One firmware runs every stick; a stick is told apart by how many LEDs it has. A long stick
// (6 ft, about 1,000 LEDs) is allowed more current, and its strip takes longer to send than one
// frame lasts, so it is driven differently (src/lights.cpp). A short stick (4 ft, about 400) is
// driven as it always was.
const int LONG_FROM = 600;             // more LEDs than this: a long stick
const uint16_t SHORT_SUPPLY_MA = 2600; // the most a short stick may draw (its charger gives 3 A)
const uint16_t LONG_SUPPLY_MA = 3000;  // and a long one: all the charger gives, with no margin
inline bool isLong(int leds) { return leds > LONG_FROM; }
inline uint16_t supplyFor(int leds) { return isLong(leds) ? LONG_SUPPLY_MA : SHORT_SUPPLY_MA; }
// The most sticks on one network, every group counted (AIL-232). 32: a heartbeat with a line of 32
// still fits one Wi-Fi frame (src/mesh.h, HEARTBEAT_MAX), and 32 sticks of 16 channels fill one DMX
// universe exactly (dmxpacket.h, autoAddress). A stick heard when the list is full is reported to
// the app by name (mesh.h, Mesh::full()).
const int MAX_STICKS = 32;

// Groups (docs/interface.md, "Groups"). Every stick belongs to exactly one group; each group has
// its own scene, leader and clock, so the sticks at home are not changed by the ones in the lab.
// A group id is 1 to 8 characters, a-z and 0-9, made once when the group is made and never
// changed: renaming a group or a new leader keeps it. A stick that has never been put in a group
// is in "main".
const char DEFAULT_GROUP[] = "main";
const char DEFAULT_GROUP_NAME[] = "Sticks";
inline bool validGroupId(const char* g) {
  if (!g) return false;
  size_t n = strlen(g);
  if (n < 1 || n > 8) return false;
  for (size_t i = 0; i < n; i++) if (!((g[i] >= 'a' && g[i] <= 'z') || (g[i] >= '0' && g[i] <= '9'))) return false;
  return true;
}

// What all sticks show together.
struct Scene {
  uint32_t rev = 1;             // goes up with every change; the highest wins
  bool on = true;
  uint32_t powerRev = 0;       // a group power command cancels temporary single-stick wakes
  char effect[12] = "rainbow";
  char color[12] = "auto";      // "auto", "white", a palette id, or "#rrggbb"
  float brightness = 0.85f;     // 0.05 .. 1
  float speed = 1.0f;           // 0 .. 2.5; 0 holds every effect still
  bool sync = true;
  bool audio = false;
  // Effect time was `tAt` seconds when the shared clock read `cAt` milliseconds. Every stick works
  // out the same effect time from these two numbers, so they stay in step without sending frames.
  float tAt = 0;
  uint32_t cAt = 0;
};

// Settings one stick holds for itself only. An empty string or a negative number means "not set".
struct Own {
  char effect[12] = "";
  char color[12] = "";
  float brightness = -1;
  float speed = -1;
  bool awake = false;          // temporary individual wake under group Off, never persisted
  bool off = false;             // switched off on its own (Solo, or "Off" on its screen); not kept over a restart
  bool any() const { return effect[0] || color[0] || brightness >= 0 || speed >= 0 || off || awake; }
  void clear() { effect[0] = 0; color[0] = 0; brightness = -1; speed = -1; off = awake = false; }
  bool same(const Own& o) const {
    return !strcmp(effect, o.effect) && !strcmp(color, o.color) && brightness == o.brightness && speed == o.speed && off == o.off && awake == o.awake;
  }
};

// Where a stick's lights are: the first lit LED's height above the floor and the lit length, in
// millimetres. `set`: measured on this stick (the app's Align screen), not the usual for its build.
struct Body {
  int16_t firstMm;
  uint16_t litMm;
  bool set;
};
static const int BODY_MIN_MM = 100, BODY_MAX_MM = 5000;   // the lit length; the first light is within +-BODY_MAX_MM

// The usual body from the number of LEDs, for the two builds there are: a PVC stick (5 ft, two
// reels, about 597 LEDs 1.983 mm apart up the stick, the strip ending 6 mm under the top) and a
// wood stick (4 ft, about 400 LEDs 2.46 mm apart, ending 25 mm under the top). The strip is taken
// to end where it does on those and to start as far down as its LEDs reach.
inline Body usualBody(int leds) {
  if (leds < 1) leds = 1;
  int len = leds >= 500 ? (leds * 1983 + 500) / 1000 : (leds * 2460 + 500) / 1000;
  if (len < 1) len = 1;
  if (len > BODY_MAX_MM) len = BODY_MAX_MM;
  return Body{(int16_t)((leds >= 500 ? 1518 : 1194) - len), (uint16_t)len, false};
}

// One stick: this one, or another one it has heard from.
struct Stick {
  char id[13] = "";             // Wi-Fi MAC as 12 hex digits; never changes
  char name[21] = "";
  uint8_t slot = 0;             // the number written on the stick; 0 = not numbered yet
  uint16_t leds = 0;
  bool startsAtBottom = true;   // which end pixel 0 is at
  // Where its lights are, in millimetres: how high the first lit LED is above the floor the stick
  // stands on (a base that lifts it counts), and how long the lit part is. litMm 0 = not set: the
  // usual for its build is taken (body()). Set from the app's Align screen (docs/interface.md).
  int16_t firstMm = 0;
  uint16_t litMm = 0;
  char fw[24] = "";                         // e.g. "0.9.13-dmx-groups"
  char group[9] = "main";       // its group's id (model::DEFAULT_GROUP until it is put in another)
  char groupName[21] = "Sticks";
  uint32_t groupNameRev = 0;    // goes up with every rename of the group; the highest wins
  // On loan: the group this stick was in before it was moved into a group that had sticks, so any
  // phone can send it back (docs/interface.md, "Lending a stick"). Empty when it is not on loan.
  char from[9] = "";
  char fromName[21] = "";
  Own own;
  // how it is doing
  bool online = false;
  int8_t rssi = 0;
  uint32_t ip = 0;
  uint32_t uptime = 0;          // seconds
  uint32_t heardAt = 0;         // this stick's own clock, when the other was last heard
  bool everHeard = false;
  uint32_t holdUntil = 0;       // a change made here is on its way to that stick: ignore older news until then
  bool streaming = false;       // showing live frames from a computer (src/livestream.cpp)
  // A lighting desk (src/dmx.cpp): the stick's desk setting (dmxp::Desk: off, auto, desk), its
  // fixture mode (dmxp::Mode), and the universe and start address it reads its channels from.
  // Address 0 means the default for its number (dmxp::autoAddress).
  uint8_t deskMode = dmxp::OFF;
  uint8_t dmxMode = dmxp::STANDARD;
  uint16_t dmxUniverse = 1;
  uint16_t dmxAddress = 0;
  uint8_t deskState = 0;        // 0 no desk, 1 waiting (Desk mode, dark), 2 live, 3 holding after the signal went
  uint16_t dmxStart() const { return dmxAddress ? dmxAddress : dmxp::autoAddress(slot); }

  Body body() const { return litMm ? Body{firstMm, litMm, true} : usualBody(leds); }

  bool defaultName() const {
    char d[21];
    snprintf(d, sizeof(d), "Stick %u", slot);
    return !name[0] || !strcmp(name, d) || !strcmp(name, "New stick");
  }
  void nameFromSlot() { if (slot) snprintf(name, sizeof(name), "Stick %u", slot); else strcpy(name, "New stick"); }
};

inline void copyText(char* dst, size_t size, const char* src) {
  if (!src) src = "";
  strncpy(dst, src, size - 1);
  dst[size - 1] = 0;
}

}  // namespace model
