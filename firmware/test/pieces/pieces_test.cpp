// A state like the stick's, written whole and written in pieces: the two texts must be the same
// byte for byte, whatever the size of the buffer, and the pieces must come first, middle, last.
#include <ArduinoJson.h>
#include <cstdio>
#include <string>
#include <vector>
#include "pieces.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

struct Got {
  std::string text;
  std::vector<size_t> sizes;
  int firsts = 0, lasts = 0, afterLast = 0, failAt = -1;
};
static bool take(void* ctx, const char* data, size_t n, bool first, bool last) {
  Got& g = *(Got*)ctx;
  if (g.failAt >= 0 && (int)g.sizes.size() == g.failAt) return false;
  if (g.lasts) g.afterLast++;
  if (first) g.firsts++;
  if (last) g.lasts++;
  if (first != g.sizes.empty()) g.afterLast++;   // "first" on the first piece and on no other
  g.text.append(data, n);
  g.sizes.push_back(n);
  return true;
}

static void stick(JsonObject o, int i) {
  char id[13], name[24];
  snprintf(id, sizeof(id), "a4f00fe1%04x", i);
  snprintf(name, sizeof(name), i == 3 ? "Caf\xC3\xA9 \"%02d\"\\" : "Stick %02d", i);
  o["id"] = id; o["slot"] = i; o["name"] = name; o["online"] = i % 3 != 0; o["rssi"] = -40 - i;
  o["leds"] = 597; o["direction"] = "up"; o["from"] = nullptr;
  JsonObject d = o["dmx"].to<JsonObject>();
  d["desk"] = "off"; d["universe"] = 1; d["address"] = 1 + 16 * i; d["auto"] = true;
  o["own"].to<JsonObject>();
}
static void song(JsonObject o, int i) {
  char id[16]; snprintf(id, sizeof(id), "song-%d", i);
  o["id"] = id; o["title"] = "Horizons (Remix)"; o["durationMs"] = 180000 + i;
}
static void head(JsonObject o) {
  o["api"] = 2; o["build"] = "af7f37d014"; o["fps"] = 35.9; o["test"] = false;
  JsonObject sc = o["scene"].to<JsonObject>();
  sc["on"] = false; sc["effect"] = "confetti"; sc["brightness"] = 0.55;
  JsonArray strip = o["strip"].to<JsonArray>();
  for (int i = 0; i < 5; i++) strip.add(i / 4.0);
  o["full"].to<JsonArray>();
}
static void showHead(JsonObject o) {
  o["song"] = nullptr; o["playing"] = false; o["set"] = "cue";
  JsonObject h = o["hits"].to<JsonArray>().add<JsonObject>();
  h["id"] = "charge"; h["hold"] = true;
}

// in one document, in the order the pieces come: the small fields, the sticks, the show and its songs
static std::string whole(int sticks, int songs) {
  JsonDocument doc;
  doc["t"] = "hello";
  JsonObject sys = doc["system"].to<JsonObject>();
  head(sys);
  JsonArray list = sys["sticks"].to<JsonArray>();
  for (int i = 0; i < sticks; i++) stick(list.add<JsonObject>(), i);
  JsonObject show = sys["show"].to<JsonObject>();
  showHead(show);
  JsonArray sl = show["songs"].to<JsonArray>();
  for (int i = 0; i < songs; i++) song(sl.add<JsonObject>(), i);
  std::string s;
  serializeJson(doc, s);
  return s;
}

static bool inPieces(pieces::Out& out, int sticks, int songs) {
  out.text("{\"t\":\"hello\",\"system\":");
  pieces::Object sys(out);
  sys.open();
  { JsonDocument d; head(d.to<JsonObject>()); sys.members(d.as<JsonObjectConst>()); }
  sys.key("sticks");
  { pieces::Array list(out); list.open();
    for (int i = 0; i < sticks && out.ok(); i++) { JsonDocument d; stick(d.to<JsonObject>(), i); list.add(d); }
    list.close(); }
  sys.key("show");
  { pieces::Object show(out); show.open();
    { JsonDocument d; showHead(d.to<JsonObject>()); show.members(d.as<JsonObjectConst>()); }
    show.key("songs");
    pieces::Array list(out); list.open();
    for (int i = 0; i < songs && out.ok(); i++) { JsonDocument d; song(d.to<JsonObject>(), i); list.add(d); }
    list.close(); show.close(); }
  sys.close();
  out.text("}");
  return out.end();
}

int main() {
  static const size_t SIZES[] = {1, 2, 7, 64, 255, 1460, 100000};
  static const int SHAPES[][2] = {{0, 0}, {1, 1}, {10, 23}, {32, 40}};
  for (auto& shape : SHAPES) {
    std::string want = whole(shape[0], shape[1]);
    for (size_t size : SIZES) {
      std::vector<char> buf(size);
      Got g;
      pieces::Out out(buf.data(), size, take, &g);
      CHECK(inPieces(out, shape[0], shape[1]));
      CHECK(g.text == want);
      CHECK(g.firsts == 1 && g.lasts == 1 && g.afterLast == 0);
      CHECK(out.bytes() == want.size() && out.count() == (int)g.sizes.size());
      for (size_t i = 0; i < g.sizes.size(); i++) {
        CHECK(g.sizes[i] <= size);
        if (i + 1 < g.sizes.size()) CHECK(g.sizes[i] == size);      // every piece but the last is full
      }
      JsonDocument back;                                             // and a reader takes it
      CHECK(!deserializeJson(back, g.text));
      CHECK((int)back["system"]["sticks"].size() == shape[0] && (int)back["system"]["show"]["songs"].size() == shape[1]);
    }
  }
  // a text that ends exactly on a full buffer still gets its last piece, and only one
  { char buf[4]; Got g; pieces::Out out(buf, 4, take, &g); out.text("abcdefgh"); CHECK(out.end() && out.end());
    CHECK(g.text == "abcdefgh" && g.lasts == 1 && g.sizes.size() == 2); }
  // nothing written: one empty piece, first and last
  { char buf[4]; Got g; pieces::Out out(buf, 4, take, &g); CHECK(out.end()); CHECK(g.sizes.size() == 1 && g.firsts == 1 && g.lasts == 1 && g.text.empty()); }
  // a piece that is not taken: nothing follows it, and the writer is told
  for (int failAt = 0; failAt < 6; failAt++) {
    char buf[64]; Got g; g.failAt = failAt;
    pieces::Out out(buf, sizeof(buf), take, &g);
    CHECK(!inPieces(out, 10, 23));
    CHECK(!out.ok() && (int)g.sizes.size() == failAt && g.lasts == 0);
    CHECK(out.bytes() == (size_t)failAt * 64);
  }
  // names with quotes, backslashes and letters outside ASCII keep their escapes
  { char buf[16]; Got g; pieces::Out out(buf, 16, take, &g); pieces::Object o(out); o.open();
    o.key("a\"b\\c"); out.text("1"); o.key("caf\xC3\xA9"); out.text("null"); o.close(); CHECK(out.end());
    JsonDocument back; CHECK(!deserializeJson(back, g.text)); CHECK(back["a\"b\\c"] == 1 && back["caf\xC3\xA9"].isNull() && back.size() == 2); }
  printf("pieces: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
