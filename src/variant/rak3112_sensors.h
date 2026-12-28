#pragma once

#include <stdint.h>

namespace axlora::variant::wisblock {

struct Environment {
  float temperatureC;
  float humidityPercent;
  float pressureHpa;
  uint32_t gasOhms;
};

struct DateTime {
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
};

enum class Result { Ok, Pending, Busy, Invalid, Unset, IoError };

bool parseDateTime(const char* text, DateTime& value);
bool validDateTime(const DateTime& value);
Result configureClockBackup();
Result startEnvironment();
Result pollEnvironment(Environment& value);
Result readClock(DateTime& value);
Result setClock(const DateTime& value);

}
