// Live frames from a computer: the packet format and when a stick shows them.
//
// A computer on the Wi-Fi sends each stick its whole strip, frame by frame, by UDP to port 4878
// (docs/interface.md, "Live frames"). This file has no hardware in it: it reads a packet, decides
// whether to show it, and turns it into what the strip is sent. The tests in test/frames run it on
// a computer; src/livestream.cpp gives it the packets that arrive.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace frames {

const uint16_t PORT = 4878;
const size_t HEADER = 10;              // "SKF1", sequence (2), flags, send time, pixel count (2)
const size_t PART_HEADER = 12;         // "SKF2", sequence (2), flags, send time, pixels in the frame (2), first pixel of this part (2)
const uint16_t MAX_PIXELS = 1200;      // the longest frame a stick takes
const int MAX_PARTS = 8;               // a frame may come in this many parts at most
const uint8_t LAST_FRAME = 0x01;       // flags bit 0: the stream ends with this packet
const uint8_t HOLD_BITS = 0x0E;        // flags bits 1 to 3: hold the frame this many times 40 ms (src/pacer.h)
inline uint32_t holdMs(uint8_t flags) { return ((flags & HOLD_BITS) >> 1) * 40; }
const uint32_t MOST_HOLD_MS = 280;
const uint32_t ANY_SEQUENCE_MS = 500;  // after this long without a frame, any sequence number is taken
const uint32_t END_MS = 1500;          // after this long without a frame, the stick goes back to its scene

struct Packet {
  uint16_t seq = 0;
  uint8_t flags = 0;
  uint8_t sent = 0;                    // the sender's clock when it was sent, in steps of 4 ms; read only with a hold
  uint16_t n = 0;                      // pixels in the packet
  const uint8_t* rgb = nullptr;        // n * 3 bytes, pixel 0 at the floor end, already gamma-encoded
};

// False for a packet with the wrong magic, or whose length is not exactly HEADER + n * 3.
bool parse(const uint8_t* data, size_t len, Packet* out);

// A frame longer than one Wi-Fi packet (487 pixels) comes as several "SKF2" packets, each a part
// of the strip. All parts of a frame carry the same sequence number. The frame is shown once every
// pixel has arrived; the parts may come in any order.
struct Part {
  uint16_t seq = 0;
  uint8_t flags = 0;
  uint8_t sent = 0;
  uint16_t total = 0;                  // pixels in the whole frame
  uint16_t offset = 0;                 // first pixel of this part
  uint16_t n = 0;                      // pixels in this part
  const uint8_t* rgb = nullptr;
};

// False for the wrong magic, a length that is not PART_HEADER plus whole pixels, a frame longer
// than MAX_PIXELS, or a part that runs past the end of its frame.
bool parsePart(const uint8_t* data, size_t len, Part* out);

// True if sequence number `seq` is older than `last` (or the same): a difference of more than
// 32768 counts as older, so the numbers can wrap.
inline bool older(uint16_t seq, uint16_t last) {
  uint16_t d = (uint16_t)(seq - last);
  return d == 0 || d > 32768;
}

// Decides which packets are shown and when stream mode starts and ends.
class Receiver {
 public:
  enum Result { SHOWN, BAD, OLD, ENDED, PART };

  // A packet arrived at `now` (milliseconds). SHOWN: it is the newest frame, call takeFresh() to
  // get it. BAD: wrong magic or length. OLD: an older sequence number. ENDED: it carried the
  // last-frame flag and stream mode is over. PART: a part of a longer frame that is not whole yet.
  Result offer(const uint8_t* data, size_t len, uint32_t now);
  void tick(uint32_t now);             // ends stream mode END_MS after the last frame

  bool active() const { return active_; }
  // The newest frame since the last call, or false if none came. The pointer stays valid until
  // the next offer().
  bool takeFresh(Packet* out);
  uint8_t newestFlags() const { return packet_.flags; }
  void putBack() { fresh_ = active_; }  // the frame just taken is to be shown after all
  bool startedSince() { bool v = started_; started_ = false; return v; }   // stream mode began since asked
  bool endedSince() { bool v = ended_; ended_ = false; return v; }         // and ended since asked

  // Counted from the start of the latest stream: frames taken, frames not shown (older sequence,
  // replaced by a newer one before the strip was next sent, or a frame in parts that a newer one
  // overtook before its last part came), and packets that were not frames.
  uint32_t frames = 0, dropped = 0, bad = 0;
  uint16_t lastSeq() const { return seq_; }
  uint32_t lastAt() const { return at_; }

 private:
  void start();
  Result offerPart(const uint8_t* data, size_t len, uint32_t now);
  void take(uint16_t seq, uint8_t flags, uint8_t sent, uint16_t n);
  bool active_ = false, have_ = false, fresh_ = false, started_ = false, ended_ = false;
  uint16_t seq_ = 0;
  uint32_t at_ = 0;                    // when the last frame was taken
  uint8_t buf_[HEADER + 3 * MAX_PIXELS];   // the newest frame
  Packet packet_;
  // the frame being put together from parts
  bool building_ = false;
  uint16_t buildSeq_ = 0, buildTotal_ = 0, buildGot_ = 0;
  uint8_t buildFlags_ = 0, buildSent_ = 0;
  int buildParts_ = 0;
  uint16_t buildOffsets_[MAX_PARTS];
  uint8_t build_[3 * MAX_PIXELS];
};

// Puts a frame into the strip's own order. Logical pixel i (0 = floor end) goes to strip pixel i
// when pixel 0 is at the bottom, otherwise to count - 1 - i. Pixels the frame does not cover are
// dark. `out` holds count * 3 bytes, r g b.
void place(const Packet& p, int count, bool startsAtBottom, uint8_t* out);

// How much to scale the strip so it stays under what the power supply can give. The same model as
// the effects use (src/lights.cpp, currentLimit): 20 mA per colour at full, 1 mA per LED idle,
// 120 mA for the controller. The effects square their values for gamma before sending; these
// values are sent as they are, so each counts as value / 255 of a full colour.
float limit(const uint8_t* rgb, int count, uint16_t supplyMa);

}  // namespace frames
