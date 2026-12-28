// The time of day, for the effects that show it (Living Day). A stick on a network with the
// internet asks a time server; a stick with none takes the time a phone or Home Assistant sends
// with the "clock" command (docs/interface.md). The time zone comes with that command too and is
// kept in flash. Without both the time and the zone, the time of day is not known.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace wallclock {

void begin();                   // load the time zone from flash
void loop();                    // asks the time servers once the stick is online
// From the "clock" command. Any of the three may be missing. False if the rule is not usable.
bool set(const char* zone, const char* rule, double nowMs);
uint32_t unixNow();             // seconds since 1970, UTC; 0 = not known
float dayMinutes();             // local minutes after midnight, seconds as a fraction; -1 = not known
int dayNumber();                // the local date, days since 1 January 1970; -1 = not known
// The owner's wake time and bedtime for Living Day, minutes after midnight (-1 = its defaults), from
// the "clock" command's "wake" and "bed"; kept in flash.
void setSleep(int wake, int bed);   // -2 leaves one as it is
int wake();
int bed();
void json(JsonObject o);        // {"known","now","source","zone","rule","minutes","wake","bed"}

}  // namespace wallclock
