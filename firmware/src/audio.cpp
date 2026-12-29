#include "audio.h"

#include <Preferences.h>
#include <driver/i2s.h>
#include <esp_system.h>
#include <soc/dport_reg.h>

#include "liveplay.h"
#include "state.h"

namespace audio {

static const int RATE = 16000;
static const int BLOCK = 128;                 // 8 ms of sound: short, so a beat is noticed soon after it sounds
// Whole-strip brightness must not pulse faster than 3 times a second (photosensitivity), so beats
// closer together than this are ignored.
static const uint32_t MIN_GAP_MS = 340;
// With no steady tempo, a hit counts as a beat when it is this much louder than the last half
// second or so. Measured: on a song with no clear pulse the loudest hits read 1.35 to 1.6.
static const float LOUDER_THAN_USUAL = 1.3f;
// Below this the room counts as quiet. Measured on a Mini on 2026-11-26: a quiet room reads about
// 0.0002, a phone playing music beside the stick about 0.001 with beats near 0.003.
static const float FLOOR = 0.0006f;

static bool ready = false;
static uint32_t startedAt = 0;
static float usual = 0, dc[2] = {0, 0};
// A beat is looked for in the lower part of the sound (80 Hz to about 1.5 kHz), where the pulse
// of the music is; cymbals above it would set off beats between the beats. A phone's speaker has
// nothing below a few hundred hertz, so a narrower, bass-only band hears only microphone noise.
static float low[2] = {0, 0};
static float quick = 0, wide = 0, before = 0, standout = 0;
// Tempo tracking. onset[] holds how sharply the sound rose in each of the last HIST blocks (8 ms
// each, about four seconds). lag is the time between beats in blocks (0 = no steady tempo found),
// sureness how strongly the history repeats at that lag, nextBeat the block at which the next
// pulse is due.
static const int HIST = 512;
static const int LAG_MIN = 38, LAG_MAX = 125;   // 304 ms to 1 s between beats: 197 down to 60 a minute
static const float LEAD = 2.0f;                 // blocks: beats are sent this early
static float onset[HIST];
static int at = 0;
static float lag = 0, sureness = 0, nextBeat = 0, recent = 0;
static uint32_t estimatedAt = 0, quiet = 0;
static int weak = 0, moved = 0;
static float movedBy = 0;
static float chan[2] = {0, 0};   // loudness last heard on each channel, for the readout
static uint32_t lastBeat = 0;
static bool beat = false;
static float beatLevel = 0;

// The microphone is switched on the first time it is needed, not at start-up. If switching it on
// ever crashes the board, a note left in flash stops the next start from trying again, so a bad
// microphone setup cannot keep a stick from running its lights.
static Preferences note;
static bool tried = false;
static const char* status_ = "off";          // off, on, failed, or skipped (the last attempt did not finish)
static float lastLoud = 0, peak = 0;
static uint32_t blocks = 0;
// When the block just read ended (millis). After a slow turn of the loop several are read at once,
// and only the newest of them ended now.
static uint32_t blockAt = 0;
// How much sound may wait while the loop does something else: QUEUE blocks of 8 ms. With 6, a slow
// turn of the loop lost sound (about one block in twelve with the show on), and since time is
// counted in blocks the music then seemed faster than it was: the hits told ahead fell at the
// wrong moment and were told again when heard.
static const int QUEUE = 16;
static uint32_t lost = 0, longest = 0, lookedAt = 0;   // blocks that did not fit, the longest wait between two looks, the last look

const char* status() { return status_; }
float level() { return lastLoud; }
float peakLevel() { float p = peak; peak = 0; return p; }
float usualLevel() { return usual; }
float wideLevel() { return wide; }
static float pulseBlocks() { return lag * 8 < 400 ? lag * 2 : lag; }
float tempo() { return lag > 0 ? 60000.0f / (pulseBlocks() * 8) : 0; }   // of the pulse the stick shows
float sure() { return sureness; }
float standOut() { float v = standout; standout = 0; return v; }   // most a sound stood out from the usual level since last asked
float channelLevel(int c);
uint32_t blocksRead() { return blocks; }
uint32_t blocksLost() { return lost; }
uint32_t longestGapMs() { uint32_t g = longest; longest = 0; return g; }

void begin() {
  note.begin("sticks-mic", false);
}

// The microphone's samples are written straight into memory by the chip, and a restart does not
// stop that (esp_restart resets the serial ports, timers and SPI, not I2S). Until the new start
// switches it off, sound would be written over the starting firmware. So it is switched off first.
#ifndef STICK_MIC_LEFT_ON              // a bench build leaves it on, to see what that does
static void offBeforeRestart() { DPORT_SET_PERI_REG_MASK(DPORT_PERIP_RST_EN_REG, DPORT_I2S0_RST); }
#endif

static void start() {
  tried = true;
  if (note.getBool("starting", false)) { Serial.println("microphone: the last attempt did not finish; left off"); note.putBool("starting", false); status_ = "skipped"; return; }
  note.putBool("starting", true);
  i2s_config_t config = {};
  config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
  config.sample_rate = RATE;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  // Both channels are read. The microphone speaks on one, and which one the driver calls "left"
  // differs between versions of the ESP32 software; the silent one is ignored below.
  config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.dma_buf_count = QUEUE;
  config.dma_buf_len = BLOCK;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = STICK_MIC_SCK;
  pins.ws_io_num = STICK_MIC_WS;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = STICK_MIC_SD;
  ready = i2s_driver_install(I2S_NUM_0, &config, 0, nullptr) == ESP_OK && i2s_set_pin(I2S_NUM_0, &pins) == ESP_OK;
#ifndef STICK_MIC_LEFT_ON
  esp_register_shutdown_handler(offBeforeRestart);
#endif
  startedAt = millis();
  status_ = ready ? "on" : "failed";
  Serial.printf("microphone: %s\n", ready ? "on" : "could not start");
}

float channelLevel(int c) { return chan[c & 1]; }

bool takeBeat(float* level) {
  if (!beat) return false;
  beat = false;
  *level = beatLevel;
  return true;
}

static void hear(const int32_t* samples);

void loop() {
  state::lock();
  bool listening = state::scene.audio && state::sticks.isLeader() && state::sticks.anyAwake() && !state::sticks.settling(millis());
  state::unlock();
#ifdef STICK_MIC_ALWAYS                // a bench build: the microphone runs on a stick that follows too
  listening = true;
#endif
  if (listening && !tried) start();
  if (!ready) return;
  // it has run for a few seconds without trouble: clear the note
  if (startedAt && millis() - startedAt > 5000) { note.putBool("starting", false); startedAt = 0; }

  // Everything that has arrived is taken, without waiting, so the lights never stall on the
  // microphone and a beat is not left sitting in the queue while a frame is sent to the strip.
  const uint32_t look = millis();
  if (listening && lookedAt) {
    const uint32_t waited = look - lookedAt;
    if (waited > longest) longest = waited;
    if (waited > QUEUE * 8) lost += (waited - QUEUE * 8 + 7) / 8;
  }
  lookedAt = listening ? look : 0;
  static int32_t samples[BLOCK * 2];
  for (int turn = 0; turn < QUEUE; turn++) {
    size_t got = 0;
    if (i2s_read(I2S_NUM_0, samples, sizeof(samples), &got, 0) != ESP_OK || got < sizeof(samples)) {
      // nothing is waiting: the block last read ended within the last 8 ms
      const int32_t off = (int32_t)(look - 4 - blockAt);
      if (turn) blockAt = off > 12 || off < -12 ? look - 4 : blockAt + off / 4;
      return;
    }
    blockAt += 8;
    if (!listening) continue;
    if ((int32_t)(look - blockAt) < 0 || look - blockAt > QUEUE * 8) blockAt = look;
    hear(samples);
  }
}

// The history, newest first: back = 0 is the block just heard.
static inline float past(int back) { return onset[(at - 1 - back + 2 * HIST) % HIST]; }

// Finds the tempo and where the beats fall. For each possible time between beats, the history is
// compared with itself shifted by that time; music with a steady pulse matches itself best at the
// beat's own spacing. Then the beats are lined up: the position that collects the most "rises"
// when stepped back through the history at that spacing is where the beats are.
static void findTempo() {
  static float match[LAG_MAX + 2];
  float power = 0;
  for (int i = 0; i < HIST; i++) power += past(i) * past(i);
  power /= HIST;
  if (power < 0.0005f) { if (sureness < 0.12f) lag = 0; sureness *= 0.8f; return; }

  // With a tempo already found, only spacings close to it are looked at: a song does not change
  // tempo from one half second to the next, but a busy bar can make another spacing fit better
  // for a moment.
  bool had = lag > 0;
  int from = had ? max(LAG_MIN, (int)(lag * 0.95f)) : LAG_MIN, to = had ? min(LAG_MAX, (int)(lag * 1.05f + 1)) : LAG_MAX;
  int best = 0;
  float bestScore = 0;
  for (int L = from - 1; L <= to + 1; L++) {
    float sum = 0;
    for (int i = 0; i + L < HIST; i++) sum += past(i) * past(i + L);
    match[L] = sum / (HIST - L);
    if (L < from || L > to) continue;
    // ordinary tempos (around 120 a minute) are preferred when half or double fits as well
    float octaves = log2f(L / 62.0f);
    float score = match[L] * expf(-0.5f * octaves * octaves / 0.8f);
    if (score > bestScore) { bestScore = score; best = L; }
  }
  if (!best) return;
  // Half the spacing fits music almost as well as the spacing itself whenever the true beat is the
  // faster one (every second beat still lines up). Then the faster one is the beat.
  if (!had) {
    int half = (best + 1) / 2;
    if (half >= LAG_MIN) {
      float sum = 0;
      for (int i = 0; i + half < HIST; i++) sum += past(i) * past(i + half);
      float fit = sum / (HIST - half);
      if (fit > 0.5f * match[best]) {
        // the two neighbours are needed for the fine adjustment below
        for (int L = half - 1; L <= half + 1; L += 2) {
          float t = 0;
          for (int i = 0; i + L < HIST; i++) t += past(i) * past(i + L);
          match[L] = t / (HIST - L);
        }
        match[half] = fit;
        best = half;
      }
    }
  }
  float now_ = match[best] / power;
  sureness += (now_ - sureness) * 0.5f;
  if (had) {
    // the tempo is let go only after it has stopped fitting for about two seconds
    // (measured: a song with a clear pulse reads 0.5 to 0.65 here; one where the tracker wandered, about 0.33)
    weak = now_ < 0.3f ? weak + 1 : 0;
    if (weak >= 5) { lag = 0; weak = 0; sureness = 0; return; }
  } else if (sureness < 0.42f) return;

  // the exact spacing lies between whole blocks: take the top of the curve through three points
  float y0 = match[best - 1], y1 = match[best], y2 = match[best + 1];
  float bend = y0 - 2 * y1 + y2;
  float exact = best + (bend < 0 ? 0.5f * (y0 - y2) / bend : 0.0f);
  exact = constrain(exact, best - 0.5f, best + 0.5f);
  // a tempo that is already held moves slowly: one reading is a rough thing, and following each
  // one makes the pulse wander
  lag = had ? lag + (exact - lag) * 0.1f : exact;

  // where the beats fall
  int steps = (int)(lag + 0.5f), where = 0;
  float most = -1;
  for (int p = 0; p < steps; p++) {
    float sum = 0;
    for (float back = (float)p; back < HIST - 1; back += lag) {
      int i = (int)(back + 0.5f);
      // a beat is a few blocks wide: its neighbours count for half
      sum += past(i) + 0.5f * (i > 0 ? past(i - 1) : 0) + 0.5f * (i + 1 < HIST ? past(i + 1) : 0);
    }
    if (sum > most) { most = sum; where = p; }
  }
  float lastOne = (float)blocks - where;                 // the block of the newest beat
  if (!had) {
    nextBeat = lastOne + pulseBlocks();
  } else {
    // keep the beat that is already scheduled and move it toward where the beats really are
    float off = fmodf(lastOne - nextBeat, lag);
    if (off > lag / 2) off -= lag;
    if (off < -lag / 2) off += lag;
    // A small difference is taken up gradually. A large one is a different idea of where the
    // beat is: it is believed only when three readings in a row say the same.
    if (fabsf(off) <= 3) { nextBeat += off * 0.4f; moved = 0; }
    else if (moved && fabsf(off - movedBy) <= 3) { if (++moved >= 3) { nextBeat += off; moved = 0; } }
    else { moved = 1; movedBy = off; }
  }
  while (nextBeat <= (float)blocks) nextBeat += pulseBlocks();
  while (nextBeat > (float)blocks + pulseBlocks() + 1) nextBeat -= pulseBlocks();
}

// One block of sound: updates the levels and decides whether a beat just happened.
static void hear(const int32_t* samples) {
  // Loudness of this block on each channel: of the whole sound, and of its low part alone.
  float sum[2] = {0, 0}, sumLow[2] = {0, 0};
  for (int i = 0; i < BLOCK * 2; i++) {
    int c = i & 1;
    float v = (samples[i] >> 8) / 8388608.0f;
    dc[c] += (v - dc[c]) * 0.03f;                 // the microphone's offset and rumble below about 80 Hz
    v -= dc[c];
    low[c] += (v - low[c]) * 0.45f;               // low-pass, about 1.5 kHz at 16 kHz
    sum[c] += v * v;
    sumLow[c] += low[c] * low[c];
  }
  chan[0] = sqrtf(sum[0] / BLOCK); chan[1] = sqrtf(sum[1] / BLOCK);
  int use = chan[1] > chan[0] ? 1 : 0;             // the channel the microphone speaks on
  float loud = chan[use], bass = sqrtf(sumLow[use] / BLOCK);
  lastLoud = loud; if (loud > peak) peak = loud; blocks++;
  // the second listening engine and the music-driven show (src/liveplay.h) take the same block
  {
    static float mono[BLOCK];
    for (int i = 0; i < BLOCK; i++) mono[i] = (samples[i * 2 + use] >> 8) / 8388608.0f;
    liveshow::heard(mono, blockAt);
  }

  // Three followers: the low part over about 20 ms (quick), over about half a second (usual), and
  // the whole sound over about 50 ms (wide, to tell music from a quiet room).
  before = quick;
  if (usual > 0 && quick / usual > standout) standout = quick / usual;
  quick += (bass - quick) * 0.4f;
  wide += (loud - wide) * 0.15f;

  bool music = wide > FLOOR;
  quiet = music ? 0 : quiet + 1;
  float ratio = quick / (usual + 0.00001f);

  // How sharply the sound just rose, one number per block, kept for the last four seconds. The
  // tempo is read from this history, not from single hits.
  float rise = music ? min(3.0f, max(0.0f, quick - before) / (usual + 0.00001f)) : 0.0f;
  onset[at] = rise;
  at = (at + 1) % HIST;
  recent = max(rise, recent * 0.99f);

  if (quiet > 190) {                               // a second and a half of quiet: the music stopped
    if (lag > 0) { lag = 0; sureness = 0; }
  } else if (blocks - estimatedAt >= 48) {         // about every 0.4 s
    estimatedAt = blocks;
    findTempo();
  }

  uint32_t now = millis();
  if (lag > 0) {
    // The tempo is known: beats are sent when they are due, a touch early to make up for the time
    // it takes to reach the lights. Faster than 150 a minute, every second beat is shown.
    if ((float)blocks + LEAD >= nextBeat) {
      nextBeat += pulseBlocks();
      if (now - lastBeat > MIN_GAP_MS) {
        lastBeat = now;
        beat = true;
        beatLevel = constrain(0.6f + recent * 0.5f, 0.6f, 1.0f);
      }
    }
  } else if (music && ratio > LOUDER_THAN_USUAL && quick > before && now - lastBeat > MIN_GAP_MS) {
    // No steady tempo (speech, a quiet passage, the first seconds of a song): each hit that
    // stands out is shown as it comes.
    lastBeat = now;
    beat = true;
    beatLevel = constrain(0.55f + (ratio - 1.1f) * 0.9f, 0.55f, 1.0f);
  }
  usual += (bass - usual) * 0.016f;
}

}  // namespace audio
