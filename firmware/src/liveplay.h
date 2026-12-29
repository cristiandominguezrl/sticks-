// The music-driven show on the stick: the glue between src/live.h, src/livewire.h, the
// microphone, the mesh and the strip.
#pragma once
#include <ArduinoJson.h>

namespace liveshow {

bool known(const char* effectId);          // "live" or one of the s-<name> show effects

// --- the stick that listens ---
void heard(const float* block, uint32_t endedAt);   // endedAt: millis() at the end of the block            // one block of sound (128 samples, -1..1), from audio.cpp
void loop();                               // main loop, without the lock: passes the show on to the group

// --- every stick, with the state lock held ---
void fromStick(JsonObjectConst m);         // {t:"lv"}, {t:"lk"} and {t:"le"} from the listening stick
// The frame for scene effect `effectId` at `atMs` (millis()): false when it is not one of ours.
// `hasColor`/`rgb`: the scene's colour; `seconds`: the shared effect time; `mic`: the scene listens.
bool select(const char* effectId, uint32_t atMs, bool hasColor, const float rgb[3], float seconds, bool mic, int participants, float place);

// --- the strip, after select(), no lock needed ---
void fxPrep(int pixels);
void fxPixel(int i, int n, float out[3]);

// for /api/system
void json(JsonObject o);

}  // namespace liveshow
