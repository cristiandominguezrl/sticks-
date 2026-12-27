// A lighting desk on the Wi-Fi: Art-Net (UDP 6454) and sACN (UDP 5568). See src/dmxpacket.h for
// the packets, the two fixture modes and their channels, and docs/interface.md, "Lighting desks".
//
// Each stick has a desk setting, stored with it and set from the app:
//   Off   it ignores desks
//   Auto  a desk takes over while it sends; 3 s after the last sACN packet, or 10 s after the last
//         Art-Net packet, the stick shows the app's scene again
//   Desk  the stick belongs to the desk. It is dark until the first packet. When the signal goes
//         it holds the last look for ever, with the strobe stopped. It leaves Desk mode only when
//         the app switches it to Off or Auto.
// While the desk decides (active()), state::effectId() and the others ask here first.
#pragma once
#include <ArduinoJson.h>
#include <stdint.h>

namespace dmx {

// Reads every packet waiting on both ports, answers Art-Net polls and follows changes to the
// stick's desk setting, universe, address and mode. Called from the LED loop. Takes the state lock.
void poll(uint32_t now);

bool active();               // the desk decides what the stick shows
bool owned();                // the stick is in Desk mode, whatever the signal is doing
bool waiting();              // Desk mode, nothing received yet since the stick started: dark

// Valid while active(); call with the state lock held.
const char* effectId();      // an effect id, or "solid"
bool rgb(float out[3]);      // true when the colour is the desk's red, green and blue (16-bit, as floats)
const char* colorId();       // otherwise a palette id or "auto"
float brightness();          // 0 to 1
float speed();               // 0 to 2.5
bool together();             // on the sticks' shared clock
float effectTime(uint32_t clockMs, float shared, float speed);
bool strobeOpen(uint32_t clockMs);   // always true once the signal is lost

const char* stateName();     // "off", "idle", "waiting", "live" or "holding"
void json(JsonObject o);     // for /api/system

}  // namespace dmx
