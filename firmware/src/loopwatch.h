// The restart on a hang (0.9.47).
//
// The main loop does everything a stick is seen to do: the button, the other sticks, the songs,
// the strip. If it ever stops (a wait that never ends, two parts each waiting for the other), the
// stick would keep its last picture until someone pulled the plug. So the loop has to report in
// (`alive`) on every pass. If it has not for HANG_S seconds, the chip's own watchdog restarts
// the stick, and the logbook counts that start as a crash (fleet.cpp).
//
// HANG_S is far above the longest wait the loop takes on purpose (a few seconds, joining a
// network), so a slow moment is never taken for a hang.
//
// It also keeps a note of where the loop was. Before each part of the loop runs, its name goes
// into a few bytes of memory that a restart does not clear (`at`). After a start that followed a
// hang or a crash, that name is saved and shows in /api/system as "stopped": where the stick was
// the last time it stopped by itself, and how many times that has happened. A power cut clears
// those bytes, so a stick that was unplugged leaves no note.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace loopwatch {

const uint32_t HANG_S = 30;

enum Stage : uint8_t {
  SETUP, BUTTON, NET, UPDATE, FLEET, FAR, CLOCK, WEB, GAME, PAIR, AUDIO, LIVE, SONG, FOLLOW, STATE, LIGHTS, IDLE, RESTART,
  STAGES
};

void starting();              // first thing in setup(): a crash from here on counts as one while starting
void begin();                 // in setup(), after fleet::begin(): reads the note of the last start
void arm();                   // at the end of setup(): from here the loop has to report in
void at(Stage s);             // the loop is about to run this part
void alive();                 // once every pass of the loop
void watch(bool on);          // while a computer's frames play: notes which parts hold up the slow passes
void heldJson(JsonObject o);  // {"net": 812, "lights": 95}: ms each part took in passes of SLOW_MS or more
const uint32_t SLOW_MS = 40;
void json(JsonObject o);      // {"at": "lights", "count": 2}, for /api/system; empty when it never happened

}  // namespace loopwatch
