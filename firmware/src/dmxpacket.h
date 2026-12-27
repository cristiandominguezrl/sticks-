// A lighting desk drives a stick over the Wi-Fi: Art-Net and sACN (E1.31) packets, the stick's two
// fixture modes and what their channels mean.
//
// Each stick reads its channels from its own start address in one universe (docs/interface.md,
// "Lighting desks"). The channels pick one of the stick's own effects, its colour, brightness,
// strobe and rate; the stick still draws the effect itself. This file has no hardware in it: it
// reads a packet, keeps the stick's channels and turns them into settings. The tests in test/dmx run
// it on a computer; src/dmx.cpp gives it the packets that arrive.
//
// The two modes are published in fixture files (fixtures/) as "Standard v1" and "Extended v1".
// A published mode never changes: new behaviour goes into a new mode. The one change allowed is
// giving an unassigned effect number an effect.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace dmxp {

const uint16_t ARTNET_PORT = 6454;
const uint16_t SACN_PORT = 5568;
const uint16_t MAX_UNIVERSE = 63999;   // the highest sACN universe

// ---------------------------------------------------------------- packets

// One universe of DMX from either protocol. Universes are counted as sACN counts them, from 1.
// Art-Net counts from 0, so Art-Net universe 0 (net 0, sub-net 0, universe 0) is universe 1 here.
// This is how QLC+ numbers them: its universe 1 goes out as Art-Net 0 and as sACN 1.
struct Universe {
  uint16_t universe = 0;
  uint16_t slots = 0;                  // DMX values in the packet, 1 to 512
  const uint8_t* data = nullptr;       // value of DMX address 1 first
  bool sacn = false;
  uint8_t priority = 100;              // sACN only; Art-Net has none
  bool terminated = false;             // sACN only: the desk has stopped sending this universe
};

// False for anything that is not an ArtDmx packet (opcode 0x5000) of 2 to 512 values.
bool parseArtnet(const uint8_t* p, size_t len, Universe* out);
// False for anything that is not an E1.31 data packet with start code 0, including sACN
// discovery packets and packets marked "preview".
bool parseSacn(const uint8_t* p, size_t len, Universe* out);

// An ArtPoll: a desk asking which Art-Net nodes are on the network.
bool isArtPoll(const uint8_t* p, size_t len);
// The answer, so a desk lists the stick by name and universe. `out` holds ARTPOLLREPLY bytes.
const size_t ARTPOLLREPLY = 239;
struct PollInfo {
  uint8_t ip[4] = {0, 0, 0, 0};
  uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
  uint16_t universe = 1;               // counted from 1, as above
  const char* shortName = "";          // up to 17 characters are sent
  const char* longName = "";           // up to 63
  const char* report = "";             // up to 63
};
size_t buildPollReply(const PollInfo& info, uint8_t out[ARTPOLLREPLY]);

// ---------------------------------------------------------------- modes and channels

// What a stick does with a desk. Stored on the stick and set from the app.
enum Desk : uint8_t {
  OFF = 0,                             // ignores DMX
  AUTO = 1,                            // a desk takes over while it sends; the app gets the stick back when it stops
  DESK = 2,                            // the stick belongs to the desk: on signal loss it holds the last look
};
enum Mode : uint8_t {
  STANDARD = 0,                        // 11 channels
  EXTENDED = 1,                        // 13 channels: Standard plus palette and clock
};
const int MAX_CHANNELS = 13;
inline int footprint(Mode m) { return m == EXTENDED ? 13 : 11; }
inline uint16_t maxAddress(Mode m) { return (uint16_t)(512 - footprint(m) + 1); }

// The default start address: (number - 1) * 16 + 1, so sticks 1 to 8 sit at 1, 17, 33 ... 113 and
// both modes fit. Sticks 33 and up start again from 1; give them their own address or universe.
const int ADDRESS_STEP = 16;
inline uint16_t autoAddress(uint8_t slot) { return slot ? (uint16_t)(((slot - 1) % 32) * ADDRESS_STEP + 1) : 1; }

// Effect numbers on the effect channel: the DMX value is the effect's number. 0 is Solid (plain
// colour from red, green and blue). A number never changes and is never reused; a new effect takes
// the next free number. Values with no effect play Solid, so a show written for an older profile
// never meets a different effect.
struct Numbered { uint8_t number; const char* id; };
extern const Numbered EFFECTS[];
extern const int EFFECT_COUNT;
// Effects the firmware has that are not on the desk (the sync test pattern).
extern const char* const NOT_ON_DESK[];
extern const int NOT_ON_DESK_COUNT;
// The effect id for a DMX value, or nullptr for Solid.
const char* effectFor(uint8_t value);

// The palette colours, in the order the Extended mode's palette channel picks them.
const int PALETTE_COUNT = 6;
extern const char* const PALETTE_IDS[PALETTE_COUNT];

const float MAX_STROBE_HZ = 10.0f;     // the fastest the strobe flashes
const uint32_t FLASH_MS = 40;          // how long each flash stays on (half the period, when that is shorter)

// The effect speed for a rate value: 0 holds still, 1 is a tenth of normal speed, 128 normal, 255
// two and a half times. Each step is the same ratio within each half.
float speedFor(uint8_t rate);

// What the channels ask for.
struct Settings {
  float dimmer = 0;                    // 0 to 1, from 16 bits
  float rgb[3] = {0, 0, 0};            // 0 to 1 each, from 16 bits
  float strobeHz = 0;                  // 0: no strobe, else 1 to 10 flashes a second
  const char* effect = nullptr;        // effect id, or nullptr for Solid
  float speed = 1;                     // 0 to 2.5
  enum Color { RGB, PALETTE, AUTO } color = RGB;   // Extended only; Standard always uses red, green and blue
  int palette = 0;                     // index into PALETTE_IDS, when color is PALETTE
  bool together = true;                // on the sticks' shared clock; Standard always is
};

// Channel values from the stick's start address, ch[0] first: footprint(mode) of them.
Settings decode(const uint8_t* ch, Mode mode);

// Whether a strobing stick is lit at shared-clock time `clockMs`. Every stick uses the same clock,
// so sticks on the same strobe value flash together.
bool strobeOpen(float hz, uint32_t clockMs);

// Effect time for a stick on the desk's rate. While the rate stays the same, effect time runs at
// that speed from where it was when the rate last changed, counted on the shared clock, so sticks
// given the same rate stay in step. Starts from the app's shared effect time when the desk takes
// over, so the effect does not jump.
class Timing {
 public:
  void reset() { anchored_ = false; }
  // `shared`: the app's shared effect time at `clockMs`, used only to start from.
  float time(uint32_t clockMs, float speed, float shared);
 private:
  bool anchored_ = false;
  float t_ = 0, speed_ = 0;
  uint32_t at_ = 0;
};

// ---------------------------------------------------------------- the stick's channels over time

// A source counts as gone this long after its last packet. sACN desks send at least once a second
// (E1.31 allows a receiver 2.5 s). Art-Net desks may send only when a value changes: QLC+ then
// repeats the universe every 2 s and Art-Net allows 4 s, so a stick waits long enough to miss one.
// In Auto mode the stick then goes back to the app's scene. In Desk mode it holds the last look,
// with the strobe stopped.
const uint32_t SACN_END_MS = 3000;
const uint32_t ARTNET_END_MS = 10000;

class Listener {
 public:
  void setPatch(uint16_t universe, uint16_t address, Mode mode, Desk desk);
  uint16_t universe() const { return universe_; }
  uint16_t address() const { return address_; }
  Mode mode() const { return mode_; }
  Desk desk() const { return desk_; }

  // A packet on either port at `now` (milliseconds). True if it carried this stick's universe and
  // was taken.
  bool offer(const uint8_t* p, size_t len, bool sacnPort, uint32_t now);
  void tick(uint32_t now);

  // Data is arriving: the last packet is younger than the timeout.
  bool live() const { return live_; }
  // The desk decides what the stick shows: in Auto while data arrives, in Desk mode always.
  bool active() const { return desk_ == DESK || (desk_ == AUTO && live_); }
  // Desk mode only. waiting: nothing has arrived since the stick started, so it stays dark.
  // lost: data came and has stopped, so it holds the last look without strobe.
  bool waiting() const { return desk_ == DESK && !seen_; }
  bool lost() const { return desk_ == DESK && seen_ && !live_; }
  const uint8_t* channels() const { return ch_; }
  bool changedSince() { bool v = changed_; changed_ = false; return v; }   // active() changed since asked

  // Counted since the stick started: packets for this universe, packets for other universes, and
  // packets on the ports that were not DMX (ArtPoll and others). `sacn`: how the last one came.
  uint32_t packets = 0, others = 0, bad = 0;
  bool sacn = false;
  uint32_t lastAt() const { return at_; }

 private:
  void setLive(bool on);
  uint16_t universe_ = 1, address_ = 1;
  Mode mode_ = STANDARD;
  Desk desk_ = OFF;
  uint8_t ch_[MAX_CHANNELS] = {};
  bool live_ = false, seen_ = false, changed_ = false, wasActive_ = false;
  uint32_t at_ = 0;
  // sACN: a source of higher priority wins; a lower one is ignored until the higher one stops
  uint8_t priority_ = 0;
  uint32_t priorityAt_ = 0;
};

}  // namespace dmxp
