#include "loopwatch.h"

#include <Preferences.h>
#include <esp_system.h>
#include <esp_debug_helpers.h>
#include <esp_private/panic_internal.h>
#include <esp_task_wdt.h>
#include <freertos/xtensa_context.h>
#include <rom/rtc.h>

namespace loopwatch {

static const char* const NAMES[STAGES] = {
  "setup", "button", "net", "update", "fleet", "far", "clock", "web", "game", "pair", "audio", "live", "song",
  "follow", "state", "lights", "idle", "restart"
};

// Kept through a restart, lost in a power cut. The mark says the stage was written by this code.
static const uint32_t MARK = 0x571C4A7u;
static RTC_NOINIT_ATTR uint32_t mark;
static RTC_NOINIT_ATTR uint8_t stage;
#ifdef STICK_HANG_TEST
static RTC_NOINIT_ATTR uint32_t tested;   // a test build hangs once, on purpose (see `alive`)
#endif

static char lastAt[10] = "";
static uint32_t count = 0;
static String crash;             // what the last crash was ("" when none is known)

static bool stoppedByItself() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return true;
    default: return false;
  }
}

// What a crash was, noted at the moment it happens (this core is built without crash dumps). The
// chip's own handler comes through here first; the note goes into the memory a restart does not
// clear, and the next good start saves it. With the build's .elf file the addresses give the line
// of code. `ms` is the time since that start: a few hundred means it crashed while starting.
struct Note {
  uint32_t mark, ms, cause, pc, bt[12];
  uint8_t depth, core, kind;
  char task[12];
};
static RTC_NOINIT_ATTR Note note;

extern "C" void __real_esp_panic_handler(panic_info_t* info);
extern "C" void __wrap_esp_panic_handler(panic_info_t* info) {
  static bool once = false;
  if (!once && info && info->frame) {
    once = true;                    // a crash inside this note goes straight on to the chip's handler
    const XtExcFrame* f = (const XtExcFrame*)info->frame;
    note.mark = 0;
    note.ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
    note.cause = f->exccause;
    note.pc = f->pc;
    note.core = info->core;
    note.kind = info->exception;
    TaskHandle_t t = xTaskGetCurrentTaskHandleForCPU(info->core);
    const char* name = t ? pcTaskGetTaskName(t) : "none";
    int i = 0;
    for (; i < (int)sizeof(note.task) - 1 && name[i]; i++) note.task[i] = name[i];
    note.task[i] = 0;
    note.depth = 0;
    note.mark = MARK;               // from here the note holds, even if the walk below fails
    esp_backtrace_frame_t at = {};
    at.pc = f->pc; at.sp = f->a1; at.next_pc = f->a0; at.exc_frame = f;
    while (note.depth < 12 && at.next_pc) {
      if (!esp_backtrace_get_next_frame(&at)) break;
      note.bt[note.depth] = esp_cpu_process_stack_pc(at.pc);
      note.depth = note.depth + 1;
    }
  }
  __real_esp_panic_handler(info);
}

static String readNote() {
  if (note.mark != MARK || note.depth > 12) return "";
  static const char* const KINDS[] = {"debug", "interrupt watchdog", "watchdog", "abort", "fault"};
  char part[96];
  note.task[sizeof(note.task) - 1] = 0;
  snprintf(part, sizeof(part), "%s in %s, core %u, %lu ms, cause %lu, %08lx", note.kind < 5 ? KINDS[note.kind] : "?", note.task,
           note.core, (unsigned long)note.ms, (unsigned long)note.cause, (unsigned long)note.pc);
  String out = part;
  for (int i = 0; i < note.depth; i++) { snprintf(part, sizeof(part), " %08lx", (unsigned long)note.bt[i]); out += part; }
  return out;
}

// First thing in setup(): from here a crash counts as one while starting, not where the loop was.
static uint8_t stageWas = 0;
void starting() {
  stageWas = mark == MARK && stage < STAGES ? stage : (uint8_t)STAGES;
  mark = MARK;
  stage = SETUP;
}

void begin() {
  Preferences prefs;
  prefs.begin("loopwatch", false);
  count = prefs.getUInt("count", 0);
  if (prefs.isKey("at")) prefs.getString("at", lastAt, sizeof(lastAt));
  if (stoppedByItself()) {
    strlcpy(lastAt, stageWas < STAGES ? NAMES[stageWas] : "unknown", sizeof(lastAt));
    count++;
    prefs.putString("at", lastAt);
    prefs.putUInt("count", count);
    // 1 power, 12 a restart asked for, 7 to 9 and 16 the chip's own watchdogs, for each half of the chip
    crash = String((int)rtc_get_reset_reason(0)) + "/" + String((int)rtc_get_reset_reason(1)) + " " + FW_VERSION + " " + readNote();
    prefs.putString("crash", crash);
  } else if (prefs.isKey("crash")) crash = prefs.getString("crash", "");
  prefs.end();
  note.mark = 0;
}

void arm() {
  // The core already watches for the radio's side being starved; this adds the main loop, and sets
  // one time for both.
  esp_task_wdt_init(HANG_S, true);
  esp_task_wdt_add(nullptr);
}

// Where the slow passes of the loop spend their time, while frames from a computer play.
static bool watching = false;
static uint32_t since = 0, passAt = 0, took[STAGES], held[STAGES];   // microseconds, and held in milliseconds
void at(Stage s) {
  if (watching) { const uint32_t us = micros(); if (stage < STAGES) took[stage] += us - since; since = us; }
  stage = s;
}
void watch(bool on) {
  if (on == watching) return;
  if (on) { memset(held, 0, sizeof(held)); memset(took, 0, sizeof(took)); since = passAt = micros(); }
  watching = on;
}
static void passDone() {
  const uint32_t us = micros();
  if (stage < STAGES) took[stage] += us - since;
  since = us;
  if (us - passAt >= SLOW_MS * 1000) for (int i = 0; i < STAGES; i++) held[i] += (took[i] + 500) / 1000;
  memset(took, 0, sizeof(took));
  passAt = us;
}
void heldJson(JsonObject o) { for (int i = 0; i < STAGES; i++) if (held[i]) o[NAMES[i]] = held[i]; }

void alive() {
  esp_task_wdt_reset();
  if (watching) passDone();
#ifdef STICK_HANG_TEST
  // Only in a build made to try the watchdog: 100 seconds after the first start the loop stops in
  // "audio", once. The stick must restart by itself about HANG_S later and say so in /api/system.
  if (tested != MARK && millis() > 100000) { tested = MARK; stage = AUDIO; for (;;) delay(1000); }
#endif
}

void json(JsonObject o) {
  if (!count) return;
  o["at"] = lastAt;
  o["count"] = count;
  if (crash.length()) o["crash"] = crash;
}

}  // namespace loopwatch
