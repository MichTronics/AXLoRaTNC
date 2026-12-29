#include <Arduino.h>
#include <NimBLEDevice.h>
#include <unity.h>
#include <nimble/nimble/host/include/host/ble_gatt.h>
#include <nimble/nimble/host/include/host/ble_store.h>

#define private public
#include "tnc/ble_kiss.h"
#undef private

using axlora::tnc::BleKiss;

namespace {
BleKiss* ble = nullptr;
BleKiss* service = nullptr;
bool interceptTerminate = false;
unsigned terminateCalls = 0;

int write(uint16_t handle, const uint8_t* value, size_t len) {
  ble_gatt_access_ctxt context{};
  context.op = BLE_GATT_ACCESS_OP_WRITE_CHR;
  context.om = ble_hs_mbuf_from_flat(value, len);
  TEST_ASSERT_NOT_NULL(context.om);
  const int result = ble->onAccess(ble->connId_, handle, &context);
  os_mbuf_free_chain(context.om);
  return result;
}

void test_custom_passkey_required_before_start() {
  TEST_ASSERT_FALSE(ble->command("on"));
  TEST_ASSERT_FALSE(ble->command("passkey 004750"));
  TEST_ASSERT_FALSE(ble->start());
  TEST_ASSERT_FALSE(ble->started_);
}

void test_authentication_and_subscription_required() {
  const uint8_t hello[]{1, 1, 32, 0, 0, 0, 0, 0};
  ble->authenticated_ = false;
  TEST_ASSERT_EQUAL(BLE_ATT_ERR_INSUFFICIENT_AUTHEN, write(3, hello, sizeof(hello)));
  ble->authenticated_ = true;
  const uint8_t kiss[]{0xC0, 0x00, 0xC0};
  TEST_ASSERT_EQUAL(BLE_ATT_ERR_WRITE_NOT_PERMITTED, write(1, kiss, sizeof(kiss)));
  ble->outputSubscribed_ = false;
  TEST_ASSERT_EQUAL(BLE_ATT_ERR_WRITE_NOT_PERMITTED, write(3, hello, sizeof(hello)));
  TEST_ASSERT_FALSE(ble->active());
  ble->outputSubscribed_ = true;
  TEST_ASSERT_EQUAL(0, write(3, hello, sizeof(hello)));
  TEST_ASSERT_TRUE(ble->active());
  TEST_ASSERT_EQUAL(32, ble->txCredit_);
}

void test_queue_full_write_is_rejected_without_partial_acceptance() {
  const uint8_t first[]{0xC0, 0x0E, 0xDB, 0xDC};
  ble->ownerActive_ = true;
  ble->rxHead_ = 2;
  ble->rxUsed_ = BleKiss::QUEUE_SIZE - sizeof(first);
  TEST_ASSERT_EQUAL(0, write(1, first, sizeof(first)));
  TEST_ASSERT_EQUAL(BleKiss::QUEUE_SIZE, ble->rxUsed_);
  TEST_ASSERT_EQUAL_HEX8(0xC0, ble->rxQueue_[BleKiss::QUEUE_SIZE - 2]);
  TEST_ASSERT_EQUAL_HEX8(0xDC, ble->rxQueue_[1]);
  TEST_ASSERT_EQUAL(BLE_ATT_ERR_INSUFFICIENT_RES, write(1, first, 1));
  TEST_ASSERT_EQUAL(BleKiss::QUEUE_SIZE, ble->rxUsed_);
}

void test_credit_limits_and_invalid_messages() {
  const uint8_t hello[]{1, 1, 0, 16, 0, 0, 0, 0};
  const uint8_t grant[]{1, 2, 1, 0, 0, 0, 0, 0};
  const uint8_t reserved[]{1, 1, 32, 0, 1, 0, 0, 0};
  TEST_ASSERT_EQUAL(0, write(3, hello, sizeof(hello)));
  TEST_ASSERT_EQUAL(4096, ble->txCredit_);
  TEST_ASSERT_EQUAL(BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN, write(3, grant, sizeof(grant)));
  TEST_ASSERT_EQUAL(4096, ble->txCredit_);
  TEST_ASSERT_EQUAL(BLE_ATT_ERR_INVALID_PDU, write(3, reserved, sizeof(reserved)));
  TEST_ASSERT_EQUAL(BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN, write(3, hello, sizeof(hello) - 1));
  ble->txCredit_ = 4095;
  TEST_ASSERT_EQUAL(0, write(3, grant, sizeof(grant)));
  TEST_ASSERT_EQUAL(4096, ble->txCredit_);
}

void test_busy_host_and_unsupported_version() {
  const uint8_t hello[]{1, 1, 32, 0, 0, 0, 0, 0};
  const uint8_t future[]{2, 1, 32, 0, 0, 0, 0, 0};
  ble->allowClient_ = false;
  ble->busyReason_ = 3;
  TEST_ASSERT_EQUAL(0, write(3, hello, sizeof(hello)));
  TEST_ASSERT_FALSE(ble->active());
  TEST_ASSERT_EQUAL(2, ble->statusState_);
  TEST_ASSERT_EQUAL(3, ble->statusReason_);
  TEST_ASSERT_TRUE(ble->disconnectAfterIndication_);
  TEST_ASSERT_EQUAL(0, write(3, future, sizeof(future)));
  TEST_ASSERT_EQUAL(1, ble->pendingError_);
  TEST_ASSERT_EQUAL(4, ble->statusReason_);
}

void test_indication_send_is_not_confirmation() {
  ble->indicationPending_ = true;
  ble->statusPending_ = true;
  ble->controlIndication_ = BleKiss::ControlIndication::Status;
  ble_gap_event event{};
  event.type = BLE_GAP_EVENT_NOTIFY_TX;
  event.notify_tx.conn_handle = ble->connId_;
  event.notify_tx.attr_handle = ble->controlHandle_;
  event.notify_tx.indication = 1;
  event.notify_tx.status = 0;
  ble->onGapEvent(&event);
  TEST_ASSERT_TRUE(ble->indicationPending_);
  TEST_ASSERT_TRUE(ble->statusPending_);
  event.notify_tx.status = BLE_HS_EBUSY;
  ble->onGapEvent(&event);
  TEST_ASSERT_FALSE(ble->closePending_);
  TEST_ASSERT_TRUE(ble->statusPending_);
  event.notify_tx.status = BLE_HS_EDONE;
  ble->onGapEvent(&event);
  TEST_ASSERT_FALSE(ble->indicationPending_);
  TEST_ASSERT_FALSE(ble->statusPending_);
}

void test_failed_confirmation_and_disconnect_clear_link() {
  ble->ownerActive_ = true;
  ble->rxUsed_ = 20;
  ble->txUsed_ = 10;
  ble->txCredit_ = 32;
  ble->indicationPending_ = true;
  ble_gap_event event{};
  event.type = BLE_GAP_EVENT_NOTIFY_TX;
  event.notify_tx.conn_handle = ble->connId_;
  event.notify_tx.attr_handle = ble->outputHandle_;
  event.notify_tx.indication = 1;
  event.notify_tx.status = BLE_HS_ETIMEOUT;
  ble->onGapEvent(&event);
  TEST_ASSERT_TRUE(ble->closePending_);
  event = {};
  event.type = BLE_GAP_EVENT_DISCONNECT;
  event.disconnect.conn.conn_handle = ble->connId_;
  ble->onGapEvent(&event);
  TEST_ASSERT_FALSE(ble->active());
  TEST_ASSERT_EQUAL(0, ble->rxUsed_);
  TEST_ASSERT_EQUAL(0, ble->txUsed_);
  TEST_ASSERT_EQUAL(0, ble->txCredit_);
  TEST_ASSERT_TRUE(ble->resetDecoderPending_);
}

void test_control_read_preserves_gpng_status_shape() {
  ble->rxUsed_ = 0x123;
  ble->statusState_ = 1;
  ble_gatt_access_ctxt context{};
  context.op = BLE_GATT_ACCESS_OP_READ_CHR;
  context.om = ble_hs_mbuf_att_pkt();
  TEST_ASSERT_NOT_NULL(context.om);
  const int result = ble->onAccess(ble->connId_, ble->controlHandle_, &context);
  uint8_t value[8]{};
  const size_t len = OS_MBUF_PKTLEN(context.om);
  const int copied = os_mbuf_copydata(context.om, 0, sizeof(value), value);
  os_mbuf_free_chain(context.om);
  const uint8_t expected[]{1, 0x81, 0xDD, 0x0E, 1, 0, 0, 0};
  TEST_ASSERT_EQUAL(0, result);
  TEST_ASSERT_EQUAL(8, len);
  TEST_ASSERT_EQUAL(0, copied);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, value, sizeof(expected));
}

void test_losing_indication_subscription_closes_owner() {
  ble->ownerActive_ = true;
  ble_gap_event event{};
  event.type = BLE_GAP_EVENT_SUBSCRIBE;
  event.subscribe.conn_handle = ble->connId_;
  event.subscribe.attr_handle = ble->controlHandle_;
  event.subscribe.cur_indicate = 0;
  ble->onGapEvent(&event);
  TEST_ASSERT_FALSE(ble->controlSubscribed_);
  TEST_ASSERT_TRUE(ble->closePending_);
}

void test_clear_identity_bond_while_advertising() {
  ble_store_value_sec peer{};
  peer.peer_addr.type = BLE_ADDR_PUBLIC;
  const uint8_t address[]{0x02, 0x04, 0x06, 0x08, 0x0A, 0x0C};
  memcpy(peer.peer_addr.val, address, sizeof(address));
  const int removed = ble_gap_unpair(&peer.peer_addr);
  TEST_ASSERT_TRUE(removed == 0 || removed == BLE_HS_ENOENT);
  if (NimBLEDevice::getNumBonds() != 0) {
    TEST_IGNORE_MESSAGE("Clear existing client bonds explicitly before testing deletion");
  }
  peer.irk_present = 1;
  memset(peer.irk, 0x55, sizeof(peer.irk));
  TEST_ASSERT_EQUAL(0, ble_store_write_our_sec(&peer));
  TEST_ASSERT_EQUAL(0, ble_store_write_peer_sec(&peer));
  TEST_ASSERT_GREATER_THAN(0, NimBLEDevice::getNumBonds());
  ble->connected_ = false;
  ble->started_ = true;
  ble->serviceReady_ = true;
  ble->requestedEnabled_ = true;
  ble->maybeStartAdvertising();
  TEST_ASSERT_TRUE(ble_gap_adv_active());
  TEST_ASSERT_TRUE(ble->clearBonds());
  TEST_ASSERT_EQUAL(0, NimBLEDevice::getNumBonds());
  TEST_ASSERT_TRUE(ble_gap_adv_active());
  TEST_ASSERT_EQUAL(0, ble_gap_adv_stop());
}

void test_gap_gatt_and_kiss_services_are_registered() {
  const ble_uuid16_t gap = BLE_UUID16_INIT(0x1800);
  const ble_uuid16_t gatt = BLE_UUID16_INIT(0x1801);
  uint16_t gapHandle = 0, gattHandle = 0, kissHandle = 0;
  TEST_ASSERT_EQUAL(0, ble_gatts_find_svc(&gap.u, &gapHandle));
  TEST_ASSERT_EQUAL(0, ble_gatts_find_svc(&gatt.u, &gattHandle));
  TEST_ASSERT_EQUAL(0, ble_gatts_find_svc(service->services_[0].uuid, &kissHandle));
  TEST_ASSERT_NOT_EQUAL(gapHandle, gattHandle);
  TEST_ASSERT_NOT_EQUAL(gattHandle, kissHandle);
}

void test_disconnect_already_in_progress_is_not_retried() {
  interceptTerminate = true;
  terminateCalls = 0;
  ble->started_ = true;
  ble->ownerActive_ = true;
  ble->closePending_ = true;
  ble->loop(true, 0);
  TEST_ASSERT_FALSE(ble->closePending_);
  ble->loop(true, 0);
  TEST_ASSERT_EQUAL(1, terminateCalls);
}
}

extern "C" int __real_ble_gap_terminate(uint16_t conn, uint8_t reason);
extern "C" int __wrap_ble_gap_terminate(uint16_t conn, uint8_t reason) {
  if (interceptTerminate) {
    ++terminateCalls;
    return BLE_HS_EALREADY;
  }
  return __real_ble_gap_terminate(conn, reason);
}

void setUp() {
  ble = new BleKiss;
  TEST_ASSERT_NOT_NULL(ble);
  ble->connId_ = 42;
  ble->inputHandle_ = 1;
  ble->outputHandle_ = 2;
  ble->controlHandle_ = 3;
  ble->connected_ = true;
  ble->authenticated_ = true;
  ble->outputSubscribed_ = true;
  ble->controlSubscribed_ = true;
  ble->allowClient_ = true;
  ble->resetBonds_ = false;
}

void tearDown() {
  interceptTerminate = false;
  delete ble;
  ble = nullptr;
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  UNITY_BEGIN();
  service = new BleKiss;
  TEST_ASSERT_NOT_NULL(service);
  // Start the backend fixture without modifying this board's stored passkey or bonds.
  memcpy(service->passkey_, "725163", sizeof(service->passkey_));
  service->resetBonds_ = false;
  TEST_ASSERT_TRUE(service->start());
  RUN_TEST(test_custom_passkey_required_before_start);
  RUN_TEST(test_authentication_and_subscription_required);
  RUN_TEST(test_queue_full_write_is_rejected_without_partial_acceptance);
  RUN_TEST(test_credit_limits_and_invalid_messages);
  RUN_TEST(test_busy_host_and_unsupported_version);
  RUN_TEST(test_indication_send_is_not_confirmation);
  RUN_TEST(test_failed_confirmation_and_disconnect_clear_link);
  RUN_TEST(test_control_read_preserves_gpng_status_shape);
  RUN_TEST(test_losing_indication_subscription_closes_owner);
  RUN_TEST(test_clear_identity_bond_while_advertising);
  RUN_TEST(test_gap_gatt_and_kiss_services_are_registered);
  RUN_TEST(test_disconnect_already_in_progress_is_not_retried);
  UNITY_END();
}

void loop() {
  delay(1000);
}
