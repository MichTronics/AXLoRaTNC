#pragma once

#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)

#include <stddef.h>
#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <NimBLEDevice.h>
#include "ax25/ax25_kiss.h"

extern "C" {
#include <nimble/nimble/host/include/host/ble_gatt.h>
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

  enum class ControlIndication : uint8_t { None, Error, Status };

  static int gapCallback(ble_gap_event* event, void* arg);
  static int accessCallback(uint16_t conn, uint16_t handle,
                            ble_gatt_access_ctxt* context, void* arg);
  int onGapEvent(ble_gap_event* event);
  int onAccess(uint16_t conn, uint16_t handle, ble_gatt_access_ctxt* context);

  bool start();
  void configureSecurity();
  bool applyPendingPasskey();
  void maybeStartAdvertising();
  void resetLinkLocked();
  bool enqueue(uint8_t* queue, size_t& head, size_t& used,
               const uint8_t* data, size_t len);
  bool dequeue(uint8_t* queue, size_t& head, size_t& used,
               uint8_t* data, size_t len);
  bool handleControlWrite(const uint8_t* value, size_t len, int& status);
  bool saveEnabled(bool enabled);
  bool savePasskey(const char* passkey);
  bool clearBonds();
  bool wifiIsOff() const;

  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  uint8_t rxQueue_[QUEUE_SIZE]{};
  uint8_t txQueue_[QUEUE_SIZE]{};
  size_t rxHead_ = 0;
  size_t rxUsed_ = 0;
  size_t txHead_ = 0;
  size_t txUsed_ = 0;
  ax25::KissDecoder decoder_;
  char passkey_[7]{};
  bool resetBonds_ = true;
  char deviceName_[sizeof("AXLoRaTNC-0000")]{};
  uint8_t advData_[3 + 2 + sizeof(deviceName_) - 1]{};
  ble_gatt_chr_def characteristics_[4]{};
  ble_gatt_svc_def services_[2]{};
  uint16_t inputHandle_ = 0;
  uint16_t outputHandle_ = 0;
  uint16_t controlHandle_ = 0;
  uint16_t connId_ = BLE_HS_CONN_HANDLE_NONE;
  uint16_t mtu_ = 23;
  uint16_t txCredit_ = 0;
  uint32_t connectedAtMs_ = 0;
  uint32_t authenticatedAtMs_ = 0;
  uint32_t linkGeneration_ = 0;
  uint8_t statusState_ = 0;
  uint8_t statusReason_ = 0;
  uint8_t pendingError_ = 0;
  ControlIndication controlIndication_ = ControlIndication::None;
  uint8_t busyReason_ = 1;
  bool requestedEnabled_ = false;
  bool started_ = false;
  bool serviceReady_ = false;
  bool advertising_ = false;
  bool connected_ = false;
  bool authenticated_ = false;
  bool ownerActive_ = false;
  bool allowClient_ = false;
  bool outputSubscribed_ = false;
  bool controlSubscribed_ = false;
  bool indicationPending_ = false;
  bool statusPending_ = false;
  bool disconnectAfterIndication_ = false;
  bool closePending_ = false;
  bool restartAdvertising_ = false;
  bool resetDecoderPending_ = false;
};

}

#endif
