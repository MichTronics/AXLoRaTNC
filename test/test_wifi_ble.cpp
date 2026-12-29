#include "native/Arduino.h"
#include "native/Preferences.h"
#include <cassert>
#include "esp_bt.h"
#include "tnc/wifi_kiss.h"

namespace axlora::util {
bool logEnabled() { return true; }
}

int main() {
  Preferences::values.clear();
  axlora::tnc::WifiKiss wifi;
  wifi.begin();
  assert(wifi.command("ssid Test"));
  testBluetoothControllerStatus = 1;
  Serial.output.clear();
  assert(!wifi.command("sta"));
  assert(WiFi.modeCalls == 0);
  assert(Preferences::values.count("axlora_wifi:mode") == 0);
  const std::string error(Serial.output.begin(), Serial.output.end());
  assert(error.find("disable BLE and restart") != std::string::npos);

  testBluetoothControllerStatus = ESP_BT_CONTROLLER_STATUS_IDLE;
  assert(wifi.command("sta"));
  assert(WiFi.currentMode == WIFI_STA);
  assert(Preferences::values.at("axlora_wifi:mode").number == 1);
  assert(wifi.command("off"));

  Preferences::values["axlora_wifi:mode"].number = 1;
  WiFi.modeCalls = 0;
  testBluetoothControllerStatus = 1;
  axlora::tnc::WifiKiss restarted;
  restarted.begin();
  assert(WiFi.modeCalls == 0);
  assert(Preferences::values.at("axlora_wifi:mode").number == 1);
}
