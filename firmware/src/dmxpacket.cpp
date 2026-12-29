#include "dmxpacket.h"

#include <math.h>
#include <string.h>

namespace dmxp {

// Effect numbers, published in fixtures/. Append only: never renumber, never reuse a number.
const Numbered EFFECTS[] = {
  {1, "rainbow"}, {2, "comet"}, {3, "sparkle"}, {4, "breathe"}, {5, "wipe"}, {6, "fire"}, {7, "pulse"},
  {8, "chase"}, {9, "wave"}, {10, "scanner"}, {11, "plasma"}, {12, "confetti"}, {13, "relay"},
  {14, "snake"}, {15, "pingpong"}, {16, "ripple"}, {17, "rain"}, {18, "aurora"}, {19, "stack"},
  {20, "stripes"}, {21, "harvest"}, {22, "candle"}, {23, "halloween"}, {24, "christmas"}, {25, "snow"},
  {26, "valentine"}, {27, "newyear"}, {28, "thump"}, {29, "meter"}, {30, "sparks"}, {31, "hop"},
  {32, "beatrelay"}, {33, "beatripple"},
};
const int EFFECT_COUNT = sizeof(EFFECTS) / sizeof(EFFECTS[0]);
const char* const NOT_ON_DESK[] = {"insync", "livingday", "celebrate", "orrery", "locksmith", "murmur", "counter", "eclipse", "imprint", "refrain",
                                   "swell", "gather", "arch", "lighthouse", "unison", "morse", "plumb", "loom", "arrival", "duet",
                                   "shutter", "flashbulbs", "blackout", "surge"};
const int NOT_ON_DESK_COUNT = sizeof(NOT_ON_DESK) / sizeof(NOT_ON_DESK[0]);

const char* const PALETTE_IDS[PALETTE_COUNT] = {"pink", "yellow", "cyan", "lime", "orange", "violet"};

const char* effectFor(uint8_t value) {
  for (int i = 0; i < EFFECT_COUNT; i++) if (EFFECTS[i].number == value) return EFFECTS[i].id;
  return nullptr;
}

static uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

// ---------------------------------------------------------------- packets

bool parseArtnet(const uint8_t* p, size_t len, Universe* out) {
  const size_t HEAD = 18;
  if (len < HEAD || memcmp(p, "Art-Net\0", 8) != 0) return false;
  uint16_t opcode = (uint16_t)(p[8] | (p[9] << 8));        // the only little-endian field
  if (opcode != 0x5000) return false;
  if (be16(p + 10) < 14) return false;                      // protocol version
  uint16_t n = be16(p + 16);
  if (n < 2 || n > 512 || len < HEAD + n) return false;
  uint16_t port = (uint16_t)(((p[15] & 0x7f) << 8) | p[14]);   // net, sub-net and universe
  out->universe = (uint16_t)(port + 1);
  out->slots = n;
  out->data = p + HEAD;
  out->sacn = false;
  out->priority = 100;
  out->terminated = false;
  return true;
}

bool parseSacn(const uint8_t* p, size_t len, Universe* out) {
  static const uint8_t ACN_ID[12] = {'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0, 0, 0};
  const size_t HEAD = 126;                                  // up to and including the start code
  if (len < HEAD) return false;
  if (be16(p) != 0x0010 || be16(p + 2) != 0 || memcmp(p + 4, ACN_ID, 12) != 0) return false;
  if (be32(p + 18) != 0x00000004) return false;             // root layer: E1.31 data (not extended or discovery)
  if (be32(p + 40) != 0x00000002) return false;             // framing layer: DMP
  uint8_t options = p[112];
  if (options & 0x80) return false;                         // preview data, for a desk's own screens
  uint16_t universe = be16(p + 113);
  if (universe < 1 || universe > MAX_UNIVERSE) return false;
  if (p[117] != 0x02 || p[118] != 0xa1 || be16(p + 119) != 0 || be16(p + 121) != 1) return false;
  uint16_t count = be16(p + 123);                           // the start code and the values
  if (count < 1 || count > 513 || len < HEAD - 1 + count) return false;
  if (p[125] != 0) return false;                            // start code 0: dimmer levels
  out->universe = universe;
  out->slots = (uint16_t)(count - 1);
  out->data = p + HEAD;
  out->sacn = true;
  out->priority = p[108] > 200 ? 200 : p[108];
  out->terminated = (options & 0x40) != 0;
  return true;
}

bool isArtPoll(const uint8_t* p, size_t len) {
  return len >= 14 && memcmp(p, "Art-Net\0", 8) == 0 && p[8] == 0x00 && p[9] == 0x20;
}

static void text(uint8_t* at, size_t size, const char* s) {
  memset(at, 0, size);
  if (s) strncpy((char*)at, s, size - 1);
}

// Art-Net 4, ArtPollReply. Fields the stick has no use for stay 0.
size_t buildPollReply(const PollInfo& info, uint8_t out[ARTPOLLREPLY]) {
  memset(out, 0, ARTPOLLREPLY);
  memcpy(out, "Art-Net\0", 8);
  out[8] = 0x00; out[9] = 0x21;                             // OpPollReply, little-endian
  memcpy(out + 10, info.ip, 4);
  out[14] = 0x36; out[15] = 0x19;                           // port 6454, little-endian
  out[17] = 1;                                              // firmware revision of this reply format
  uint16_t port = (uint16_t)(info.universe - 1);            // Art-Net counts from 0
  out[18] = (uint8_t)((port >> 8) & 0x7f);                  // net
  out[19] = (uint8_t)((port >> 4) & 0x0f);                  // sub-net
  out[20] = 0x00; out[21] = 0xff;                           // OEM code: unknown
  out[23] = 0xe0;                                           // indicators normal, addresses set over the network
  text(out + 26, 18, info.shortName);
  text(out + 44, 64, info.longName);
  text(out + 108, 64, info.report);
  out[173] = 1;                                             // one port
  out[174] = 0x80;                                          // it takes DMX from the network
  out[182] = 0x80;                                          // and shows it
  out[190] = (uint8_t)(port & 0x0f);                        // its universe
  memcpy(out + 201, info.mac, 6);
  memcpy(out + 207, info.ip, 4);
  out[211] = 1;                                             // bind index
  out[212] = 0x08;                                          // 15-bit port addresses
  out[217] = 0x00;                                          // on signal loss: hold
  return ARTPOLLREPLY;
}

// ---------------------------------------------------------------- channels

float speedFor(uint8_t rate) {
  if (rate == 0) return 0;
  if (rate <= 128) return 0.1f * powf(10.0f, (rate - 1) / 127.0f);
  return powf(2.5f, (rate - 128) / 127.0f);
}

// Channel ranges. The fixture definitions in fixtures/ list the same ranges.
Settings decode(const uint8_t* ch, Mode mode) {
  Settings s;
  s.dimmer = be16(ch) / 65535.0f;                           // 1-2
  for (int c = 0; c < 3; c++) s.rgb[c] = be16(ch + 2 + 2 * c) / 65535.0f;   // 3-8
  int st = ch[8];                                           // 9: 0-7 open, 8-255 from 1 to 10 flashes a second
  s.strobeHz = st < 8 ? 0 : 1.0f + (st - 8) * ((MAX_STROBE_HZ - 1.0f) / 247.0f);
  s.effect = effectFor(ch[9]);                              // 10
  s.speed = speedFor(ch[10]);                               // 11
  if (mode == EXTENDED) {
    // 12, palette: 0-15 red, green and blue; six colours of 16 values from 16; 112-127 auto;
    // 128-255 red, green and blue again (kept for later)
    int c = ch[11];
    if (c >= 16 && c < 16 + 16 * PALETTE_COUNT) { s.color = Settings::PALETTE; s.palette = (c - 16) / 16; }
    else if (c >= 112 && c < 128) s.color = Settings::AUTO;
    else s.color = Settings::RGB;
    s.together = ch[12] < 128;                              // 13: 0-127 shared clock, 128-255 own
  }
  return s;
}

bool strobeOpen(float hz, uint32_t clockMs) {
  if (hz <= 0) return true;
  if (hz > MAX_STROBE_HZ) hz = MAX_STROBE_HZ;
  uint32_t period = (uint32_t)(1000.0f / hz + 0.5f);
  uint32_t on = period / 2 < FLASH_MS ? period / 2 : FLASH_MS;
  return clockMs % period < on;
}

float Timing::time(uint32_t clockMs, float speed, float shared) {
  if (!anchored_) { anchored_ = true; t_ = shared; speed_ = speed; at_ = clockMs; }
  if (speed != speed_) {
    t_ += (int32_t)(clockMs - at_) / 1000.0f * speed_;
    at_ = clockMs;
    speed_ = speed;
  }
  return t_ + (int32_t)(clockMs - at_) / 1000.0f * speed_;
}

// ---------------------------------------------------------------- the listener

void Listener::setPatch(uint16_t universe, uint16_t address, Mode mode, Desk desk) {
  if (desk != desk_) {
    // A stick switched into Desk mode waits, dark, for the desk; one switched out lets go of it.
    if (desk == OFF || desk_ == OFF) { live_ = false; seen_ = false; memset(ch_, 0, sizeof(ch_)); }
    if (desk == DESK && desk_ == AUTO) seen_ = live_;
    desk_ = desk;
  }
  universe_ = universe; address_ = address; mode_ = mode;
  setLive(live_);
}

void Listener::setLive(bool on) {
  live_ = on;
  bool a = active();
  if (a != wasActive_) { wasActive_ = a; changed_ = true; }
}

bool Listener::offer(const uint8_t* p, size_t len, bool sacnPort, uint32_t now) {
  if (desk_ == OFF) return false;
  Universe u;
  if (!(sacnPort ? parseSacn(p, len, &u) : parseArtnet(p, len, &u))) { bad++; return false; }
  if (u.universe != universe_) { others++; return false; }
  if (u.sacn) {
    bool held = now - priorityAt_ < SACN_END_MS;
    if (held && u.priority < priority_) return false;       // a desk of higher priority is sending
    priority_ = u.priority;
    priorityAt_ = now;
    if (u.terminated) {                                     // the desk says it has stopped: as if the signal were lost
      priorityAt_ = 0;
      setLive(false);
      return true;
    }
  }
  packets++;
  sacn = u.sacn;
  int n = footprint(mode_);
  for (int i = 0; i < MAX_CHANNELS; i++) {
    int at = address_ - 1 + i;
    ch_[i] = i < n && at < u.slots ? u.data[at] : 0;       // a short universe leaves the rest at 0
  }
  at_ = now;
  seen_ = true;
  setLive(true);
  return true;
}

void Listener::tick(uint32_t now) {
  if (live_ && now - at_ > (sacn ? SACN_END_MS : ARTNET_END_MS)) setLive(false);
}

}  // namespace dmxp
