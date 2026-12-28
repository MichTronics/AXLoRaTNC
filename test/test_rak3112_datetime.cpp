#include "variant/rak3112_sensors.h"
#include <cassert>

using axlora::variant::wisblock::DateTime;
using axlora::variant::wisblock::parseDateTime;

int main() {
  DateTime time{};
  assert(parseDateTime("2024-02-29 23:59:59", time));
  assert(time.year == 2024 && time.month == 2 && time.day == 29 &&
         time.hour == 23 && time.minute == 59 && time.second == 59);
  assert(parseDateTime("2000-02-29 00:00:00", time));
  assert(!parseDateTime("2023-02-29 12:00:00", time));
  assert(!parseDateTime("2024-04-31 12:00:00", time));
  assert(!parseDateTime("2100-01-01 00:00:00", time));
  assert(!parseDateTime("2024-01-01 24:00:00", time));
  assert(!parseDateTime("2024-01-01 00:60:00", time));
  assert(!parseDateTime("2024-01-01T00:00:00", time));
  assert(!parseDateTime("2024-01-01 00:00:00 extra", time));
  assert(!parseDateTime(nullptr, time));
  return 0;
}
