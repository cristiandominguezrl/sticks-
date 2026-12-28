// Built twice by preserve.py. Write only deterministic fields, never object padding.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "parade_data.h"

using namespace parade;
static const int pixels = 389;  // any fixed length will do; both builds draw the same one
static float rgb[pixels * 3];
static int frames = 0;

static void emit(int tag, int n, int pos, int ms, bool active, float keep) {
  const int fields[] = {tag, n, pos, ms, active};
  if (fwrite(fields, sizeof fields, 1, stdout) != 1 ||
      fwrite(&keep, sizeof keep, 1, stdout) != 1 ||
      fwrite(rgb, sizeof rgb, 1, stdout) != 1) exit(2);
  ++frames;
}

static void live(int kind, int n, bool second) {
  const uint8_t a[] = {234, 160, 90}, b[] = {32, 150, 255};
  HeroState state;
  const bool hold = HEROES[kind].hold;
  const int start = 1000, release = hold && !second ? 8250 : 600;
  heroHit(state, kind, true, start);
  int painted = 0;
  for (int t = -1; t <= release + 6000; ++t) {
    // Explicit hold/release, lost finger-up with no repeats, single and repeated taps.
    if (hold && !second && t > 0 && t < release && t % 250 == 0) heroHit(state, kind, true, start + t);
    if (hold && !second && t == release) heroHit(state, kind, false, start + t);
    if (!hold && second && t == 250) heroHit(state, kind, true, start + t);
    if (t % 50 && abs(t - release) > 1 && abs(t) > 1 && abs(t - 250) > 1 &&
        abs(t - release - BLIND_RELEASE_MS) > 1) continue;
    for (int pos = 1; pos <= n; ++pos) {
      for (int i = 0; i < pixels * 3; ++i) rgb[i] = (i % 17) / 32.0f;
      float keep = 1;
      const bool active = heroPaint(state, start + t, pos, n, pixels, a, b, rgb, &keep,
                                    second ? NO_BEAT : (start + t) * 1024 / 500);
      if (active) ++painted;
      emit(kind * 2 + second, n, pos, t, active, keep);
    }
    const bool pending = heroTidy(state, start + t, n);
    if (t == release + 6000 && (pending || !painted)) exit(3);
  }
}

static void playback(const Song& song, int tag, int n, int step = 71) {
  int drawn = 0;
  for (int pos = 1; pos <= n; ++pos) {
    ShowCursor cursor;
    for (int t = 0; t < (int)song.durationMs; t += step) {
      Look look = resolve(song, pos, n, t, Look());
      if (!look.fx) continue;
      ShowFrame frame;
      showPrep(song, *look.cue, look.at, look.end, pos, n, pixels, t, cursor, frame);
      for (int i = 0; i < pixels; ++i) showPixel(frame, i, pixels, rgb + i * 3);
      emit(tag, n, pos, t, true, 1);
      ++drawn;
    }
  }
  if (!drawn) exit(4);
}

int main(int argc, char**) {
  static_assert(HERO_COUNT == 8, "Check the legacy pad mapping");
  static_assert(PROG_COUNT == 21, "Check the legacy program mapping");
  const Song* bench = nullptr;
  for (int i = 0; i < SONG_COUNT; ++i)
    if (!strcmp(SONGS[i].id, "test-fx")) bench = &SONGS[i];
  if (!bench) return 5;
  uint16_t gaps[32];
  for (auto& gap : gaps) gap = 500;
  for (int n : {1, 2, 4, 7}) {
    for (int kind = 0; kind < HERO_COUNT; ++kind) {
      live(kind, n, false);
      live(kind, n, true);
    }
    playback(*bench, 99, n);
    for (int p = 0; p < PROG_COUNT; ++p) {
      const Cue cues[] = {
        {0, FX, 0, (uint8_t)p, ALL, 255, 8, "\377\100\240\100\140\377\130"},
        {4000, FX, FX_REVERSE | FX_SPARKLE | FX_HIT, (uint8_t)p, ALL, 190, 16, "\240\160\001\140\360\020\100"}
      };
      const Song s = {"fx", "FX", 8000, cues, 2, 0, gaps, 33, nullptr, 0};
      playback(s, 100 + p, n);
    }
  }
  fprintf(stderr, "%d frames from eight Live pads, test-fx and 21 scored programs\n", frames);
  if (argc == 2) {
    const int begin = frames;
    int songs = 0;
    for (int i = 0; i < SONG_COUNT; ++i) {
      const Song& s = SONGS[i];
      if (!strncmp(s.id, "test-", 5)) continue;
      for (int j = 0; j < s.cueCount; ++j) {
        if (s.cues[j].type != FX) continue;
        playback(s, 200 + i, 4, 113);
        ++songs;
        break;
      }
    }
    if (!songs) return 7;
    fprintf(stderr, "%d frames from %d external cue shows\n", frames - begin, songs);
  }
  return fflush(stdout) ? 6 : 0;
}
