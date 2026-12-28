#if defined(AXLORA_VARIANT_RAK3112)

#include "rak3112_sensors.h"
#include <Arduino.h>
#include <Adafruit_BME680.h>
#include <Wire.h>
#include <math.h>
#include "pins.h"

namespace axlora::variant::wisblock {
namespace {

constexpr uint8_t RTC_ADDRESS = 0x52;
constexpr uint8_t RTC_STATUS = 0x0e;
constexpr uint8_t RTC_CONTROL1 = 0x0f;
constexpr uint8_t RTC_CONTROL2 = 0x10;
constexpr uint8_t RTC_PORF = 0x01;
constexpr uint8_t RTC_EEBUSY = 0x80;
constexpr uint8_t RTC_EERD = 0x08;
constexpr uint8_t RTC_12H = 0x02;
constexpr uint8_t RTC_EEADDR = 0x25;
constexpr uint8_t RTC_EEDATA = 0x26;
constexpr uint8_t RTC_EECMD = 0x27;
constexpr uint8_t RTC_BACKUP = 0x37;
constexpr uint8_t RTC_BSM_MASK = 0x0c;
constexpr uint8_t RTC_BACKUP_CONFIG_MASK = 0x3f;
constexpr uint8_t RTC_BACKUP_CONFIG = 0x34; // Trickle charge, fast-edge detection, direct switch, 3 kohm.
Adafruit_BME680 bme(&Wire);
bool busReady = false;
bool sensorReady = false;
bool readingPending = false;
bool backupReady = false;

uint8_t bcd(uint8_t n) { return static_cast<uint8_t>((n / 10) * 16 + n % 10); }
bool decimal(uint8_t raw, uint8_t& value) {
  if ((raw & 0x0f) > 9 || (raw >> 4) > 9) return false;
  value = static_cast<uint8_t>((raw >> 4) * 10 + (raw & 0x0f));
  return true;
}

bool beginBus() {
  if (busReady) return true;
  pinMode(PIN_WISBLOCK_POWER, OUTPUT);
  digitalWrite(PIN_WISBLOCK_POWER, HIGH);
  delay(20);
  busReady = Wire.begin(PIN_WISBLOCK_SDA, PIN_WISBLOCK_SCL);
  return busReady;
}

bool readRegisters(uint8_t reg, uint8_t* out, size_t count) {
  Wire.beginTransmission(RTC_ADDRESS);
  if (Wire.write(reg) != 1) {
    Wire.endTransmission();
    return false;
  }
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(RTC_ADDRESS, count) != count) return false;
  for (size_t i = 0; i < count; ++i) {
    if (!Wire.available()) return false;
    out[i] = static_cast<uint8_t>(Wire.read());
  }
  return true;
}

bool writeRegisters(uint8_t reg, const uint8_t* data, size_t count) {
  Wire.beginTransmission(RTC_ADDRESS);
  if (Wire.write(reg) != 1 || Wire.write(data, count) != count) {
    Wire.endTransmission();
    return false;
  }
  return Wire.endTransmission() == 0;
}

bool writeRegister(uint8_t reg, uint8_t value) {
  return writeRegisters(reg, &value, 1);
}

bool waitEeprom() {
  const uint32_t start = millis();
  do {
    uint8_t status = 0;
    if (!readRegisters(RTC_STATUS, &status, 1)) return false;
    if (!(status & RTC_EEBUSY)) return true;
    delay(1);
  } while (static_cast<uint32_t>(millis() - start) < 150);
  return false;
}

bool readBackupEeprom(uint8_t& value) {
  if (!writeRegister(RTC_EEADDR, RTC_BACKUP) || !writeRegister(RTC_EECMD, 0) ||
      !writeRegister(RTC_EECMD, 0x22)) return false;
  delay(2);
  return waitEeprom() && readRegisters(RTC_EEDATA, &value, 1);
}

uint8_t weekday(const DateTime& t) {
  static constexpr uint8_t offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  const int year = t.year - (t.month < 3 ? 1 : 0);
  return static_cast<uint8_t>((year + year / 4 - year / 100 + year / 400 +
                               offsets[t.month - 1] + t.day) % 7);
}

}

Result configureClockBackup() {
  if (backupReady) return Result::Ok;
  if (!beginBus() || !waitEeprom()) return Result::IoError;
  uint8_t control = 0, active = 0;
  if (!readRegisters(RTC_CONTROL1, &control, 1) ||
      !readRegisters(RTC_BACKUP, &active, 1) ||
      !writeRegister(RTC_CONTROL1, control | RTC_EERD)) return Result::IoError;

  bool ok = waitEeprom();
  if (ok) ok = writeRegister(RTC_BACKUP, active & ~RTC_BSM_MASK);
  if (ok) delay(2);
  uint8_t stored = 0;
  if (ok) ok = readBackupEeprom(stored);
  const uint8_t desired = (stored & ~RTC_BACKUP_CONFIG_MASK) | RTC_BACKUP_CONFIG;
  if (ok && stored != desired) {
    ok = writeRegister(RTC_EEADDR, RTC_BACKUP) &&
         writeRegister(RTC_EEDATA, desired) &&
         writeRegister(RTC_EECMD, 0) && writeRegister(RTC_EECMD, 0x21);
    if (ok) {
      delay(20);
      ok = waitEeprom() && readBackupEeprom(stored) && stored == desired;
    }
  }
  if (ok) {
    ok = writeRegister(RTC_BACKUP, desired);
    uint8_t verified = 0;
    if (ok) ok = readRegisters(RTC_BACKUP, &verified, 1) && verified == desired;
  } else {
    // Restore the active settings if EEPROM access failed.
    writeRegister(RTC_BACKUP, active);
  }
  if (!writeRegister(RTC_CONTROL1, control)) ok = false;
  backupReady = ok;
  return ok ? Result::Ok : Result::IoError;
}

Result startEnvironment() {
  if (readingPending) return Result::Busy;
  if (!beginBus()) return Result::IoError;
  if (!sensorReady) {
    sensorReady = bme.begin(0x76);
    if (!sensorReady) return Result::IoError;
  }
  bme.temperature = NAN;
  bme.humidity = NAN;
  bme.pressure = 0;
  bme.gas_resistance = 0;
  if (bme.beginReading() == 0) return Result::IoError;
  readingPending = true;
  return Result::Pending;
}

Result pollEnvironment(Environment& value) {
  if (!readingPending) return Result::Invalid;
  const int remaining = bme.remainingReadingMillis();
  if (remaining > 0) return Result::Pending;
  readingPending = false;
  if (remaining != Adafruit_BME680::reading_complete || !bme.endReading() ||
      !isfinite(bme.temperature) || !isfinite(bme.humidity) || bme.pressure == 0) {
    return Result::IoError;
  }
  value = {bme.temperature, bme.humidity, bme.pressure / 100.0f, bme.gas_resistance};
  return Result::Ok;
}

Result readClock(DateTime& value) {
  if (configureClockBackup() != Result::Ok) return Result::IoError;
  uint8_t status = 0, control = 0, data[7]{};
  if (!readRegisters(RTC_STATUS, &status, 1) || !readRegisters(RTC_CONTROL2, &control, 1) ||
      !readRegisters(0, data, sizeof(data))) return Result::IoError;
  if (status & RTC_PORF) return Result::Unset;
  uint8_t year = 0, hour = 0;
  DateTime parsed{};
  const bool mode12 = (control & RTC_12H) != 0;
  if (!decimal(data[0] & 0x7f, parsed.second) ||
      !decimal(data[1] & 0x7f, parsed.minute) ||
      !decimal(data[2] & (mode12 ? 0x1f : 0x3f), hour) ||
      !decimal(data[4] & 0x3f, parsed.day) || !decimal(data[5] & 0x1f, parsed.month) ||
      !decimal(data[6], year)) return Result::Invalid;
  if (mode12) {
    if (hour < 1 || hour > 12) return Result::Invalid;
    hour = static_cast<uint8_t>((hour % 12) + ((data[2] & 0x20) ? 12 : 0));
  }
  parsed.hour = hour;
  parsed.year = static_cast<uint16_t>(2000 + year);
  if (!validDateTime(parsed)) return Result::Invalid;
  value = parsed;
  return Result::Ok;
}

Result setClock(const DateTime& value) {
  if (!validDateTime(value)) return Result::Invalid;
  if (configureClockBackup() != Result::Ok) return Result::IoError;
  uint8_t status = 0, control = 0;
  if (!readRegisters(RTC_STATUS, &status, 1) ||
      !readRegisters(RTC_CONTROL2, &control, 1)) return Result::IoError;
  uint8_t hour = bcd(value.hour);
  if (control & RTC_12H) {
    hour = bcd(static_cast<uint8_t>(value.hour % 12 ? value.hour % 12 : 12));
    if (value.hour >= 12) hour |= 0x20;
  }
  const uint8_t data[] = {bcd(value.second), bcd(value.minute), hour, bcd(weekday(value)),
                          bcd(value.day), bcd(value.month), bcd(value.year - 2000)};
  if (!writeRegisters(0, data, sizeof(data))) return Result::IoError;
  status &= static_cast<uint8_t>(~RTC_PORF);
  if (!writeRegisters(RTC_STATUS, &status, 1)) return Result::IoError;
  return Result::Ok;
}

}
#endif
