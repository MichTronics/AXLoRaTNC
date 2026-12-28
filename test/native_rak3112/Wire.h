#pragma once
#include <stdint.h>
#include <stddef.h>
#include <vector>

struct TestWire {
  uint8_t registers[256]{};
  uint8_t eeprom[256]{};
  std::vector<uint8_t> tx;
  uint8_t address = 0;
  size_t remaining = 0;
  int eepromWrites = 0;
  bool present = true;
  bool stuckBusy = false;
  bool failEepromWrite = false;
  bool invalidSequence = false;

  bool begin(int, int) { return true; }
  void beginTransmission(uint8_t) { tx.clear(); }
  size_t write(uint8_t byte) { tx.push_back(byte); return 1; }
  size_t write(const uint8_t* data, size_t count) {
    tx.insert(tx.end(), data, data + count);
    return count;
  }
  int endTransmission(bool = true) {
    if (!present || tx.empty()) return 1;
    address = tx[0];
    for (size_t i = 1; i < tx.size(); ++i) {
      const uint8_t reg = static_cast<uint8_t>(address + i - 1);
      const uint8_t value = tx[i];
      if (reg == 0x27 && (value == 0x21 || value == 0x22)) {
        if (!(registers[0x0f] & 0x08) || (registers[0x37] & 0x0c)) invalidSequence = true;
        if (value == 0x22) registers[0x26] = eeprom[registers[0x25]];
        if (value == 0x21) {
          if (failEepromWrite) return 1;
          eeprom[registers[0x25]] = registers[0x26];
          ++eepromWrites;
        }
      }
      registers[reg] = value;
    }
    return 0;
  }
  size_t requestFrom(uint8_t, size_t count) {
    remaining = present ? count : 0;
    return remaining;
  }
  int available() { return static_cast<int>(remaining); }
  int read() {
    --remaining;
    const uint8_t value = registers[address++];
    return stuckBusy && address == 0x0f ? value | 0x80 : value;
  }
};

inline TestWire Wire;
