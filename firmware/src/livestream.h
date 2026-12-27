// Live frames from a computer on the Wi-Fi (UDP port 4878). See src/frames.h for the rules and
// docs/interface.md, "Live frames", for the packet.
#pragma once
#include <ArduinoJson.h>

#include "frames.h"

namespace stream {

// Takes every packet waiting on the port, keeps the newest frame, and ends stream mode when the
// frames stop. Called from the LED loop, which runs on the main loop. Opens the port once the
// stick is on a Wi-Fi.
void poll(uint32_t now);
bool active();
bool takeFresh(frames::Packet* out);
void json(JsonObject o);   // for /api/system: on, frames, dropped, bad, seq, ago

}  // namespace stream
