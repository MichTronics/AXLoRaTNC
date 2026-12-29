#include "native/Arduino.h"
#include "native/Preferences.h"
#include <cassert>
#include <iostream>
#include "ax25/ax25_fcs.h"
#include "tnc/tnc.h"
#include "radio/lora_driver.h"
#include "tnc/ded_protocol.h"
#include "variant/sensecap_solar_power.h"

using namespace axlora;

namespace axlora::tnc {
#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)
extern bool testBleActive;
extern bool testBleActivateAfterCheck;
extern std::vector<uint8_t> testBleOutput;
#endif
struct TncTestAccess {
  static void hostmode(Tnc& modem) {
    modem.serialMode_ = SerialMode::Wa8ded;
    modem.dedHostMode_ = true;
    modem.dedTxEnabled_ = false;
  }
  static void command(Tnc& modem, uint8_t channel, const char* text) {
    modem.handleDedHostFrame(channel, 1, reinterpret_cast<const uint8_t*>(text), strlen(text));
  }
  static void receive(Tnc& modem) { modem.serviceRadio(); }
  static void status(Tnc& modem) { modem.checkLinkStatusEvents(); }
  static void byte(Tnc& modem, uint8_t byte) { modem.serviceWa8dedHost(byte); }
  static void loopback(Tnc& modem) { modem.serviceLoopbackTx(); }
  static void terminalLine(Tnc& modem, uint8_t channel, const char* text) {
    modem.dedSelectedChannel_ = channel;
    modem.handleDedTerminalLine(text, false);
  }
  static void clearEvents(Tnc& modem) { modem.dedEvents_.clear(); }
  static bool enqueue(Tnc& modem, uint8_t channel, uint8_t code, const uint8_t* data, size_t len) {
    return modem.enqueueDedEvent(channel, code, data, len);
  }
  static void kiss(Tnc& modem, const ax25::KissFrame& frame) { modem.handleKiss(frame); }
  static void kissTcp(Tnc& modem, const ax25::KissFrame& frame) {
    modem.handleKiss(frame, KissSource::Tcp);
  }
  static void controlBle(Tnc& modem, const ax25::KissFrame& frame) {
    modem.handleKiss(frame, KissSource::Ble);
  }
  static void enableTransmit(Tnc& modem) { modem.dedTxEnabled_ = true; }
  static ax25::LinkLayer& link(Tnc& modem, uint8_t channel) { return modem.channels_[channel].link; }
  static void kissMode(Tnc& m) { m.serialMode_ = SerialMode::Kiss; m.dedTxEnabled_ = true; }
  static size_t depth(Tnc& m) { return m.rawTxQueue_.size(); }
  static size_t capacity(Tnc& m) { return m.rawTxQueue_.capacity(); }
  static bool held(Tnc& m) { return m.kissHeld_; }
  static uint64_t airtime(Tnc& m) { return m.dutyWindow_.usage(m.dutyNowMs(), m.dutyCyclePpm_).usedUs; }
  static void rawService(Tnc& modem) { modem.serviceRawTx(true); }
#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)
  static void finishRaw(Tnc& modem, const uint8_t* data, size_t len, radio::Result result) {
    assert(len <= sizeof(modem.activeTx_.data));
    memcpy(modem.activeTx_.data, data, len);
    modem.activeTx_.len = len;
    modem.activeTx_.chIdx = 0xff;
    modem.finishRawTx(result);
  }
#endif
  static void fullDuplex(Tnc& modem) { modem.kissParams_.fullDuplex = 1; }
  static bool raw(Tnc& modem, const uint8_t* data, size_t len) {
    return modem.enqueueRawTx(data, len, 0);
  }
  static bool popRawBytes(Tnc& modem, std::vector<uint8_t>& bytes) {
    Tnc::PendingRawTx tx{};
    if (!modem.rawTxQueue_.pop(tx)) return false;
    bytes.assign(tx.data, tx.data + tx.len);
    return true;
  }
  static void console(Tnc& modem, char* text) { modem.handleConsoleLine(text); }
  static void heard(Tnc& modem, const ax25::Frame& frame) { modem.observeHeard(frame, -90, 8); }
  static void fillControlRoutes(Tnc& modem) {
    for (auto& heard : modem.mheard_) if (heard.active) heard.frames = UINT32_MAX;
    for (uint8_t i = 0; i < modem.mailbox_.maxMessages(); ++i) {
      assert(modem.mailbox_.post("LONGDX-15", "LONGDX-15", "Test message"));
    }
    for (auto& route : modem.netromRoutes_) {
      route.active = true;
      strcpy(route.alias, "LONGDX");
      assert(ax25::parseAddress("LONGDX-15", route.node));
      assert(ax25::parseAddress("LONGDX-15", route.heardFrom));
      route.quality = 255;
    }
  }
  static void updateUptime(Tnc& modem) { modem.updateUptime(); }
#if !defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  static void nodeLine(Tnc& modem, const char* text) { modem.handleNodeLine(0, text); }
#endif
  static bool repeat(Tnc& modem, const ax25::Frame& frame) { return modem.maybeDigipeat(frame); }
  static bool popRaw(Tnc& modem, ax25::Frame& frame, bool priority = false) {
    Tnc::PendingRawTx tx{};
    auto& queue = priority ? modem.rawTxPriorityQueue_ : modem.rawTxQueue_;
    return queue.pop(tx) && ax25::decodeFrame(tx.data, tx.len, frame, true);
  }
#if defined(AXLORA_RELAY)
  static void relayResponses(Tnc& modem, uint8_t channel) { modem.serviceRelayResponses(channel); }
  static void input(Tnc& modem, uint8_t channel, const char* text) {
    modem.processNodeInput(channel, reinterpret_cast<const uint8_t*>(text), strlen(text));
  }
  static bool mheardPending(Tnc& modem, uint8_t channel) {
    return modem.channels_[channel].relayMheardPending;
  }
  static const char* manager(Tnc& modem) { return modem.manager_; }
  static ax25::LinkState state(Tnc& modem, uint8_t channel) {
    return modem.channels_[channel].link.state();
  }
  static void connectedInput(Tnc& modem, uint8_t channel, uint8_t nr, const char* text) {
    ax25::LinkLayer& link = modem.channels_[channel].link;
    ax25::Frame frame{};
    frame.source = link.peer();
    frame.destination = link.local();
    frame.command = true;
    frame.control = ax25::makeI(0, nr, false);
    frame.pid = ax25::PID_NO_LAYER3;
    frame.infoLen = strlen(text);
    assert(frame.infoLen <= sizeof(frame.info));
    memcpy(frame.info, text, frame.infoLen);
    uint8_t encoded[MAX_PACKET_BYTES]{};
    size_t length = 0;
    assert(ax25::encodeFrame(frame, encoded, sizeof(encoded), length, true));
    link.receive(encoded, length);
  }
  static void acknowledge(Tnc& modem, uint8_t channel, uint8_t& next) {
    ax25::LinkLayer& link = modem.channels_[channel].link;
    const uint8_t count = link.outstandingFrameCount();
    if (count == 0) return;
    next = static_cast<uint8_t>((next + count) & 7);
    ax25::Frame frame{};
    frame.source = link.peer();
    frame.destination = link.local();
    frame.command = false;
    frame.control = ax25::makeS(ax25::SFrameType::RR, next, false);
    uint8_t encoded[MAX_PACKET_BYTES]{};
    size_t length = 0;
    assert(ax25::encodeFrame(frame, encoded, sizeof(encoded), length, true));
    link.receive(encoded, length);
  }
  static bool relayDrained(Tnc& modem, uint8_t channel) {
    const auto& cs = modem.channels_[channel];
    return !cs.relayMheardPending && cs.link.connectedQueueSize() == 0 &&
           cs.link.outstandingFrameCount() == 0;
  }
#endif
};
}

#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
namespace axlora::variant {
bool testBatteryAvailable = true;
uint16_t testBatteryMillivolts = 3975;
bool readBatteryMillivolts(uint16_t& millivolts) {
  if (!testBatteryAvailable) return false;
  millivolts = testBatteryMillivolts;
  return true;
}
}
#endif

namespace axlora::util {
bool logEnabled() { return false; }
void setLogEnabled(bool) {}
}

namespace axlora::radio {
class TestRadio : public Driver {
 public:
  std::deque<RxPacket> packets;
  std::vector<ax25::Frame> transmitted;
  unsigned frequencyUpdates = 0;
  Result init() override { return Result::Ok; }
  Result startResult = Result::Ok, pollResult = Result::Ok;
  Result pollTx() override { return pollResult; }
  Result send(const uint8_t* data, size_t len) override {
    if (startResult != Result::Ok && startResult != Result::InProgress) return startResult;
    ax25::Frame frame{};
    assert(ax25::decodeFrame(data, len, frame, true));
    transmitted.push_back(frame);
    return startResult;
  }
  Result receive(RxPacket& packet) override {
    if (packets.empty()) return Result::NoPacket;
    packet = packets.front(); packets.pop_front(); return Result::Ok;
  }
  Result setFrequency(float) override { ++frequencyUpdates; return Result::Ok; }
  Result setFrequencyCorrection(float) override { return Result::Ok; }
  Result setPower(int8_t) override { return Result::Ok; }
  Result setSpreadingFactor(uint8_t) override { return Result::Ok; }
  Result setBandwidth(float) override { return Result::Ok; }
  Result setCodingRate(uint8_t) override { return Result::Ok; }
  uint32_t testAirtimeUs = 103000;
  size_t estimatedLen = 0;
  uint32_t airtimeUs(size_t len) override { estimatedLen = len; return testAirtimeUs; }
  float getRSSI() override { return 0; }
  float getSNR() override { return 0; }
  void sleep() override {}
  void standby() override {}
} testRadio;
Driver& driver() { return testRadio; }
Stats& stats() { static Stats value; return value; }
const char* resultName(Result) { return "TEST"; }
}

static tnc::Tnc modem;

std::vector<uint8_t> command(uint8_t channel, const char* text) {
  Serial.output.clear();
  tnc::TncTestAccess::command(modem, channel, text);
  return Serial.output;
}

void reply(uint8_t channel, const char* text, uint8_t code, const char* payload = nullptr) {
  std::vector<uint8_t> expected{channel, code};
  if (payload != nullptr) {
    expected.insert(expected.end(), payload, payload + strlen(payload));
    expected.push_back(0);
  }
  const auto actual = command(channel, text);
  if (actual != expected) {
    std::cerr << "Unexpected reply to ch" << unsigned(channel) << " " << text << "\n";
    for (uint8_t byte : actual) std::cerr << unsigned(byte) << " ";
    std::cerr << "\n";
    std::abort();
  }
}

void inject(const ax25::Frame& frame) {
  radio::RxPacket packet{};
  assert(ax25::encodeFrame(frame, packet.data, sizeof(packet.data), packet.len, true));
  radio::testRadio.packets.push_back(packet);
  testMillis += 200;
  tnc::TncTestAccess::receive(modem);
}

void testCommands() {
  reply(0, "F500", 0);
  reply(0, "F", 1, "500");
  reply(1, "F1200", 0);
  reply(1, "F", 1, "1200");
  reply(2, "F", 1, "500");
  reply(0, "F", 1, "500");
  reply(1, "N7", 0); reply(1, "N", 1, "7"); reply(2, "N", 1, "20");
  reply(1, "O1", 0); reply(1, "O", 1, "1"); reply(2, "O", 1, "3");
  reply(0, "@T2 150", 0); reply(0, "@T2", 1, "150");
  reply(0, "@T3 18000", 0); reply(0, "@T3", 1, "18000");
  reply(0, "@V0", 0); reply(0, "@V", 1, "0");
  reply(0, "@D1", 0); reply(0, "@D", 1, "1");
  reply(0, "@D0", 0);
  reply(0, "@I256", 0); reply(0, "@I", 1, "256");
  reply(0, "@H2", 0); reply(0, "@H", 1, "2");
  reply(0, "@N9600", 0); reply(0, "@N", 1, "9600");
  reply(0, "@O19200", 0); reply(0, "@O", 1, "19200");
  reply(0, "@U1", 0); reply(0, "@U", 1, "1");
  reply(0, "@F1", 0); reply(0, "@F", 1, "1");
  reply(0, "JHOST", 1, "1");
  reply(0, "Y8", 0); reply(0, "Y", 1, "8 (0)");
  reply(0, "U1Away!", 0); reply(0, "U", 1, "1 Away!");
  reply(0, "U0", 0); reply(0, "U", 1, "0 Away!");
  reply(0, "C CQ N1DIG N2DIG", 0);
  reply(0, "C", 1, "CQ via N1DIG N2DIG");
  assert(Preferences::values.at("axloratnc:d_upath").text == "N1DIG N2DIG");
  reply(0, "F0", 2, "INVALID VALUE: 0");
  reply(0, "@I257", 2, "INVALID VALUE: 257");
  reply(0, "@N1234", 2, "INVALID VALUE: 1234");
  reply(0, "U1", 0);
  std::string oversized = "U1 " + std::string(73, 'x');
  reply(0, oversized.c_str(), 2, "MESSAGE TOO LONG");
  reply(0, "U0", 0);
  reply(1, "C", 1, "CHANNEL NOT CONNECTED");
  reply(1, "D", 1, "CHANNEL NOT CONNECTED");
  reply(0, "H", 2, "INVALID COMMAND: H");
  reply(0, "S", 2, "INVALID COMMAND: S");
  reply(0, "@S", 2, "INVALID EXTENDED COMMAND: S");
  reply(11, "I", 2, "INVALID CHANNEL NUMBER");
  reply(11, "G", 2, "INVALID CHANNEL NUMBER");
  reply(0, "A2", 2, "INVALID VALUE: 2");
  reply(0, "T65", 2, "INVALID VALUE: 65");
  reply(0, "G2", 2, "INVALID VALUE: 2");
  reply(0, "M IUN", 2, "INVALID PARAMETER");
  reply(0, "K 28.02.24", 0); reply(0, "K 23:59:59", 0); reply(0, "K2", 0);
  testMillis += 2000;
  reply(0, "K", 1, "2 29.02.24 00:00:01");
  reply(0, "K 31.02.24", 2, "INVALID PARAMETER");
  reply(0, "K0", 0);
}

void testUnprotoPersistence() {
  const auto checkAfterRestart = [](const char* route) {
    tnc::Tnc restarted;
    restarted.begin("N1LOC");
    tnc::TncTestAccess::hostmode(restarted);
    Serial.output.clear();
    tnc::TncTestAccess::command(restarted, 0, "C");
    std::vector<uint8_t> expected{0, 1};
    expected.insert(expected.end(), route, route + strlen(route) + 1);
    assert(Serial.output == expected);
  };

  reply(0, "C APRS-3 via N1ABCX-15,N2ABCX-15,N3ABCX-15,N4ABCX-15,N5ABCX-15,N6ABCX-15", 0);
  assert(Preferences::values.at("axloratnc:d_uproto").text == "APRS-3");
  checkAfterRestart("APRS-3 via N1ABCX-15 N2ABCX-15 N3ABCX-15 N4ABCX-15 N5ABCX-15 N6ABCX-15");
  reply(0, "@V0", 0);
  reply(0, "C CQ via DIGI-2", 0);
  checkAfterRestart("CQ via DIGI-2");
  reply(0, "C CQ", 0);
  assert(Preferences::values.at("axloratnc:d_upath").text.empty());
  checkAfterRestart("CQ");
  reply(0, "@V1", 0);
}

void testMonitorAndPolling() {
  tnc::TncTestAccess::clearEvents(modem);
  reply(0, "M IUSC + N1SRC", 0);
  reply(0, "M", 1, "IUSC + N1SRC");
  ax25::Frame frame{};
  ax25::parseAddress("N1SRC-3", frame.source);
  ax25::parseAddress("CQ", frame.destination);
  frame.infoLen = 3; memcpy(frame.info, "\0\xC0\xDB", 3);
  inject(frame);
  reply(0, "L", 1, "0 1");
  assert(command(255, "G") == std::vector<uint8_t>({255, 1, 1, 0}));
  reply(0, "G1", 0);
  reply(0, "G 0", 5, "fm N1SRC-3 to CQ ctl UI^ pid F0");
  reply(0, "L", 1, "0 0");
  assert(command(0, "G0") == std::vector<uint8_t>({0, 6, 2, 0, 0xC0, 0xDB}));
  reply(0, "G", 0);
  reply(255, "G", 1, "");
  frame.control = ax25::makeS(ax25::SFrameType::RR, 3, false);
  frame.command = false; frame.infoLen = 0;
  inject(frame);
  reply(0, "G0", 4, "fm N1SRC-3 to CQ ctl RR3v");
  frame.control = ax25::makeI(2, 4, true); frame.command = true;
  char header[160]{};
  tnc::ded::monitorHeader(frame, header, sizeof(header));
  assert(strcmp(header, "fm N1SRC-3 to CQ ctl I42+ pid F0") == 0);
  reply(0, "M U -", 0);
  frame.control = ax25::makeU(ax25::UFrameType::SABM, true);
  inject(frame); reply(0, "G", 0);
  reply(0, "M S", 0); inject(frame);
  reply(0, "G0", 4, "fm N1SRC-3 to CQ ctl SABM+");
  tnc::TncTestAccess::clearEvents(modem);
  const uint8_t byte = 42;
  assert(tnc::TncTestAccess::enqueue(modem, 1, 7, &byte, 1));
  assert(tnc::TncTestAccess::enqueue(modem, 2, 7, &byte, 1));
  assert(tnc::TncTestAccess::enqueue(modem, 1, 3, reinterpret_cast<const uint8_t*>("status"), 6));
  reply(1, "G1", 3, "status");
  assert(command(1, "G0") == std::vector<uint8_t>({1, 7, 0, 42}));
  assert(command(2, "G0") == std::vector<uint8_t>({2, 7, 0, 42}));
}

void testChannelsAndMaximumPayload() {
  tnc::TncTestAccess::clearEvents(modem);
  reply(0, "M N", 0);
  ax25::Frame frame{};
  ax25::parseAddress("N1LOC", frame.destination);
  ax25::parseAddress("N1PEER", frame.source);
  ax25::parseAddress("N1DIG", frame.repeaters[0]);
  frame.repeaterCount = 1;
  frame.control = ax25::makeU(ax25::UFrameType::SABM, true);
  inject(frame);
  tnc::TncTestAccess::status(modem);
  reply(1, "G1", 3, "(1) CONNECTED to N1PEER via N1DIG");
  reply(1, "L", 1, "0 0 0 0 0 4");
  reply(0, "F600", 0); reply(1, "F", 1, "1200");
  inject(frame);
  tnc::TncTestAccess::status(modem);
  reply(1, "G1", 3, "(1) LINK RESET fm N1PEER via N1DIG");
  frame.control = ax25::makeI(0, 0, true);
  frame.infoLen = 256;
  for (size_t i = 0; i < frame.infoLen; ++i) frame.info[i] = static_cast<uint8_t>(i);
  inject(frame);
  reply(1, "L", 1, "0 1 0 0 0 4");
  std::vector<uint8_t> expected{1, 7, 255};
  expected.insert(expected.end(), frame.info, frame.info + 256);
  assert(command(1, "G0") == expected);
  const uint8_t data = 7;
  for (size_t i = 0; i < 32; ++i)
    assert(tnc::TncTestAccess::enqueue(modem, 2, 7, &data, 1));
  frame.control = ax25::makeU(ax25::UFrameType::DM, true);
  frame.infoLen = 0;
  inject(frame);
  tnc::TncTestAccess::status(modem);
  assert(command(2, "G0") == std::vector<uint8_t>({2, 7, 0, data}));
  tnc::TncTestAccess::status(modem);
  reply(1, "G1", 3, "(1) DISCONNECTED fm N1PEER via N1DIG");
  reply(1, "F", 1, "600");
  reply(0, "F500", 0);
  reply(1, "N", 1, "20");
  reply(1, "O", 1, "3");
  tnc::TncTestAccess::clearEvents(modem);
  Serial.output.clear();
  for (uint8_t byte : {uint8_t(1), uint8_t(0), uint8_t(255)})
    tnc::TncTestAccess::byte(modem, byte);
  for (unsigned i = 0; i < 256; ++i)
    tnc::TncTestAccess::byte(modem, static_cast<uint8_t>(i));
  assert(Serial.output == std::vector<uint8_t>({1, 0}));
}

void testIncomingConnectText() {
  reply(0, "C CQ", 0);
  reply(0, "U1 Welcome!", 0);
  reply(1, "C N1LOC", 0);
  tnc::TncTestAccess::status(modem);
  tnc::TncTestAccess::loopback(modem);
  tnc::TncTestAccess::status(modem);
  tnc::TncTestAccess::status(modem);
  tnc::TncTestAccess::loopback(modem);
  const auto received = command(1, "G0");
  const char text[] = "Welcome!\r";
  std::vector<uint8_t> expected{1, 7, sizeof(text) - 2};
  expected.insert(expected.end(), text, text + sizeof(text) - 1);
  assert(received == expected);
  reply(2, "G0", 0);
  tnc::TncTestAccess::terminalLine(modem, 1, "hi");
  tnc::TncTestAccess::loopback(modem);
  assert(command(2, "G0") == std::vector<uint8_t>({2, 7, 2, 'h', 'i', '\r'}));
  reply(0, "U0", 0);
}

struct Receiver {
  bool ready = false;
  std::vector<ax25::Frame> sent;
  std::vector<uint8_t> received;
};
bool captureTx(const uint8_t* data, size_t len, void* context) {
  ax25::Frame frame{};
  assert(ax25::decodeFrame(data, len, frame, true));
  static_cast<Receiver*>(context)->sent.push_back(frame);
  return true;
}
bool captureData(const uint8_t* data, size_t len, bool, void* context) {
  auto& receiver = *static_cast<Receiver*>(context);
  if (!receiver.ready) return false;
  receiver.received.insert(receiver.received.end(), data, data + len);
  return true;
}
bool receiverReady(void* context) { return static_cast<Receiver*>(context)->ready; }

struct LinkFixture {
  ax25::LinkLayer link;
  ax25::L2Config config{};
  ax25::Frame incoming{};
  Receiver receiver;

  LinkFixture() {
    testMillis = 0;
    assert(ax25::parseAddress("N1LOC", config.local));
    assert(ax25::parseAddress("N1PEER", incoming.source));
    incoming.destination = config.local;
    config.t1Ms = 100;
    config.t2Ms = 20;
    config.t3Ms = 1000;
    config.t4Ms = 500;
    config.n2 = 9;
    receiver.ready = true;
    link.begin(config, captureTx, captureData, &receiver, receiverReady);
  }
  void deliver() {
    uint8_t bytes[MAX_PACKET_BYTES]{};
    size_t len = 0;
    assert(ax25::encodeFrame(incoming, bytes, sizeof(bytes), len, true));
    link.receive(bytes, len);
  }
  void receiveU(ax25::UFrameType type) {
    incoming.command = type == ax25::UFrameType::SABM;
    incoming.control = ax25::makeU(type, true);
    incoming.infoLen = 0;
    deliver();
  }
  void receiveS(ax25::SFrameType type, bool command, bool pf, uint8_t nr = 0) {
    incoming.command = command;
    incoming.control = ax25::makeS(type, nr, pf);
    incoming.infoLen = 0;
    deliver();
  }
  void advance(uint32_t ms) { testMillis += ms; link.loop(); }
};

void testLinkTimeouts() {
  {
    LinkFixture f;
    assert(f.link.connectTo(f.incoming.source));
    for (unsigned i = 0; i < 9; ++i) f.advance(f.config.t1Ms);
    assert(f.receiver.sent.size() == 10);
    assert(f.link.state() == ax25::LinkState::Connecting);
    for (const auto& frame : f.receiver.sent)
      assert(ax25::uType(frame.control) == ax25::UFrameType::SABM);
    f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Disconnected);
    assert(f.receiver.sent.size() == 10);
  }
  {
    LinkFixture f;
    f.receiveU(ax25::UFrameType::SABM);
    assert(f.link.disconnect());
    for (unsigned i = 0; i < 9; ++i) f.advance(f.config.t1Ms);
    assert(f.receiver.sent.size() == 11);
    for (size_t i = 1; i < f.receiver.sent.size(); ++i)
      assert(ax25::uType(f.receiver.sent[i].control) == ax25::UFrameType::DISC);
    f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Disconnected);
  }
  {
    LinkFixture f;
    f.receiveU(ax25::UFrameType::SABM);
    for (unsigned i = 0; i < 4; ++i) {
      f.advance(200);
      f.receiveU(ax25::UFrameType::SABM);
      assert(ax25::uType(f.receiver.sent.back().control) == ax25::UFrameType::UA);
    }
    f.advance(200);
    assert(f.link.state() == ax25::LinkState::Recovery);
    assert(f.receiver.sent.back().command);
    assert(ax25::sType(f.receiver.sent.back().control) == ax25::SFrameType::RR);
    assert((f.receiver.sent.back().control & 0x10) != 0);
    for (unsigned i = 0; i < 9; ++i) {
      f.receiveU(ax25::UFrameType::SABM);
      assert(ax25::uType(f.receiver.sent.back().control) == ax25::UFrameType::UA);
      f.advance(f.config.t1Ms);
      assert(f.link.state() == ax25::LinkState::Recovery);
    }
    f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Disconnected);
  }
  {
    LinkFixture f;
    f.receiveU(ax25::UFrameType::SABM);
    f.advance(f.config.t3Ms);
    f.receiveS(ax25::SFrameType::RR, true, true);
    assert(f.link.state() == ax25::LinkState::Recovery);
    assert(!f.receiver.sent.back().command);
    assert((f.receiver.sent.back().control & 0x10) != 0);
    f.advance(f.config.t1Ms);
    f.receiveS(ax25::SFrameType::RR, false, true);
    assert(f.link.state() == ax25::LinkState::Connected);
    assert(f.link.retryCount() == 0);
    const size_t count = f.receiver.sent.size();
    f.advance(f.config.t1Ms);
    assert(f.receiver.sent.size() == count);
  }
  {
    LinkFixture f;
    f.receiveU(ax25::UFrameType::SABM);
    assert(f.link.sendConnected(reinterpret_cast<const uint8_t*>("hello"), 5));
    f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Recovery);
    f.receiveS(ax25::SFrameType::RR, false, false, 1);
    assert(f.link.outstandingFrameCount() == 0);
    assert(f.link.state() == ax25::LinkState::Recovery);
    f.advance(f.config.t1Ms);
    assert(f.receiver.sent.back().command);
    assert(ax25::kind(f.receiver.sent.back().control) == ax25::FrameKind::S);
    for (unsigned i = 0; i < 9; ++i) f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Disconnected);
  }
  {
    LinkFixture f;
    f.receiveU(ax25::UFrameType::SABM);
    assert(f.link.sendConnected(reinterpret_cast<const uint8_t*>("hello"), 5));
    f.advance(f.config.t1Ms);
    f.receiveU(ax25::UFrameType::SABM);
    assert(f.link.state() == ax25::LinkState::Recovery);
    for (unsigned i = 0; i < 9; ++i) {
      f.receiveU(ax25::UFrameType::SABM);
      f.advance(f.config.t1Ms);
    }
    assert(f.link.state() == ax25::LinkState::Disconnected);
  }
  {
    LinkFixture f;
    f.receiveU(ax25::UFrameType::SABM);
    f.receiveS(ax25::SFrameType::RNR, false, false);
    f.advance(f.config.t4Ms);
    assert(f.link.state() == ax25::LinkState::Recovery);
    assert(f.receiver.sent.back().command && (f.receiver.sent.back().control & 0x10));
    for (unsigned i = 0; i < 10; ++i) f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Disconnected);
  }
  {
    LinkFixture f;
    f.receiveU(ax25::UFrameType::SABM);
    assert(f.link.sendConnected(reinterpret_cast<const uint8_t*>("hello"), 5));
    f.receiveS(ax25::SFrameType::RNR, false, false);
    f.advance(f.config.t1Ms);
    f.receiveS(ax25::SFrameType::RNR, false, true);
    assert(f.link.state() == ax25::LinkState::Connected);
    f.receiveS(ax25::SFrameType::RR, false, false);
    assert(ax25::kind(f.receiver.sent.back().control) == ax25::FrameKind::I);
    f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Recovery);
  }
  {
    LinkFixture f;
    f.link.setRetryLimit(0);
    assert(f.link.connectTo(f.incoming.source));
    for (unsigned i = 0; i < 260; ++i) f.advance(f.config.t1Ms);
    assert(f.link.state() == ax25::LinkState::Connecting);
    assert(f.receiver.sent.size() == 261);
  }
}

void testQueuedLinkTimeouts() {
  testMillis = 0;
  static tnc::Tnc sender;
  sender.begin("N1LOC");
  tnc::TncTestAccess::enableTransmit(sender);
  tnc::TncTestAccess::fullDuplex(sender);
  auto& link = tnc::TncTestAccess::link(sender, 0);
  link.setTimers(100, 20, 1000, 500);
  link.setRetryLimit(1);
  radio::testRadio.transmitted.clear();
  assert(sender.connect(0, "N1PEER"));
  testMillis += 1000;
  link.loop();
  assert(link.state() == ax25::LinkState::Connecting);
  assert(link.retryCount() == 0);
  tnc::TncTestAccess::rawService(sender);
  assert(radio::testRadio.transmitted.size() == 1);
  assert(sender.sendUi("CQ", "other"));
  testMillis += 90;
  tnc::TncTestAccess::rawService(sender);
  assert(radio::testRadio.transmitted.size() == 2);
  testMillis += 10;
  link.loop();
  assert(link.retryCount() == 1);
  testMillis += 1000;
  link.loop();
  assert(link.state() == ax25::LinkState::Connecting);
  assert(link.retryCount() == 1);
  tnc::TncTestAccess::rawService(sender);
  assert(radio::testRadio.transmitted.size() == 3);
  testMillis += 100;
  link.loop();
  assert(link.state() == ax25::LinkState::Disconnected);

  assert(sender.connect(0, "N1PEER"));
  assert(sender.disconnect(0));
  tnc::TncTestAccess::rawService(sender);
  assert(radio::testRadio.transmitted.size() == 3);

  assert(sender.connect(0, "N1PEER"));
  tnc::TncTestAccess::rawService(sender);
  ax25::Frame response{};
  assert(ax25::parseAddress("N1PEER", response.source));
  response.destination = link.local();
  response.command = false;
  response.control = ax25::makeU(ax25::UFrameType::UA, true);
  uint8_t bytes[MAX_PACKET_BYTES]{};
  size_t len = 0;
  auto deliver = [&] {
    assert(ax25::encodeFrame(response, bytes, sizeof(bytes), len, true));
    link.receive(bytes, len);
  };
  deliver();
  assert(sender.sendConnected(0, "first"));
  assert(sender.sendConnected(0, "second"));
  testMillis += radio::DutyWindow::GAP_MS;  // Let the first I-frame leave after SABM.
  tnc::TncTestAccess::rawService(sender);
  response.control = ax25::makeS(ax25::SFrameType::RR, 1, false);
  deliver();
  testMillis += 1000;
  link.loop();
  assert(link.state() == ax25::LinkState::Connected);
  tnc::TncTestAccess::rawService(sender);
  testMillis += 100;
  link.loop();
  assert(link.state() == ax25::LinkState::Recovery);
  tnc::TncTestAccess::terminalLine(sender, 1, "queued");
  assert(link.connectedQueueSize() == 1);
}

void testReceiveBackpressure() {
  ax25::LinkLayer link;
  ax25::L2Config config{};
  ax25::parseAddress("N1LOC", config.local);
  Receiver receiver;
  link.begin(config, captureTx, captureData, &receiver, receiverReady);
  ax25::Frame incoming{};
  incoming.destination = config.local;
  ax25::parseAddress("N1PEER", incoming.source);
  auto deliver = [&] {
    uint8_t data[MAX_PACKET_BYTES]{}; size_t len = 0;
    assert(ax25::encodeFrame(incoming, data, sizeof(data), len, true));
    link.receive(data, len);
  };
  incoming.control = ax25::makeU(ax25::UFrameType::SABM, true); deliver();
  incoming.control = ax25::makeI(0, 0, true);
  incoming.infoLen = 3; memcpy(incoming.info, "abc", 3); deliver();
  assert(receiver.received.empty());
  assert(link.hostState() == 7);
  assert(ax25::sType(receiver.sent.back().control) == ax25::SFrameType::RNR);
  assert(ax25::nr(receiver.sent.back().control) == 0);
  receiver.ready = true; link.loop();
  assert(link.hostState() == 4);
  assert(ax25::sType(receiver.sent.back().control) == ax25::SFrameType::RR);
  assert(ax25::nr(receiver.sent.back().control) == 0);
  deliver();
  assert(receiver.received == std::vector<uint8_t>({'a', 'b', 'c'}));
  assert(ax25::nr(receiver.sent.back().control) == 1);
  deliver();
  assert(receiver.received.size() == 3);
  incoming.control = ax25::makeU(ax25::UFrameType::SABM, true);
  incoming.infoLen = 0;
  deliver();
  link.setIPollLength(4);
  assert(link.sendConnected(reinterpret_cast<const uint8_t*>("abc"), 3));
  testMillis += config.t1Ms + 1; link.loop();
  assert(link.hostState() == 6);
  assert(ax25::kind(receiver.sent.back().control) == ax25::FrameKind::I);
  assert((receiver.sent.back().control & 0x10) != 0);
  testMillis += config.t1Ms + 1; link.loop();
  testMillis += config.t1Ms + 1; link.loop();
  assert(ax25::kind(receiver.sent.back().control) == ax25::FrameKind::S);
  assert((receiver.sent.back().control & 0x10) != 0);
  deliver();
  link.setIPollLength(3);
  assert(link.sendConnected(reinterpret_cast<const uint8_t*>("abc"), 3));
  testMillis += config.t1Ms + 1; link.loop();
  assert(ax25::kind(receiver.sent.back().control) == ax25::FrameKind::S);
  assert((receiver.sent.back().control & 0x10) != 0);

  ax25::Address path{};
  ax25::parseAddress("N1DIG", path);
  link.setPath(&path, 1);
  ax25::Address uiPath{};
  ax25::parseAddress("N2DIG", uiPath);
  assert(link.sendUi(incoming.source, reinterpret_cast<const uint8_t*>("ui"), 2,
                     &uiPath, 1, true));
  assert(ax25::addressEquals(link.path()[0], path));
  assert(ax25::addressEquals(receiver.sent.back().repeaters[0], uiPath));
  assert((receiver.sent.back().control & 0x10) != 0);
  assert(link.sendUi(incoming.source, reinterpret_cast<const uint8_t*>("ui"), 2, &uiPath, 0));
  assert(receiver.sent.back().repeaterCount == 0);
  ax25::Address uiSource{};
  ax25::parseAddress("N2SRC", uiSource);
  assert(link.sendUi(incoming.source, reinterpret_cast<const uint8_t*>("ui"), 2,
                     &uiPath, 0, false, &uiSource));
  assert(ax25::addressEquals(receiver.sent.back().source, uiSource));
  assert(ax25::addressEquals(link.local(), config.local));
}

void testOversizedRadioFrames() {
  static tnc::Tnc sender;
  sender.begin("N1LOC");
  tnc::TncTestAccess::enableTransmit(sender);
  ax25::Frame frame{};
  assert(ax25::parseAddress("N1LOC", frame.source));
  assert(ax25::parseAddress("N1PEER", frame.destination));
  frame.control = ax25::makeI(3, 5, true);
  frame.infoLen = 237;
  memset(frame.info, 'x', sizeof(frame.info));
  ax25::KissFrame kiss{};
  assert(ax25::encodeFrame(frame, kiss.data, sizeof(kiss.data), kiss.len, false));
  std::vector<uint8_t> sent;
  tnc::TncTestAccess::kiss(sender, kiss);
  assert(tnc::TncTestAccess::popRawBytes(sender, sent));
  assert(sent.size() == MAX_LORA_PACKET_BYTES);
  assert(memcmp(sent.data(), kiss.data, kiss.len) == 0);
  assert(ax25::checkFcs(sent.data(), sent.size()));

  frame.repeaterCount = ax25::MAX_REPEATERS;
  for (auto& repeater : frame.repeaters) assert(ax25::parseAddress("N1DIG", repeater));
  frame.infoLen = 196;
  assert(ax25::encodeFrame(frame, kiss.data, sizeof(kiss.data), kiss.len, false));
  tnc::TncTestAccess::kiss(sender, kiss);
  assert(tnc::TncTestAccess::popRawBytes(sender, sent));
  assert(sent.size() <= MAX_LORA_PACKET_BYTES);
  assert(memcmp(sent.data(), kiss.data, 58) == 0);
  ax25::Frame decoded{};
  assert(ax25::decodeFrame(sent.data(), sent.size(), decoded, true));
  assert(decoded.control == frame.control);
  assert(std::string(reinterpret_cast<const char*>(decoded.info), decoded.infoLen) ==
         "\rAXLoRa: payload too large. Max payload 195 bytes, payload 196 bytes "
         "(packet 256 bytes, max 255).\r");

  uint8_t raw[MAX_PACKET_BYTES]{};
  size_t rawLen = 0;
  assert(ax25::encodeFrame(frame, raw, sizeof(raw), rawLen, true));
  assert(tnc::TncTestAccess::raw(sender, raw, rawLen));
  assert(tnc::TncTestAccess::popRawBytes(sender, sent));
  assert(ax25::decodeFrame(sent.data(), sent.size(), decoded, true));
  assert(decoded.control == frame.control && decoded.repeaterCount == frame.repeaterCount);
  raw[rawLen - 1] ^= 1;
  assert(!tnc::TncTestAccess::raw(sender, raw, rawLen));

  frame.control = ax25::makeU(ax25::UFrameType::UI, false);
  frame.repeaterCount = 0;
  frame.infoLen = 237;
  assert(ax25::encodeFrame(frame, kiss.data, sizeof(kiss.data), kiss.len, false));
  memmove(kiss.data + 17, kiss.data + 16, frame.infoLen);
  kiss.data[15] = ax25::PID_ESCAPE;
  kiss.data[16] = ax25::PID_NO_LAYER3;
  ++kiss.len;
  tnc::TncTestAccess::kiss(sender, kiss);
  assert(tnc::TncTestAccess::popRawBytes(sender, sent));
  assert(memcmp(sent.data(), kiss.data, 17) == 0);
  assert(ax25::decodeFrame(sent.data(), sent.size(), decoded, true));
  assert(std::string(reinterpret_cast<const char*>(decoded.info), decoded.infoLen) ==
         "\rAXLoRa: payload too large. Max payload 236 bytes, payload 237 bytes "
         "(packet 256 bytes, max 255).\r");

  frame.infoLen = 256;
  assert(ax25::encodeFrame(frame, kiss.data, sizeof(kiss.data), kiss.len, false));
  memset(kiss.data + kiss.len, 'z', sizeof(kiss.data) - kiss.len);
  kiss.len = sizeof(kiss.data);
  tnc::TncTestAccess::kiss(sender, kiss);
  assert(tnc::TncTestAccess::popRawBytes(sender, sent));
  assert(ax25::decodeFrame(sent.data(), sent.size(), decoded, true));
  assert(std::string(reinterpret_cast<const char*>(decoded.info), decoded.infoLen) ==
         "\rAXLoRa: payload too large. Max payload 237 bytes, payload 314 bytes "
         "(packet 332 bytes, max 255).\r");

  frame.control = ax25::makeU(ax25::UFrameType::TEST, false);
  assert(ax25::encodeFrame(frame, raw, sizeof(raw), rawLen, true));
  assert(!tnc::TncTestAccess::raw(sender, raw, rawLen));
  assert(!tnc::TncTestAccess::popRawBytes(sender, sent));
}

template<class Chip>
class TestLoRa : public radio::LoRaDriver<Chip> {
 public:
  using Result = radio::Result;
  TestLoRa() : radio::LoRaDriver<Chip>(0) {}
  Chip& chip() { return this->radio_; }
  bool tx = false;
  void setTransmitting(bool enabled) override { tx = enabled; }
  Result init() override { return this->armReceive(); }
  Result receive(radio::RxPacket&) override {
    return this->packetReady() ? Result::Ok : Result::NoPacket;
  }
  Result setFrequency(float) override { return Result::Ok; }
  Result setFrequencyCorrection(float) override { return Result::Ok; }
  Result setPower(int8_t) override { return Result::Ok; }
  Result setSpreadingFactor(uint8_t) override { return Result::Ok; }
  Result setBandwidth(float) override { return Result::Ok; }
  Result setCodingRate(uint8_t) override { return Result::Ok; }
  uint32_t airtimeUs(size_t len) override { return chip().getTimeOnAir(len); }
  float getRSSI() override { return 0; }
  float getSNR() override { return 0; }
  void standby() override {}
};

void testRadioModes() {
  using radio::Result;
  TestLoRa<SX1262> modem;
  auto& chip = modem.chip();
  testMillis = UINT32_MAX - 30;
  assert(modem.init() == Result::Ok);
  uint8_t packet[10]{};
  auto send = [&] { return modem.send(packet, sizeof(packet)); };
  chip.irq = RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED;
  assert(send() == Result::Busy);
  testMillis += 40;
  assert(send() == Result::Busy);
  chip.irq = RADIOLIB_SX126X_IRQ_HEADER_VALID;
  assert(send() == Result::Busy);
  testMillis += 400;
  assert(send() == Result::Busy);
  testMillis += 500; // a stale detection must expire
  chip.stage = -1;
  assert(send() == Result::StartFailed && !modem.tx);
  chip.stage = 0;
  assert(send() == Result::InProgress && modem.tx);
  assert(modem.pollTx() == Result::InProgress);
  testDio = true;
  chip.irq = RADIOLIB_SX126X_IRQ_RX_DONE;
  assert(modem.pollTx() == Result::InProgress); // wrong IRQ
  chip.irq = RADIOLIB_SX126X_IRQ_TX_DONE;
  chip.restart = -1;
  assert(modem.pollTx() == Result::Ok && !modem.tx);
  assert(send() == Result::Busy && chip.finishes == 1);
  assert(radio::stats().rxRestartFailures == 1);
  radio::RxPacket rx{};
  chip.restart = 0;
  testMillis += 50;
  modem.receive(rx);
  assert(radio::stats().rxRecoveries == 1 && chip.finishes == 1);
  assert(send() == Result::InProgress);
  testMillis += 300;
  assert(modem.pollTx() == Result::HardwareError && !modem.tx);
  assert(radio::stats().txTimeouts == 1);
  chip.launch = -1;
  chip.restart = -1;
  assert(send() == Result::HardwareError && !modem.tx);
  for (int i = 0; i < 3; ++i) {
    testMillis += 50;
    modem.receive(rx);
  }
  assert(modem.needsInit());
  TestLoRa<SX1276> older;
  assert(older.init() == Result::Ok);
  for (int status : {0x01, 0x02, 0x05, 0x06}) {
    older.chip().status = status;
    assert(older.send(packet, sizeof(packet)) == Result::Busy);
  }
  older.chip().status = 0x04;
  testDio = true;
  assert(older.send(packet, sizeof(packet)) == Result::Busy);
  testDio = false;
  // RxOngoing alone must not block TX when no packet is waiting.
  for (int status : {0x00, 0x04}) {
    older.chip().status = status;
    assert(older.send(packet, sizeof(packet)) == Result::InProgress);
    older.chip().irq = RADIOLIB_SX127X_CLEAR_IRQ_FLAG_TX_DONE;
    testDio = true;
    assert(older.pollTx() == Result::Ok && !older.tx);
  }
  testMillis = 0;
  radio::stats() = {};
}

void testModemTurnaround() {
  using Access = tnc::TncTestAccess;
  using radio::Result;
  testMillis = 0;
  Preferences::values.clear();
  Serial.input.clear();
  Serial.output.clear();
  static tnc::Tnc bridge;
  bridge.begin("N1LOC");
  Access::kissMode(bridge);
  auto& fake = radio::testRadio;
  fake.transmitted.clear();
  auto run = [&](uint32_t t) { testMillis = t; bridge.loop(true); };
  auto frame = [](int seq) {
    ax25::Frame f{};
    assert(ax25::parseAddress("N1SRC", f.source));
    assert(ax25::parseAddress("N1DST", f.destination));
    if (seq < 0) {
      f.control = ax25::makeS(ax25::SFrameType::RR, 1, false);
    } else {
      f.control = ax25::makeI(seq, 0, false);
      f.pid = ax25::PID_NO_LAYER3;
      f.infoLen = 128;
      memset(f.info, 'A' + seq, f.infoLen);
    }
    ax25::KissFrame kiss{};
    assert(ax25::encodeFrame(f, kiss.data, sizeof(kiss.data), kiss.len, false));
    return kiss;
  };
  auto input = [&](const ax25::KissFrame& kiss) {
    uint8_t bytes[700]{};
    size_t n = 0;
    assert(ax25::encodeKiss(kiss, bytes, sizeof(bytes), n));
    Serial.input.insert(Serial.input.end(), bytes, bytes + n);
  };
  auto rx = [&] {
    radio::RxPacket packet{};
    auto f = frame(-1);
    assert(ax25::appendFcs(f.data, f.len, packet.data, sizeof(packet.data), packet.len));
    fake.packets.push_back(packet);
  };

  // A fast reply in the very same loop must wait, even at millis()==0.
  fake.startResult = Result::InProgress;
  fake.pollResult = Result::InProgress;
  input(frame(0));
  rx();
  run(0);
  run(199);
  assert(fake.transmitted.empty());
  run(200);
  assert(bridge.transmitting() && fake.transmitted.size() == 1);
  assert(Access::airtime(bridge) == 0);

  // Consume more than 512 bytes while TX is still on air.
  for (int i = 1; i <= 4; ++i) input(frame(i));
  assert(Serial.input.size() > 512);
  run(205);
  assert(Serial.input.empty() && Access::depth(bridge) == 4);
  input(frame(0)); // exact duplicate in flight
  auto changed = frame(1);
  changed.data[changed.len - 1] ^= 1;
  input(changed);  // same N(S), different data
  input(frame(-1));
  run(235);
  assert(Access::depth(bridge) == 5 && fake.transmitted.size() == 1);
  fake.pollResult = Result::Ok;
  run(700);
  assert(!bridge.transmitting() && Access::airtime(bridge) == fake.testAirtimeUs);
  run(949);
  assert(fake.transmitted.size() == 1);
  fake.startResult = Result::Busy; // a preamble is being received
  run(950);
  fake.startResult = Result::Ok;
  rx();
  run(970);
  run(1169);
  assert(fake.transmitted.size() == 1);
  run(1170);
  assert(fake.transmitted.size() == 2);
  assert(ax25::kind(fake.transmitted.back().control) == ax25::FrameKind::S);

  // Already queued data must still respect the current host TXDELAY.
  ax25::KissFrame delay{};
  delay.command = ax25::KissCommand::TxDelay;
  delay.len = 1;
  delay.data[0] = 40;
  input(delay);
  run(1420);
  run(1619);
  assert(fake.transmitted.size() == 2);
  fake.startResult = Result::StartFailed;
  run(1620);
  run(1669);
  assert(Access::depth(bridge) == 5);
  fake.startResult = Result::InProgress;
  run(1670);
  assert(bridge.transmitting() && ax25::ns(fake.transmitted.back().control) == 1);
  fake.pollResult = Result::HardwareError;
  run(2000);
  assert(Access::airtime(bridge) == 3 * fake.testAirtimeUs);
  assert(Access::depth(bridge) == 4 && !bridge.transmitting());
  fake.startResult = fake.pollResult = Result::Ok;
  run(2450);
  assert(ax25::ns(fake.transmitted.back().control) == 2);

  auto stats = [](tnc::Tnc& device) {
    char cmd[] = "stats";
    Serial.output.clear();
    Access::console(device, cmd);
    return std::string(Serial.output.begin(), Serial.output.end());
  };
  const auto report = stats(bridge);
  assert(report.find("rx_busy=1 ") != std::string::npos);
  assert(report.find("tx_retries=1 ") != std::string::npos);
  assert(report.find("kiss_iframe_dupes=1 ") != std::string::npos);

  // Saturate one queue only. Keep the decoded frame and resume in order.
  static tnc::Tnc full;
  full.begin("N1LOC");
  Access::kissMode(full);
  const size_t capacity = Access::capacity(full);
  for (size_t i = 0; i < capacity; ++i) assert(full.sendUi("CQ", "filler"));
  input(frame(6));
  input(frame(7));
  full.loop(false);
  assert(Access::held(full) && !Serial.input.empty());
  assert(stats(full).find("kiss_held=1 kiss_stalls=1 queue_full_drops=0") != std::string::npos);
  ax25::Frame out{};
  for (size_t i = 0; i < capacity; ++i) assert(Access::popRaw(full, out));
  full.loop(false);
  assert(!Access::held(full) && Serial.input.empty());
  assert(Access::popRaw(full, out) && ax25::ns(out.control) == 6);
  assert(Access::popRaw(full, out) && ax25::ns(out.control) == 7);

  // A retriable pre-launch failure is bounded and consumes no airtime.
  fake.startResult = Result::StartFailed;
  input(frame(1));
  for (auto t : {3000U, 3050U, 3150U, 3350U}) {
    testMillis = t;
    full.loop(true);
  }
  assert(Access::depth(full) == 0 && Access::airtime(full) == 0);
  fake.startResult = Result::Ok;
  assert(stats(full).find("tx_retries=3 ") != std::string::npos);

  // Near clock wrap a fresh RX event must guard even a frame already
  // waiting in the queue. Then an RX restart needs a full listen window.
  testMillis = UINT32_MAX - 100;
  input(frame(2));
  rx();
  full.loop(true);
  const auto before = fake.transmitted.size();
  testMillis += 199;
  full.loop(true);
  assert(fake.transmitted.size() == before);
  testMillis += 1;
  full.loop(true);
  assert(fake.transmitted.size() == before + 1);
  input(frame(3));
  ++radio::stats().rxRecoveries;
  testMillis += 250;
  full.loop(true);
  assert(fake.transmitted.size() == before + 1);
  testMillis += 250;
  full.loop(true);
  assert(fake.transmitted.size() == before + 2);
  fake.transmitted.clear();
  radio::stats() = {};
  testMillis = 0;
  Serial.output.clear();
}

void testDutyQueue() {
  testMillis = 0;
  Preferences::values.clear();
  static tnc::Tnc sender;
  sender.begin("N1LOC");
  tnc::TncTestAccess::enableTransmit(sender);
  tnc::TncTestAccess::fullDuplex(sender);
  auto& fake = radio::testRadio;
  fake.transmitted.clear();
  auto console = [&](const char* command) {
    char text[64]{};
    strcpy(text, command);
    Serial.output.clear();
    tnc::TncTestAccess::console(sender, text);
    return std::string(Serial.output.begin(), Serial.output.end());
  };
  auto send = [&](uint32_t t) {
    testMillis = t;
    tnc::TncTestAccess::rawService(sender);
  };
  console("duty 0.1"); // 3600 ms total, 3420 ms for data
  fake.testAirtimeUs = 1710000;
  for (int i = 0; i < 3; ++i) assert(sender.sendUi("CQ", "hello"));
  send(0);
  assert(fake.estimatedLen == 23);
  send(49);
  assert(fake.transmitted.size() == 1);
  send(50);
  assert(fake.transmitted.size() == 2);
  for (unsigned t = 100; t < 1000; t += 50) send(t);
  assert(fake.transmitted.size() == 2);
  assert(radio::stats().dutyDeferred == 1 && radio::stats().dutyDrops == 0);
  assert(console("duty").find("status=WAITING") != std::string::npos);

  // A KISS RR bypasses queued data, but cannot exceed the full budget.
  ax25::Frame rr{};
  assert(ax25::parseAddress("N1LOC", rr.source));
  assert(ax25::parseAddress("N1PEER", rr.destination));
  rr.control = ax25::makeS(ax25::SFrameType::RR, 1, false);
  ax25::KissFrame kiss{};
  assert(ax25::encodeFrame(rr, kiss.data, sizeof(kiss.data), kiss.len, false));
  fake.testAirtimeUs = 102912;
  tnc::TncTestAccess::kiss(sender, kiss);
  send(1000);
  assert(fake.transmitted.size() == 3 && fake.estimatedLen == 17);
  tnc::TncTestAccess::kiss(sender, kiss);
  send(1050);
  assert(fake.transmitted.size() == 3 && radio::stats().dutyDeferred == 2);
  display::DisplayInfo info{};
  sender.fillDisplayInfo(info);
  assert(info.dutyControlOnly && info.dutyRemainingUs == 77088 && info.dutyUsedUs == 3522912);
  assert(console("duty").find("tx_60min=3 last_tx=102.912ms") != std::string::npos);
  send(3600999);
  assert(fake.transmitted.size() == 3);
  send(3601000);
  assert(fake.transmitted.size() == 4);
  send(3601050);
  assert(fake.transmitted.size() == 5);

  // No permanent head-of-line block if a single packet exceeds the limit.
  assert(sender.sendUi("CQ", "large"));
  fake.testAirtimeUs = 4000000;
  send(3601100);
  assert(radio::stats().dutyDrops == 1 && fake.transmitted.size() == 5);
  assert(sender.sendUi("CQ", "next"));
  fake.testAirtimeUs = 3300000;
  send(3601150);
  assert(fake.transmitted.size() == 5);
  console("duty 9.5");
  send(3601151);
  assert(fake.transmitted.size() == 6);
  console("duty off");
  assert(sender.sendUi("CQ", "lab"));
  send(3601250);
  console("duty on");
  sender.fillDisplayInfo(info);
  assert(info.dutyLimitPpm == 95000 && info.dutyUsedUs == 6805824);
  assert(console("duty nan").find("usage:") != std::string::npos);
  assert(console("duty 1x").find("usage:") != std::string::npos);
  assert(console("duty 0.00001").find("usage:") != std::string::npos);
  fake.testAirtimeUs = 103000;
  fake.transmitted.clear();
  radio::stats() = {};
  Preferences::values.clear();
  Serial.output.clear();
  testMillis = 0;
}

void testSerialBaudRates() {
  const auto check = [](uint32_t kiss, uint32_t ded) {
    tnc::Tnc station;
    station.begin("N1LOC");
    display::DisplayInfo info{};
    station.fillDisplayInfo(info);
    assert(info.baudKiss == kiss);
    assert(info.baudDed == ded);
  };
  Preferences::values.clear();
  check(115200, 115200);
  Preferences prefs;
  assert(prefs.begin("axloratnc", false));
  prefs.putULong("baud_kiss", 9600);
  prefs.putULong("baud_ded", 12345);
  check(9600, 115200);
  prefs.putULong("baud_kiss", 0);
  prefs.putULong("baud_ded", 57600);
  check(115200, 57600);
  prefs.end();
  Preferences::values.clear();
}

void testMheardAges() {
  testMillis = 0;
  Preferences::values.clear();
  static tnc::Tnc station;
  station.begin("N1LOC");
  ax25::Frame frame{};
  ax25::parseAddress("N1PEER", frame.source);
  ax25::parseAddress("CQ", frame.destination);
  tnc::TncTestAccess::heard(station, frame);
  const auto output = [&]() {
    char command[] = "mheard";
    Serial.output.clear();
    tnc::TncTestAccess::console(station, command);
    return std::string(Serial.output.begin(), Serial.output.end());
  };
  const auto check = [&](uint32_t time, const char* expected) {
    testMillis = time;
    const std::string text = output();
    assert(text.find("first ago") != std::string::npos);
    assert(text.find(expected) != std::string::npos);
  };
  check(59999, "<1 min ago");
  check(60000, "1 min ago");
  check(3599999, "59 min ago");
  check(3600000, "1 hour ago");
  check(86399999, "23 hours ago");
  check(86400000, "1 day ago");
  check(172800000, "2 days ago");
  tnc::TncTestAccess::heard(station, frame);
  testMillis += 60000;
  const std::string updated = output();
  assert(updated.find("2 days ago") != std::string::npos);
  assert(updated.find("1 min ago") != std::string::npos);

#if !defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  ax25::Frame connect = frame;
  ax25::parseAddress("N1LOC", connect.destination);
  connect.control = ax25::makeU(ax25::UFrameType::SABM, true);
  radio::RxPacket packet{};
  assert(ax25::encodeFrame(connect, packet.data, sizeof(packet.data), packet.len, true));
  radio::testRadio.packets.push_back(packet);
  tnc::TncTestAccess::receive(station);
  tnc::TncTestAccess::nodeLine(station, "MHEARD");
  std::string response;
  std::vector<uint8_t> bytes;
  while (tnc::TncTestAccess::popRawBytes(station, bytes)) {
    ax25::Frame sent{};
    assert(ax25::decodeFrame(bytes.data(), bytes.size(), sent, true));
    if (ax25::kind(sent.control) == ax25::FrameKind::I)
      response.append(reinterpret_cast<const char*>(sent.info), sent.infoLen);
  }
  assert(response.find("first ago") != std::string::npos);
  assert(response.find("2 days ago") != std::string::npos);
  assert(response.find("<1 min ago") != std::string::npos);
#endif

  testMillis = 0xFFFFFF00;
  tnc::TncTestAccess::updateUptime(station);
  testMillis = 3600000UL - 256;
  const std::string wrapped = output();
  assert(wrapped.find("49 days ago") != std::string::npos);
#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  assert(wrapped.find("47 days ago") != std::string::npos);
#endif
  testMillis = 0xFFFFFF00;
  tnc::TncTestAccess::updateUptime(station);
  testMillis = 86400000UL - 256;
  assert(output().find("100 days ago") != std::string::npos);

  display::DisplayInfo info{};
  station.fillDisplayInfo(info);
  assert(info.mheard[0].active);
  assert(strcmp(info.mheard[0].call, "N1PEER") == 0);

  for (unsigned i = 0; i < 20; ++i) {
    char call[8]{};
    snprintf(call, sizeof(call), "N%uABC", i);
    assert(ax25::parseAddress(call, frame.source));
    tnc::TncTestAccess::heard(station, frame);
    ++testMillis;
  }
  const std::string full = output();
  assert(full.find("N1PEER") == std::string::npos);
  assert(full.find("N19ABC") != std::string::npos);
}

#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
void testSolarMheardAge() {
  testMillis = 0;
  Preferences::values.clear();
  static tnc::Tnc relay;
  relay.begin("N1DIG");
  ax25::Frame incoming{};
  ax25::parseAddress("N1PEER", incoming.source);
  ax25::parseAddress("N1DIG", incoming.destination);
  incoming.control = ax25::makeU(ax25::UFrameType::SABM, true);
  radio::RxPacket packet{};
  assert(ax25::encodeFrame(incoming, packet.data, sizeof(packet.data), packet.len, true));
  radio::testRadio.packets.push_back(packet);
  tnc::TncTestAccess::receive(relay);
  tnc::TncTestAccess::status(relay);
  tnc::TncTestAccess::relayResponses(relay, 0);
  ax25::Frame sent{};
  assert(tnc::TncTestAccess::popRaw(relay, sent));
  testMillis = 61UL * 60000;
  tnc::TncTestAccess::input(relay, 0, "//mh\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, sent));
  assert(tnc::TncTestAccess::popRaw(relay, sent));
  const std::string row(reinterpret_cast<const char*>(sent.info), sent.infoLen);
  assert(row.find("1 hour ago") != std::string::npos);
  assert(row.find("1 hour ago", row.find("1 hour ago") + 1) != std::string::npos);
}
#endif

void testWideDigipeating() {
  using Access = tnc::TncTestAccess;
  testMillis = 100;
  Preferences::values.clear();
  static tnc::Tnc first, second;
  first.begin("N1DIG-1");
  auto console = [](tnc::Tnc& station, std::string command) {
    Serial.output.clear();
    Access::console(station, command.data());
    return std::string(Serial.output.begin(), Serial.output.end());
  };
  auto address = [](const char* name, bool used = false) {
    ax25::Address a{};
    assert(ax25::parseAddress(name, a));
    a.repeated = used;
    return a;
  };
  ax25::Frame frame{}, sent{}, last{};
  frame.source = address("N1SRC-7");
  frame.destination = address("APRS");
  frame.repeaters[0] = address("WIDE2-2");
  frame.repeaterCount = 1;
  frame.infoLen = 3;
  frame.info[0] = '>';
  frame.info[2] = 0xFE;
  assert(console(first, "digi on").find("wide=1") != std::string::npos);
  assert(!Access::repeat(first, frame));
  ax25::Frame localHop = frame;
  localHop.repeaters[0] = address("WIDE1-1");
  localHop.source = address("N1DIG-1");
  assert(!Access::repeat(first, localHop));
  localHop.source = address("N1SRC-8");
  assert(Access::repeat(first, localHop) && Access::popRaw(first, sent));
  assert(sent.repeaterCount == 1 && sent.repeaters[0].repeated);
  assert(ax25::addressEquals(sent.repeaters[0], address("N1DIG-1")));
  console(first, "digi wide off");
  static tnc::Tnc disabled;
  disabled.begin("N1DIG-1");
  assert(console(disabled, "digi").find("wide=0") != std::string::npos);
  assert(!Access::repeat(disabled, localHop));
  console(first, "digi wide 2");
  for (const char* bad : {"4", "2x", "-1", "1 2"}) {
    assert(console(first, std::string("digi wide ") + bad).find("usage:") != std::string::npos);
  }
  second.begin("N2DIG-2");
  assert(console(second, "digi").find("wide=2") != std::string::npos);
  console(first, "digi mode ui");

  // Receive a real encoded frame in unattended mode. U alone must not enable R.
  Access::hostmode(first);
  Access::enableTransmit(first);
  Access::command(first, 0, "R0");
  Access::command(first, 0, "U1Away");
  radio::RxPacket rx{};
  assert(ax25::encodeFrame(frame, rx.data, sizeof(rx.data), rx.len, true));
  radio::testRadio.packets.push_back(rx);
  Access::receive(first);
  assert(!Access::popRaw(first, sent));
  Access::command(first, 0, "R1");
  radio::testRadio.packets.push_back(rx);
  Access::receive(first);
  assert(Access::popRaw(first, sent));
  assert(sent.repeaterCount == 2 && sent.repeaters[0].repeated && !sent.repeaters[1].repeated);
  assert(ax25::addressEquals(sent.repeaters[0], address("N1DIG-1")));
  assert(ax25::addressEquals(sent.repeaters[1], address("WIDE2-1")));
  assert(Access::repeat(second, sent) && Access::popRaw(second, last));
  assert(last.repeaterCount == 2 && last.repeaters[0].repeated && last.repeaters[1].repeated);
  assert(ax25::addressEquals(last.repeaters[0], sent.repeaters[0]));
  assert(ax25::addressEquals(last.repeaters[1], address("N2DIG-2")));
  assert(ax25::addressEquals(last.source, frame.source) && ax25::addressEquals(last.destination, frame.destination));
  assert(last.pid == frame.pid && last.control == frame.control && last.infoLen == frame.infoLen);
  assert(memcmp(frame.info, last.info, frame.infoLen) == 0);

  // Different path, same UI frame. A different PID is a separate packet.
  sent.repeaters[0] = address("N3DIG", true);
  assert(!Access::repeat(first, sent));
  sent.pid = 0xCF;
  assert(Access::repeat(first, sent) && Access::popRaw(first, last));
  assert(last.pid == 0xCF && !last.pidEscaped);
  sent.pidEscaped = true;
  assert(Access::repeat(first, sent) && Access::popRaw(first, last));
  assert(last.pid == 0xCF && last.pidEscaped && last.infoLen == sent.infoLen);
  testMillis += 30000;
  sent.repeaters[0] = address("N1DIG-1", true);
  assert(!Access::repeat(first, sent));  // Even after the cache expires.
  sent.repeaters[0] = address("N3DIG");
  assert(!Access::repeat(first, sent));  // Never skip an unused hop.
  assert(Access::repeat(first, frame) && Access::popRaw(first, sent));

  console(second, "digi mode all");
  frame.control = ax25::CTRL_SABM;
  assert(!Access::repeat(second, frame));
  frame.control = ax25::CTRL_UI;
  ++frame.info[2];
  for (const char* invalid : {"WIDE", "WIDE0-1", "WIDE2", "WIDE2-5", "WIDE3-1", "WIDE12-1"}) {
    frame.repeaters[0] = address(invalid);
    assert(!Access::repeat(second, frame));
  }
  console(second, "digialias WIDE1-1");
  frame.repeaters[0] = address("WIDE1-1");
  frame.repeaters[1] = address("WIDE2-1");
  frame.repeaterCount = 2;
  assert(Access::repeat(second, frame) && Access::popRaw(second, sent));
  assert(sent.repeaterCount == 2 && ax25::addressEquals(sent.repeaters[0], address("N2DIG-2")));
  assert(sent.repeaters[0].repeated && !sent.repeaters[1].repeated);
  assert(ax25::addressEquals(sent.repeaters[1], frame.repeaters[1]));
  console(second, "digi wide off");
  ++frame.info[1];
  assert(Access::repeat(second, frame) && Access::popRaw(second, sent));
  assert(sent.repeaters[0].repeated && ax25::addressEquals(sent.repeaters[0], frame.repeaters[0]));

  console(second, "digi wide 3");
  frame.repeaters[0] = address("N3DIG", true);
  frame.repeaters[1] = address("WIDE3-3");
  for (uint8_t i = 2; i < ax25::MAX_REPEATERS; ++i) frame.repeaters[i] = address("N4DIG");
  frame.repeaterCount = ax25::MAX_REPEATERS;
  ++frame.info[1];
  assert(!Access::repeat(second, frame));
  frame.repeaters[1] = address("WIDE3-1");  // Replacement fits even with six VIA addresses.
  assert(Access::repeat(second, frame) && Access::popRaw(second, sent));
  assert(sent.repeaterCount == ax25::MAX_REPEATERS && sent.repeaters[1].repeated);
  frame.repeaters[1] = address("WIDE3-3");
  ++frame.info[1];
  --frame.repeaterCount;
  assert(Access::repeat(second, frame) && Access::popRaw(second, sent));
  assert(sent.repeaterCount == ax25::MAX_REPEATERS);
  assert(sent.repeaters[0].repeated && ax25::addressEquals(sent.repeaters[0], frame.repeaters[0]));
  assert(sent.repeaters[1].repeated && ax25::addressEquals(sent.repeaters[1], address("N2DIG-2")));
  assert(!sent.repeaters[2].repeated && ax25::addressEquals(sent.repeaters[2], address("WIDE3-2")));
  assert(ax25::addressEquals(sent.repeaters[3], frame.repeaters[2]));

  frame.repeaterCount = 1;
  frame.repeaters[0] = address("WIDE2-2");
  frame.infoLen = MAX_LORA_PACKET_BYTES - 18 - 2 * 7 + 1;
  assert(!Access::repeat(second, frame));
  assert(!Access::popRaw(second, sent));
  --frame.infoLen;
  assert(Access::repeat(second, frame) && Access::popRaw(second, sent));
  assert(sent.infoLen == frame.infoLen);
  console(second, "digi wide 0");
  ++frame.info[1];
  assert(!Access::repeat(second, frame));
  console(second, "digi wide 2");
  console(second, "mode kiss");
  assert(ax25::encodeFrame(frame, rx.data, sizeof(rx.data), rx.len, true));
  radio::testRadio.packets.push_back(rx);
  Access::receive(second);
  assert(!Access::popRaw(second, sent));
  Preferences::values.clear();
}

#if defined(AXLORA_RELAY)
void testRelay() {
  testMillis = 0;
  Preferences::values.clear();
#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  Preferences::failBegin = true;
  static tnc::Tnc unavailable;
  unavailable.begin("N1DIG");
  assert(!unavailable.settingsReady());
  Preferences::failBegin = false;
#endif
  static tnc::Tnc relay;
  relay.begin("N1DIG");
#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  assert(relay.settingsReady());
#endif
  char manager[] = "manager Example Operator";
  tnc::TncTestAccess::console(relay, manager);
  assert(Preferences::values.at("axloratnc:manager").text == "Example Operator");
  static tnc::Tnc reloaded;
  reloaded.begin("N1DIG");
  assert(strcmp(tnc::TncTestAccess::manager(reloaded), "Example Operator") == 0);
  radio::testRadio.frequencyUpdates = 0;
  relay.loop(true);
  relay.loop(false);
  relay.loop(true);
  assert(radio::testRadio.frequencyUpdates == 2);

  ax25::Frame frame{};
  ax25::parseAddress("N1PEER", frame.source);
  ax25::parseAddress("N1DEST", frame.destination);
  ax25::parseAddress("N1DIG", frame.repeaters[0]);
  frame.repeaterCount = 1;
  frame.control = ax25::makeU(ax25::UFrameType::UI, false);
  assert(tnc::TncTestAccess::repeat(relay, frame));
  ax25::Frame repeated{};
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(repeated.repeaters[0].repeated);
  frame.control = ax25::makeU(ax25::UFrameType::SABM, true);
  assert(tnc::TncTestAccess::repeat(relay, frame));
  assert(tnc::TncTestAccess::popRaw(relay, repeated, true));
  assert(repeated.repeaters[0].repeated);
  ax25::parseAddress("N2DIG", frame.repeaters[0]);
  assert(!tnc::TncTestAccess::repeat(relay, frame));

  frame.repeaterCount = 0;
  ax25::parseAddress("N1DIG", frame.destination);
  radio::RxPacket packet{};
  assert(ax25::encodeFrame(frame, packet.data, sizeof(packet.data), packet.len, true));
  radio::testRadio.packets.push_back(packet);
  Serial.output.clear();
  tnc::TncTestAccess::receive(relay);
  assert(Serial.output.empty());
  tnc::TncTestAccess::status(relay);
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(std::string(reinterpret_cast<const char*>(repeated.info), repeated.infoLen) ==
         "This station is managed by Example Operator.\r");

  tnc::TncTestAccess::input(relay, 0, "ignored\r//mHeArD\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(std::string(reinterpret_cast<const char*>(repeated.info), repeated.infoLen).find("first ago") != std::string::npos);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  const std::string heardRow(reinterpret_cast<const char*>(repeated.info), repeated.infoLen);
  assert(heardRow.find("N1PEER") == 0);
  assert(heardRow.find("<1 min ago") != std::string::npos);
  assert(!tnc::TncTestAccess::mheardPending(relay, 0));
  for (unsigned i = 0; i < 20; ++i) {
    char call[8]{};
    snprintf(call, sizeof(call), "N%uABC", i);
    assert(ax25::parseAddress(call, frame.source));
    tnc::TncTestAccess::heard(relay, frame);
  }
  tnc::TncTestAccess::input(relay, 0, "//MH\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::mheardPending(relay, 0));
  uint8_t acknowledged = 0;
  unsigned lines = 0;
  for (unsigned attempt = 0; attempt < 40; ++attempt) {
    tnc::TncTestAccess::acknowledge(relay, 0, acknowledged);
    tnc::TncTestAccess::relayResponses(relay, 0);
    while (tnc::TncTestAccess::popRaw(relay, repeated)) {
      if (ax25::kind(repeated.control) == ax25::FrameKind::I) ++lines;
    }
    if (tnc::TncTestAccess::relayDrained(relay, 0)) break;
  }
  assert(tnc::TncTestAccess::relayDrained(relay, 0));
  assert(lines == 21);

#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  assert(variant::batteryPercentageFromMillivolts(3000) == 0);
  assert(variant::batteryPercentageFromMillivolts(3750) == 50);
  assert(variant::batteryPercentageFromMillivolts(4200) == 100);
  assert(variant::batteryPercentageFromMillivolts(4500) == 100);
  const std::string battery = "Battery: 3.975 V (75%)";
#else
  const std::string battery = "Battery: unavailable";
#endif

  radio::stats().txOk = 8;
  radio::stats().rxOk = 19;
  testMillis = 61UL * 60000;
  tnc::TncTestAccess::input(relay, 0, "//i\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(std::string(reinterpret_cast<const char*>(repeated.info), repeated.infoLen) ==
         battery + "  TX: 8  RX: 19  Uptime: 01 hour and 01 minute\r");
  tnc::TncTestAccess::acknowledge(relay, 0, acknowledged);

#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  variant::testBatteryAvailable = false;
#endif
  testMillis = (23UL * 60 + 59) * 60000;
  tnc::TncTestAccess::input(relay, 0, "//I\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(std::string(reinterpret_cast<const char*>(repeated.info), repeated.infoLen) ==
         "Battery: unavailable  TX: 8  RX: 19  Uptime: 23 hours and 59 minutes\r");
  tnc::TncTestAccess::acknowledge(relay, 0, acknowledged);

#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  variant::testBatteryAvailable = true;
#endif
  testMillis = 24UL * 60 * 60000;
  tnc::TncTestAccess::input(relay, 0, "//I\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(std::string(reinterpret_cast<const char*>(repeated.info), repeated.infoLen) ==
         battery + "  TX: 8  RX: 19  Uptime: 1 day and 00 hours\r");
  tnc::TncTestAccess::acknowledge(relay, 0, acknowledged);

  testMillis = 25UL * 60 * 60000;
  tnc::TncTestAccess::input(relay, 0, "//I\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(std::string(reinterpret_cast<const char*>(repeated.info), repeated.infoLen) ==
         battery + "  TX: 8  RX: 19  Uptime: 1 day and 01 hour\r");
  tnc::TncTestAccess::acknowledge(relay, 0, acknowledged);

  testMillis = 0xFFFFFF00;
  tnc::TncTestAccess::updateUptime(relay);
  testMillis = 3600000UL - 256;
  tnc::TncTestAccess::input(relay, 0, "//I\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(std::string(reinterpret_cast<const char*>(repeated.info), repeated.infoLen) ==
         battery + "  TX: 8  RX: 19  Uptime: 49 days and 18 hours\r");
  tnc::TncTestAccess::acknowledge(relay, 0, acknowledged);

  ax25::Frame secondConnect{};
  ax25::parseAddress("N2PEER", secondConnect.source);
  ax25::parseAddress("N1DIG", secondConnect.destination);
  secondConnect.control = ax25::makeU(ax25::UFrameType::SABM, true);
  radio::RxPacket secondPacket{};
  assert(ax25::encodeFrame(secondConnect, secondPacket.data, sizeof(secondPacket.data),
                           secondPacket.len, true));
  radio::testRadio.packets.push_back(secondPacket);
  tnc::TncTestAccess::receive(relay);
  tnc::TncTestAccess::status(relay);
  tnc::TncTestAccess::relayResponses(relay, 1);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));

  tnc::TncTestAccess::input(relay, 0, "//cS\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  std::string connectionStatus(reinterpret_cast<const char*>(repeated.info), repeated.infoLen);
  assert(connectionStatus.find("Active connections:\r") != std::string::npos);
  assert(connectionStatus.find("Channel 1: N1PEER\r") != std::string::npos);
  assert(connectionStatus.find("Channel 2: N2PEER\r") != std::string::npos);

  tnc::TncTestAccess::input(relay, 0, "//CSTATUS\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  connectionStatus.assign(reinterpret_cast<const char*>(repeated.info), repeated.infoLen);
  assert(connectionStatus.find("Channel 1: N1PEER\r") != std::string::npos);
  assert(connectionStatus.find("Channel 2: N2PEER\r") != std::string::npos);

  while (tnc::TncTestAccess::popRaw(relay, repeated, true)) {}
  tnc::TncTestAccess::input(relay, 0, "//I\r");
  tnc::TncTestAccess::relayResponses(relay, 0);
  ax25::parseAddress("N3UNIQ", frame.source);
  ax25::parseAddress("N1DEST", frame.destination);
  ax25::parseAddress("N1DIG", frame.repeaters[0]);
  frame.repeaterCount = 1;
  frame.control = ax25::makeU(ax25::UFrameType::UI, false);
  assert(tnc::TncTestAccess::repeat(relay, frame));

  tnc::TncTestAccess::connectedInput(relay, 0, acknowledged, "//q\r");
  assert(tnc::TncTestAccess::state(relay, 0) == ax25::LinkState::Connected);
  tnc::TncTestAccess::relayResponses(relay, 0);
  assert(tnc::TncTestAccess::state(relay, 0) == ax25::LinkState::Disconnecting);
  assert(tnc::TncTestAccess::popRaw(relay, repeated, true));
  assert(ax25::uType(repeated.control) == ax25::UFrameType::DISC);
  assert(tnc::TncTestAccess::popRaw(relay, repeated));
  assert(ax25::addressEquals(repeated.source, frame.source));
  assert(!tnc::TncTestAccess::popRaw(relay, repeated));
}
#endif

static std::string consoleRequest(tnc::Tnc& station, std::string request) {
  Serial.output.clear();
  request += '\r';
  Serial.input.insert(Serial.input.end(), request.begin(), request.end());
  while (Serial.available()) station.loop(true);
  return std::string(Serial.output.begin(), Serial.output.end());
}

#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)
static void testBleTransmitEcho() {
  using Access = tnc::TncTestAccess;
  Preferences::values.clear();
  static tnc::Tnc station;
  station.begin("N1LOC");

  ax25::Frame frame{};
  assert(ax25::parseAddress("N1SRC", frame.source));
  assert(ax25::parseAddress("N1DST", frame.destination));
  frame.control = ax25::makeU(ax25::UFrameType::UI, false);
  frame.pid = ax25::PID_NO_LAYER3;
  frame.info[0] = 'X';
  frame.infoLen = 1;
  radio::RxPacket packet{};
  assert(ax25::encodeFrame(frame, packet.data, sizeof(packet.data), packet.len, true));

  tnc::testBleActive = true;
  tnc::testBleOutput.clear();
  Serial.output.clear();
  Access::finishRaw(station, packet.data, packet.len, radio::Result::Ok);
  assert(tnc::testBleOutput.empty());
  assert(Serial.output.empty());

  radio::testRadio.packets.push_back(packet);
  Access::receive(station);
  ax25::KissDecoder decoder;
  ax25::KissFrame received{};
  bool complete = false;
  for (uint8_t byte : tnc::testBleOutput) complete |= decoder.feed(byte, received);
  assert(complete && received.len == packet.len - 2);
  assert(memcmp(received.data, packet.data, received.len) == 0);

  tnc::testBleActive = false;
  tnc::testBleOutput.clear();
  Serial.output.clear();
  Access::finishRaw(station, packet.data, packet.len, radio::Result::Ok);
  decoder.reset();
  complete = false;
  for (uint8_t byte : Serial.output) complete |= decoder.feed(byte, received);
  assert(complete && received.len == packet.len - 2);
  assert(memcmp(received.data, packet.data, received.len) == 0);
  assert(tnc::testBleOutput.empty());

  // BLE may acquire ownership on its callback thread after the console check.
  tnc::testBleActivateAfterCheck = true;
  Serial.output.clear();
  Access::finishRaw(station, packet.data, packet.len, radio::Result::Ok);
  assert(tnc::testBleActive && tnc::testBleOutput.empty());
  decoder.reset();
  complete = false;
  for (uint8_t byte : Serial.output) complete |= decoder.feed(byte, received);
  assert(complete && received.len == packet.len - 2);
  tnc::testBleActive = false;
}

static void testBleOwnsIncomingConnection() {
  using Access = tnc::TncTestAccess;
  Preferences::values.clear();
  static tnc::Tnc station;
  station.begin("N1LOC");
  ax25::Frame frame{};
  assert(ax25::parseAddress("N1SRC", frame.source));
  assert(ax25::parseAddress("N1LOC", frame.destination));
  frame.control = ax25::makeU(ax25::UFrameType::SABM, true);
  radio::RxPacket packet{};
  assert(ax25::encodeFrame(frame, packet.data, sizeof(packet.data), packet.len, true));

  tnc::testBleActive = true;
  tnc::testBleOutput.clear();
  radio::testRadio.packets.push_back(packet);
  Access::receive(station);
  assert(!tnc::testBleOutput.empty());
  assert(Access::link(station, 0).state() == ax25::LinkState::Disconnected);
  assert(Access::depth(station) == 0);

  tnc::testBleActive = false;
  radio::testRadio.packets.push_back(packet);
  Access::receive(station);
  assert(Access::link(station, 0).state() == ax25::LinkState::Connected);
}
#endif

static void testKissControl() {
  using Access = tnc::TncTestAccess;
  Preferences::values.clear();
  static tnc::Tnc station;
  station.begin("N1LOC");
  station.loop(true);
  Access::kissMode(station);
  ax25::KissFrame request{};
  request.command = ax25::KissCommand::AxLoRaControl;
  memcpy(request.data, "AXLoRaTNC", 9);
  request.data[9] = 1;
  request.data[10] = 1;
  request.data[11] = 0xc0;
  request.data[12] = 0xdb;
  request.len = 15;
  auto decode = [&](const std::vector<uint8_t>& bytes, uint8_t& flags) {
    assert(!bytes.empty() && bytes.front() == ax25::KISS_FEND && bytes.back() == ax25::KISS_FEND);
    ax25::KissDecoder decoder;
    ax25::KissFrame reply{};
    std::string text;
    unsigned sequence = 0;
    flags = 0;
    for (uint8_t byte : bytes) {
      if (!decoder.feed(byte, reply)) continue;
      assert(reply.port == 0 && reply.command == ax25::KissCommand::AxLoRaControl);
      assert(reply.len >= 15 && memcmp(reply.data, "AXLoRaTNC", 9) == 0);
      assert(reply.data[9] == 1 && reply.data[10] == (request.data[10] | 0x80));
      assert(reply.data[11] == 0xc0 && reply.data[12] == 0xdb && reply.data[13] == sequence++);
      if (!text.empty()) assert(flags & 1);
      flags = reply.data[14];
      text.append(reinterpret_cast<char*>(reply.data + 15), reply.len - 15);
    }
    assert(sequence && !(flags & 1));
    assert(Access::depth(station) == 0);
    assert(station.quietSerialMode());
    return text;
  };
  auto ask = [&](const std::string& command) {
    request.data[10] = 2;
    request.len = 15 + command.size();
    memcpy(request.data + 15, command.data(), command.size());
    Serial.output.clear();
    Access::kiss(station, request);
    uint8_t flags = 0;
    const auto text = decode(Serial.output, flags);
    return std::make_pair(text, flags);
  };
  Serial.output.clear();
  Access::kiss(station, request);
  uint8_t flags = 0;
  assert(decode(Serial.output, flags).find("\"product\":\"AXLoRaTNC\"") != std::string::npos);
  assert(flags == 0);
  Serial.output.clear();
  Access::kissTcp(station, request);
  assert(Serial.output.empty() && Access::depth(station) == 0);
  const auto get = ask("config get ab");
  assert(get.first.find("@AXL ab {\"schema\":1") != std::string::npos && get.second == 0);
  assert(ask("config set ab text \"hello\"").first.find("{\"ok\":true}") != std::string::npos);
  const char tcpSetting[] = "config set ab text \"network\"";
  request.len = 15 + sizeof(tcpSetting) - 1;
  memcpy(request.data + 15, tcpSetting, sizeof(tcpSetting) - 1);
  Access::kissTcp(station, request);
  assert(ask("config get ab").first.find("\"text\":\"hello\"") != std::string::npos);
  assert(ask("config set ab sf 99").first.find("{\"error\":") != std::string::npos);
  for (const char* command : {"mode console", "KISS ON", "config reboot ab", "sendui CQ nope",
        "beacon now", "node broadcast", "ble off", "config set ab wifi \"off\"",
        "config import ab password \"secret\"", "config get ab\n"}) {
    const auto result = ask(command);
    assert(result.second & 4);
  }
  ask("help");
#if defined(AXLORA_VARIANT_RAK3112)
  assert(ask("environment invalid").second & 4);
  const char* environment = "environment ";
  request.len = 15 + strlen(environment);
  memcpy(request.data + 15, environment, strlen(environment));
  Serial.output.clear();
  Access::kiss(station, request);
  assert(Serial.output.empty());
  assert(ask("config get ab").second & 4);
  Serial.output.clear();
  station.loop(true);
  assert(decode(Serial.output, flags).find("environment temperature=23.00 C") != std::string::npos);
  assert(flags == 0);
#endif
  for (unsigned i = 0; i < 20; ++i) {
    ax25::Frame heard{};
    char call[12]{};
    snprintf(call, sizeof(call), "TEST%u-15", i);
    assert(ax25::parseAddress(call, heard.source));
    assert(ax25::parseAddress("LONGDX-15", heard.destination));
    Access::heard(station, heard);
  }
  Access::fillControlRoutes(station);
  const auto longReply = ask("config monitor ab");
  assert(longReply.first.size() == 2048 && (longReply.second & 2));
  request.data[9] = 2;
  Serial.output.clear();
  Access::kiss(station, request);
  assert(decode(Serial.output, flags).find("Unsupported version") != std::string::npos && (flags & 4));
  request.data[9] = 1;
  request.data[0] = 'X';
  Serial.output.clear();
  Access::kiss(station, request);
  assert(Serial.output.empty() && Access::depth(station) == 0);
  request.data[0] = 'A';
  request.port = 1;
  Access::kiss(station, request);
  assert(Serial.output.empty() && Access::depth(station) == 0);
  request.port = 0;
#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)
  tnc::testBleActive = true;
  tnc::testBleOutput.clear();
  request.data[10] = 1;
  request.len = 15;
  Access::controlBle(station, request);
  assert(Serial.output.empty());
  assert(decode(tnc::testBleOutput, flags).find("AXLoRaTNC") != std::string::npos);
  tnc::testBleActive = false;
#endif
  Serial.output.clear();
  Preferences::values.clear();
}

static void testConfigProtocol() {
  Preferences::values.clear();
  static tnc::Tnc station;
  station.begin("N1LOC");
  station.loop(true);
  const auto ask = [&](const std::string& command) {
    return consoleRequest(station, "config " + command);
  };
  assert(ask("get").find("@AXL 0 {\"schema\":1") != std::string::npos);
  for (const char* command : {
      "set ab callsign \"n0test-15\"", "set ab path \"TEST-1,WIDE2-1\"",
      "set ab sf 9", "set ab frequency 869.4625", "set ab power 12",
      "set ab bandwidth 125", "set ab cr 6", "set ab guard true", "set ab duty 0.0001",
      "set ab digiAlias \"TEST\"", "set ab wide 2", "set ab mode \"ui\"",
      "set ab alias \"ams\"", "set ab ident \"Test node\"", "set ab broadcast 3600",
      "set ab interval 600", "set ab destination \"APRS\"", "import ab text \"a\\\"b\\\\c\""
  }) assert(ask(command).find("@AXL ab {\"ok\":true}") != std::string::npos);
  const auto snapshot = ask("export ff");
  for (const char* fragment : {"\"callsign\":\"N0TEST-15\"", "\"path\":\"TEST-1,WIDE2-1\"",
        "\"text\":\"a\\\"b\\\\c\"", "\"alias\":\"AMS\"", "\"sf\":9", "\"duty\":0.0001"})
    assert(snapshot.find(fragment) != std::string::npos);
  for (const char* command : {
      "set ab callsign \"CALL-x\"", "set ab callsign \"CALL-16\"", "set ab sf 13",
      "set ab path \"TEST,,TEST\"", "set ab power 23", "set ab frequency nan",
      "set ab wide 4", "set ab interval 9", "set ab node 1", "set ab text \"oops",
      "set ab text \"a\\nb\"", "set ab password \"do-not-echo\""
  }) {
    const auto reply = ask(command);
    assert(reply.find("@AXL ab {\"error\":") != std::string::npos);
    assert(reply.find("do-not-echo") == std::string::npos);
  }
  assert(ask("set ab sf 7" + std::string(256, ' ')).find("line too long") != std::string::npos);
  Preferences::failBegin = true;
  assert(ask("set ab sf 7").find("write failed") != std::string::npos);
  Preferences::failBegin = false;
  assert(ask("export ff") == snapshot);
  assert(ask("defaults 1").find("\"callsign\":\"N0CALL\"") != std::string::npos);
  assert(ask("monitor 1").find("\"heard\":[]") != std::string::npos);
  static tnc::Tnc restarted;
  restarted.begin("N1LOC");
  assert(consoleRequest(restarted,"config get ff") == snapshot);
  Preferences::values.clear();
  Serial.output.clear();
}

int main(int argc, char** argv) {
  if (argc == 2 && strcmp(argv[1], "--control") == 0) {
    testKissControl();
    return 0;
  }
#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)
  testBleTransmitEcho();
  testBleOwnsIncomingConnection();
#endif
  testConfigProtocol();
  testKissControl();
  testRadioModes();
  testModemTurnaround();
  std::cout << "Modem turnaround and KISS burst tests passed" << std::endl;
  testDutyQueue();
  std::cout << "Duty queue tests passed" << std::endl;
  if (argc == 2 && strcmp(argv[1], "--duty") == 0) {
    testQueuedLinkTimeouts();
    return 0;
  }
  modem.begin("N1LOC");
  tnc::TncTestAccess::hostmode(modem);
  testCommands();
  testUnprotoPersistence();
  testMonitorAndPolling();
  testChannelsAndMaximumPayload();
  testIncomingConnectText();
  testReceiveBackpressure();
  testLinkTimeouts();
  testQueuedLinkTimeouts();
  testOversizedRadioFrames();
  testSerialBaudRates();
  testMheardAges();
  testWideDigipeating();
  std::cout << "WIDEn-N digipeater tests passed\n";
#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
  testSolarMheardAge();
#endif
#if defined(AXLORA_RELAY)
  testRelay();
#endif
  std::cout << "WA8DED command, monitor, polling and receive-backpressure tests passed\n";
}
