// Checks the frames held for an even pace (src/pacer.h), on a computer, with frames that arrive
// late and in bunches as they do over a busy Wi-Fi.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "../../src/pacer.h"

using frames::Pacer;
using frames::Packet;
static int failures = 0;
static void check(bool ok, const char* what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) failures++; }

static uint8_t px[1200 * 3];
static Packet pic(uint16_t seq, uint32_t sentMs, int hold = 120, uint16_t n = 3) {
  Packet p;
  memset(px, seq & 255, sizeof(px));
  p.seq = seq; p.flags = (uint8_t)(hold / 40 << 1); p.sent = (uint8_t)(sentMs / 4); p.n = n; p.rgb = px;
  return p;
}

// ---- a pretend show, through the same steps as the stick's loop ----
struct Sent { uint32_t at, arrives; bool lost; };
struct Result { double notShown, lostOnAir; int longestGap; double off; uint32_t worst; };
static Result play(const std::vector<Sent>& s, int hold, int leds) {
  frames::Receiver rx; Pacer pacer;
  std::vector<std::pair<uint32_t, int>> order;
  for (size_t i = 0; i < s.size(); i++) if (!s[i].lost) order.push_back({s[i].arrives, (int)i});
  std::stable_sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first < b.first; });
  const uint32_t strip = leds * 30 / 1000 + 1;
  size_t k = 0; int shown = 0, gap = 0; uint32_t last = 0; std::vector<double> age;
  for (uint32_t now = 1000; now < s.back().at + 1000;) {
    for (; k < order.size() && order[k].first <= now; k++) {
      const int i = order[k].second;
      const Packet p = pic((uint16_t)i, s[i].at, hold, (uint16_t)leds);
      std::vector<uint8_t> d = {'S', 'K', 'F', '1', (uint8_t)(i >> 8), (uint8_t)i, p.flags, p.sent, (uint8_t)(leds >> 8), (uint8_t)leds};
      d.insert(d.end(), p.rgb, p.rgb + leds * 3);
      if (rx.offer(d.data(), d.size(), now) != frames::Receiver::SHOWN) continue;
      Packet t;
      if (hold && rx.takeFresh(&t)) pacer.put(t, now);
    }
    Packet out;
    if (rx.takeFresh(&out) || pacer.take(now, &out)) {
      shown++;
      if (last) gap = std::max(gap, (int)(now - last));
      last = now;
      age.push_back((double)now - s[out.seq].at);
      now += strip;                                  // the loop stands still while the strip is sent
    } else now++;
  }
  double mean = 0, var = 0; int lost = 0;
  for (double a : age) mean += a / age.size();
  for (double a : age) var += (a - mean) * (a - mean) / age.size();
  for (auto& x : s) lost += x.lost;
  return {100.0 * (s.size() - shown) / s.size(), 100.0 * lost / s.size(), gap, std::sqrt(var), pacer.worst};
}

// 25 frames a second for two minutes, sent 32 to 48 ms apart. The air stops for a while now and
// then; what was sent meanwhile arrives together when it opens again.
static std::vector<Sent> air(int stallMost, double share, double loss, unsigned seed) {
  std::mt19937 r(seed);
  auto u = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(r); };
  std::vector<Sent> s;
  double t = 1000, stallAt = 1200, stallEnd = 1200;
  for (int i = 0; i < 3000; i++) {
    t += u(32, 48);
    while (t > stallEnd && stallMost) {              // `share` of the time is stalled
      const double len = u(20, stallMost);
      stallAt = stallEnd + len * (1 - share) / share * u(0.5, 1.5);
      stallEnd = stallAt + len;
    }
    double arrives = t + 3 + u(0, 4);
    if (stallMost && arrives > stallAt && arrives < stallEnd) arrives = stallEnd + u(0, 2);
    if (!s.empty()) arrives = std::max(arrives, (double)s.back().arrives);   // the router sends a stick its packets in order
    s.push_back({(uint32_t)t, (uint32_t)arrives, u(0, 1) < loss});
  }
  return s;
}

int main() {
  Packet out;
  {
    Pacer p; int at[5] = {0};
    // sent at 0, 40, 80, 120, 160; the first arrives in time, the next three together at 123
    p.put(pic(0, 1000), 1003);
    p.put(pic(1, 1040), 1123); p.put(pic(2, 1080), 1123); p.put(pic(3, 1120), 1123); p.put(pic(4, 1160), 1163);
    bool right = true;
    for (int now = 1100; now < 1400; now++) if (p.take(now, &out)) { at[out.seq] = now; right &= out.rgb[0] == out.seq && out.rgb[8] == out.seq; }
    check(at[0] == 1123 && at[1] == 1163 && at[2] == 1203 && at[3] == 1243 && at[4] == 1283, "three that arrive together are shown 40 ms apart, each 120 ms after the quickest trip");
    check(right, "each with its own pixels");
    check(p.skipped == 0 && p.tooLate == 0 && p.worst == 80, "none is skipped, and the latest was 80 ms behind");
  }
  {
    Pacer p; int n = 0;
    p.put(pic(0, 1000), 1003); p.take(1123, &out);
    p.put(pic(1, 1040), 1303);
    check(p.take(1303, &out) && out.seq == 1 && p.tooLate == 1, "one that comes after its time is shown at once, and counted");
    for (int i = 2; i < 6; i++) p.put(pic(i, 1000 + 40 * i), 1323);
    check(p.take(1323, &out) && out.seq == 5 && p.skipped == 3, "after a long stop the newest of those that are due is shown, so the light is in time again");
    for (int i = 6; i < 30; i++) p.put(pic(i, 1000 + 40 * i), 1330);
    check(p.waiting() == Pacer::SLOTS, "no more wait than there is room for: the oldest goes");
    while (p.take(9000, &out)) n++;
    check(n == 1 && out.seq == 29, "and the newest is kept");
  }
  {
    Pacer p; bool even = true; uint32_t was = 0;
    for (int i = 0; i < 400; i++) {                 // 16 seconds: the send time starts again many times
      const uint32_t t = 5000 + 40 * i;
      p.put(pic(i, t), t + 5);
      for (uint32_t now = t + 5; now < t + 45; now++) if (p.take(now, &out)) { if (was) even &= now - was >= 39 && now - was <= 41; was = now; }
    }
    check(even && p.skipped == 0, "the send time starts again every second without a jump");
  }
  {
    Pacer p; uint32_t worst = 0;                    // the sender's clock runs 100 millionths fast or slow, for an hour
    for (int way = -1; way <= 1; way += 2) {
      p.end();
      for (int i = 0; i < 90000; i++) {
        const uint32_t t = 100000 + 40 * i;
        const uint32_t sent = (uint32_t)(t * (1.0 + way * 1e-4));
        p.put(pic(i, sent), t + 5);
        for (uint32_t now = t + 5; now < t + 45; now++) p.take(now, &out);
        worst = std::max(worst, p.worst);
      }
    }
    check(worst <= 8 && p.skipped == 0, "clocks that drift apart for an hour do not move the pictures");
  }
  {
    Pacer p; const uint32_t t = 0xFFFFFF80u; int n = 0;
    for (int i = 0; i < 10; i++) { p.put(pic(i, 40 * i), t + 40 * i + 5); for (int k = 5; k < 45; k++) n += p.take(t + 40 * i + k, &out); }
    check(n >= 6 && p.skipped == 0, "the stick's clock may start again from zero while frames wait");
  }
  {
    Pacer p;
    check(p.put(pic(0, 0, 120, 1018), 0), "a frame of a long stick is held too");
    for (int i = 1; i < 10; i++) p.put(pic(i, i * 40, 120, 1018), 5);
    check(p.waiting() == 5, "five of them at most, in 16 kB");
    p.end();
    check(!p.holding() && !p.take(9999, &out), "when the stream ends the memory is given back");
  }

  printf("\n25 pictures a second for two minutes; the air stops for up to that long, in all 25 %% of the time\n");
  printf("%-26s %-10s %-12s %-14s %s\n", "", "hold", "not shown", "longest gap", "timing spread");
  struct Row { const char* name; int stall; double share, loss; };
  for (const Row r : {Row{"calm", 0, 0, 0}, Row{"stops up to 80 ms", 80, .25, 0}, Row{"stops up to 120 ms", 120, .25, 0},
                      Row{"stops up to 200 ms", 200, .25, 0}, Row{"up to 120 ms, 5 % lost", 120, .25, .05}})
    for (int leds : {400, 597}) for (int hold : {0, 80, 120, 160, 200}) {
      const Result x = play(air(r.stall, r.share, r.loss, 7), hold, leds);
      printf("%-26s %3d LEDs %3d ms   %5.1f %%      %4d ms        %5.1f ms\n", r.name, leds, hold, x.notShown, x.longestGap, x.off);
      if (hold >= r.stall && hold >= 120) check(x.notShown <= x.lostOnAir + 0.2, "with a hold as long as the stops, every picture that arrives is shown");
    }
  printf(failures ? "FAILED: %d\n" : "PASSED\n", failures);
  return failures != 0;
}
