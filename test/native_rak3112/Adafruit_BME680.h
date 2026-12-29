#pragma once
#include <stdint.h>
#include "Wire.h"

struct Adafruit_BME680 {
  explicit Adafruit_BME680(TestWire*) {}
  float temperature = 0;
  float humidity = 0;
  float pressure = 0;
  uint32_t gas_resistance = 0;
  static constexpr int reading_complete = 0;
  bool begin(uint8_t) { return true; }
  uint32_t beginReading() { return 1; }
  int remainingReadingMillis() { return 0; }
  bool endReading() {
    temperature = 23;
    humidity = 50;
    pressure = 100000;
    gas_resistance = 1000;
    return true;
  }
};
