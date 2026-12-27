#include "livestream.h"

#include <Arduino.h>
#include <lwip/sockets.h>

#include "net.h"
#include "state.h"
#include "web.h"

namespace stream {

static frames::Receiver rx;
static int sock = -1;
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
  // everything waiting is read now; only the newest frame is kept
  for (int turn = 0; turn < 16; turn++) {
    int n = recv(sock, packet, sizeof(packet), MSG_DONTWAIT);
    if (n < 0) break;
    rx.offer(packet, (size_t)n, now);
  }
  rx.tick(now);
  if (rx.startedSince()) changed(true);
  if (rx.endedSince() && !rx.active()) changed(false);
}

bool active() { return rx.active(); }
bool takeFresh(frames::Packet* out) { return rx.takeFresh(out); }

void json(JsonObject o) {
  o["on"] = rx.active();
  o["frames"] = rx.frames;
  o["dropped"] = rx.dropped;
  o["bad"] = rx.bad;
  o["seq"] = rx.lastSeq();
  o["ago"] = rx.lastAt() ? (uint32_t)(millis() - rx.lastAt()) : 0;
  o["max"] = frames::MAX_PIXELS;     // longest frame taken; more than 487 pixels come in parts
}

}  // namespace stream
