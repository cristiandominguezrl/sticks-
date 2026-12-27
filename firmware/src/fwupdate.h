// Firmware updates from sticks.party (AIL-345).
//
// A stick checks http://sticks.party/firmware/<channel>.json five seconds after each router
// connection. Failed checks back off. Successful checks repeat twice a day. Only when the app
// asks for installation does the stick download the build. It checks the build's
// signature against the key built into this firmware, and only then switches to it. A build that
// was not signed by the Sticks! release key is thrown away and the stick keeps running.
//
// A new build starts on trial: if it does not stay up for a minute three starts in a row, the
// stick goes back to the build it had, by itself, and says so (rolledBack).
//
// Builds made on a computer (not the release build) still take unsigned files from the app, so
// development goes on as before. A release build takes an unsigned file only in the first two
// minutes after it was plugged in: someone who can unplug the stick can always put their own
// firmware on it, nobody else on the Wi-Fi can.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <mbedtls/sha256.h>

namespace fwupdate {

void begin();                     // first thing in setup(): settles a build that is on trial
void loop();

void statusJson(JsonObject o);    // GET /api/update
bool busy();                      // downloading or installing a build
// POST /api/update: {"action":"check"} | {"action":"install"} | {"channel":"stable"|"beta"}.
// Returns "" when taken, or why not: "busy", "noUpdate", "badRequest".
const char* command(JsonObjectConst in);

// Compares two "a.b.c" versions: <0, 0 or >0.
int compare(const char* a, const char* b);

// The upload path (POST /api/ota) checks the same signature as a download.
class Signature {
 public:
  void start();
  void add(const uint8_t* data, size_t n);
  // `sig` is the base64 (or base64url) ECDSA P-256 signature of the file's SHA-256.
  // `sha256Hex`, when given, must also match.
  bool check(const char* sig, const char* sha256Hex = nullptr);
  // after a failed check: "badHash" (not the file the feed names) or "badSignature"
  const char* why() const { return why_; }
 private:
  mbedtls_sha256_context ctx_;
  const char* why_ = "";
};

bool unsignedAllowed();           // see the top of this file
// Serialize image writes and strip transmissions on both update paths.
bool beginImage(size_t bytes);
bool writeImage(uint8_t* data, size_t bytes);
bool finishImage(const char* to);
void cancelImage();

}  // namespace fwupdate
