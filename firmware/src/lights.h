// Drives the LED strip: the running effect, plus the short patterns that say what the stick is
// doing (looking for Wi-Fi, in setup, being identified, updating).
#pragma once
#include "fleetlog.h"
#include <Arduino.h>

namespace lights {

enum Status { RUNNING, SETUP, JOINING };

void begin();
void loop();                      // draws one frame when it is time for one
void resize();                    // call after the LED count changes
void setStatus(Status s);
// While a stick has no Wi-Fi it shows the setup or joining pattern for a while, then plays its
// saved effect on its own. Holding keeps the pattern on: a stick that was never given a Wi-Fi,
// or one whose setup network a phone has joined.
void holdStatus(bool yes);
// Update state is separate from the Wi-Fi status. A reconnect cannot interrupt it.
void updateStarted();
void setProgress(float fraction);
void updateComplete();
void updateCancelled();
void updateStats(uint32_t& frames, uint32_t& errors);
void countTest(int n);            // show the first n LEDs with a green light on the last; 0 ends it
void identify();                  // three warm-white flashes
void fire(uint32_t afterMs = 0);  // one warm comet from the bottom to the top, now or in a moment
void joined();                    // joined the Wi-Fi: a cyan comet climbs the stick and the effect arrives behind it
void cue(int kind, int32_t inMs);  // play a cue (fx::cueById) once, starting inMs from now; negative = it already started
void beat(float level, int n);     // the music hit beat number n: remembered for the effects, the strip swells and falls away
// Living Day's celebrations (the "celebrate" command): the form the stick that heard it gives one
// in the color rgb (rgb[0] < 0: gold) at this time of day, 0 kept for the morning, -1 not played
// (the stick is not on Living Day, a desk or a show has it, or one is playing), and in inMs when it
// should start (a quarter hour after waking for one kept); then celebrate() starts it on every stick
// at the same instant of the shared clock.
int celebrateForm(const float rgb[3], uint32_t* inMs);
void celebrate(int form, const float rgb[3], uint32_t atClock);
// Living Day at another time of day for a while, for trying it: from `minutes`, `rate` times as
// fast as the clock (60: an hour a minute), for at most 15 minutes; minutes < 0 stops it.
void preview(float minutes, float rate);
fleet::Drive drive();              // how hard the LEDs are working right now, for the logbook
void probe(float out[5], bool brightest);   // what the strip was last sent, or the brightest frame since last asked
float rate();                     // strip updates a second, measured
uint32_t mended();                // values the guard before the LEDs put right since the start (src/compose.h); 0 when every effect is sound
int blur();                       // pictures averaged into each frame: 1 on a short stick, up to 3 on a long one
bool steadyWire();                              // the strip is sent by memory transfer, not from an interrupt
float drawMs();                   // smoothed time to work out one frame, ms
void failed();                    // two red pulses at the bottom: the Wi-Fi could not be joined, or an update failed
void holdProgress(float fraction); // Boot button held: a red bar climbs, all red at 1 = let go to forget the Wi-Fi

}  // namespace lights
