#include <cstdio>
#include <cstdlib>
#include <vector>
#include "fxvm.h"
#include "demo.h"

static int failed = 0;
static void ok(bool good, const char* what) { printf("%s %s\n", good ? "ok  " : "FAIL", what); failed += !good; }
typedef std::vector<uint8_t> File;
static void sign(File& f) { uint32_t w = fxvm::crc32(fxvm::crc32(0, f.data(), 52), f.data() + 56, f.size() - 56); memcpy(&f[52], &w, 4); }
static bool refused(const File& f, const char* why) { return !strcmp(fxvm::check(f.data(), f.size()), why); }

int main() {
  const File demo(DEMO, DEMO + sizeof(DEMO));
  static fxvm::Player player;
  static float out[300], part[300];
  fx::Ctx c{}; c.gn = 1; for (float& x : c.ba) x = 99;

  ok(refused(demo, ""), "a sound file is accepted");
  player.use(demo.data());
  bool same = true;
  for (const auto& s : SHOULD) { c.t = s[1]; player.begin(c, 100); player.draw(0, 100, out); for (int k = 0; k < 3; k++) same = same && fabsf(out[(int)s[0] * 3 + k] - s[2 + k]) < 1e-3f; }
  ok(same, "its light is the app's");
  for (int i = 0; i < 100; i += fxvm::RUN) player.draw(i, i + fxvm::RUN < 100 ? i + fxvm::RUN : 100, part + i * 3);
  ok(!memcmp(out, part, sizeof(out)), "drawn 16 lights at a time it is the same");

  File f = demo; f[60] ^= 1; ok(refused(f, "damaged"), "a changed byte is found");
  f = demo; f.resize(f.size() - 6); ok(refused(f, "badLength"), "a cut file is found");
  f = demo; f[4] = 2; sign(f); ok(refused(f, "newer"), "a file of a later kind is refused");
  f = demo; f[12] = 'f'; sign(f); ok(refused(f, "badName"), "an id like a built-in effect's is refused");
  f = demo; memcpy(&f[12], "x-tenletters", 13); sign(f); ok(refused(f, "badName"), "an id too long for the stick is refused");
  ok(!strcmp(fxvm::check(demo.data(), 10), "notAnEffect"), "a few bytes are refused");

  srand(7);
  long played = 0; bool fine = true;
  for (int r = 0; r < 100000; r++) {          // damaged on purpose, with the checksum put right
    f = demo;
    for (int j = 0; j < 1 + rand() % 4; j++) f[rand() % 5 ? 56 + rand() % (f.size() - 56) : 5 + rand() % 7] = (uint8_t)rand();
    sign(f);
    if (fxvm::check(f.data(), f.size())[0]) continue;
    played++;
    player.use(f.data()); c.t = r * .1f; player.begin(c, 50); player.draw(0, 50, out);
    for (int i = 0; i < 150; i++) fine = fine && out[i] >= 0 && out[i] <= 4;
  }
  ok(fine && played > 1000, "hostile files draw nothing out of range");
  return failed ? 1 : 0;
}
