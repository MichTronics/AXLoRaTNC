#pragma once

#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)

#include <stddef.h>
#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include "ax25/ax25_kiss.h"

extern "C" {
#include <esp_gap_ble_api.h>
#include <esp_gatts_api.h>
}

namespace axlora::tnc {

class BleKiss {
 public:
  void begin();
  void loop(bool allowClient, uint8_t busyReason);
  bool command(const char* args);
  bool active() const;
  bool readFrame(ax25::KissFrame& frame);
  void sendFrame(const uint8_t* data, size_t len);
  void closeClient();

 private:
  static constexpr size_t QUEUE_SIZE = 4096;
  static constexpr size_t CONTROL_SIZE = 8;
  static constexpr uint16_t MAX_CREDIT = 4096;
  static constexpr uint16_t MAX_ATT_VALUE = 514;

  enum class Adding : uint8_t { None, Input, Output, Control };
  enum class ControlIndication : uint8_t { None, Error, Status };

  static void gapCallback(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* param);
  static void gattsCallback(esp_gatts_cb_event_t event, esp_gatt_if_t gattsIf,
                            esp_ble_gatts_cb_param_t* param);
  void onGapEvent(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* param);
  void onGattsEvent(esp_gatts_cb_event_t event, esp_gatt_if_t gattsIf,
                    esp_ble_gatts_cb_param_t* param);

  bool start();
  bool configureSecurity();
  bool addCharacteristic(const uint8_t uuid[16], esp_gatt_perm_t permissions,
                         esp_gatt_char_prop_t properties, uint16_t maxLength);
  bool addCccd();
  void maybeStartAdvertising();
  void resetLinkLocked();
  bool enqueue(uint8_t* queue, size_t& head, size_t& used,
               const uint8_t* data, size_t len);
  bool dequeue(uint8_t* queue, size_t& head, size_t& used,
               uint8_t* data, size_t len);
  void sendWriteResponse(esp_gatt_if_t gattsIf, const esp_ble_gatts_cb_param_t* param,
                         esp_gatt_status_t status);
  void sendReadResponse(esp_gatt_if_t gattsIf, const esp_ble_gatts_cb_param_t* param);
  bool handleControlWrite(const uint8_t* value, size_t len, esp_gatt_status_t& status);
  bool saveEnabled(bool enabled);
  bool savePasskey(const char* passkey);
  bool clearBonds();
  bool wifiIsOff() const;

  static BleKiss* instance_;
  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  uint8_t rxQueue_[QUEUE_SIZE]{};
  uint8_t txQueue_[QUEUE_SIZE]{};
  size_t rxHead_ = 0;
  size_t rxUsed_ = 0;
  size_t txHead_ = 0;
  size_t txUsed_ = 0;
  ax25::KissDecoder decoder_;
  char passkey_[7] = "004750";
  char deviceName_[sizeof("AXLoRaTNC-0000")]{};
  uint8_t advData_[3 + 2 + sizeof(deviceName_) - 1]{};
  esp_gatt_if_t gattsIf_ = ESP_GATT_IF_NONE;
  uint16_t serviceHandle_ = 0;
  uint16_t inputHandle_ = 0;
  uint16_t outputHandle_ = 0;
  uint16_t controlHandle_ = 0;
  uint16_t outputCccdHandle_ = 0;
  uint16_t controlCccdHandle_ = 0;
  uint16_t connId_ = 0;
  uint16_t mtu_ = 23;
  uint16_t txCredit_ = 0;
  uint32_t connectedAtMs_ = 0;
  uint32_t authenticatedAtMs_ = 0;
  uint8_t peerAddress_[6]{};
  uint8_t statusState_ = 0;
  uint8_t statusReason_ = 0;
  uint8_t pendingError_ = 0;
  ControlIndication controlIndication_ = ControlIndication::None;
  uint8_t busyReason_ = 1;
  uint8_t descriptorStage_ = 0;
  Adding adding_ = Adding::None;
  bool requestedEnabled_ = false;
  bool started_ = false;
  bool serviceReady_ = false;
  bool advDataReady_ = false;
  bool scanDataReady_ = false;
  bool advertising_ = false;
  bool connected_ = false;
  bool authenticated_ = false;
  bool ownerActive_ = false;
  bool allowClient_ = false;
  bool outputSubscribed_ = false;
  bool controlSubscribed_ = false;
  bool indicationPending_ = false;
  bool congested_ = false;
  bool statusPending_ = false;
  bool disconnectAfterIndication_ = false;
  bool closePending_ = false;
  bool restartAdvertising_ = false;
  bool resetDecoderPending_ = false;
};

}

#endif
