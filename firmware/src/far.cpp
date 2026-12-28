#include "far.h"

#include <Preferences.h>
#include <WiFi.h>
#include <mbedtls/aes.h>
#include <mbedtls/sha256.h>
#include <time.h>

#include "farwire.h"
#include "fwupdate.h"
#include "net.h"
#include "state.h"
#include "stripio.h"
#include "uECC.h"
#include "web.h"

namespace far {

using namespace farwire;

static const char HOST[] = "sticks.party";
static const int MAX_PHONES = 8;              // as many as the relay lets a stick name
static const int MAX_SESSIONS = 3;            // phones afar at the same moment
static const uint32_t TASK_STACK = 6144;
// Free memory. The far link is the first thing to go when it runs short: its task is not started
// (and with it the line) below START, a phone is told "busy" instead of the state below HELLO,
// news waits below NEWS (both are above what is free while a phone at home is being sent the state), and after two seconds below SHUT the line is closed and the
// task ends, which gives back everything the far link holds.
static const uint32_t START_HEAP = 64000, HELLO_HEAP = 58000, NEWS_HEAP = 58000, SHUT_HEAP = 47000;
static const uint32_t REST_MS = 60000;        // after ending for want of memory, not started again for this long
static const uint32_t PING_MS = 50000;        // the relay's end drops a line that says nothing for too long
static const uint32_t DEAD_MS = 130000;       // nothing heard for this long, pings included: the line is dead
static const uint32_t FIRST_RETRY_MS = 5000, LAST_RETRY_MS = 300000;
static const size_t MAX_IN = 4608;            // the longest frame taken from the relay: a command, sealed
static const size_t MAX_OUT = 16384;          // the longest text sealed for a phone: the whole state

// ---------- the sums ----------

static void sha(const uint8_t* data, size_t n, uint8_t out[32]) { mbedtls_sha256_ret(data, n, out, 0); }
static void aes(const uint8_t key[32], const uint8_t in[16], uint8_t out[16]) {
  mbedtls_aes_context c;
  mbedtls_aes_init(&c);
  mbedtls_aes_setkey_enc(&c, key, 256);
  mbedtls_aes_crypt_ecb(&c, MBEDTLS_AES_ENCRYPT, in, out);
  mbedtls_aes_free(&c);
}
static const Crypto crypto = {sha, aes};

static int rng(uint8_t* dest, unsigned size) {
  esp_fill_random(dest, size);                // true random numbers while the radio is on
  return 1;
}

// ---------- what is kept ----------

// A phone the stick let in: the key it signs with (the relay is given this), the secret this stick and that
// phone share, and what the app called the phone. The secret is worked out once, when it is let in.
struct Phone {
  uint8_t sign[64];
  uint8_t secret[32];
  char label[28];
  uint32_t when;                              // seconds since 1970, 0 if the stick did not know the time
  uint32_t ticket;                            // the number of the ticket it was let in with (fleet.h)
};

static Preferences prefs;
static Phone phones[MAX_PHONES];
static char names[MAX_PHONES][17];            // each phone's short name (farwire::phoneId)
static int phoneCount = 0;
static Phone aside;                           // not let in yet: its ticket has not linked the stick (confirm)
static bool haveAside = false;
static volatile uint32_t tableRev = 0;        // counts every change to the list
static bool haveKeys = false;
static uint8_t signPub[64], agreePub[64];
static char myId[13] = "";

// The list of phones and the job below are touched by the web server and by the far
// link's own task.
static StaticSemaphore_t guardStorage;
static SemaphoreHandle_t guard;
struct Guard {
  Guard() { xSemaphoreTake(guard, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(guard); }
};

// The long sums of letting a phone in are done by the far link's task, which has the stack for them; the
// web server waits for the answer.
struct Job {
  bool pending = false, taken = false, ok = false;
  const char* why = "failed";
  uint8_t sign[64], agree[64];
  char label[28];
  uint32_t ticket;
  char phone[17];
};
static Job job;
static StaticSemaphore_t jobStorage;
static SemaphoreHandle_t jobDone;

static void savePhones() {
  stripio::Guard gate;                         // not while the strip is being sent (stripio.h)
  if (phoneCount) prefs.putBytes("phones", phones, sizeof(Phone) * phoneCount);
  else prefs.remove("phones");
}

static int findPhone(const char* name) {
  for (int i = 0; i < phoneCount; i++) if (!strcmp(names[i], name)) return i;
  return -1;
}

// ---------- the line ----------

enum Line { OFF, WAITING, CONNECTING, PROVING, ON };
static volatile Line state_ = OFF;
static const char* volatile why_ = "";        // why the line is not on
static volatile uint32_t spare_ = 0, dials_ = 0, upAt_ = 0;
static volatile bool running = false;
static volatile uint32_t restUntil = 0;       // the task ended for want of memory: not before then
static WiFiClient line;                       // only the far link's task touches it
static uint32_t heardAt = 0, pingAt = 0, tryAt = 0, retryMs = FIRST_RETRY_MS, seenRev = 0;

// A phone afar, while it has a line to this stick through the relay.
struct Afar {
  bool used = false;
  char name[17] = "";
  char client[13] = "";                       // the app's own id for itself, as on the stick's WebSocket
  Session s;
};
static Afar afar[MAX_SESSIONS];
static volatile int listening = 0;            // sessions with their keys made
static volatile bool changed[2];              // news for them (below)

static void countListening() {
  int n = 0;
  for (auto& a : afar) if (a.used && a.s.live) n++;
  listening = n;
  if (!n) for (auto& c : changed) c = false;
}

static bool readAll(uint8_t* buf, size_t n, uint32_t ms) {
  const uint32_t began = millis();
  size_t got = 0;
  while (got < n) {
    int r = line.available() ? line.read(buf + got, n - got) : 0;
    if (r > 0) { got += r; continue; }
    if (!line.connected() || millis() - began > ms) return false;
    delay(2);
  }
  return true;
}

// One frame to the relay, written piece by piece: nothing is copied a second time to be sent.
struct Out {
  uint8_t mask[4];
  uint8_t buf[256];
  size_t n = 0, at = 0;
  bool ok = true;
  Out(uint8_t op, size_t len) {
    esp_fill_random(mask, sizeof(mask));
    n = wsHead(buf, op, len, mask);
  }
  void flush() {
    if (n && ok) ok = line.write(buf, n) == n;
    n = 0;
  }
  void add(const char* text, size_t len) {
    for (size_t i = 0; i < len; i++) {
      if (n == sizeof(buf)) flush();
      buf[n++] = (uint8_t)text[i] ^ mask[at++ & 3];
    }
  }
  void addBase64(const uint8_t* raw, size_t len) {
    char four[68];
    for (size_t i = 0; i < len; i += 48) add(four, base64Encode(raw + i, len - i < 48 ? len - i : 48, four));
  }
};

static bool sendText(const char* text) {
  size_t len = strlen(text);
  Out o(WS_TEXT, len);
  o.add(text, len);
  o.flush();
  return o.ok;
}

// A frame for one phone: {"t":"to","p":<its name>,"m":<the frame as base64>}
static bool sendTo(const char* name, const uint8_t* frame, size_t n) {
  char head[48];
  int h = snprintf(head, sizeof(head), "{\"t\":\"to\",\"p\":\"%s\",\"m\":\"", name);
  Out o(WS_TEXT, h + base64Size(n) + 2);
  o.add(head, h);
  o.addBase64(frame, n);
  o.add("\"}", 2);
  o.flush();
  return o.ok;
}

// A sealed message on its way out. The text is written into it piece by piece and leaves sealed,
// as base64, inside the frame for the relay: the stick never holds a second copy of it. ArduinoJson
// can serialize straight into one.
struct SealedOut {
  Out& o;
  Sealer& z;
  uint8_t buf[48], rest[3];
  size_t n = 0, have = 0;
  SealedOut(Out& out, Sealer& sealer) : o(out), z(sealer) {}
  void base64(const uint8_t* p, size_t len) {
    char four[5];
    for (size_t i = 0; i < len; i++) {
      rest[have++] = p[i];
      if (have == 3) { base64Encode(rest, 3, four); o.add(four, 4); have = 0; }
    }
  }
  void flush() {
    sealUpdate(z, buf, n);
    base64(buf, n);
    n = 0;
  }
  size_t write(uint8_t c) {
    if (n == sizeof(buf)) flush();
    buf[n++] = c;
    return 1;
  }
  size_t write(const uint8_t* p, size_t len) {
    for (size_t i = 0; i < len; i++) write(p[i]);
    return len;
  }
  void end() {
    flush();
    uint8_t tag[TAG];
    char four[5];
    sealEnd(z, tag);
    base64(tag, TAG);
    if (have) { base64Encode(rest, have, four); o.add(four, 4); }
  }
};

// Sends `n` bytes of text, which `fill` writes, sealed for one phone. True unless the line broke.
template <typename Fill>
static bool sendSealed(Afar& a, size_t n, Fill fill) {
  if (!a.s.live || n > MAX_OUT) return true;
  Sealer z;
  uint8_t first[HEAD];
  if (!sealBegin(z, crypto, a.s, first)) return true;
  char head[48];
  int h = snprintf(head, sizeof(head), "{\"t\":\"to\",\"p\":\"%s\",\"m\":\"", a.name);
  Out o(WS_TEXT, h + base64Size(HEAD + n + TAG) + 2);
  o.add(head, h);
  SealedOut out(o, z);
  out.base64(first, HEAD);
  fill(out);
  out.end();
  o.add("\"}", 2);
  o.flush();
  return o.ok;
}

static bool tell(Afar& a, const char* text, size_t n) {
  return sendSealed(a, n, [&](SealedOut& out) { out.write((const uint8_t*)text, n); });
}

static bool tell(Afar& a, const JsonDocument& doc) {
  return sendSealed(a, measureJson(doc), [&](SealedOut& out) { serializeJson(doc, out); });
}

// What a phone is told when it asks: the part of the state the Effects screen shows. With memory
// short it is told to ask again.
static bool hello(Afar& a) {
  JsonDocument doc;
  if (ESP.getFreeHeap() < HELLO_HEAP) doc["t"] = "busy";
  else web::farHelloDoc(doc);
  return tell(a, doc);
}

// ---------- news for the phones afar ----------

// What every phone at home hears about the scene and the sticks, a phone afar hears too. Nothing is
// kept waiting: a change only raises a flag, and the far link's task writes the news itself when
// it is its turn and there is memory for it. A slider's steps so become one message.
enum Kind { SCENE, STICKS, KINDS };
static const uint32_t NEWS_GAP_MS[KINDS] = {250, 3000};
static uint32_t toldAt[KINDS] = {0, 0};

void news(const char* type) {
  if (!listening) return;
  if (!strcmp(type, "scene")) changed[SCENE] = true;
  else if (!strcmp(type, "sticks")) changed[STICKS] = true;
}

static void dropNews() {
  for (int k = 0; k < KINDS; k++) changed[k] = false;
}

static bool tellNews(uint32_t now) {
  for (int k = 0; k < KINDS; k++) {
    if (!changed[k] || now - toldAt[k] < NEWS_GAP_MS[k]) continue;
    if (ESP.getFreeHeap() < NEWS_HEAP) return true;           // later
    changed[k] = false;
    toldAt[k] = now;
    JsonDocument doc;
    if (k == SCENE) web::sceneDoc(doc); else web::sticksDoc(doc);
    for (auto& a : afar) if (a.used && !tell(a, doc)) return false;
  }
  return true;
}

// ---------- what the relay says ----------

static void endSessions() {
  for (auto& a : afar) a = Afar();
  listening = 0;
  dropNews();
}

// "who": the relay asks the stick to prove itself. The answer is signed with the stick's own key
// and names the phones it will listen to.
static bool prove(const char* nonce) {
  uint8_t key[32], hash[32], sig[64];
  char text[96];
  int n = snprintf(text, sizeof(text), "sticks-far stick v1\n%s\n%s", myId, nonce);
  if (n <= 0 || n >= (int)sizeof(text)) return false;
  char* out = (char*)malloc(240 + 92 * MAX_PHONES);
  if (!out) return false;
  char pub64[92], sig64[92];
  size_t at = 0;
  bool ok;
  {
    Guard lock;
    ok = haveKeys && prefs.getBytes("sk", key, sizeof(key)) == sizeof(key);
    base64Encode(signPub, sizeof(signPub), pub64);
    at = snprintf(out, 240, "{\"t\":\"me\",\"key\":\"%s\",\"sig\":\"", pub64);
    seenRev = tableRev;
  }
  if (ok) {
    sha((const uint8_t*)text, n, hash);
    ok = uECC_sign(key, hash, sizeof(hash), sig, uECC_secp256r1()) == 1;
  }
  memset(key, 0, sizeof(key));
  if (ok) {
    base64Encode(sig, sizeof(sig), sig64);
    at += snprintf(out + at, 120, "%s\",\"phones\":[", sig64);
    Guard lock;
    for (int i = 0; i < phoneCount; i++) {
      base64Encode(phones[i].sign, 64, pub64);
      at += snprintf(out + at, 92, "%s\"%s\"", i ? "," : "", pub64);
    }
    at += snprintf(out + at, 4, "]}");
    ok = sendText(out);
  }
  free(out);
  return ok;
}

// The list of phones changed while the line is up: the relay is told, and a phone that was
// forgotten loses its session here too.
static bool tellPhones() {
  char* out = (char*)malloc(40 + 92 * MAX_PHONES);
  if (!out) return false;
  size_t at = snprintf(out, 40, "{\"t\":\"phones\",\"phones\":[");
  {
    Guard lock;
    seenRev = tableRev;
    char pub64[92];
    for (int i = 0; i < phoneCount; i++) {
      base64Encode(phones[i].sign, 64, pub64);
      at += snprintf(out + at, 92, "%s\"%s\"", i ? "," : "", pub64);
    }
    for (auto& a : afar) if (a.used && findPhone(a.name) < 0) a = Afar();
  }
  countListening();
  snprintf(out + at, 4, "]}");
  bool ok = sendText(out);
  free(out);
  return ok;
}

static Afar* sessionOf(const char* name) {
  for (auto& a : afar) if (a.used && !strcmp(a.name, name)) return &a;
  return nullptr;
}

// "open": one of the phones has a line to this stick. A session starts with 16 fresh random bytes.
static bool opened(const char* name) {
  {
    Guard lock;
    if (findPhone(name) < 0) return true;
  }
  Afar* a = sessionOf(name);
  if (!a) for (auto& free_ : afar) if (!free_.used) { a = &free_; break; }
  if (!a) return true;                        // three phones are on already
  *a = Afar();
  a->used = true;
  strlcpy(a->name, name, sizeof(a->name));
  uint8_t random[NONCE], frame[1 + NONCE];
  esp_fill_random(random, sizeof(random));
  size_t n = start(a->s, random, frame);
  countListening();
  return sendTo(name, frame, n);
}

// One command from a phone afar, opened: answered the way the stick's own WebSocket answers.
static bool asked(Afar& a, const char* text, size_t len) {
  JsonDocument m;
  if (deserializeJson(m, text, len) || !m.is<JsonObject>()) return true;
  const char* t = m["t"] | "";
  if (!strcmp(t, "hello")) {
    strlcpy(a.client, m["c"] | "", sizeof(a.client));
    return hello(a);
  }
  const bool hadSeq = !m["seq"].isNull();
  const long seq = m["seq"] | 0L;
  const bool stop = !strcmp(t, "show") && (m["stop"] | false) && m["song"].isNull();
  const bool may = allowed(t, stop);
  const bool ok = may && web::fromFar(m, a.client);
  if (!hadSeq) return true;
  JsonDocument ack;
  ack["t"] = ok ? "ack" : "nack";
  ack["seq"] = seq;
  if (!may) ack["why"] = "home";              // this one needs the phone on the stick's own network
  return tell(a, ack);
}

// "from": a frame from a phone, as base64. It is decoded into `room` (the buffer the relay's
// message came in, which is done with) and opened there.
static bool fromPhone(const char* name, const char* m64, uint8_t* frame, size_t room) {
  Afar* a = sessionOf(name);
  if (!a) return true;
  int n = base64Decode(m64, strlen(m64), frame, room);
  if (n < 1) return true;
  if (frame[0] == PHONE_HELLO) {
    uint8_t secret[32];
    {
      Guard lock;
      int i = findPhone(name);
      if (i < 0) return true;
      memcpy(secret, phones[i].secret, sizeof(secret));
    }
    phoneHello(crypto, a->s, secret, frame, n);
    memset(secret, 0, sizeof(secret));
    countListening();
    return true;                              // the app asks for the state itself, with its hello
  }
  int textLen = open(crypto, a->s, frame, n);
  if (textLen < 0) return true;               // not ours, changed on the way, or seen before
  return asked(*a, (const char*)frame + HEAD, textLen);
}

static bool onText(char* text, size_t len) {
  JsonDocument doc;
  if (deserializeJson(doc, (const char*)text, len)) return false;      // the document keeps its own copy of every string
  const char* t = doc["t"] | "";
  if (!strcmp(t, "who")) {
    state_ = PROVING;
    return prove(doc["n"] | "");
  }
  if (!strcmp(t, "ok")) {
    state_ = ON;
    why_ = "";
    upAt_ = millis();
    return true;
  }
  if (state_ != ON) return true;
  char name[17];
  strlcpy(name, doc["p"] | "", sizeof(name));
  if (!strcmp(t, "open")) return opened(name);
  if (!strcmp(t, "shut")) {
    Afar* a = sessionOf(name);
    if (a) *a = Afar();
    countListening();
    return true;
  }
  if (!strcmp(t, "from") && doc["m"].is<const char*>()) return fromPhone(name, doc["m"].as<const char*>(), (uint8_t*)text, len);
  return true;
}

// Takes what has arrived. False: hang up.
static bool takeFrames() {
  while (line.available()) {
    uint8_t head[4], op = 0;
    size_t len = 0;
    if (!readAll(head, 2, 3000)) return false;
    int h = wsParse(head, 2, &op, &len);
    if (h == 0) {
      if (!readAll(head + 2, 2, 3000)) return false;
      h = wsParse(head, 4, &op, &len);
    }
    if (h <= 0 || len > MAX_IN) { why_ = "badFrame"; return false; }
    char* buf = (char*)malloc(len + 1);
    if (!buf) { why_ = "memory"; return false; }
    bool ok = readAll((uint8_t*)buf, len, 5000);
    buf[len] = 0;
    if (ok) {
      heardAt = millis();
      if (op == WS_TEXT) ok = onText(buf, len);
      else if (op == WS_PING) { Out o(WS_PONG, len < 126 ? len : 0); if (len < 126) o.add(buf, len); o.flush(); ok = o.ok; }
      else if (op == WS_CLOSE) {
        // the relay's reasons (far/worker.js): 4403 it knows this stick under another key
        int code = len >= 2 ? ((uint8_t)buf[0] << 8 | (uint8_t)buf[1]) : 0;
        why_ = code == 4403 ? "otherKey" : code == 4409 ? "replaced" : code == 4401 ? "refused" : "closed";
        if (code == 4403 || code == 4401) retryMs = LAST_RETRY_MS;
        ok = false;
      }
    }
    free(buf);
    if (!ok) return false;
  }
  return line.connected();
}

static bool dial() {
  IPAddress ip;
  net::keepIPv4NameServers();
  if (!WiFi.hostByName(HOST, ip) || ip == IPAddress(0, 0, 0, 0)) return false;
  if (!line.connect(ip, 80, 8000)) return false;
  line.setNoDelay(true);
  uint8_t random[16];
  char key64[28];
  esp_fill_random(random, sizeof(random));
  base64Encode(random, sizeof(random), key64);
  line.printf("GET /far/stick?id=%s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
              "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n", myId, HOST, key64);
  // the answer's first line, then the rest of its head up to the empty line
  char first[16] = "";
  size_t at = 0, total = 0;
  int ends = 0;
  const uint32_t began = millis();
  while (ends < 4 && total < 2048 && millis() - began < 8000) {
    int ch = line.available() ? line.read() : -1;
    if (ch < 0) { if (!line.connected()) break; delay(2); continue; }
    total++;
    if (at < sizeof(first) - 1) first[at++] = (char)ch;
    ends = (ch == '\r' && (ends == 0 || ends == 2)) || (ch == '\n' && (ends == 1 || ends == 3)) ? ends + 1 : (ch == '\r' ? 1 : 0);
  }
  return ends == 4 && !strncmp(first, "HTTP/1.1 101", 12);
}

static void hangUp(uint32_t now, uint32_t waitMs) {
  line.stop();
  endSessions();
  state_ = WAITING;
  tryAt = now + waitMs + (esp_random() % (waitMs / 2 + 1));     // not every stick at the same moment
}

// Why the line should not be up right now, or nullptr.
static const char* blocker(uint32_t now) {
  static uint32_t lowSince = 0;
  if (!phoneCount) return "noPhone";
  if (net::mode() != net::ONLINE || net::away()) return "noRouter";
  if (fwupdate::busy()) return "updating";
  // a moment's dip (a phone at home being sent the state, say) is not a shortage
  if (ESP.getFreeHeap() >= SHUT_HEAP) lowSince = 0;
  else if (!lowSince) lowSince = now | 1;
  else if (now - lowSince > 2000) { lowSince = 0; return "memory"; }
  return nullptr;
}

// ---------- letting a phone in: the long sums ----------

static bool ownKeys() {
  if (haveKeys) return true;
  uint8_t sk[32], ak[32], sp[64], ap[64];
  bool ok = uECC_make_key(sp, sk, uECC_secp256r1()) && uECC_make_key(ap, ak, uECC_secp256r1());
  if (ok) {
    Guard lock;
    stripio::Guard gate;
    prefs.putBytes("sk", sk, sizeof(sk));
    prefs.putBytes("ak", ak, sizeof(ak));
    prefs.putBytes("sp", sp, sizeof(sp));
    prefs.putBytes("ap", ap, sizeof(ap));
    memcpy(signPub, sp, sizeof(signPub));
    memcpy(agreePub, ap, sizeof(agreePub));
    haveKeys = true;
  }
  memset(sk, 0, sizeof(sk));
  memset(ak, 0, sizeof(ak));
  return ok;
}

static void doJob() {
  Job j;
  {
    Guard lock;
    if (!job.pending || job.taken) return;
    job.taken = true;
    j = job;
  }
  uint8_t ak[32], secret[32];
  const char* why = "failed";
  bool ok = ownKeys();
  if (ok) {
    { Guard lock; ok = prefs.getBytes("ak", ak, sizeof(ak)) == sizeof(ak); }
    ok = ok && uECC_shared_secret(j.agree, ak, secret, uECC_secp256r1()) == 1;
    memset(ak, 0, sizeof(ak));
  }
  char name[17] = "";
  if (ok) {
    phoneId(crypto, j.sign, name);
    Guard lock;
    if (findPhone(name) < 0 && phoneCount == MAX_PHONES) { ok = false; why = "full"; }
    else {
      memcpy(aside.sign, j.sign, 64);
      memcpy(aside.secret, secret, 32);
      strlcpy(aside.label, j.label, sizeof(aside.label));
      time_t t = time(nullptr);
      aside.when = t > 1700000000 ? (uint32_t)t : 0;
      aside.ticket = j.ticket;
      haveAside = true;
    }
  }
  memset(secret, 0, sizeof(secret));
  {
    Guard lock;
    job.ok = ok;
    job.why = why;
    strlcpy(job.phone, name, sizeof(job.phone));
    job.pending = job.taken = false;
  }
  xSemaphoreGive(jobDone);
}

// ---------- the task ----------

static void task(void*) {
  uint32_t idleSince = millis();
  for (;;) {
    doJob();
    uint32_t now = millis();
    spare_ = uxTaskGetStackHighWaterMark(nullptr);
    const char* block = blocker(now);
    if (block) {
      if (state_ != OFF) { hangUp(now, 0); state_ = OFF; }
      why_ = block;
      if (!strcmp(block, "memory")) {
        // the task ends, so its own memory comes back too; loop() starts it again when there is room
        Guard lock;
        if (!job.pending) { restUntil = (now + REST_MS) | 1; running = false; break; }
      }
      // with no phone and none being let in, the task ends and gives its memory back
      bool wanted;
      { Guard lock; wanted = phoneCount || job.pending; }
      if (wanted) idleSince = now;
      else if (now - idleSince > 30000) {
        Guard lock;
        if (!job.pending) { running = false; break; }
      }
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }
    idleSince = now;
    if (state_ == OFF) state_ = WAITING;
    if (state_ == WAITING) {
      if ((int32_t)(now - tryAt) < 0) { vTaskDelay(pdMS_TO_TICKS(250)); continue; }
      state_ = CONNECTING;
      dials_ = dials_ + 1;
      if (!dial()) {
        why_ = "noAnswer";
        hangUp(millis(), retryMs);
        retryMs = min(retryMs * 2, LAST_RETRY_MS);
        continue;
      }
      heardAt = pingAt = millis();
    }
    bool ok = takeFrames();
    now = millis();
    if (ok && state_ == ON) {
      if (now - upAt_ > 60000) retryMs = FIRST_RETRY_MS;           // the line held: next time, try again soon
      if (seenRev != tableRev) ok = tellPhones();
      if (ok && listening) ok = tellNews(now);
      if (ok && now - pingAt >= PING_MS) { pingAt = now; Out o(WS_PING, 0); o.flush(); ok = o.ok; }
    }
    if (ok && now - heardAt > DEAD_MS) { ok = false; why_ = "silent"; }
    if (ok && state_ != ON && now - heardAt > 15000) { ok = false; why_ = "noAnswer"; }
    if (!ok) {
      if (!why_[0]) why_ = "dropped";
      hangUp(now, retryMs);
      retryMs = min(retryMs * 2, LAST_RETRY_MS);
      continue;
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  vTaskDelete(nullptr);                        // the line was hung up before `running` was cleared
}

static void ensureTask() {
  {
    Guard lock;
    if (running) return;
    running = true;
  }
  // on the radio's core, away from the one that draws the strip
  if (xTaskCreatePinnedToCore(task, "far", TASK_STACK, nullptr, 1, nullptr, 0) != pdPASS) {
    Guard lock;
    running = false;
  }
}

void begin() {
  guard = xSemaphoreCreateMutexStatic(&guardStorage);
  jobDone = xSemaphoreCreateBinaryStatic(&jobStorage);
  uECC_set_rng(rng);
  state::lock();
  strlcpy(myId, state::me.id, sizeof(myId));
  state::unlock();
  prefs.begin("far", false);
  haveKeys = prefs.isKey("sp") && prefs.isKey("ap") && prefs.isKey("sk") && prefs.isKey("ak")
             && prefs.getBytes("sp", signPub, sizeof(signPub)) == sizeof(signPub)
             && prefs.getBytes("ap", agreePub, sizeof(agreePub)) == sizeof(agreePub);
  size_t bytes = prefs.isKey("phones") ? prefs.getBytesLength("phones") : 0;
  if (haveKeys && bytes && bytes % sizeof(Phone) == 0 && bytes <= sizeof(phones)) {
    phoneCount = prefs.getBytes("phones", phones, sizeof(phones)) / sizeof(Phone);
    for (int i = 0; i < phoneCount; i++) {
      phones[i].label[sizeof(phones[i].label) - 1] = 0;
      phoneId(crypto, phones[i].sign, names[i]);
    }
  }
}

void loop() {
  static uint32_t looked = 0;
  uint32_t now = millis();
  if (now - looked < 500) return;
  looked = now;
  if (restUntil && (int32_t)(now - restUntil) >= 0) restUntil = 0;
  bool wanted;
  {
    Guard lock;
    wanted = !running && (job.pending || (phoneCount && !restUntil && ESP.getFreeHeap() >= START_HEAP));
  }
  if (wanted) ensureTask();
}

// ---------- for the app ----------

void statusJson(JsonObject o) {
  static const char* const LINES[] = {"off", "waiting", "connecting", "proving", "on"};
  uint32_t now = millis();
  Guard lock;
  Line l = state_;
  o["line"] = LINES[l];
  if (l != ON && phoneCount && !running && ESP.getFreeHeap() < START_HEAP) o["why"] = "memory";
  else if (l != ON && why_[0]) o["why"] = why_;
  if (l == ON) o["up"] = (now - upAt_) / 1000;
  o["listening"] = (int)listening;
  o["dials"] = dials_;
  if (spare_) o["spare"] = spare_;
  if (haveKeys) {
    char pub64[92];
    base64Encode(signPub, sizeof(signPub), pub64);
    o["sign"] = pub64;
    base64Encode(agreePub, sizeof(agreePub), pub64);
    o["agree"] = pub64;
  }
  if (haveAside) o["aside"] = true;            // a phone waits for its ticket to be used
  JsonArray list = o["phones"].to<JsonArray>();
  for (int i = 0; i < phoneCount; i++) {
    JsonObject p = list.add<JsonObject>();
    p["id"] = names[i];
    p["label"] = phones[i].label;
    if (phones[i].when) p["when"] = phones[i].when;
  }
}

// At most 24 bytes of the label, cut between characters.
static void copyLabel(char* to, size_t size, const char* from) {
  size_t n = strnlen(from, 24);
  while (n && ((uint8_t)from[n] & 0xC0) == 0x80) n--;
  if (n >= size) n = size - 1;
  memcpy(to, from, n);
  to[n] = 0;
  for (size_t i = 0; i < n; i++) if ((uint8_t)to[i] < 0x20) to[i] = ' ';
}

const char* add(JsonObjectConst in, uint32_t ticket, JsonObject out) {
  const char* sign64 = in["sign"] | "";
  const char* agree64 = in["agree"] | "";
  Job j;
  if (base64Decode(sign64, strlen(sign64), j.sign, sizeof(j.sign)) != 64 || base64Decode(agree64, strlen(agree64), j.agree, sizeof(j.agree)) != 64) return "badKey";
  copyLabel(j.label, sizeof(j.label), in["label"] | "");
  j.ticket = ticket;
  // a key that is not a point on the curve would give the secret away
  if (!uECC_valid_public_key(j.sign, uECC_secp256r1()) || !uECC_valid_public_key(j.agree, uECC_secp256r1())) return "badKey";
  {
    Guard lock;
    if (job.pending) return "failed";
    job = j;
    job.pending = true;
  }
  xSemaphoreTake(jobDone, 0);                  // an answer nobody waited for
  ensureTask();
  if (xSemaphoreTake(jobDone, pdMS_TO_TICKS(12000)) != pdTRUE) return "failed";
  Guard lock;
  if (!job.ok) return job.why;
  char pub64[92];
  out["id"] = myId;
  base64Encode(signPub, sizeof(signPub), pub64);
  out["sign"] = pub64;
  base64Encode(agreePub, sizeof(agreePub), pub64);
  out["agree"] = pub64;
  out["phone"] = job.phone;
  return "";
}

bool waiting() {
  Guard lock;
  return haveAside;
}

void whoJson(JsonObject o) {
  Guard lock;
  JsonArray in = o["in"].to<JsonArray>();
  for (int i = 0; i < phoneCount; i++) in.add((char*)names[i]);     // as a char*, ArduinoJson keeps a copy
  if (haveAside) o["aside"] = true;
}

void confirm(uint32_t ticket) {
  Guard lock;
  if (!ticket || !haveAside || aside.ticket != ticket) return;
  char name[17];
  phoneId(crypto, aside.sign, name);
  int i = findPhone(name);                    // the same phone let in again takes its old place
  if (i < 0 && phoneCount < MAX_PHONES) i = phoneCount++;
  if (i >= 0) {
    phones[i] = aside;
    strlcpy(names[i], name, sizeof(names[i]));
    savePhones();
    tableRev++;
  }
  memset(&aside, 0, sizeof(aside));
  haveAside = false;
}

// With the list's guard held.
static void drop(int i) {
  for (int k = i; k + 1 < phoneCount; k++) {
    phones[k] = phones[k + 1];
    memcpy(names[k], names[k + 1], sizeof(names[k]));
  }
  phoneCount--;
  memset(&phones[phoneCount], 0, sizeof(Phone));
}

const char* forget(const char* phone) {
  Guard lock;
  int i = findPhone(phone);
  if (i < 0) return "unknown";
  drop(i);
  savePhones();
  tableRev++;
  return "";
}

void forgetBefore(uint32_t ticket) {
  Guard lock;
  int was = phoneCount;
  for (int i = phoneCount - 1; i >= 0; i--) if (phones[i].ticket < ticket) drop(i);
  if (phoneCount == was) return;
  savePhones();
  tableRev++;
}

}  // namespace far
