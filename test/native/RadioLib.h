#pragma once
#include <Arduino.h>

// Small RadioLib test double for the DIO, RF mode and recovery paths.
constexpr int RADIOLIB_ERR_NONE = 0, RADIOLIB_RADIO_MODE_TX = 1;
constexpr int RADIOLIB_SX126X_IRQ_TX_DONE = 1, RADIOLIB_SX126X_IRQ_RX_DONE = 2;
constexpr int RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED = 4, RADIOLIB_SX126X_IRQ_HEADER_VALID = 16;
constexpr int RADIOLIB_SX127X_CLEAR_IRQ_FLAG_TX_DONE = 8;
constexpr int RADIOLIB_IRQ_PREAMBLE_DETECTED = 2;
constexpr int RADIOLIB_SX126X_RX_TIMEOUT_INF = 0xffffff;
constexpr int RADIOLIB_IRQ_RX_DEFAULT_FLAGS = 0x72, RADIOLIB_IRQ_RX_DEFAULT_MASK = 2;
struct Module { Module(int, int, int, uint32_t) {} };
struct RadioModeConfig_t {
  struct { const uint8_t* data; size_t len; uint8_t addr; } transmit;
};
inline bool testDio = false;
inline int digitalRead(int) { return testDio; }
struct TestChip {
  int irq = 0, stage = 0, launch = 0, restart = 0, status = 0;
  unsigned starts = 0, finishes = 0;
  explicit TestChip(Module*) {}
  int startReceive() { ++starts; irq = 0; testDio = false; return restart; }
  int stageMode(int, RadioModeConfig_t*) { return stage; }
  int launchMode() { return launch; }
  int getIrqFlags() { return irq; }
  int finishTransmit() { ++finishes; return 0; }
  uint32_t getTimeOnAir(size_t len) { return 40000 + len * 3000; }
  void sleep() {}
};
struct SX1262 : TestChip {
  using TestChip::TestChip;
  int startReceive(int, uint32_t, uint32_t, int) { return TestChip::startReceive(); }
  void clearIrqFlags(int mask) { irq &= ~mask; }
};
struct SX1276 : TestChip {
  using TestChip::TestChip;
  int getModemStatus() { return status; }
};
