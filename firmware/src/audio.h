// The microphone. The leading stick listens for beats and tells the others, so all of them pulse
// together. On 2026-11-26 the microphone was seen to deliver room noise on one channel; beat detection has not been tried with real music yet.
#pragma once
#include <Arduino.h>

namespace audio {

void begin();
void loop();          // returns quickly; call every loop
bool takeBeat(float* level);   // a beat was heard since last asked (only on the stick that listens)

// For checking the microphone from outside (GET /api/system).
const char* status();   // off, on, failed, skipped
float level();          // loudness of the last 20 ms, 0..1
float peakLevel();      // loudest since last asked
float usualLevel();     // the level a beat has to stand out from
float wideLevel();      // the whole sound over about 50 ms
float tempo();          // beats a minute once a steady tempo is found, else 0
float sure();           // how strongly the last four seconds repeat at that tempo, 0..1
float standOut();       // most a sound stood out from the usual level since last asked (a beat needs 1.5)
float channelLevel(int c);   // loudness on each of the two I2S channels
uint32_t blocksRead();
uint32_t blocksLost();      // about how many blocks were lost because the loop came back too late
uint32_t longestGapMs();    // the longest time between two looks at the microphone since last asked

}  // namespace audio
