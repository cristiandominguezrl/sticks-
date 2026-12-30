#include "livestream.h"

#include <Arduino.h>
#include <lwip/sockets.h>

#include "loopwatch.h"
#include "net.h"
#include "pacer.h"
#include "state.h"
#include "web.h"

namespace stream {

static frames::Receiver rx;
static frames::Pacer pacer;                      // frames that wait for their time, if the sender asks for it
static int sock = -1;
// How long the main loop stayed away from the port while frames came: tells a stick that is held up
// from a Wi-Fi that delivers in bunches. Counted from the start of the latest stream.
static const uint32_t STALL_MS = 40;             // a frame's time at 25 a second
static uint32_t lookedAt = 0, longestAway = 0, stalls = 0;
// Without IP reassembly on the ESP32, one Wi-Fi packet (1472 bytes of UDP) is the largest that
// arrives: a whole frame of up to 487 pixels ("SKF1"), or one part of a longer frame ("SKF2").
// The buffer is larger so a longer packet is read whole and then refused by its length.
static uint8_t packet[frames::HEADER + 3 * 1200 + 1];

static void open() {
  int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s < 0) return;
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons(frames::PORT);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(s, (sockaddr*)&at, sizeof(at)) < 0) { close(s); return; }
  fcntl(s, F_SETFL, O_NONBLOCK);
  sock = s;
  Serial.printf("live frames: listening on UDP %u\n", frames::PORT);
}

static void changed(bool on) {
  loopwatch::watch(on);
  state::lock();
  state::me.streaming = on;
  state::unlock();
  web::rosterChanged();
  Serial.printf("live frames: %s\n", on ? "started" : "ended");
}

void poll(uint32_t now) {
  if (sock < 0) {
    if (!net::online()) return;
    open();
    if (sock < 0) return;
  }
  if (rx.active() && lookedAt) {
    const uint32_t away = now - lookedAt;
    if (away > longestAway) longestAway = away;
    if (away >= STALL_MS) stalls++;
  }
  lookedAt = now;
  // everything waiting is read now; only the newest frame is kept
  for (int turn = 0; turn < 16; turn++) {
    int n = recv(sock, packet, sizeof(packet), MSG_DONTWAIT);
    if (n < 0) break;
    const bool was = rx.active();
    if (rx.offer(packet, (size_t)n, now) != frames::Receiver::SHOWN) continue;
    if (!was) { pacer.count(); longestAway = stalls = 0; }
    frames::Packet p;
    if (!frames::holdMs(rx.newestFlags())) { pacer.end(); continue; }   // a sender that does not ask: as it comes
    if (!rx.takeFresh(&p)) continue;
    if (!pacer.put(p, now)) rx.putBack();         // no memory to hold it: shown as it comes
  }
  rx.tick(now);
  if (rx.startedSince()) changed(true);
  if (rx.endedSince() && !rx.active()) changed(false);
  if (!rx.active() && pacer.holding()) pacer.end();   // the frames still waiting go with the stream
}

bool active() { return rx.active(); }
bool takeFresh(frames::Packet* out) {
  if (rx.takeFresh(out)) return true;
  return rx.active() && pacer.take(millis(), out);
}

void json(JsonObject o) {
  o["on"] = rx.active();
  o["frames"] = rx.frames;
  o["dropped"] = rx.dropped;
  o["bad"] = rx.bad;
  o["seq"] = rx.lastSeq();
  o["ago"] = rx.lastAt() ? (uint32_t)(millis() - rx.lastAt()) : 0;
  o["hold"] = frames::MOST_HOLD_MS;  // the longest a frame can be held; a sender looks for this before it asks
  o["skipped"] = pacer.skipped;
  o["late"] = pacer.tooLate;
  o["worst"] = pacer.worst;
  o["away"] = longestAway;
  o["stalls"] = stalls;
  loopwatch::heldJson(o["held"].to<JsonObject>());
  o["max"] = frames::MAX_PIXELS;     // longest frame taken; more than 487 pixels come in parts
}

}  // namespace stream
