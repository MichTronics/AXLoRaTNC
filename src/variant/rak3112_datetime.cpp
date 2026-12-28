#if defined(AXLORA_VARIANT_RAK3112)

#include "rak3112_sensors.h"
#include <stddef.h>
#include <string.h>

namespace axlora::variant::wisblock {

bool validDateTime(const DateTime& t) {
  if (t.year < 2000 || t.year > 2099 || t.month < 1 || t.month > 12 ||
      t.day < 1 || t.hour > 23 || t.minute > 59 || t.second > 59) return false;
  static constexpr uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (t.year % 4 == 0) && (t.year % 100 != 0 || t.year % 400 == 0);
  return t.day <= days[t.month - 1] + ((t.month == 2 && leap) ? 1 : 0);
}

bool parseDateTime(const char* text, DateTime& value) {
  if (text == nullptr || strlen(text) != 19 || text[4] != '-' || text[7] != '-' ||
      text[10] != ' ' || text[13] != ':' || text[16] != ':') return false;
  for (size_t i = 0; i < 19; ++i) {
    if (i == 4 || i == 7 || i == 10 || i == 13 || i == 16) continue;
    if (text[i] < '0' || text[i] > '9') return false;
  }
  const auto two = [text](size_t i) { return (text[i] - '0') * 10 + text[i + 1] - '0'; };
  DateTime parsed{static_cast<uint16_t>(two(0) * 100 + two(2)),
                  static_cast<uint8_t>(two(5)), static_cast<uint8_t>(two(8)),
                  static_cast<uint8_t>(two(11)), static_cast<uint8_t>(two(14)),
                  static_cast<uint8_t>(two(17))};
  if (!validDateTime(parsed)) return false;
  value = parsed;
  return true;
}

}
#endif
