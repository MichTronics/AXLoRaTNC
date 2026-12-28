#pragma once
constexpr int ESP_BT_CONTROLLER_STATUS_IDLE = 0;
inline int testBluetoothControllerStatus = ESP_BT_CONTROLLER_STATUS_IDLE;
inline int esp_bt_controller_get_status() { return testBluetoothControllerStatus; }
