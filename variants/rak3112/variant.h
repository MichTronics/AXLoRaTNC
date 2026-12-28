#pragma once

#include "pins.h"
#include "radio_config.h"

namespace axlora::variant {

static constexpr const char* NAME = "rak3112";
static constexpr bool HAS_OLED = false;
static constexpr bool HAS_GPS = false;
static constexpr bool HAS_BLE = false;
static constexpr uint32_t SERIAL_BAUD = 115200;
static constexpr const char* DEFAULT_CALLSIGN = "N0CALL";

}
