#include "frames.h"

#include <string.h>

namespace frames {

bool parse(const uint8_t* d, size_t len, Packet* out) {
  if (!d || len < HEADER) return false;
  if (d[0] != 'S' || d[1] != 'K' || d[2] != 'F' || d[3] != '1') return false;
  uint16_t n = (uint16_t)((d[8] << 8) | d[9]);
  if (len != HEADER + (size_t)n * 3) return false;
  out->seq = (uint16_t)((d[4] << 8) | d[5]);
  out->flags = d[6];
  out->sent = d[7];
  out->n = n;
  out->rgb = d + HEADER;
  return true;
}

bool parsePart(const uint8_t* d, size_t len, Part* out) {
  if (!d || len < PART_HEADER) return false;
  if (d[0] != 'S' || d[1] != 'K' || d[2] != 'F' || d[3] != '2') return false;
  if ((len - PART_HEADER) % 3) return false;
  uint16_t total = (uint16_t)((d[8] << 8) | d[9]);
  uint16_t offset = (uint16_t)((d[10] << 8) | d[11]);
  size_t n = (len - PART_HEADER) / 3;
  if (total > MAX_PIXELS || offset + n > total) return false;
  out->seq = (uint16_t)((d[4] << 8) | d[5]);
  out->flags = d[6];
  out->sent = d[7];
  out->total = total;
  out->offset = offset;
  out->n = (uint16_t)n;
  out->rgb = d + PART_HEADER;
  return true;
}

void Receiver::start() {
  active_ = true;
  started_ = true;
  frames = dropped = bad = 0;
}

// A whole frame with this number has arrived (as one packet, or its last part): it becomes the
// newest frame, or ends the stream if it carries the last-frame flag. buf_ already holds its pixels.
void Receiver::take(uint16_t seq, uint8_t flags, uint8_t sent, uint16_t n) {
  have_ = true;
  seq_ = seq;
  if (flags & LAST_FRAME) {
    if (active_) { active_ = false; ended_ = true; }
    if (fresh_) dropped++;
    fresh_ = false;
    return;
  }
  if (!active_) start();
  if (fresh_) dropped++;             // the one waiting was never shown
  packet_.seq = seq;
  packet_.flags = flags;
  packet_.sent = sent;
  packet_.n = n;
  packet_.rgb = buf_ + HEADER;
  fresh_ = true;
  frames++;
}

Receiver::Result Receiver::offer(const uint8_t* data, size_t len, uint32_t now) {
  if (data && len >= 4 && data[3] == '2') return offerPart(data, len, now);
  Packet p;
  if (!parse(data, len, &p)) { bad++; return BAD; }
  bool anySequence = !have_ || now - at_ > ANY_SEQUENCE_MS;
  if (!anySequence && older(p.seq, seq_)) { if (active_) dropped++; return OLD; }
  if (building_) { building_ = false; if (active_) dropped++; }   // a whole frame overtook one in parts
  at_ = now;
  const size_t most = (sizeof(buf_) - HEADER) / 3;
  uint16_t n = p.n < most ? p.n : (uint16_t)most;
  if (!(p.flags & LAST_FRAME)) memcpy(buf_ + HEADER, p.rgb, (size_t)n * 3);
  take(p.seq, p.flags, p.sent, n);
  return (p.flags & LAST_FRAME) ? ENDED : SHOWN;
}

// A part of a frame. PART while the frame is not whole yet; SHOWN or ENDED with its last part.
Receiver::Result Receiver::offerPart(const uint8_t* data, size_t len, uint32_t now) {
  Part p;
  if (!parsePart(data, len, &p)) { bad++; return BAD; }
  bool anySequence = !have_ || now - at_ > ANY_SEQUENCE_MS;
  if (building_ && !anySequence && p.seq == buildSeq_) {
    if (p.total != buildTotal_) { bad++; return BAD; }
  } else {
    if (!anySequence && (older(p.seq, seq_) || (building_ && older(p.seq, buildSeq_)))) { if (active_) dropped++; return OLD; }
    if (building_ && active_) dropped++;                           // the frame before never became whole
    building_ = true;
    buildSeq_ = p.seq;
    buildTotal_ = p.total;
    buildFlags_ = 0;
    buildSent_ = p.sent;
    buildGot_ = 0;
    buildParts_ = 0;
  }
  have_ = true;
  at_ = now;
  buildFlags_ |= p.flags;
  for (int i = 0; i < buildParts_; i++) if (buildOffsets_[i] == p.offset) return PART;   // the same part twice
  if (p.n) {
    if (buildParts_ >= MAX_PARTS) { bad++; return BAD; }
    buildOffsets_[buildParts_++] = p.offset;
    memcpy(build_ + (size_t)p.offset * 3, p.rgb, (size_t)p.n * 3);
    buildGot_ += p.n;
  }
  bool last = buildFlags_ & LAST_FRAME;
  if (!last && buildGot_ < buildTotal_) return PART;
  building_ = false;
  if (!last) memcpy(buf_ + HEADER, build_, (size_t)buildTotal_ * 3);
  take(buildSeq_, buildFlags_, buildSent_, buildTotal_);
  return last ? ENDED : SHOWN;
}

void Receiver::tick(uint32_t now) {
  if (active_ && now - at_ >= END_MS) {
    building_ = false;
    active_ = false;
    ended_ = true;
    fresh_ = false;
  }
}

bool Receiver::takeFresh(Packet* out) {
  if (!active_ || !fresh_) return false;
  fresh_ = false;
  *out = packet_;
  return true;
}

void place(const Packet& p, int count, bool startsAtBottom, uint8_t* out) {
  int n = p.n < count ? p.n : count;
  memset(out, 0, (size_t)count * 3);
  for (int i = 0; i < n; i++) {
    int px = startsAtBottom ? i : count - 1 - i;
    memcpy(out + px * 3, p.rgb + i * 3, 3);
  }
}

float limit(const uint8_t* rgb, int count, uint16_t supplyMa) {
  const float MA_PER_CHANNEL = 20.0f, MA_IDLE_PER_LED = 1.0f, MA_CONTROLLER = 120.0f;
  uint32_t total = 0;
  for (int i = 0; i < count * 3; i++) total += rgb[i];
  float sum = total / 255.0f;
  float supply = supplyMa;
  float need = sum * MA_PER_CHANNEL + count * MA_IDLE_PER_LED + MA_CONTROLLER;
  float budget = supply - count * MA_IDLE_PER_LED - MA_CONTROLLER;
  if (need <= supply || budget <= 0) return budget <= 0 ? 0.0f : 1.0f;
  return budget / (sum * MA_PER_CHANNEL);
}

}  // namespace frames
