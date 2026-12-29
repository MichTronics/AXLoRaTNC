#include "ble_kiss.h"

#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <string.h>
#include "esp_bt.h"
#include "esp_err.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "util/log.h"

extern "C" {
#include <nimble/nimble/host/include/host/ble_hs_mbuf.h>
#include <nimble/nimble/host/include/host/ble_sm.h>
#include <nimble/nimble/host/include/host/ble_store.h>
#include <nimble/nimble/host/src/ble_gatt_priv.h>
#include <nimble/nimble/host/services/gap/include/services/gap/ble_svc_gap.h>
#include <nimble/nimble/host/services/gatt/include/services/gatt/ble_svc_gatt.h>
}

namespace axlora::tnc {
namespace {

constexpr uint32_t PAIRING_TIMEOUT_MS = 120000;
constexpr uint32_t HELLO_TIMEOUT_MS = 5000;
constexpr uint8_t PROTOCOL_VERSION = 1;
constexpr uint8_t ERROR_OVERFLOW = 3;

const ble_uuid128_t SERVICE_UUID = BLE_UUID128_INIT(
  0x91, 0x39, 0x3A, 0xB2, 0x9C, 0x74, 0x7D, 0x99,
  0x7D, 0x4F, 0x35, 0x70, 0x89, 0x3E, 0xF2, 0x32);
const ble_uuid128_t INPUT_UUID = BLE_UUID128_INIT(
  0xCF, 0x5C, 0xEC, 0xA9, 0xD1, 0x71, 0x88, 0x90,
  0x0E, 0x48, 0x3E, 0x0A, 0x37, 0x6C, 0x90, 0x37);
const ble_uuid128_t OUTPUT_UUID = BLE_UUID128_INIT(
  0x0C, 0x1D, 0x6D, 0xA2, 0xB8, 0x05, 0x8E, 0x9F,
  0x03, 0x47, 0x5B, 0x9C, 0x5B, 0x8E, 0x31, 0xDD);
const ble_uuid128_t CONTROL_UUID = BLE_UUID128_INIT(
  0xC0, 0x25, 0x0B, 0x5A, 0x98, 0xFF, 0xE6, 0x9C,
  0x6B, 0x4F, 0x6B, 0x59, 0xEC, 0x09, 0x8A, 0xC3);

const uint8_t SCAN_RESPONSE[] = {
  0x11, BLE_HS_ADV_TYPE_COMP_UUIDS128,
  0x91, 0x39, 0x3A, 0xB2, 0x9C, 0x74, 0x7D, 0x99,
  0x7D, 0x4F, 0x35, 0x70, 0x89, 0x3E, 0xF2, 0x32,
};

bool validPasskey(const char* passkey) {
  if (strlen(passkey) != 6) return false;
  for (size_t i = 0; i < 6; ++i) {
    if (passkey[i] < '0' || passkey[i] > '9') return false;
  }
  return strcmp(passkey, "004750") != 0;
}

}

void BleKiss::begin() {
  Preferences prefs;
  if (!prefs.begin("axlora_ble", true)) {
    LOG_ERR("BLE settings unavailable; BLE remains off");
    return;
  }
  const bool requestedEnabled = prefs.getBool("enabled", false);
  // Arduino-ESP32's buffer overload returns the byte count including NUL.
  const bool hasPasskey = prefs.getString("passkey", passkey_, sizeof(passkey_)) == sizeof(passkey_) &&
                          validPasskey(passkey_);
  resetBonds_ = prefs.getBool("reset_bonds", true);
  prefs.end();
  if (!hasPasskey) {
    passkey_[0] = '\0';
    if (requestedEnabled) {
      if (!saveEnabled(false)) LOG_ERR("could not save disabled BLE setting");
      LOG_WARN("Set a device passkey from the USB console before enabling BLE");
    }
    return;
  }
  portENTER_CRITICAL(&mux_);
  requestedEnabled_ = requestedEnabled;
  portEXIT_CRITICAL(&mux_);
  if (requestedEnabled && !start()) {
    portENTER_CRITICAL(&mux_);
    requestedEnabled_ = false;
    portEXIT_CRITICAL(&mux_);
    LOG_ERR("BLE startup failed; check console and retry ble on");
  }
}

bool BleKiss::wifiIsOff() const {
  wifi_mode_t mode = WIFI_MODE_NULL;
  const esp_err_t result = esp_wifi_get_mode(&mode);
  if (result == ESP_ERR_WIFI_NOT_INIT) return true;
  if (result != ESP_OK) {
    LOG_ERR("cannot verify Wi-Fi state before BLE start: %s", esp_err_to_name(result));
    return false;
  }
  return mode == WIFI_MODE_NULL;
}

void BleKiss::configureSecurity() {
  uint32_t passkey = 0;
  for (size_t i = 0; i < 6; ++i) passkey = passkey * 10U + (passkey_[i] - '0');
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setSecurityPasskey(passkey);
  ble_hs_cfg.sm_sc_only = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
}

bool BleKiss::applyPendingPasskey() {
  if (!resetBonds_) return true;
  if (!clearBonds()) return false;
  Preferences prefs;
  if (!prefs.begin("axlora_ble", false) || !prefs.putBool("reset_bonds", false)) {
    LOG_ERR("Could not save BLE bond reset; advertising stays off");
    return false;
  }
  prefs.end();
  resetBonds_ = false;
  configureSecurity();
  return true;
}

bool BleKiss::start() {
  if (!validPasskey(passkey_)) return false;
  if (started_) {
    if (!applyPendingPasskey()) return false;
    maybeStartAdvertising();
    return true;
  }
  if (!wifiIsOff()) {
    LOG_ERR("BLE cannot start while Wi-Fi is active");
    return false;
  }
  if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE) {
    LOG_ERR("BLE controller is already initialized by another component");
    return false;
  }
  uint8_t mac[6]{};
  const esp_err_t macResult = esp_read_mac(mac, ESP_MAC_BT);
  if (macResult != ESP_OK) {
    LOG_ERR("cannot read BLE address: %s", esp_err_to_name(macResult));
    return false;
  }
  const int nameLength = snprintf(deviceName_, sizeof(deviceName_), "AXLoRaTNC-%02X%02X",
                                  static_cast<unsigned>(mac[4]), static_cast<unsigned>(mac[5]));
  if (nameLength != static_cast<int>(sizeof(deviceName_) - 1)) {
    LOG_ERR("cannot format BLE device name");
    return false;
  }
  advData_[0] = 0x02;
  advData_[1] = BLE_HS_ADV_TYPE_FLAGS;
  advData_[2] = 0x06;
  advData_[3] = static_cast<uint8_t>(nameLength + 1);
  advData_[4] = BLE_HS_ADV_TYPE_COMP_NAME;
  memcpy(advData_ + 5, deviceName_, static_cast<size_t>(nameLength));

  if (!NimBLEDevice::init(deviceName_)) {
    LOG_ERR("NimBLE initialization failed; restart before retrying");
    return false;
  }
  configureSecurity();
  ble_svc_gap_init();
  ble_svc_gatt_init();
  // NimBLE 2.5.1 exposes CCCD authentication permissions through this host API.
  ble_gatts_set_clt_cfg_perm_flags(BLE_ATT_F_READ | BLE_ATT_F_WRITE |
                                  BLE_ATT_F_READ_AUTHEN | BLE_ATT_F_WRITE_AUTHEN);
  const ble_uuid_t* uuids[] = {&INPUT_UUID.u, &OUTPUT_UUID.u, &CONTROL_UUID.u};
  const ble_gatt_chr_flags flags[] = {
    BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_AUTHEN,
    BLE_GATT_CHR_F_INDICATE,
    BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_INDICATE |
        BLE_GATT_CHR_F_READ_AUTHEN | BLE_GATT_CHR_F_WRITE_AUTHEN,
  };
  uint16_t* handles[] = {&inputHandle_, &outputHandle_, &controlHandle_};
  for (size_t i = 0; i < 3; ++i) {
    characteristics_[i].uuid = uuids[i];
    characteristics_[i].access_cb = accessCallback;
    characteristics_[i].arg = this;
    characteristics_[i].flags = flags[i];
    characteristics_[i].min_key_size = 16;
    characteristics_[i].val_handle = handles[i];
  }
  services_[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
  services_[0].uuid = &SERVICE_UUID.u;
  services_[0].characteristics = characteristics_;
  int result = ble_gatts_count_cfg(services_);
  if (result == 0) result = ble_gatts_add_svcs(services_);
  if (result == 0) result = ble_gatts_start();
  if (result == 0 && !NimBLEDevice::setMTU(MAX_ATT_VALUE + 3)) result = BLE_HS_EINVAL;
  if (result == 0) result = ble_gap_adv_set_data(advData_, sizeof(advData_));
  if (result == 0) result = ble_gap_adv_rsp_set_data(SCAN_RESPONSE, sizeof(SCAN_RESPONSE));
  if (result != 0) {
    LOG_ERR("NimBLE GATT/advertising setup failed: %d", result);
    if (!NimBLEDevice::deinit(true)) LOG_ERR("NimBLE cleanup failed; restart required");
    return false;
  }
  started_ = true;
  serviceReady_ = true;
  if (!applyPendingPasskey()) return false;
  LOG_INFO("BLE KISS starting (NimBLE)");
  maybeStartAdvertising();
  return true;
}

int BleKiss::gapCallback(ble_gap_event* event, void* arg) {
  return static_cast<BleKiss*>(arg)->onGapEvent(event);
}

int BleKiss::accessCallback(uint16_t conn, uint16_t handle,
                            ble_gatt_access_ctxt* context, void* arg) {
  return static_cast<BleKiss*>(arg)->onAccess(conn, handle, context);
}

int BleKiss::onGapEvent(ble_gap_event* event) {
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
      if (event->connect.status != 0) {
        portENTER_CRITICAL(&mux_);
        advertising_ = false;
        restartAdvertising_ = requestedEnabled_;
        portEXIT_CRITICAL(&mux_);
        LOG_WARN("BLE connection failed: %d", event->connect.status);
        break;
      }
      bool reject = false;
      portENTER_CRITICAL(&mux_);
      advertising_ = false;
      if (connected_ || !requestedEnabled_) {
        reject = true;
      } else {
        resetLinkLocked();
        ++linkGeneration_;
        connId_ = event->connect.conn_handle;
        connected_ = true;
        authenticated_ = false;
        connectedAtMs_ = millis();
      }
      portEXIT_CRITICAL(&mux_);
      if (reject) {
        const int result = ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        if (result != 0) LOG_WARN("BLE extra/disabled client disconnect failed: %d", result);
        break;
      }
      const int result = ble_gap_security_initiate(event->connect.conn_handle);
      if (result != 0 && result != BLE_HS_EALREADY) {
        LOG_WARN("BLE encryption request failed: %d", result);
        closeClient();
      }
      LOG_INFO("BLE client connected; awaiting authenticated pairing");
      break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
      portENTER_CRITICAL(&mux_);
      if (event->disconnect.conn.conn_handle == connId_) {
        resetLinkLocked();
        ++linkGeneration_;
        connId_ = BLE_HS_CONN_HANDLE_NONE;
        connected_ = false;
        authenticated_ = false;
        restartAdvertising_ = requestedEnabled_;
      }
      portEXIT_CRITICAL(&mux_);
      LOG_INFO("BLE client disconnected");
      break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
      ble_gap_conn_desc connection{};
      const bool secure = event->enc_change.status == 0 &&
          ble_gap_conn_find(event->enc_change.conn_handle, &connection) == 0 &&
          connection.sec_state.encrypted && connection.sec_state.authenticated &&
          connection.sec_state.bonded && connection.sec_state.key_size == 16;
      portENTER_CRITICAL(&mux_);
      if (event->enc_change.conn_handle == connId_) {
        authenticated_ = secure;
        if (secure) authenticatedAtMs_ = millis();
        else closePending_ = connected_;
      }
      portEXIT_CRITICAL(&mux_);
      if (!secure) LOG_WARN("BLE pairing did not meet authenticated bonding requirements");
      else LOG_INFO("BLE peer authenticated and bonded");
      break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
      ble_sm_io io{};
      io.action = event->passkey.params.action;
      if (io.action != BLE_SM_IOACT_DISP) {
        LOG_WARN("BLE unexpected pairing action: %u", static_cast<unsigned>(io.action));
        closeClient();
        break;
      }
      for (size_t i = 0; i < 6; ++i) io.passkey = io.passkey * 10U + (passkey_[i] - '0');
      const int result = ble_sm_inject_io(event->passkey.conn_handle, &io);
      if (result != 0) {
        LOG_WARN("BLE passkey response failed: %d", result);
        closeClient();
      }
      break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      LOG_WARN("BLE peer requested replacement pairing; clear bonds explicitly");
      closeClient();
      return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_SUBSCRIBE:
      portENTER_CRITICAL(&mux_);
      if (event->subscribe.conn_handle == connId_) {
        if (event->subscribe.attr_handle == outputHandle_) {
          outputSubscribed_ = event->subscribe.cur_indicate;
        } else if (event->subscribe.attr_handle == controlHandle_) {
          controlSubscribed_ = event->subscribe.cur_indicate;
        }
        if (ownerActive_ && (!outputSubscribed_ || !controlSubscribed_)) closePending_ = true;
      }
      portEXIT_CRITICAL(&mux_);
      break;
    case BLE_GAP_EVENT_MTU:
      portENTER_CRITICAL(&mux_);
      if (event->mtu.conn_handle == connId_) mtu_ = event->mtu.value;
      portEXIT_CRITICAL(&mux_);
      break;
    case BLE_GAP_EVENT_NOTIFY_TX:
      if (!event->notify_tx.indication || event->notify_tx.status == 0 ||
          event->notify_tx.status == BLE_HS_EBUSY ||
          event->notify_tx.status == BLE_HS_EAGAIN) break;
      portENTER_CRITICAL(&mux_);
      if (event->notify_tx.conn_handle == connId_ &&
          (event->notify_tx.attr_handle == controlHandle_ ||
           event->notify_tx.attr_handle == outputHandle_)) {
        indicationPending_ = false;
        if (event->notify_tx.status == BLE_HS_EDONE) {
          if (event->notify_tx.attr_handle == controlHandle_) {
            if (controlIndication_ == ControlIndication::Error) pendingError_ = 0;
            else if (controlIndication_ == ControlIndication::Status) statusPending_ = false;
            controlIndication_ = ControlIndication::None;
            if (disconnectAfterIndication_ && pendingError_ == 0 && !statusPending_) {
              closePending_ = true;
              disconnectAfterIndication_ = false;
            }
          }
        } else {
          controlIndication_ = ControlIndication::None;
          closePending_ = true;
        }
      }
      portEXIT_CRITICAL(&mux_);
      if (event->notify_tx.status != BLE_HS_EDONE) {
        LOG_WARN("BLE indication confirmation failed: %d", event->notify_tx.status);
      }
      break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
      portENTER_CRITICAL(&mux_);
      advertising_ = false;
      restartAdvertising_ = requestedEnabled_;
      portEXIT_CRITICAL(&mux_);
      break;
    default:
      break;
  }
  return 0;
}

int BleKiss::onAccess(uint16_t conn, uint16_t handle, ble_gatt_access_ctxt* context) {
  portENTER_CRITICAL(&mux_);
  const bool secure = connected_ && conn == connId_ && authenticated_;
  portEXIT_CRITICAL(&mux_);
  if (!secure) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;

  if (context->op == BLE_GATT_ACCESS_OP_READ_CHR) {
    if (handle != controlHandle_) return BLE_ATT_ERR_READ_NOT_PERMITTED;
    uint8_t value[CONTROL_SIZE]{PROTOCOL_VERSION, 0x81};
    portENTER_CRITICAL(&mux_);
    const uint16_t free = static_cast<uint16_t>(QUEUE_SIZE - rxUsed_);
    value[2] = static_cast<uint8_t>(free & 0xFF);
    value[3] = static_cast<uint8_t>(free >> 8);
    value[4] = statusState_;
    value[5] = statusReason_;
    portEXIT_CRITICAL(&mux_);
    return os_mbuf_append(context->om, value, sizeof(value)) == 0
        ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
  }
  if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_REQ_NOT_SUPPORTED;
  const size_t len = OS_MBUF_PKTLEN(context->om);
  if (len == 0 || len > MAX_ATT_VALUE) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  uint8_t value[MAX_ATT_VALUE]{};
  if (os_mbuf_copydata(context->om, 0, static_cast<int>(len), value) != 0) {
    return BLE_ATT_ERR_UNLIKELY;
  }
  int status = 0;
  if (handle == inputHandle_) {
    portENTER_CRITICAL(&mux_);
    if (!connected_ || conn != connId_ || !authenticated_ || !ownerActive_) {
      status = BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    } else if (!enqueue(rxQueue_, rxHead_, rxUsed_, value, len)) {
      status = BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    portEXIT_CRITICAL(&mux_);
  } else if (handle == controlHandle_) {
    if (!handleControlWrite(value, len, status)) status = BLE_ATT_ERR_INVALID_PDU;
  } else {
    status = BLE_ATT_ERR_WRITE_NOT_PERMITTED;
  }
  // NimBLE sends ATT success only after this callback accepts the complete value.
  return status;
}

void BleKiss::maybeStartAdvertising() {
  bool shouldStart = false;
  portENTER_CRITICAL(&mux_);
  if (requestedEnabled_ && serviceReady_ && !resetBonds_ && !connected_ && !advertising_) {
    advertising_ = true;
    shouldStart = true;
  }
  portEXIT_CRITICAL(&mux_);
  if (!shouldStart) return;
  ble_gap_adv_params params{};
  params.itvl_min = 0x40;
  params.itvl_max = 0x80;
  params.conn_mode = BLE_GAP_CONN_MODE_UND;
  params.disc_mode = BLE_GAP_DISC_MODE_GEN;
  const int result = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, nullptr, BLE_HS_FOREVER,
                                      &params, gapCallback, this);
  if (result != 0) {
    portENTER_CRITICAL(&mux_);
    advertising_ = false;
    portEXIT_CRITICAL(&mux_);
    LOG_ERR("BLE advertising request failed: %d", result);
  }
}

void BleKiss::resetLinkLocked() {
  rxHead_ = rxUsed_ = txHead_ = txUsed_ = 0;
  mtu_ = 23;
  txCredit_ = 0;
  ownerActive_ = false;
  statusState_ = 0;
  statusReason_ = 0;
  outputSubscribed_ = false;
  controlSubscribed_ = false;
  indicationPending_ = false;
  statusPending_ = false;
  disconnectAfterIndication_ = false;
  pendingError_ = 0;
  controlIndication_ = ControlIndication::None;
  connectedAtMs_ = 0;
  authenticatedAtMs_ = 0;
  closePending_ = false;
  resetDecoderPending_ = true;
}

bool BleKiss::enqueue(uint8_t* queue, size_t& head, size_t& used,
                      const uint8_t* data, size_t len) {
  if (len > QUEUE_SIZE - used) return false;
  const size_t tail = (head + used) % QUEUE_SIZE;
  const size_t first = len < QUEUE_SIZE - tail ? len : QUEUE_SIZE - tail;
  memcpy(queue + tail, data, first);
  if (len > first) memcpy(queue, data + first, len - first);
  used += len;
  return true;
}

bool BleKiss::dequeue(uint8_t* queue, size_t& head, size_t& used,
                      uint8_t* data, size_t len) {
  if (len > used) return false;
  const size_t first = len < QUEUE_SIZE - head ? len : QUEUE_SIZE - head;
  memcpy(data, queue + head, first);
  if (len > first) memcpy(data + first, queue, len - first);
  head = (head + len) % QUEUE_SIZE;
  used -= len;
  return true;
}

bool BleKiss::handleControlWrite(const uint8_t* value, size_t len, int& status) {
  if (len != CONTROL_SIZE) {
    status = BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    return true;
  }
  if (value[0] != PROTOCOL_VERSION) {
    portENTER_CRITICAL(&mux_);
    pendingError_ = 1;
    statusState_ = 2;
    statusReason_ = 4;
    statusPending_ = true;
    disconnectAfterIndication_ = true;
    portEXIT_CRITICAL(&mux_);
    return true;
  }
  if (value[4] != 0 || value[5] != 0 || value[6] != 0 || value[7] != 0) {
    status = BLE_ATT_ERR_INVALID_PDU;
    return true;
  }
  const uint16_t amount = static_cast<uint16_t>(value[2]) |
      (static_cast<uint16_t>(value[3]) << 8);
  if (value[1] == 0x01) {
    if (amount == 0 || amount > MAX_CREDIT) {
      status = BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
      return true;
    }
    portENTER_CRITICAL(&mux_);
    if (!connected_ || !authenticated_ || !outputSubscribed_ || !controlSubscribed_) {
      status = BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    } else if (!allowClient_) {
      ownerActive_ = false;
      statusState_ = 2;
      statusReason_ = busyReason_ == 0 ? 1 : busyReason_;
      statusPending_ = true;
      disconnectAfterIndication_ = true;
    } else {
      ownerActive_ = true;
      txCredit_ = amount;
      statusState_ = 1;
      statusReason_ = 0;
      statusPending_ = true;
    }
    portEXIT_CRITICAL(&mux_);
    return true;
  }
  if (value[1] == 0x02) {
    portENTER_CRITICAL(&mux_);
    if (!ownerActive_ || amount == 0 || amount > MAX_CREDIT - txCredit_) {
      status = BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    } else {
      txCredit_ = static_cast<uint16_t>(txCredit_ + amount);
    }
    portEXIT_CRITICAL(&mux_);
    return true;
  }
  status = BLE_ATT_ERR_INVALID_PDU;
  return true;
}

void BleKiss::loop(bool allowClient, uint8_t busyReason) {
  if (!started_) return;
  bool close = false;
  bool restartAdvertising = false;
  bool requestedEnabled = false;
  uint16_t closeConn = BLE_HS_CONN_HANDLE_NONE;
  portENTER_CRITICAL(&mux_);
  allowClient_ = allowClient;
  busyReason_ = busyReason;
  requestedEnabled = requestedEnabled_;
  if (connected_ && !ownerActive_) {
    const uint32_t since = authenticated_ ? authenticatedAtMs_ : connectedAtMs_;
    const uint32_t timeout = authenticated_ ? HELLO_TIMEOUT_MS : PAIRING_TIMEOUT_MS;
    if (static_cast<uint32_t>(millis() - since) >= timeout) closePending_ = true;
  }
  if (ownerActive_ && !allowClient_) closePending_ = true;
  if (resetDecoderPending_) {
    resetDecoderPending_ = false;
    decoder_.reset();
  }
  if (closePending_ && connected_) {
    closePending_ = false;
    close = true;
    closeConn = connId_;
  }
  restartAdvertising = restartAdvertising_;
  restartAdvertising_ = false;
  portEXIT_CRITICAL(&mux_);

  if (close) {
    const int result = ble_gap_terminate(closeConn, BLE_ERR_REM_USER_CONN_TERM);
    if (result != 0 && result != BLE_HS_ENOTCONN && result != BLE_HS_EALREADY) {
      LOG_WARN("BLE disconnect request failed: %d", result);
      portENTER_CRITICAL(&mux_);
      if (connected_ && connId_ == closeConn) closePending_ = true;
      portEXIT_CRITICAL(&mux_);
    }
    return;
  }
  if (restartAdvertising && requestedEnabled) maybeStartAdvertising();
  if (!requestedEnabled) return;
  maybeStartAdvertising();

  uint8_t indication[MAX_ATT_VALUE]{};
  uint16_t indicationHandle = 0;
  uint16_t indicationLen = 0;
  bool sendData = false;
  uint16_t connId = 0;
  uint32_t generation = 0;
  portENTER_CRITICAL(&mux_);
  connId = connId_;
  generation = linkGeneration_;
  if (connected_ && authenticated_ && !indicationPending_) {
    if (pendingError_ != 0 && controlSubscribed_) {
      indicationHandle = controlHandle_;
      indicationLen = CONTROL_SIZE;
      indication[0] = PROTOCOL_VERSION;
      indication[1] = 0x82;
      indication[2] = pendingError_;
      indicationPending_ = true;
      controlIndication_ = ControlIndication::Error;
    } else if (statusPending_ && controlSubscribed_) {
      indicationHandle = controlHandle_;
      indicationLen = CONTROL_SIZE;
      indication[0] = PROTOCOL_VERSION;
      indication[1] = 0x81;
      const uint16_t free = static_cast<uint16_t>(QUEUE_SIZE - rxUsed_);
      indication[2] = static_cast<uint8_t>(free & 0xFF);
      indication[3] = static_cast<uint8_t>(free >> 8);
      indication[4] = statusState_;
      indication[5] = statusReason_;
      indicationPending_ = true;
      controlIndication_ = ControlIndication::Status;
    } else if (ownerActive_ && outputSubscribed_ && txCredit_ > 0 && txUsed_ > 0) {
      sendData = true;
      indicationHandle = outputHandle_;
      const size_t mtuPayload = mtu_ > 3 ? mtu_ - 3 : 20;
      const size_t maxPayload = mtuPayload < MAX_ATT_VALUE ? mtuPayload : MAX_ATT_VALUE;
      indicationLen = static_cast<uint16_t>(
          txUsed_ < txCredit_ ? (txUsed_ < maxPayload ? txUsed_ : maxPayload)
                              : (txCredit_ < maxPayload ? txCredit_ : maxPayload));
      const size_t first = indicationLen < QUEUE_SIZE - txHead_
          ? indicationLen : QUEUE_SIZE - txHead_;
      memcpy(indication, txQueue_ + txHead_, first);
      if (indicationLen > first) memcpy(indication + first, txQueue_, indicationLen - first);
      indicationPending_ = true;
    }
  }
  portEXIT_CRITICAL(&mux_);

  if (indicationLen != 0) {
    os_mbuf* buffer = ble_hs_mbuf_from_flat(indication, indicationLen);
    // indicate_custom consumes the mbuf on both success and failure.
    const int result = buffer != nullptr
        ? ble_gatts_indicate_custom(connId, indicationHandle, buffer) : BLE_HS_ENOMEM;
    portENTER_CRITICAL(&mux_);
    if (connected_ && linkGeneration_ == generation) {
      if (result == 0) {
        if (sendData) {
          if (indicationLen <= txUsed_ && indicationLen <= txCredit_) {
            txHead_ = (txHead_ + indicationLen) % QUEUE_SIZE;
            txUsed_ -= indicationLen;
            txCredit_ = static_cast<uint16_t>(txCredit_ - indicationLen);
          } else {
            closePending_ = true;
          }
        }
      } else {
        indicationPending_ = false;
        controlIndication_ = ControlIndication::None;
        if (result != BLE_HS_EBUSY && result != BLE_HS_EAGAIN) closePending_ = true;
      }
    }
    portEXIT_CRITICAL(&mux_);
    if (result != 0 && result != BLE_HS_EBUSY && result != BLE_HS_EAGAIN) {
      LOG_WARN("BLE indication failed: %d", result);
    }
  }
}

bool BleKiss::active() const {
  portENTER_CRITICAL(&mux_);
  const bool active = ownerActive_ && connected_ && authenticated_;
  portEXIT_CRITICAL(&mux_);
  return active;
}

bool BleKiss::readFrame(ax25::KissFrame& frame) {
  if (!active()) return false;
  for (size_t count = 0; count < 192; ++count) {
    uint8_t byte = 0;
    portENTER_CRITICAL(&mux_);
    const bool available = dequeue(rxQueue_, rxHead_, rxUsed_, &byte, 1);
    portEXIT_CRITICAL(&mux_);
    if (!available) break;
    if (decoder_.feed(byte, frame)) return true;
  }
  return false;
}

void BleKiss::sendFrame(const uint8_t* data, size_t len) {
  if (data == nullptr || len == 0) return;
  portENTER_CRITICAL(&mux_);
  if (ownerActive_ && connected_) {
    if (!enqueue(txQueue_, txHead_, txUsed_, data, len)) {
      pendingError_ = ERROR_OVERFLOW;
      disconnectAfterIndication_ = true;
      statusState_ = 2;
      statusReason_ = 1;
    }
  }
  portEXIT_CRITICAL(&mux_);
}

void BleKiss::closeClient() {
  portENTER_CRITICAL(&mux_);
  if (connected_) closePending_ = true;
  ownerActive_ = false;
  portEXIT_CRITICAL(&mux_);
}

bool BleKiss::saveEnabled(bool enabled) {
  Preferences prefs;
  if (!prefs.begin("axlora_ble", false)) return false;
  const bool saved = prefs.putBool("enabled", enabled);
  prefs.end();
  return saved;
}

bool BleKiss::savePasskey(const char* passkey) {
  Preferences prefs;
  if (!prefs.begin("axlora_ble", false)) return false;
  // Persist the reset before changing the passkey so a reboot cannot retain
  // a bond made with an earlier passkey after the setting changes.
  if (!prefs.putBool("reset_bonds", true)) return false;
  resetBonds_ = true;
  const bool saved = prefs.putString("passkey", passkey) == 6;
  prefs.end();
  return saved;
}

bool BleKiss::clearBonds() {
  if (!started_) {
    Serial.println("ERROR: enable BLE and restart before clearing bonds");
    return false;
  }
  const bool wasAdvertising = ble_gap_adv_active() != 0;
  if (wasAdvertising) {
    const int result = ble_gap_adv_stop();
    if (result != 0) {
      Serial.printf("ERROR: could not pause BLE advertising: %d\r\n", result);
      return false;
    }
    portENTER_CRITICAL(&mux_);
    advertising_ = false;
    portEXIT_CRITICAL(&mux_);
  }
  const int count = NimBLEDevice::getNumBonds();
  ble_addr_t peers[MYNEWT_VAL(BLE_STORE_MAX_BONDS)]{};
  int remaining = 0;
  const bool cleared = NimBLEDevice::deleteAllBonds() &&
      ble_store_util_bonded_peers(peers, &remaining, MYNEWT_VAL(BLE_STORE_MAX_BONDS)) == 0 &&
      remaining == 0;
  if (wasAdvertising) maybeStartAdvertising();
  if (!cleared) {
    Serial.println("ERROR: could not remove BLE bonds");
    return false;
  }
  Serial.printf("BLE bonds cleared: %d\r\n", count);
  return true;
}

bool BleKiss::command(const char* args) {
  if (args == nullptr || *args == '\0' || strcmp(args, "status") == 0) {
    bool connected, owner, advertising;
    bool requestedEnabled;
    size_t rxUsed, txUsed;
    portENTER_CRITICAL(&mux_);
    requestedEnabled = requestedEnabled_;
    connected = connected_;
    owner = ownerActive_;
    advertising = advertising_;
    rxUsed = rxUsed_;
    txUsed = txUsed_;
    portEXIT_CRITICAL(&mux_);
    Serial.printf("ble name=%s enabled=%u started=%u advertising=%u connected=%u owner=%u rx=%u/%u tx=%u/%u heap=%u\r\n",
                  started_ ? deviceName_ : "-", requestedEnabled ? 1U : 0U, started_ ? 1U : 0U,
                  advertising ? 1U : 0U, connected ? 1U : 0U,
                  owner ? 1U : 0U, static_cast<unsigned>(rxUsed),
                  static_cast<unsigned>(QUEUE_SIZE), static_cast<unsigned>(txUsed),
                  static_cast<unsigned>(QUEUE_SIZE), ESP.getFreeHeap());
    return true;
  }
  if (strcmp(args, "on") == 0) {
    if (!validPasskey(passkey_)) {
      Serial.println("ERROR: set a device passkey with ble passkey before enabling BLE");
      return false;
    }
    if (!wifiIsOff()) {
      Serial.println("ERROR: turn Wi-Fi off before enabling BLE");
      return false;
    }
    portENTER_CRITICAL(&mux_);
    requestedEnabled_ = true;
    portEXIT_CRITICAL(&mux_);
    if (!saveEnabled(true)) {
      portENTER_CRITICAL(&mux_);
      requestedEnabled_ = false;
      portEXIT_CRITICAL(&mux_);
      Serial.println("ERROR: could not save BLE setting");
      return false;
    }
    if (!start()) {
      portENTER_CRITICAL(&mux_);
      requestedEnabled_ = false;
      portEXIT_CRITICAL(&mux_);
      if (!saveEnabled(false)) Serial.println("ERROR: could not persist BLE startup rollback");
      return false;
    }
    Serial.printf("BLE KISS enabled; pair with %s\r\n", deviceName_);
    return true;
  }
  if (strcmp(args, "off") == 0) {
    portENTER_CRITICAL(&mux_);
    const bool wasEnabled = requestedEnabled_;
    requestedEnabled_ = false;
    portEXIT_CRITICAL(&mux_);
    if (!saveEnabled(false)) {
      portENTER_CRITICAL(&mux_);
      requestedEnabled_ = wasEnabled;
      portEXIT_CRITICAL(&mux_);
      Serial.println("ERROR: could not save BLE setting");
      return false;
    }
    portENTER_CRITICAL(&mux_);
    ownerActive_ = false;
    closePending_ = connected_;
    advertising_ = false;
    portEXIT_CRITICAL(&mux_);
    if (started_) {
      const int result = ble_gap_adv_stop();
      if (result != 0 && result != BLE_HS_EALREADY) {
        LOG_WARN("BLE advertising stop failed: %d", result);
      }
    }
    Serial.println("BLE KISS disabled");
    return true;
  }
  if (strncmp(args, "passkey ", 8) == 0) {
    const char* value = args + 8;
    if (!validPasskey(value)) {
      Serial.println("ERROR: choose six decimal digits other than the old factory passkey");
      return false;
    }
    portENTER_CRITICAL(&mux_);
    const bool enabledOrConnected = requestedEnabled_ || connected_;
    portEXIT_CRITICAL(&mux_);
    if (enabledOrConnected) {
      Serial.println("ERROR: turn BLE off and disconnect before changing the passkey");
      return false;
    }
    if (!savePasskey(value)) {
      Serial.println("ERROR: could not save BLE passkey");
      return false;
    }
    memcpy(passkey_, value, sizeof(passkey_));
    Serial.println("BLE passkey saved; ble on clears old bonds before pairing");
    return true;
  }
  if (strcmp(args, "bonds clear") == 0) return clearBonds();
  Serial.println("usage: ble [status|on|off|passkey <6 digits>|bonds clear]");
  return false;
}

}

#endif
