#include <vector>
#include "tnc/ble_kiss.h"

namespace axlora::tnc {
bool testBleActive = false;
bool testBleActivateAfterCheck = false;
std::vector<uint8_t> testBleOutput;

void BleKiss::begin() {}
void BleKiss::loop(bool, uint8_t) {}
bool BleKiss::command(const char*) { return false; }
bool BleKiss::active() const {
  const bool active = testBleActive;
  if (testBleActivateAfterCheck) {
    testBleActive = true;
    testBleActivateAfterCheck = false;
  }
  return active;
}
bool BleKiss::readFrame(ax25::KissFrame&) { return false; }
void BleKiss::sendFrame(const uint8_t* data, size_t len) {
  testBleOutput.insert(testBleOutput.end(), data, data + len);
}
void BleKiss::closeClient() { testBleActive = false; }
}
