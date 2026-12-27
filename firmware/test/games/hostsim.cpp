// The host stick's games (src/gamehost.h) as a program on a computer, for the app's mock stick
// (app/mock/server.mjs --gamesim <this program>). It reads one phone message a line, "<fd> <json>",
// and writes "P <fd> <json>" for what a phone is sent and "L <stick> <hex>" for each lane.
//   hostsim [sticks] [home] [lanes] [groups]     default 4 sticks, all at home; groups: each stick's group, with commas
#include <chrono>
#include <poll.h>
#include <string>
#include <vector>
#include <unistd.h>

#include "../../src/gamehost.h"

using namespace gamehost;

static int nsticks = 4, homeSticks = 99;
static bool lanesOut = false;

static void toPhone(void*, int fd, const char* text, size_t len) { printf("P %d %.*s\n", fd, (int)len, text); }
static void toStick(void*, const char* id, const uint8_t* p, size_t len) {
  if (!lanesOut) return;
  printf("L %s ", id);
  for (size_t i = 0; i < len; i++) printf("%02x", p[i]);
  printf("\n");
}
static std::vector<std::string> groups;          // each stick's group, when the mock says so
static int line(void*, const char* want, StickRef* out, int max) {
  auto fill = [&](int k, int i, bool home) { snprintf(out[k].id, sizeof(out[k].id), "stick%d", i); out[k].leds = 396; snprintf(out[k].name, sizeof(out[k].name), "Stick %d", i + 1); out[k].home = home; };
  if (groups.empty()) {
    int n = nsticks < max ? nsticks : max;
    for (int i = 0; i < n; i++) fill(i, i, i < homeSticks);
    return n;
  }
  // as the firmware (src/gameplay.cpp): the group asked for if a stick of it is on, else the largest; its sticks first
  std::string best = groups[0];
  size_t most = 0;
  for (auto& g : groups) { size_t c = 0; for (auto& o : groups) c += o == g; if (c > most) { most = c; best = g; } }
  for (auto& g : groups) if (want && g == want) { best = g; break; }
  int k = 0;
  for (int pass = 0; pass < 2; pass++) for (size_t i = 0; i < groups.size() && k < max; i++) if ((groups[i] != best) == (pass == 1)) fill(k++, (int)i, pass == 0);
  return k;
}
static bool load(void*, const char*, char*, size_t, int*) { return false; }
static void save(void*, const char*, const char*, int) {}

int main(int argc, char** argv) {
  if (argc > 1) nsticks = atoi(argv[1]);
  if (argc > 2) homeSticks = atoi(argv[2]);
  if (argc > 3 && argv[3][0]) lanesOut = true;
  if (argc > 4) { std::string all = argv[4]; for (size_t at = 0; at <= all.size(); ) { size_t c = all.find(',', at); if (c == std::string::npos) c = all.size(); groups.push_back(all.substr(at, c - at)); at = c + 1; } }
  setvbuf(stdout, nullptr, _IOLBF, 0);
  Host host;
  Io io = {nullptr, toPhone, toStick, line, load, save};
  auto t0 = std::chrono::steady_clock::now();
  auto ms = [&] { return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() + 1000; };
  host.begin(io, (uint32_t)std::chrono::system_clock::now().time_since_epoch().count());
  std::string buf;
  char chunk[4096];
  for (;;) {
    pollfd p = {0, POLLIN, 0};
    if (poll(&p, 1, 5) > 0) {
      ssize_t n = read(0, chunk, sizeof(chunk));
      if (n <= 0) return 0;
      buf.append(chunk, (size_t)n);
      size_t nl;
      while ((nl = buf.find('\n')) != std::string::npos) {
        std::string l = buf.substr(0, nl);
        buf.erase(0, nl + 1);
        size_t sp = l.find(' ');
        if (sp == std::string::npos) continue;
        JsonDocument d;
        if (deserializeJson(d, l.c_str() + sp + 1) || !d.is<JsonObjectConst>()) continue;
        host.message(atoi(l.c_str()), d.as<JsonObjectConst>(), ms());
      }
    }
    host.loop(ms());
  }
}
