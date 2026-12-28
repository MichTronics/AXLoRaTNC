#include <assert.h>
#include <string.h>
#include "Arduino.h"
#include "Wire.h"
#include "variant/rak3112_sensors.h"

int main(int argc, char** argv) {
  using namespace axlora::variant::wisblock;
  assert(argc == 2);
  Wire.registers[0x0f] = 0x20;
  Wire.registers[0x37] = 0xd0;
  Wire.eeprom[0x37] = 0xd0;
  Wire.eeprom[0x36] = 0x5a;

  if (strcmp(argv[1], "already") == 0) {
    Wire.registers[0x37] = Wire.eeprom[0x37] = 0xf4;
  } else if (strcmp(argv[1], "write-failure") == 0) {
    Wire.failEepromWrite = true;
  } else if (strcmp(argv[1], "absent") == 0) {
    Wire.present = false;
  } else if (strcmp(argv[1], "busy") == 0) {
    Wire.stuckBusy = true;
  } else {
    assert(strcmp(argv[1], "success") == 0);
  }

  const bool shouldSucceed = strcmp(argv[1], "success") == 0 ||
                             strcmp(argv[1], "already") == 0;
  assert((configureClockBackup() == Result::Ok) == shouldSucceed);
  assert(!Wire.invalidSequence);
  assert(Wire.registers[0x0f] == 0x20);
  assert(Wire.eeprom[0x36] == 0x5a);
  if (shouldSucceed) {
    assert(Wire.eeprom[0x37] == 0xf4);
    assert(Wire.registers[0x37] == 0xf4);
    assert(Wire.eepromWrites == (strcmp(argv[1], "success") == 0 ? 1 : 0));
    assert(configureClockBackup() == Result::Ok);
    assert(Wire.eepromWrites == (strcmp(argv[1], "success") == 0 ? 1 : 0));
  } else {
    assert(Wire.eeprom[0x37] == 0xd0);
    assert(Wire.registers[0x37] == 0xd0);
  }
  return 0;
}
