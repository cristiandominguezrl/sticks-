#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Flash erases can interrupt the ESP32 RMT driver's refill of a long strip.
// Keep each complete LED transmission and each OTA write mutually exclusive.
// Never hold this mutex across network reads, state locks or waits for the sender.
namespace stripio {
inline SemaphoreHandle_t gate() {
  static StaticSemaphore_t storage;
  static SemaphoreHandle_t handle = xSemaphoreCreateMutexStatic(&storage);
  return handle;
}
struct Guard {
  Guard() { xSemaphoreTake(gate(), portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(gate()); }
  Guard(const Guard&) = delete;
  Guard& operator=(const Guard&) = delete;
};
} // namespace stripio
