// Checks the live-frame packet and when a stick shows a frame (src/frames.*), on a computer:
// magic, length, sequence numbers and their wrap, the 500 ms and 1500 ms times, the last-frame
// flag, a pixel count different from the strip's, the strip's direction and the current limit.
#include <cmath>
#include <cstdio>
#include <vector>

#include "../../src/frames.h"

static int failures = 0;
static void check(bool ok, const char* what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) failures++;
}

// A packet as the sender makes it: pixel i is (i, 2i, 3i) mod 256 unless a colour is given.
static std::vector<uint8_t> packet(uint16_t seq, uint16_t n, uint8_t flags = 0, int r = -1, int g = 0, int b = 0) {
  std::vector<uint8_t> p = {'S', 'K', 'F', '1', (uint8_t)(seq >> 8), (uint8_t)seq, flags, 0, (uint8_t)(n >> 8), (uint8_t)n};
  for (int i = 0; i < n; i++) {
    p.push_back(r < 0 ? (uint8_t)i : (uint8_t)r);
    p.push_back(r < 0 ? (uint8_t)(2 * i) : (uint8_t)g);
    p.push_back(r < 0 ? (uint8_t)(3 * i) : (uint8_t)b);
  }
  return p;
}

// One part of a longer frame: pixels offset .. offset+n-1 of a frame of `total`, pixel i is (i, 2i, 3i) mod 256.
static std::vector<uint8_t> part(uint16_t seq, uint16_t total, uint16_t offset, uint16_t n, uint8_t flags = 0) {
  std::vector<uint8_t> p = {'S', 'K', 'F', '2', (uint8_t)(seq >> 8), (uint8_t)seq, flags, 0,
                            (uint8_t)(total >> 8), (uint8_t)total, (uint8_t)(offset >> 8), (uint8_t)offset};
  for (int i = offset; i < offset + n; i++) { p.push_back((uint8_t)i); p.push_back((uint8_t)(2 * i)); p.push_back((uint8_t)(3 * i)); }
  return p;
}

using R = frames::Receiver;
static R::Result offer(R& rx, const std::vector<uint8_t>& p, uint32_t now) { return rx.offer(p.data(), p.size(), now); }

// The effects' current limit as written in src/lights.cpp (currentLimit), on values before gamma.
static float effectsLimit(const std::vector<float>& linear, int count, float supply) {
  float sum = 0;
  for (int i = 0; i < count * 3; i++) { float v = std::fmin(1.0f, linear[i]); sum += v * v; }
  float need = sum * 20 + count * 1 + 120;
  float budget = supply - count * 1 - 120;
  if (need <= supply || budget <= 0) return budget <= 0 ? 0.0f : 1.0f;
  return budget / (sum * 20);
}

int main() {
  frames::Packet p;

  // ---- reading a packet ----
  auto good = packet(0x1234, 3, 0);
  check(frames::parse(good.data(), good.size(), &p) && p.seq == 0x1234 && p.n == 3 && p.flags == 0 && p.rgb[3] == 1 && p.rgb[4] == 2,
        "a whole packet is read: big-endian sequence and count, pixels after 10 bytes");
  auto bad = good; bad[3] = '2';
  check(!frames::parse(bad.data(), bad.size(), &p), "wrong magic is refused");
  check(!frames::parse(good.data(), good.size() - 1, &p), "one byte short is refused");
  auto longer = good; longer.push_back(0);
  check(!frames::parse(longer.data(), longer.size(), &p), "one byte too many is refused");
  check(!frames::parse(good.data(), 9, &p), "shorter than the header is refused");
  auto empty = packet(5, 0, 0);
  check(frames::parse(empty.data(), empty.size(), &p) && p.n == 0, "a frame with no pixels is valid");
  auto big = packet(1, 400, 0);
  big[8] = 0x01; big[9] = 0x91;   // says 401
  check(!frames::parse(big.data(), big.size(), &p), "a count that does not match the length is refused");

  // ---- sequence numbers ----
  check(frames::older(5, 5), "the same number counts as older");
  check(frames::older(4, 5) && !frames::older(6, 5), "smaller is older, larger is newer");
  check(!frames::older(2, 65530), "after a wrap, 2 is newer than 65530");
  check(frames::older(65530, 2), "and 65530 older than 2");
  check(!frames::older((uint16_t)(5 + 32768), 5), "a difference of exactly 32768 is newer");
  check(frames::older((uint16_t)(5 + 32769), 5), "a difference of more than 32768 is older");

  {
    R rx;
    uint32_t t = 1000;
    check(!rx.active(), "not in stream mode at start");
    check(offer(rx, packet(10, 3), t) == R::SHOWN && rx.active() && rx.startedSince(), "the first frame starts stream mode");
    check(rx.takeFresh(&p) && p.seq == 10 && !rx.takeFresh(&p), "it is handed out once");
    check(offer(rx, packet(9, 3), t + 20) == R::OLD && !rx.takeFresh(&p), "an older frame is not shown");
    check(offer(rx, packet(10, 3), t + 25) == R::OLD, "a repeated frame is not shown");
    check(offer(rx, packet(12, 3), t + 40) == R::SHOWN && offer(rx, packet(11, 3), t + 41) == R::OLD, "a gap is fine, a late one after it is not");
    // three arrive between two strip updates: only the newest is shown
    offer(rx, packet(13, 3), t + 60); offer(rx, packet(14, 3), t + 61); offer(rx, packet(15, 3), t + 62);
    check(rx.takeFresh(&p) && p.seq == 15, "of several waiting, the newest is shown");
    check(rx.frames == 5 && rx.dropped == 6, "counters: 5 frames taken, 6 not shown (3 old, 3 replaced before the strip was sent)");
    auto wrong = good; wrong[0] = 'X';
    check(rx.offer(wrong.data(), wrong.size(), t + 70) == R::BAD && rx.bad == 1 && rx.active(), "a bad packet is counted and changes nothing else");

    // wrap-around while streaming
    R w;
    offer(w, packet(65534, 3), 0); w.takeFresh(&p);
    check(offer(w, packet(65535, 3), 20) == R::SHOWN && offer(w, packet(0, 3), 40) == R::SHOWN && offer(w, packet(1, 3), 60) == R::SHOWN,
          "65534, 65535, 0, 1 are all shown");
    check(offer(w, packet(65535, 3), 80) == R::OLD, "65535 after 1 is older");
  }

  // ---- the 500 ms and 1500 ms times ----
  {
    R rx;
    offer(rx, packet(1000, 3), 0);
    check(offer(rx, packet(3, 3), 500) == R::OLD, "a much older number 500 ms after the last frame is still refused");
    check(offer(rx, packet(3, 3), 501) == R::SHOWN, "more than 500 ms after the last frame any number is taken (the sender restarted)");
    check(offer(rx, packet(2, 3), 520) == R::OLD, "and then counting goes on from the new number");
    rx.tick(2000);   // the last frame taken was at 501
    check(rx.active(), "still streaming 1499 ms after the last frame");
    rx.tick(2001);
    check(!rx.active() && rx.endedSince() && !rx.takeFresh(&p), "1500 ms after the last frame stream mode ends");
    check(offer(rx, packet(4, 3), 2100) == R::SHOWN && rx.active() && rx.startedSince(), "a newer frame starts it again");
    check(rx.frames == 1 && rx.dropped == 0 && rx.bad == 0, "counters start again from zero");
    // old frames do not keep it alive
    R k;
    offer(k, packet(50, 3), 0);
    for (uint32_t t = 50; t <= 500; t += 50) offer(k, packet(40, 3), t);
    k.tick(1500);
    check(!k.active(), "refused frames do not keep stream mode on");
  }

  // ---- the last-frame flag ----
  {
    R rx;
    offer(rx, packet(1, 3), 0);
    offer(rx, packet(2, 3), 20);
    check(offer(rx, packet(3, 3, frames::LAST_FRAME), 40) == R::ENDED && !rx.active() && rx.endedSince(), "the last-frame flag ends stream mode at once");
    check(!rx.takeFresh(&p), "and the frame waiting is not shown");
    check(offer(rx, packet(2, 3), 60) == R::OLD && !rx.active(), "a late frame from before the end does not start it again");
    check(offer(rx, packet(4, 3), 80) == R::SHOWN && rx.active(), "a newer frame does");
    R q;
    check(offer(q, packet(9, 0, frames::LAST_FRAME), 0) == R::ENDED && !q.active() && !q.startedSince(), "a last frame on its own never starts stream mode");
    R o;
    offer(o, packet(9, 3), 0);
    check(offer(o, packet(8, 3, frames::LAST_FRAME), 20) == R::OLD && o.active(), "an older last frame is ignored like any older frame");
  }

  // ---- a frame in parts ----
  {
    frames::Part q;
    auto a = part(7, 1018, 0, 486);
    check(a.size() == 1470 && frames::parsePart(a.data(), a.size(), &q) && q.seq == 7 && q.total == 1018 && q.offset == 0 && q.n == 486,
          "a part of 486 pixels is 1470 bytes and is read back");
    check(!frames::parsePart(a.data(), a.size() - 1, &q), "a part that is not whole pixels is refused");
    auto past = part(7, 1018, 600, 486);
    check(!frames::parsePart(past.data(), past.size(), &q), "a part that runs past the end of its frame is refused");
    auto huge = part(7, 1201, 0, 3);
    check(!frames::parsePart(huge.data(), huge.size(), &q), "a frame of more than 1200 pixels is refused");

    R rx;
    check(offer(rx, part(1, 1018, 0, 486), 0) == R::PART && !rx.active(), "the first part of a frame shows nothing yet");
    check(offer(rx, part(1, 1018, 486, 486), 1) == R::PART && !rx.takeFresh(&p), "nor the second");
    check(offer(rx, part(1, 1018, 972, 46), 2) == R::SHOWN && rx.active() && rx.startedSince(), "the last part makes the frame whole and starts stream mode");
    bool right = rx.takeFresh(&p) && p.seq == 1 && p.n == 1018;
    for (int i = 0; right && i < 1018; i++) right = p.rgb[i * 3] == (uint8_t)i && p.rgb[i * 3 + 1] == (uint8_t)(2 * i) && p.rgb[i * 3 + 2] == (uint8_t)(3 * i);
    check(right, "all 1018 pixels are in place");

    offer(rx, part(2, 1018, 972, 46), 20);
    offer(rx, part(2, 1018, 0, 486), 21);
    check(offer(rx, part(2, 1018, 0, 486), 22) == R::PART, "the same part twice is counted once");
    check(offer(rx, part(2, 1018, 486, 486), 23) == R::SHOWN && rx.takeFresh(&p) && p.seq == 2 && p.rgb[1000 * 3] == (uint8_t)1000, "parts may come in any order");

    offer(rx, part(3, 1018, 0, 486), 40);
    check(offer(rx, part(4, 1018, 0, 486), 60) == R::PART && rx.dropped == 1, "a newer frame replaces one that never became whole, which is counted as not shown");
    check(offer(rx, part(3, 1018, 486, 486), 61) == R::OLD, "a late part of the older frame is refused");
    offer(rx, part(4, 1018, 486, 486), 62);
    check(offer(rx, part(4, 1018, 972, 46), 63) == R::SHOWN && rx.takeFresh(&p) && p.seq == 4, "and the newer frame is shown when whole");
    check(offer(rx, part(4, 1018, 0, 486), 64) == R::OLD, "a part of a frame already shown is refused");
    check(rx.frames == 3, "three frames were taken");

    offer(rx, part(5, 1018, 0, 486), 80);
    check(offer(rx, packet(6, 3), 81) == R::SHOWN && offer(rx, part(5, 1018, 486, 486), 82) == R::OLD, "a whole frame overtakes one in parts");
    check(offer(rx, part(7, 1018, 0, 0, frames::LAST_FRAME), 100) == R::ENDED && !rx.active() && rx.endedSince(), "an empty part with the last-frame flag ends stream mode");

    R s;
    offer(s, part(1, 1018, 0, 486), 0);
    s.tick(1500);
    check(!s.active() && !s.takeFresh(&p), "parts alone never start stream mode");
    R w;
    offer(w, part(9, 1018, 0, 486), 0);
    offer(w, part(9, 1018, 486, 486), 1);
    offer(w, part(9, 1018, 972, 46), 2);
    check(offer(w, part(9, 500, 0, 486), 3) == R::OLD, "the same number again is old, whatever its length");
    offer(w, part(10, 1018, 0, 486), 20);
    check(offer(w, part(10, 900, 486, 414), 21) == R::BAD, "a part that disagrees about the frame's length is refused");
  }

  // ---- placing a frame on the strip ----
  {
    auto five = packet(1, 5);
    frames::parse(five.data(), five.size(), &p);
    std::vector<uint8_t> out(5 * 3, 99);
    frames::place(p, 5, true, out.data());
    check(out[0] == 0 && out[3] == 1 && out[4] == 2 && out[12] == 4 && out[14] == 12, "pixel 0 at the bottom: pixel i goes to strip pixel i");
    frames::place(p, 5, false, out.data());
    check(out[12] == 0 && out[13] == 0 && out[9] == 1 && out[0] == 4 && out[2] == 12, "pixel 0 at the top: pixel i goes to strip pixel count-1-i");

    std::vector<uint8_t> more(8 * 3, 99);
    frames::place(p, 8, true, more.data());
    bool dark = true;
    for (int i = 15; i < 24; i++) dark = dark && more[i] == 0;
    check(more[12] == 4 && dark, "fewer pixels than the strip: the rest are dark");
    frames::place(p, 8, false, more.data());
    dark = true;
    for (int i = 0; i < 9; i++) dark = dark && more[i] == 0;
    check(more[21] == 0 && more[9] == 4 && dark, "and with the strip upside down the dark ones are at the top");

    std::vector<uint8_t> fewer(3 * 3, 99);
    frames::place(p, 3, true, fewer.data());
    check(fewer[6] == 2 && fewer[8] == 6, "more pixels than the strip: the first ones are shown");
    frames::place(p, 3, false, fewer.data());
    check(fewer[0] == 2 && fewer[6] == 0 && fewer[8] == 0, "upside down: the first ones still start at the bottom");

    R rx;
    auto huge = packet(1, 1300);
    check(offer(rx, huge, 0) == R::SHOWN && rx.takeFresh(&p) && p.n == 1200, "a frame longer than the longest strip is cut to 1200 pixels");
  }

  // ---- the current limit ----
  {
    const int n = 389;
    std::vector<uint8_t> off(n * 3, 0), dim(n * 3, 2), white(n * 3, 255);
    check(frames::limit(off.data(), n, 1250) == 1.0f, "a dark strip is not dimmed");
    check(frames::limit(dim.data(), n, 1250) == 1.0f, "a dim one under the supply is not dimmed");
    float l = frames::limit(white.data(), n, 1250);
    float ma = l * n * 3 * 20 + n + 120;
    check(l < 0.05f && std::fabs(ma - 1250) < 1, "full white is dimmed to just what the supply gives (1250 mA)");
    check(frames::limit(white.data(), n, 400) == 0.0f, "a supply too small for the idle LEDs gives nothing");
    // the same answer as the effects' own limit for the same light: the effects square before sending
    bool same = true;
    for (int k = 0; k < 40; k++) {
      std::vector<float> linear(n * 3);
      std::vector<uint8_t> sent(n * 3);
      for (int i = 0; i < n * 3; i++) {
        float v = std::fmod((i * 37 + k * 11) % 101 / 100.0f + k * 0.013f, 1.0f);
        uint8_t e = (uint8_t)(v * v * 255 + 0.5f);
        sent[i] = e;
        linear[i] = std::sqrt(e / 255.0f);
      }
      float a = frames::limit(sent.data(), n, 1250), b = effectsLimit(linear, n, 1250);
      if (std::fabs(a - b) > 1e-4f * std::fmax(1.0f, b)) same = false;
    }
    check(same, "the limit matches the effects' limit for the same light on 40 frames");
  }

  printf("%s\n", failures ? "FAILED" : "PASSED");
  return failures ? 1 : 0;
}
