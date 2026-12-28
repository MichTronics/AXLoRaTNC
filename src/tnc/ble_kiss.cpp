#include "ble_kiss.h"

#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_err.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "util/log.h"

namespace axlora::tnc {
namespace {

constexpr uint16_t APP_ID = 0x4B49;
constexpr uint32_t PAIRING_TIMEOUT_MS = 120000;
constexpr uint32_t HELLO_TIMEOUT_MS = 5000;
constexpr uint8_t PROTOCOL_VERSION = 1;
constexpr uint8_t ERROR_OVERFLOW = 3;
constexpr uint16_t INVALID_HANDLE = 0xFFFF;

const uint8_t SERVICE_UUID[16] = {
  0x91, 0x39, 0x3A, 0xB2, 0x9C, 0x74, 0x7D, 0x99,
  0x7D, 0x4F, 0x35, 0x70, 0x89, 0x3E, 0xF2, 0x32,
};
const uint8_t INPUT_UUID[16] = {
  0xCF, 0x5C, 0xEC, 0xA9, 0xD1, 0x71, 0x88, 0x90,
  0x0E, 0x48, 0x3E, 0x0A, 0x37, 0x6C, 0x90, 0x37,
};
const uint8_t OUTPUT_UUID[16] = {
  0x0C, 0x1D, 0x6D, 0xA2, 0xB8, 0x05, 0x8E, 0x9F,
  0x03, 0x47, 0x5B, 0x9C, 0x5B, 0x8E, 0x31, 0xDD,
};
const uint8_t CONTROL_UUID[16] = {
  0xC0, 0x25, 0x0B, 0x5A, 0x98, 0xFF, 0xE6, 0x9C,
  0x6B, 0x4F, 0x6B, 0x59, 0xEC, 0x09, 0x8A, 0xC3,
};

const uint8_t SCAN_RESPONSE[] = {
  0x11, ESP_BLE_AD_TYPE_128SRV_CMPL,
  0x91, 0x39, 0x3A, 0xB2, 0x9C, 0x74, 0x7D, 0x99,
  0x7D, 0x4F, 0x35, 0x70, 0x89, 0x3E, 0xF2, 0x32,
};

esp_bt_uuid_t uuid128(const uint8_t bytes[16]) {
  esp_bt_uuid_t uuid{};
  uuid.len = ESP_UUID_LEN_128;
  memcpy(uuid.uuid.uuid128, bytes, 16);
  return uuid;
}

bool validPasskey(const char* passkey) {
  if (strlen(passkey) != 6) return false;
  for (size_t i = 0; i < 6; ++i) {
    if (passkey[i] < '0' || passkey[i] > '9') return false;
  }
  return true;
}

}

BleKiss* BleKiss::instance_ = nullptr;

void BleKiss::begin() {
  Preferences prefs;
  if (!prefs.begin("axlora_ble", true)) {
    LOG_ERR("BLE settings unavailable; BLE remains off");
    return;
  }
  const bool requestedEnabled = prefs.getBool("enabled", false);
  if (prefs.getString("passkey", passkey_, sizeof(passkey_)) != 6 ||
      !validPasskey(passkey_)) {
    memcpy(passkey_, "004750", sizeof(passkey_));
  }
  prefs.end();
  portENTER_CRITICAL(&mux_);
  requestedEnabled_ = requestedEnabled;
  portEXIT_CRITICAL(&mux_);
  if (requestedEnabled && !start()) {
    LOG_ERR("BLE startup failed; check Wi-Fi state and restart");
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

bool BleKiss::configureSecurity() {
  uint8_t auth = ESP_LE_AUTH_REQ_SC_MITM_BOND;
  uint8_t ioCapability = ESP_IO_CAP_OUT;
  uint8_t maxKeySize = 16;
  uint8_t keyDistribution = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
  uint32_t passkey = 0;
  for (size_t i = 0; i < 6; ++i) passkey = passkey * 10U + (passkey_[i] - '0');
  const struct {
    esp_ble_sm_param_t type;
    void* value;
    uint8_t size;
  } settings[] = {
    {ESP_BLE_SM_AUTHEN_REQ_MODE, &auth, sizeof(auth)},
    {ESP_BLE_SM_IOCAP_MODE, &ioCapability, sizeof(ioCapability)},
    {ESP_BLE_SM_MAX_KEY_SIZE, &maxKeySize, sizeof(maxKeySize)},
    {ESP_BLE_SM_SET_STATIC_PASSKEY, &passkey, sizeof(passkey)},
    {ESP_BLE_SM_SET_INIT_KEY, &keyDistribution, sizeof(keyDistribution)},
    {ESP_BLE_SM_SET_RSP_KEY, &keyDistribution, sizeof(keyDistribution)},
  };
  for (const auto& setting : settings) {
    const esp_err_t result = esp_ble_gap_set_security_param(
        setting.type, setting.value, setting.size);
    if (result != ESP_OK) {
      LOG_ERR("BLE security setup failed: %s", esp_err_to_name(result));
      return false;
    }
  }
  return true;
}

bool BleKiss::start() {
  if (started_) {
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
  esp_err_t result = esp_read_mac(mac, ESP_MAC_BT);
  if (result != ESP_OK) {
    LOG_ERR("cannot read BLE address: %s", esp_err_to_name(result));
    return false;
  }
  const int nameLength = snprintf(deviceName_, sizeof(deviceName_), "AXLoRaTNC-%02X%02X",
                                  static_cast<unsigned>(mac[4]), static_cast<unsigned>(mac[5]));
  if (nameLength != static_cast<int>(sizeof(deviceName_) - 1)) {
    LOG_ERR("cannot format BLE device name");
    return false;
  }
  advData_[0] = 0x02;
  advData_[1] = ESP_BLE_AD_TYPE_FLAG;
  advData_[2] = 0x06;
  advData_[3] = static_cast<uint8_t>(nameLength + 1);
  advData_[4] = ESP_BLE_AD_TYPE_NAME_CMPL;
  memcpy(advData_ + 5, deviceName_, static_cast<size_t>(nameLength));

  esp_bt_controller_config_t config = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  result = esp_bt_controller_init(&config);
  if (result != ESP_OK) {
    LOG_ERR("BLE controller init failed: %s", esp_err_to_name(result));
    return false;
  }
  result = esp_bt_controller_enable(ESP_BT_MODE_BLE);
  if (result != ESP_OK) {
    LOG_ERR("BLE controller enable failed: %s", esp_err_to_name(result));
    return false;
  }
  result = esp_bluedroid_init();
  if (result != ESP_OK) {
    LOG_ERR("BLE host init failed: %s", esp_err_to_name(result));
    return false;
  }
  result = esp_bluedroid_enable();
  if (result != ESP_OK) {
    LOG_ERR("BLE host enable failed: %s", esp_err_to_name(result));
    return false;
  }
  if (!configureSecurity()) return false;
  if (esp_ble_gap_register_callback(gapCallback) != ESP_OK ||
      esp_ble_gatts_register_callback(gattsCallback) != ESP_OK) {
    LOG_ERR("BLE callback registration failed");
    return false;
  }
  instance_ = this;
  result = esp_ble_gatts_app_register(APP_ID);
  if (result != ESP_OK) {
    LOG_ERR("BLE application registration failed: %s", esp_err_to_name(result));
    return false;
  }
  started_ = true;
  LOG_INFO("BLE KISS starting");
  return true;
}

bool BleKiss::addCharacteristic(const uint8_t uuidBytes[16],
                               esp_gatt_perm_t permissions,
                               esp_gatt_char_prop_t properties,
                               uint16_t maxLength) {
  esp_bt_uuid_t uuid = uuid128(uuidBytes);
  esp_attr_value_t value{};
  value.attr_max_len = maxLength;
  value.attr_len = 0;
  value.attr_value = nullptr;
  esp_attr_control_t control{};
  control.auto_rsp = ESP_GATT_RSP_BY_APP;
  return esp_ble_gatts_add_char(serviceHandle_, &uuid, permissions,
                                properties, &value, &control) == ESP_OK;
}

bool BleKiss::addCccd() {
  const uint16_t zero = 0;
  esp_bt_uuid_t uuid{};
  uuid.len = ESP_UUID_LEN_16;
  uuid.uuid.uuid16 = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
  esp_attr_value_t value{};
  value.attr_max_len = sizeof(zero);
  value.attr_len = sizeof(zero);
  value.attr_value = reinterpret_cast<uint8_t*>(const_cast<uint16_t*>(&zero));
  esp_attr_control_t control{};
  control.auto_rsp = ESP_GATT_RSP_BY_APP;
  return esp_ble_gatts_add_char_descr(
      serviceHandle_, &uuid,
      ESP_GATT_PERM_READ_ENC_MITM | ESP_GATT_PERM_WRITE_ENC_MITM,
      &value, &control) == ESP_OK;
}

void BleKiss::gapCallback(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* param) {
  if (instance_ != nullptr) instance_->onGapEvent(event, param);
}

void BleKiss::gattsCallback(esp_gatts_cb_event_t event, esp_gatt_if_t gattsIf,
                            esp_ble_gatts_cb_param_t* param) {
  if (instance_ != nullptr) instance_->onGattsEvent(event, gattsIf, param);
}

void BleKiss::onGapEvent(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* param) {
  switch (event) {
    case ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT:
      portENTER_CRITICAL(&mux_);
      advDataReady_ = param->adv_data_raw_cmpl.status == ESP_BT_STATUS_SUCCESS;
      portEXIT_CRITICAL(&mux_);
      break;
    case ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT:
      portENTER_CRITICAL(&mux_);
      scanDataReady_ = param->scan_rsp_data_raw_cmpl.status == ESP_BT_STATUS_SUCCESS;
      portEXIT_CRITICAL(&mux_);
      break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
      portENTER_CRITICAL(&mux_);
      advertising_ = param->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS;
      portEXIT_CRITICAL(&mux_);
      if (!advertising_) LOG_ERR("BLE advertising start failed");
      break;
    case ESP_GAP_BLE_SEC_REQ_EVT:
      if (esp_ble_gap_security_rsp(param->ble_security.ble_req.bd_addr, true) != ESP_OK) {
        LOG_ERR("BLE security request could not be accepted");
      }
      break;
    case ESP_GAP_BLE_AUTH_CMPL_EVT: {
      const auto& auth = param->ble_security.auth_cmpl;
      const bool secure = auth.success &&
          (auth.auth_mode & ESP_LE_AUTH_REQ_SC_ONLY) != 0 &&
          (auth.auth_mode & ESP_LE_AUTH_REQ_MITM) != 0 &&
          (auth.auth_mode & ESP_LE_AUTH_BOND) != 0;
      portENTER_CRITICAL(&mux_);
      authenticated_ = secure;
      if (secure) authenticatedAtMs_ = millis();
      if (!secure) closePending_ = connected_;
      portEXIT_CRITICAL(&mux_);
      if (!secure) LOG_WARN("BLE pairing did not meet authenticated bonding requirements");
      else LOG_INFO("BLE peer authenticated and bonded");
      break;
    }
    default:
      break;
  }
}

void BleKiss::onGattsEvent(esp_gatts_cb_event_t event, esp_gatt_if_t gattsIf,
                           esp_ble_gatts_cb_param_t* param) {
  switch (event) {
    case ESP_GATTS_REG_EVT: {
      if (param->reg.status != ESP_GATT_OK) {
        LOG_ERR("BLE GATT registration failed: %u", static_cast<unsigned>(param->reg.status));
        break;
      }
      gattsIf_ = gattsIf;
      if (esp_ble_gap_set_device_name(deviceName_) != ESP_OK ||
          esp_ble_gap_config_adv_data_raw(
              advData_, sizeof(advData_)) != ESP_OK ||
          esp_ble_gap_config_scan_rsp_data_raw(
              const_cast<uint8_t*>(SCAN_RESPONSE), sizeof(SCAN_RESPONSE)) != ESP_OK) {
        LOG_ERR("BLE advertising data setup failed");
        break;
      }
      esp_gatt_srvc_id_t service{};
      service.is_primary = true;
      service.id.inst_id = 0;
      service.id.uuid = uuid128(SERVICE_UUID);
      if (esp_ble_gatts_create_service(gattsIf_, &service, 12) != ESP_OK) {
        LOG_ERR("BLE KISS service creation failed");
      }
      break;
    }
    case ESP_GATTS_CREATE_EVT:
      if (param->create.status != ESP_GATT_OK) {
        LOG_ERR("BLE service creation failed");
        break;
      }
      serviceHandle_ = param->create.service_handle;
      adding_ = Adding::Input;
      if (!addCharacteristic(INPUT_UUID, ESP_GATT_PERM_WRITE_ENC_MITM,
                             ESP_GATT_CHAR_PROP_BIT_WRITE, MAX_ATT_VALUE)) {
        LOG_ERR("BLE KISS input characteristic creation failed");
      }
      break;
    case ESP_GATTS_ADD_CHAR_EVT:
      if (param->add_char.status != ESP_GATT_OK) {
        LOG_ERR("BLE characteristic creation failed");
        break;
      }
      if (adding_ == Adding::Input) {
        inputHandle_ = param->add_char.attr_handle;
        adding_ = Adding::Output;
        if (!addCharacteristic(OUTPUT_UUID, ESP_GATT_PERM_READ_ENC_MITM,
                               ESP_GATT_CHAR_PROP_BIT_INDICATE, MAX_ATT_VALUE)) {
          LOG_ERR("BLE KISS output characteristic creation failed");
        }
      } else if (adding_ == Adding::Output) {
        outputHandle_ = param->add_char.attr_handle;
        descriptorStage_ = 1;
        if (!addCccd()) LOG_ERR("BLE output CCCD creation failed");
      } else if (adding_ == Adding::Control) {
        controlHandle_ = param->add_char.attr_handle;
        descriptorStage_ = 2;
        if (!addCccd()) LOG_ERR("BLE control CCCD creation failed");
      }
      break;
    case ESP_GATTS_ADD_CHAR_DESCR_EVT:
      if (param->add_char_descr.status != ESP_GATT_OK) {
        LOG_ERR("BLE indication descriptor creation failed");
        break;
      }
      if (descriptorStage_ == 1) {
        outputCccdHandle_ = param->add_char_descr.attr_handle;
        descriptorStage_ = 0;
        adding_ = Adding::Control;
        if (!addCharacteristic(
                CONTROL_UUID,
                ESP_GATT_PERM_READ_ENC_MITM | ESP_GATT_PERM_WRITE_ENC_MITM,
                ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_WRITE |
                    ESP_GATT_CHAR_PROP_BIT_INDICATE,
                CONTROL_SIZE)) {
          LOG_ERR("BLE control characteristic creation failed");
        }
      } else if (descriptorStage_ == 2) {
        controlCccdHandle_ = param->add_char_descr.attr_handle;
        descriptorStage_ = 0;
        if (esp_ble_gatts_start_service(serviceHandle_) != ESP_OK) {
          LOG_ERR("BLE KISS service start failed");
        }
      }
      break;
    case ESP_GATTS_START_EVT:
      if (param->start.status != ESP_GATT_OK) {
        LOG_ERR("BLE KISS service start failed");
        break;
      }
      portENTER_CRITICAL(&mux_);
      serviceReady_ = true;
      portEXIT_CRITICAL(&mux_);
      break;
    case ESP_GATTS_CONNECT_EVT:
    {
      bool rejectConnection = false;
      portENTER_CRITICAL(&mux_);
      if (connected_ || !requestedEnabled_) {
        rejectConnection = true;
      } else {
        connId_ = param->connect.conn_id;
        memcpy(peerAddress_, param->connect.remote_bda, sizeof(peerAddress_));
        connected_ = true;
        authenticated_ = false;
        ownerActive_ = false;
        outputSubscribed_ = false;
        controlSubscribed_ = false;
        indicationPending_ = false;
        statusPending_ = false;
        closePending_ = false;
        congested_ = false;
        resetLinkLocked();
        connectedAtMs_ = millis();
        advertising_ = false;
      }
      portEXIT_CRITICAL(&mux_);
      if (rejectConnection) {
        if (esp_ble_gap_disconnect(param->connect.remote_bda) != ESP_OK) {
          LOG_WARN("BLE extra or disabled client disconnect request failed");
        }
        break;
      }
      if (esp_ble_set_encryption(param->connect.remote_bda, ESP_BLE_SEC_ENCRYPT_MITM) != ESP_OK) {
        LOG_WARN("BLE encryption request failed");
      }
      LOG_INFO("BLE client connected; awaiting authenticated pairing");
      break;
    }
    case ESP_GATTS_DISCONNECT_EVT:
      portENTER_CRITICAL(&mux_);
      resetLinkLocked();
      connected_ = false;
      authenticated_ = false;
      restartAdvertising_ = requestedEnabled_;
      portEXIT_CRITICAL(&mux_);
      LOG_INFO("BLE client disconnected");
      break;
    case ESP_GATTS_MTU_EVT:
      portENTER_CRITICAL(&mux_);
      if (param->mtu.conn_id == connId_) mtu_ = param->mtu.mtu;
      portEXIT_CRITICAL(&mux_);
      break;
    case ESP_GATTS_READ_EVT:
      sendReadResponse(gattsIf, param);
      break;
    case ESP_GATTS_WRITE_EVT: {
      esp_gatt_status_t status = ESP_GATT_OK;
      if (param->write.is_prep || param->write.offset != 0) {
        status = param->write.offset != 0 ? ESP_GATT_INVALID_OFFSET : ESP_GATT_REQ_NOT_SUPPORTED;
      } else if (param->write.handle == inputHandle_) {
        portENTER_CRITICAL(&mux_);
        if (!connected_ || !authenticated_ || !ownerActive_) {
          status = ESP_GATT_WRITE_NOT_PERMIT;
        } else if (param->write.len == 0) {
          status = ESP_GATT_INVALID_ATTR_LEN;
        } else if (!enqueue(rxQueue_, rxHead_, rxUsed_, param->write.value, param->write.len)) {
          status = ESP_GATT_INSUF_RESOURCE;
        }
        portEXIT_CRITICAL(&mux_);
      } else if (param->write.handle == controlHandle_) {
        if (!handleControlWrite(param->write.value, param->write.len, status)) {
          status = ESP_GATT_INVALID_PDU;
        }
      } else if (param->write.handle == outputCccdHandle_ ||
                 param->write.handle == controlCccdHandle_) {
        if (param->write.len != 2) {
          status = ESP_GATT_INVALID_ATTR_LEN;
        } else {
          const uint16_t cccd = static_cast<uint16_t>(param->write.value[0]) |
              (static_cast<uint16_t>(param->write.value[1]) << 8);
          if (cccd != 0 && cccd != 2) {
            status = ESP_GATT_INVALID_CFG;
          } else {
            portENTER_CRITICAL(&mux_);
            if (param->write.handle == outputCccdHandle_) outputSubscribed_ = cccd == 2;
            else controlSubscribed_ = cccd == 2;
            if (ownerActive_ && (!outputSubscribed_ || !controlSubscribed_)) {
              closePending_ = true;
            }
            portEXIT_CRITICAL(&mux_);
          }
        }
      } else {
        status = ESP_GATT_WRITE_NOT_PERMIT;
      }
      sendWriteResponse(gattsIf, param, status);
      break;
    }
    case ESP_GATTS_CONF_EVT:
      portENTER_CRITICAL(&mux_);
      if (param->conf.conn_id == connId_ && param->conf.handle == controlHandle_) {
        indicationPending_ = false;
        if (param->conf.status == ESP_GATT_OK) {
          if (controlIndication_ == ControlIndication::Error) pendingError_ = 0;
          else if (controlIndication_ == ControlIndication::Status) statusPending_ = false;
          controlIndication_ = ControlIndication::None;
          if (disconnectAfterIndication_ && pendingError_ == 0 && !statusPending_) {
            closePending_ = true;
            disconnectAfterIndication_ = false;
          }
        } else {
          controlIndication_ = ControlIndication::None;
          closePending_ = true;
        }
      } else if (param->conf.conn_id == connId_ && param->conf.handle == outputHandle_) {
        indicationPending_ = false;
        if (param->conf.status != ESP_GATT_OK) closePending_ = true;
      }
      portEXIT_CRITICAL(&mux_);
      break;
    case ESP_GATTS_CONGEST_EVT:
      if (param->congest.conn_id == connId_) {
        portENTER_CRITICAL(&mux_);
        congested_ = param->congest.congested;
        portEXIT_CRITICAL(&mux_);
      }
      break;
    default:
      break;
  }
}

void BleKiss::maybeStartAdvertising() {
  bool shouldStart = false;
  portENTER_CRITICAL(&mux_);
  if (requestedEnabled_ && serviceReady_ && advDataReady_ && scanDataReady_ &&
      !connected_ && !advertising_) {
    advertising_ = true;
    shouldStart = true;
  }
  portEXIT_CRITICAL(&mux_);
  if (!shouldStart) return;
  esp_ble_adv_params_t params{};
  params.adv_int_min = 0x40;
  params.adv_int_max = 0x80;
  params.adv_type = ADV_TYPE_IND;
  params.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
  params.channel_map = ADV_CHNL_ALL;
  params.adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
  const esp_err_t result = esp_ble_gap_start_advertising(&params);
  if (result != ESP_OK) {
    portENTER_CRITICAL(&mux_);
    advertising_ = false;
    portEXIT_CRITICAL(&mux_);
    LOG_ERR("BLE advertising request failed: %s", esp_err_to_name(result));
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
  congested_ = false;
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

void BleKiss::sendWriteResponse(esp_gatt_if_t gattsIf,
                                const esp_ble_gatts_cb_param_t* param,
                                esp_gatt_status_t status) {
  if (!param->write.need_rsp) return;
  const esp_err_t result = esp_ble_gatts_send_response(
      gattsIf, param->write.conn_id, param->write.trans_id, status, nullptr);
  if (result != ESP_OK) {
    portENTER_CRITICAL(&mux_);
    ownerActive_ = false;
    closePending_ = connected_;
    portEXIT_CRITICAL(&mux_);
    LOG_ERR("BLE write response failed: %s", esp_err_to_name(result));
  }
}

void BleKiss::sendReadResponse(esp_gatt_if_t gattsIf,
                               const esp_ble_gatts_cb_param_t* param) {
  if (!param->read.need_rsp) return;
  const bool control = param->read.handle == controlHandle_;
  const bool descriptor = param->read.handle == outputCccdHandle_ ||
      param->read.handle == controlCccdHandle_;
  const uint16_t valueSize = control ? CONTROL_SIZE : descriptor ? 2 : 0;
  if (valueSize == 0 || param->read.offset > valueSize) {
    esp_ble_gatts_send_response(gattsIf, param->read.conn_id, param->read.trans_id,
                                ESP_GATT_INVALID_OFFSET, nullptr);
    return;
  }
  uint8_t value[CONTROL_SIZE]{};
  portENTER_CRITICAL(&mux_);
  if (control) {
    value[0] = PROTOCOL_VERSION;
    value[1] = 0x81;
    const uint16_t free = static_cast<uint16_t>(QUEUE_SIZE - rxUsed_);
    value[2] = static_cast<uint8_t>(free & 0xFF);
    value[3] = static_cast<uint8_t>(free >> 8);
    value[4] = statusState_;
    value[5] = statusReason_;
  } else {
    const uint16_t cccd = param->read.handle == outputCccdHandle_
        ? (outputSubscribed_ ? 2 : 0)
        : (controlSubscribed_ ? 2 : 0);
    value[0] = static_cast<uint8_t>(cccd & 0xFF);
    value[1] = static_cast<uint8_t>(cccd >> 8);
  }
  portEXIT_CRITICAL(&mux_);

  esp_gatt_rsp_t response{};
  response.attr_value.handle = param->read.handle;
  response.attr_value.offset = param->read.offset;
  response.attr_value.auth_req = ESP_GATT_AUTH_REQ_MITM;
  response.attr_value.len = static_cast<uint16_t>(valueSize - param->read.offset);
  memcpy(response.attr_value.value, value + param->read.offset, response.attr_value.len);
  const esp_err_t result = esp_ble_gatts_send_response(
      gattsIf, param->read.conn_id, param->read.trans_id, ESP_GATT_OK, &response);
  if (result != ESP_OK) LOG_ERR("BLE status read response failed: %s", esp_err_to_name(result));
}

bool BleKiss::handleControlWrite(const uint8_t* value, size_t len,
                                 esp_gatt_status_t& status) {
  if (len != CONTROL_SIZE) {
    status = ESP_GATT_INVALID_ATTR_LEN;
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
    status = ESP_GATT_INVALID_PDU;
    return true;
  }
  const uint16_t amount = static_cast<uint16_t>(value[2]) |
      (static_cast<uint16_t>(value[3]) << 8);
  if (value[1] == 0x01) {
    if (amount == 0 || amount > MAX_CREDIT) {
      status = ESP_GATT_INVALID_ATTR_LEN;
      return true;
    }
    portENTER_CRITICAL(&mux_);
    if (!connected_ || !authenticated_ || !outputSubscribed_ || !controlSubscribed_) {
      status = ESP_GATT_WRITE_NOT_PERMIT;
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
      status = ESP_GATT_INVALID_ATTR_LEN;
    } else {
      txCredit_ = static_cast<uint16_t>(txCredit_ + amount);
    }
    portEXIT_CRITICAL(&mux_);
    return true;
  }
  status = ESP_GATT_INVALID_PDU;
  return true;
}

void BleKiss::loop(bool allowClient, uint8_t busyReason) {
  if (!started_) return;
  bool close = false;
  bool restartAdvertising = false;
  bool requestedEnabled = false;
  uint8_t peer[6]{};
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
    memcpy(peer, peerAddress_, sizeof(peer));
  }
  restartAdvertising = restartAdvertising_;
  restartAdvertising_ = false;
  portEXIT_CRITICAL(&mux_);

  if (close) {
    const esp_err_t result = esp_ble_gap_disconnect(peer);
    if (result != ESP_OK) LOG_WARN("BLE disconnect request failed: %s", esp_err_to_name(result));
  }
  if (restartAdvertising && requestedEnabled) maybeStartAdvertising();
  if (!requestedEnabled) return;
  maybeStartAdvertising();

  uint8_t indication[MAX_ATT_VALUE]{};
  uint16_t indicationHandle = 0;
  uint16_t indicationLen = 0;
  bool sendError = false;
  bool sendStatus = false;
  bool sendData = false;
  uint16_t connId = 0;
  portENTER_CRITICAL(&mux_);
  connId = connId_;
  if (connected_ && !congested_ && !indicationPending_) {
    if (pendingError_ != 0 && controlSubscribed_) {
      sendError = true;
      indicationHandle = controlHandle_;
      indicationLen = CONTROL_SIZE;
      indication[0] = PROTOCOL_VERSION;
      indication[1] = 0x82;
      indication[2] = pendingError_;
      indicationPending_ = true;
      controlIndication_ = ControlIndication::Error;
    } else if (statusPending_ && controlSubscribed_) {
      sendStatus = true;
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
      const size_t maxPayload = mtu_ > 3 ? mtu_ - 3 : 20;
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
    const esp_err_t result = esp_ble_gatts_send_indicate(
        gattsIf_, connId, indicationHandle, indicationLen, indication, true);
    if (result == ESP_OK) {
      portENTER_CRITICAL(&mux_);
      if (sendData) {
        uint8_t discarded[MAX_ATT_VALUE]{};
        if (indicationLen <= sizeof(discarded) && dequeue(
                txQueue_, txHead_, txUsed_, discarded, indicationLen)) {
          txCredit_ = static_cast<uint16_t>(txCredit_ - indicationLen);
        } else {
          closePending_ = true;
        }
      }
      portEXIT_CRITICAL(&mux_);
    } else {
      portENTER_CRITICAL(&mux_);
      indicationPending_ = false;
      if (sendError || sendStatus) controlIndication_ = ControlIndication::None;
      if (result != ESP_GATT_BUSY && result != ESP_GATT_CONGESTED) {
        closePending_ = true;
      }
      portEXIT_CRITICAL(&mux_);
      if (result != ESP_GATT_BUSY && result != ESP_GATT_CONGESTED) {
        LOG_WARN("BLE indication failed: %s", esp_err_to_name(result));
      }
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
  const bool saved = prefs.putString("passkey", passkey) == 6;
  prefs.end();
  return saved;
}

bool BleKiss::clearBonds() {
  if (!started_) {
    Serial.println("ERROR: enable BLE and restart before clearing bonds");
    return false;
  }
  const int count = esp_ble_get_bond_device_num();
  if (count < 0 || count > 20) {
    Serial.println("ERROR: unexpected BLE bond count");
    return false;
  }
  esp_ble_bond_dev_t bonds[20]{};
  int listed = count;
  if (listed > 0 && esp_ble_get_bond_device_list(&listed, bonds) != ESP_OK) {
    Serial.println("ERROR: could not read BLE bonds");
    return false;
  }
  for (int i = 0; i < listed; ++i) {
    if (esp_ble_remove_bond_device(bonds[i].bd_addr) != ESP_OK) {
      Serial.println("ERROR: could not remove a BLE bond");
      return false;
    }
  }
  Serial.printf("BLE bonds cleared: %d\r\n", listed);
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
      saveEnabled(false);
      return false;
    }
    Serial.printf("BLE KISS enabled; pair with %s\r\n", deviceName_);
    return true;
  }
  if (strcmp(args, "off") == 0) {
    portENTER_CRITICAL(&mux_);
    requestedEnabled_ = false;
    portEXIT_CRITICAL(&mux_);
    if (!saveEnabled(false)) {
      portENTER_CRITICAL(&mux_);
      requestedEnabled_ = true;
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
      const esp_err_t result = esp_ble_gap_stop_advertising();
      if (result != ESP_OK && result != ESP_ERR_INVALID_STATE) {
        LOG_WARN("BLE advertising stop failed: %s", esp_err_to_name(result));
      }
    }
    Serial.println("BLE KISS disabled");
    return true;
  }
  if (strncmp(args, "passkey ", 8) == 0) {
    const char* value = args + 8;
    if (!validPasskey(value)) {
      Serial.println("ERROR: passkey must be exactly six decimal digits");
      return false;
    }
    portENTER_CRITICAL(&mux_);
    const bool connected = connected_;
    portEXIT_CRITICAL(&mux_);
    if (connected) {
      Serial.println("ERROR: disconnect the BLE client before changing the passkey");
      return false;
    }
    if (!savePasskey(value)) {
      Serial.println("ERROR: could not save BLE passkey");
      return false;
    }
    memcpy(passkey_, value, sizeof(passkey_));
    if (started_ && !configureSecurity()) {
      Serial.println("ERROR: passkey saved but BLE security update failed; restart");
      return false;
    }
    if (started_ && !clearBonds()) return false;
    if (!started_) {
      Serial.println("BLE passkey saved; clear old bonds after enabling BLE");
      return true;
    }
    Serial.println("BLE passkey changed; pair again using the new passkey");
    return true;
  }
  if (strcmp(args, "bonds clear") == 0) return clearBonds();
  Serial.println("usage: ble [status|on|off|passkey <6 digits>|bonds clear]");
  return false;
}

}

#endif
