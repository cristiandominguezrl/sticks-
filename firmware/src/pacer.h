// Holds live frames for a moment and shows them at the pace they were sent.
//
// A computer sends a frame every 40 ms, but over the Wi-Fi some come late and then two or three at
// once, and of those only the newest was shown. A sender that asks for it (docs/interface.md, "An
// even pace") says in each frame when it was sent and how long to hold it. The stick keeps the
// frames that wait and shows each at the time it was sent, plus the quickest trip over the Wi-Fi
// seen lately, plus the hold. The sender draws its frames that much ahead of the music.
// No hardware in here: test/frames runs it on a computer.
#pragma once
#include <stdlib.h>
#include <string.h>

#include "frames.h"

namespace frames {

class Pacer {
 public:
  static const int SLOTS = 8;                     // frames that can wait
  static const size_t MOST_BYTES = 16 * 1024;     // and the memory they may take: a long stick keeps fewer
  static const uint32_t CLOCK_MS = 1024;          // the send time in a frame starts again after this long
  static const uint32_t FORGET_MS = 500;          // no frame for this long: the trip is measured afresh
  static const uint32_t EASE_MS = 2000;           // the quickest trip is let grow 1 ms this often, for clocks that drift

  ~Pacer() { end(); }

  // Takes a frame that asks to be held. False: there is no memory, show it now.
  bool put(const Packet& p, uint32_t now) {
    if (!room(p.n)) return false;
    const uint32_t clock = now - (uint32_t)p.sent * 4;
    if (!known_ || now - at_ > FORGET_MS) { known_ = true; base_ = clock; easedAt_ = now; }
    while (now - easedAt_ >= EASE_MS) { base_++; easedAt_ += EASE_MS; }
    at_ = now;
    int32_t late = (int32_t)((clock - base_) % CLOCK_MS);        // against the quickest trip, -512 to 511
    if (late >= (int32_t)CLOCK_MS / 2) late -= CLOCK_MS;
    if (late < 0) { base_ += late; late = 0; }
    if ((uint32_t)late > worst) worst = late;
    const int32_t wait = (int32_t)holdMs(p.flags) - late;
    if (wait < 0) tooLate++;
    if (used_ == slots_) { drop(); skipped++; }                  // full: the oldest goes
    Slot& s = slot_[(first_ + used_++) % slots_];
    s.due = now + (wait > 0 ? wait : 0);
    s.seq = p.seq; s.flags = p.flags; s.n = p.n;
    memcpy(memory_ + (size_t)(&s - slot_) * size_, p.rgb, (size_t)p.n * 3);
    return true;
  }

  // The frame to show now, or false. Of several that are due the newest, so the light keeps time.
  bool take(uint32_t now, Packet* out) {
    int due = 0;
    while (due < used_ && (int32_t)(now - slot_[(first_ + due) % slots_].due) >= 0) due++;
    if (!due) return false;
    for (; due > 1; due--) { drop(); skipped++; }
    const Slot& s = slot_[first_];
    out->seq = s.seq; out->flags = s.flags; out->n = s.n; out->sent = 0;
    out->rgb = memory_ + (size_t)first_ * size_;                 // stays in place until the next put()
    drop();
    return true;
  }

  bool holding() const { return memory_ != nullptr; }
  int waiting() const { return used_; }
  void end() { free(memory_); memory_ = nullptr; size_ = 0; slots_ = used_ = first_ = 0; known_ = false; }
  void count() { skipped = tooLate = worst = 0; }

  uint32_t skipped = 0;      // held frames never shown
  uint32_t tooLate = 0;      // came after their time: a longer hold would have caught them
  uint32_t worst = 0;        // the latest one, ms behind the quickest trip

 private:
  struct Slot { uint32_t due; uint16_t seq, n; uint8_t flags; };
  void drop() { first_ = (first_ + 1) % slots_; used_--; }
  bool room(uint16_t n) {
    const size_t need = (size_t)n * 3;
    if (!need) return false;
    if (memory_ && need <= size_) return true;
    end();
    int slots = (int)(MOST_BYTES / need);
    if (slots > SLOTS) slots = SLOTS;
    memory_ = (uint8_t*)malloc(need * slots);
    if (!memory_) return false;
    size_ = need; slots_ = slots;
    return true;
  }
  Slot slot_[SLOTS];
  uint8_t* memory_ = nullptr;
  size_t size_ = 0;
  int slots_ = 0, used_ = 0, first_ = 0;
  bool known_ = false;
  uint32_t base_ = 0, at_ = 0, easedAt_ = 0;
};

}  // namespace frames
