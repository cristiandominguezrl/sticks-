#pragma once
#include <driver/spi_master.h>
#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include "pearlwire.h"

// Every frame of the strip goes out here. Both strip senders call this on core 1 with the
// stripio mutex held, never inside the short progress snapshot critical section.
// A single DMA transaction replaces thousands of time-critical software refills.
namespace pearlwire {
class Output {
  static constexpr spi_host_device_t host = SPI2_HOST;
  spi_device_handle_t device = nullptr;
  uint8_t* data = nullptr;
  size_t capacity = 0;
  bool bus = false, tried = false;
  bool start(size_t n) {
    tried = true;
    const int actual = spi_get_actual_clock(80000000, HZ, 128);
    if (actual < 2350000 || actual > 2500000) return false;
    capacity = length(n);
    data = static_cast<uint8_t*>(heap_caps_malloc(capacity,MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!data) return false;
    spi_bus_config_t pins = {};
    pins.mosi_io_num = STICK_DATA_PIN;
    pins.miso_io_num = pins.sclk_io_num = -1;
    pins.quadwp_io_num = pins.quadhd_io_num = -1;
    pins.data4_io_num = pins.data5_io_num = pins.data6_io_num = pins.data7_io_num = -1;
    pins.max_transfer_sz = int(capacity);
    pins.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_MOSI;
    if (spi_bus_initialize(host,&pins,SPI_DMA_CH_AUTO) != ESP_OK) return false;
    bus = true;
    spi_device_interface_config_t config = {};
    config.clock_speed_hz = HZ;
    config.mode = 0;
    config.spics_io_num = -1;
    config.queue_size = 1;
    config.flags = SPI_DEVICE_HALFDUPLEX;
    return spi_bus_add_device(host,&config,&device) == ESP_OK;
  }
 public:
  // On a setup or send fault, leave the last complete picture latched. Do
  // not switch drivers mid-transfer or interrupt the firmware installation.
  bool send(const uint8_t* grb,size_t n) {
    if (!n || !grb) return false;
    if (!tried && !start(n)) return false;
    if (!device || !encode(grb,n,data,capacity)) return false;
    spi_transaction_t tx = {};
    tx.tx_buffer = data;
    tx.length = 8*length(n);
    return spi_device_transmit(device,&tx) == ESP_OK;
  }
  bool release() {
    if (!tried) return true;
    if (device && spi_bus_remove_device(device) != ESP_OK) return false;
    device = nullptr;
    if (bus) {
      if (spi_bus_free(host) != ESP_OK) return false;
      bus = false;
      const gpio_num_t pin = static_cast<gpio_num_t>(STICK_DATA_PIN);
      gpio_reset_pin(pin);
      gpio_set_level(pin,0);
      gpio_set_direction(pin,GPIO_MODE_OUTPUT);
    }
    heap_caps_free(data);
    data = nullptr; capacity = 0; tried = false;
    return true;
  }
};
} // namespace pearlwire
