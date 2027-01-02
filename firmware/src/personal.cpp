#include "personal.h"

#include <Preferences.h>
#include <nvs.h>
#include <new>

#include "fxvm.h"
#include "state.h"

namespace personal {

static Preferences prefs;
static struct Kept { char id[12]; uint32_t crc; } kept[MOST];
static int count = 0;
static uint32_t changes = 1;      // goes up when a file is saved or removed: what is being drawn is read again

static uint32_t crcOf(const uint8_t* p) { uint32_t c; memcpy(&c, p + 52, 4); return c; }
static int at(const char* id) { for (int i = 0; id && i < count; i++) if (!strcmp(kept[i].id, id)) return i; return -1; }

static void saveList() {
  String list;
  for (int i = 0; i < count; i++) { if (i) list += ','; list += kept[i].id; }
  prefs.putString("ids", list);
}

// The file `id` from storage into new memory, checked; null when it is not there or not sound.
static uint8_t* read(const char* id) {
  const size_t n = prefs.getBytesLength(id);
  if (n < (size_t)fxvm::HEAD || n > (size_t)fxvm::MOST) return nullptr;
  uint8_t* p = (uint8_t*)malloc(n);
  if (p && prefs.getBytes(id, p, n) == n && !fxvm::check(p, n)[0] && !strcmp((const char*)p + 12, id)) return p;
  free(p);
  return nullptr;
}

void begin() {
  prefs.begin("myfx", false);
  const String list = prefs.getString("ids", "");
  for (int from = 0; from < (int)list.length() && count < MOST;) {
    int to = list.indexOf(',', from);
    if (to < 0) to = list.length();
    const String id = list.substring(from, to);
    from = to + 1;
    if (uint8_t* p = read(id.c_str())) {
      strlcpy(kept[count].id, id.c_str(), sizeof(kept[count].id));
      kept[count++].crc = crcOf(p);
      free(p);
    }
  }
  if (count) Serial.printf("personal: %d effects\n", count);
}

bool has(const char* id) { return at(id) >= 0; }

// ---------- drawing ----------
// Two places, so one can fade into the other. Each is an effect like the built-in ones: prep() works
// out a picture's own values, and the lights are then drawn 16 at a time as they are asked for.
struct Place {
  fxvm::Player player;
  uint8_t* file = nullptr;
  char id[12] = "";
  uint32_t of = 0;                // `changes` when it was read
  int from = -1, n = 0;
  float block[fxvm::RUN * 3];
};
static Place* places[2] = {nullptr, nullptr};
static int last = 1;              // the place used last

template <int K> static void prep(const fx::Ctx& c, float*) {
  Place& p = *places[K];
  p.player.begin(c, p.n = c.n > 0 ? c.n : 1);
  p.from = -1;
}
template <int K> static void pixel(float, int i, int, const fx::Ctx& c, float out[3]) {
  Place& p = *places[K];
  if (!c.q) { out[0] = out[1] = out[2] = 0; return; }     // no memory for a picture's values: dark
  if (p.from < 0 || i < p.from || i >= p.from + fxvm::RUN) {
    p.from = i - i % fxvm::RUN;
    p.player.draw(p.from, min(p.from + fxvm::RUN, p.n), p.block);
  }
  memcpy(out, p.block + (i - p.from) * 3, 3 * sizeof(float));
}
static const fx::Effect EFFECT[2] = {
  {"x-0", "Personal", pixel<0>, false, prep<0>, pixel<0>, false},
  {"x-1", "Personal", pixel<1>, false, prep<1>, pixel<1>, false},
};

const fx::Effect* find(const char* id) {
  if (!has(id)) return nullptr;
  if (places[last] && places[last]->of == changes && !strcmp(places[last]->id, id)) return &EFFECT[last];
  const int k = 1 - last;         // not the one being shown
  if (!places[k]) places[k] = new (std::nothrow) Place();
  uint8_t* file = places[k] ? read(id) : nullptr;
  if (!file) return places[last] && places[last]->file ? &EFFECT[last] : nullptr;
  Place& p = *places[k];
  free(p.file);
  p.file = file;
  p.player.use(file);
  p.of = changes;
  p.from = -1;
  strlcpy(p.id, id, sizeof(p.id));
  last = k;
  return &EFFECT[k];
}

void rest(const fx::Effect* shown) {
  for (int k = 0; k < 2; k++) {
    if (!places[k] || shown == &EFFECT[k]) continue;
    free(places[k]->file);
    delete places[k];
    places[k] = nullptr;
  }
}

// ---------- saving ----------

const char* put(const uint8_t* file, size_t n) {
  const char* why = fxvm::check(file, n);
  if (why[0]) return why;
  const char* id = (const char*)file + 12;
  state::lock();
  const int was = at(id);
  const bool same = was >= 0 && kept[was].crc == crcOf(file);
  const bool full = was < 0 && count >= MOST;
  state::unlock();
  if (same) return "";
  if (full) return "full";
  // The storage also holds the Wi-Fi and everything else the stick remembers: always leave it a
  // whole free page (126 entries, which it needs to tidy itself) and room to spare.
  nvs_stats_t room;
  if (nvs_get_stats(nullptr, &room) != ESP_OK || room.free_entries < n / 32 + 4 + 126 + 60) return "full";
  if (prefs.putBytes(id, file, n) != n) return "storageFailed";
  state::lock();
  const int k = was >= 0 ? was : count++;
  strlcpy(kept[k].id, id, sizeof(kept[k].id));
  kept[k].crc = crcOf(file);
  changes++;
  if (was < 0) saveList();
  state::unlock();
  return "";
}

const char* clear() {
  state::lock();
  for (int i = 0; i < count; i++) prefs.remove(kept[i].id);
  count = 0;
  changes++;
  saveList();
  // what shows one of them goes back to the first effect
  const bool scene = !state::validEffect(state::scene.effect), own = state::me.own.effect[0] && !state::validEffect(state::me.own.effect);
  if (scene) strlcpy(state::scene.effect, fx::EFFECTS[0].id, sizeof(state::scene.effect));
  if (own) state::me.own.effect[0] = 0;
  if (scene || own) state::touch();
  state::unlock();
  return "";
}

void json(JsonArray a) {
  state::lock();
  for (int i = 0; i < count; i++) {
    char crc[9];
    snprintf(crc, sizeof(crc), "%08x", (unsigned)kept[i].crc);
    JsonObject o = a.add<JsonObject>();
    o["id"] = kept[i].id;
    o["crc"] = crc;
  }
  state::unlock();
}

}  // namespace personal
