#include "radio.h"
#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>
#include "util/timer.h"
#include "util/log.h"

#if !defined(IRAM_ATTR)
#define IRAM_ATTR
#endif

#if defined(AXLORA_VARIANT_DEVKITV1_E22) || defined(AXLORA_VARIANT_HELTEC_V3) || defined(AXLORA_VARIANT_HELTEC_V4) || defined(AXLORA_VARIANT_TBEAM_SUPREME_433) || defined(AXLORA_VARIANT_STATION_G2) || defined(AXLORA_VARIANT_SENSECAP_SOLAR) || defined(AXLORA_VARIANT_HTIT_WB32LAF)

namespace axlora::radio {
namespace {

static volatile bool rxFlag_ = false;

IRAM_ATTR static void onDio1Interrupt() {
  rxFlag_ = true;
}

constexpr uint32_t radioLibPin(int pin) {
  return pin >= 0 ? static_cast<uint32_t>(pin) : RADIOLIB_NC;
}

class Sx1262Driver final : public Driver {
 public:
  Result init() override {
    if constexpr (variant::PIN_LED_TX >= 0) {
      pinMode(variant::PIN_LED_TX, OUTPUT);
      digitalWrite(variant::PIN_LED_TX, LOW);
    }
    if constexpr (variant::PIN_LED_RX >= 0) {
      pinMode(variant::PIN_LED_RX, OUTPUT);
      digitalWrite(variant::PIN_LED_RX, LOW);
    }
#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
    SPI.setPins(variant::PIN_RADIO_SPI_MISO, variant::PIN_RADIO_SPI_SCK,
                variant::PIN_RADIO_SPI_MOSI);
    SPI.begin();
#else
    SPI.begin(variant::PIN_SPI_SCK, variant::PIN_SPI_MISO,
              variant::PIN_SPI_MOSI, variant::PIN_RADIO_CS);
#endif
#if defined(AXLORA_VARIANT_HELTEC_V4)
    initFrontEnd();
#endif
    const int16_t state = radio_.begin(variant::DEFAULT_FREQUENCY_MHZ,
                                       variant::DEFAULT_BANDWIDTH_KHZ,
                                       variant::DEFAULT_SPREADING_FACTOR,
                                       variant::DEFAULT_CODING_RATE,
                                       variant::DEFAULT_SYNC_WORD,
                                       variant::DEFAULT_TX_POWER_DBM,
                                       variant::PREAMBLE_LENGTH,
                                       variant::TCXO_VOLTAGE);
    if (state != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 init failed: %d", state);
      return Result::HardwareError;
    }
#if defined(AXLORA_VARIANT_STATION_G2) || defined(AXLORA_VARIANT_SENSECAP_SOLAR) || defined(AXLORA_VARIANT_HELTEC_V4)
    int16_t configState = radio_.setCurrentLimit(variant::DEFAULT_CURRENT_LIMIT_MA);
    if (configState == RADIOLIB_ERR_NONE) {
#if defined(AXLORA_VARIANT_SENSECAP_SOLAR)
      configState = radio_.setRxBoostedGainMode(true);
#else
      configState = radio_.setRxBoostedGainMode(false);
#endif
    }
    if (configState == RADIOLIB_ERR_NONE) {
      configState = radio_.setDio2AsRfSwitch(variant::USE_DIO2_RF_SWITCH);
    }
    if (configState != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 configuration failed: %d", configState);
      return Result::HardwareError;
    }
#elif defined(AXLORA_VARIANT_HELTEC_V3)
    const int16_t currentLimitState = radio_.setCurrentLimit(variant::DEFAULT_CURRENT_LIMIT_MA);
    if (currentLimitState != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 current limit configuration failed: %d", currentLimitState);
      return Result::HardwareError;
    }
    const int16_t rfSwitchState = radio_.setDio2AsRfSwitch(variant::USE_DIO2_RF_SWITCH);
    if (rfSwitchState != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 DIO2 RF switch configuration failed: %d", rfSwitchState);
      return Result::HardwareError;
    }
#else
    radio_.setDio2AsRfSwitch(variant::USE_DIO2_RF_SWITCH);
#endif
    if constexpr (variant::HAS_EXTERNAL_RF_SWITCH) {
      radio_.setRfSwitchPins(radioLibPin(variant::PIN_RADIO_RXEN),
                             radioLibPin(variant::PIN_RADIO_TXEN));
    }
#if defined(AXLORA_VARIANT_STATION_G2) || defined(AXLORA_VARIANT_SENSECAP_SOLAR) || defined(AXLORA_VARIANT_HELTEC_V4)
    configState = radio_.setCRC(true);
    if (configState != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 CRC configuration failed: %d", configState);
      return Result::HardwareError;
    }
#else
    radio_.setCRC(true);
#endif
    radio_.setDio1Action(onDio1Interrupt);
#if defined(AXLORA_VARIANT_STATION_G2) || defined(AXLORA_VARIANT_SENSECAP_SOLAR) || defined(AXLORA_VARIANT_HELTEC_V4)
    configState = radio_.startReceive();
    if (configState != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 receive start failed: %d", configState);
      return Result::HardwareError;
    }
#else
    radio_.startReceive();
#endif
    return Result::Ok;
  }

  Result send(const uint8_t* data, size_t len) override {
    updateRxLed();
    if (data == nullptr || len == 0) return Result::Invalid;
    if (len > MAX_LORA_PACKET_BYTES) return Result::TooLarge;
    const uint32_t now = util::nowMs();
    if (!canTransmit(now)) {
      ++stats().dutyDrops;
      LOG_RADIO("tx deferred by duty-cycle len=%u", static_cast<unsigned>(len));
      return Result::Busy;
    }
    setTxLed(true);
#if defined(AXLORA_VARIANT_HELTEC_V4)
    digitalWrite(femTxPin_, HIGH);
#endif
    const int16_t state = radio_.transmit(const_cast<uint8_t*>(data), len);
#if defined(AXLORA_VARIANT_HELTEC_V4)
    digitalWrite(femTxPin_, LOW);  // Return to RX even on a transmit timeout.
#endif
#if defined(AXLORA_VARIANT_HELTEC_V3)
    txLedHolding_ = state == RADIOLIB_ERR_NONE;
    if (txLedHolding_) {
      txLedHoldStartedMs_ = util::nowMs();
    } else {
      setTxLed(false);
    }
#else
    setTxLed(false);
#endif
    rxFlag_ = false;          // clear any RX interrupt that fired during TX
    const int16_t receiveState = radio_.startReceive();
    if (state != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 transmit failed: %d", state);
    }
    if (receiveState != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 receive restart failed: %d", receiveState);
    }
    if (state == RADIOLIB_ERR_NONE) {
      lastTxMs_      = now;
      lastAirTimeMs_ = estimateAirtimeMs(len);
      ++stats().txOk;
      LOG_RADIO("tx ok len=%u airtime=%lu ms",
                static_cast<unsigned>(len),
                static_cast<unsigned long>(lastAirTimeMs_));
      return Result::Ok;
    }
    ++stats().txFail;
    return Result::HardwareError;
  }

  Result receive(RxPacket& packet) override {
#if defined(AXLORA_VARIANT_HELTEC_V3)
    if (txLedHolding_ && util::elapsed(util::nowMs(), txLedHoldStartedMs_, kTxLedHoldMs)) {
      setTxLed(false);
      txLedHolding_ = false;
    }
#endif
    updateRxLed();
    if (!rxFlag_) return Result::NoPacket;
    rxFlag_ = false;

    packet.len = radio_.getPacketLength();
    if (packet.len == 0 || packet.len > sizeof(packet.data)) {
      radio_.startReceive();
      return Result::NoPacket;
    }
    const int16_t state = radio_.readData(packet.data, packet.len);
    if (state == RADIOLIB_ERR_NONE) {
      pulseRxLed();
      packet.rssi = radio_.getRSSI();
      packet.snr  = radio_.getSNR();
      ++stats().rxOk;
      radio_.startReceive();
      return Result::Ok;
    }
    if (state == RADIOLIB_ERR_CRC_MISMATCH) {
      ++stats().rxFail;
    }
    radio_.startReceive();
    return Result::NoPacket;
  }

  Result setFrequency(float frequencyMHz) override {
    const int16_t s = radio_.setFrequency(frequencyMHz);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    radio_.startReceive();
    return Result::Ok;
  }

  Result setFrequencyCorrection(float correctionMHz) override {
    (void)correctionMHz;
    return Result::Ok;
  }

  Result setPower(int8_t powerDbm) override {
    if (powerDbm > variant::MAX_TX_POWER_DBM) powerDbm = variant::MAX_TX_POWER_DBM;
    return radio_.setOutputPower(powerDbm) == RADIOLIB_ERR_NONE
               ? Result::Ok : Result::HardwareError;
  }

  Result setSpreadingFactor(uint8_t sf) override {
    const int16_t s = radio_.setSpreadingFactor(sf);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    radio_.startReceive();
    return Result::Ok;
  }

  Result setBandwidth(float bandwidthKhz) override {
    const int16_t s = radio_.setBandwidth(bandwidthKhz);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    radio_.startReceive();
    return Result::Ok;
  }

  Result setCodingRate(uint8_t cr) override {
    const int16_t s = radio_.setCodingRate(cr);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    radio_.startReceive();
    return Result::Ok;
  }

  void setDutyCycle(bool enabled, uint32_t dutyCyclePpm) override {
    dutyCycleEnabled_ = enabled;
    dutyCyclePpm_ = dutyCyclePpm == 0 ? variant::DUTY_CYCLE_PPM : dutyCyclePpm;
  }

  bool dutyCycleEnabled() const override { return dutyCycleEnabled_; }
  uint32_t dutyCyclePpm() const override { return dutyCyclePpm_; }

  float getRSSI()   override { return radio_.getRSSI(); }
  float getSNR()    override { return radio_.getSNR(); }
  void  sleep()     override { radio_.sleep(); }
  void  standby()   override { radio_.standby(); }

 private:
#if defined(AXLORA_VARIANT_HELTEC_V4)
  int femTxPin_ = -1;

  void initFrontEnd() {
    // Read the board strap before driving CSD. DIO2 handles the other RF switch input.
    pinMode(variant::PIN_FEM_ENABLE, INPUT);
    pinMode(variant::PIN_FEM_POWER, OUTPUT);
    digitalWrite(variant::PIN_FEM_POWER, HIGH);
    delay(5);
    const bool kct = digitalRead(variant::PIN_FEM_ENABLE) == HIGH;
    femTxPin_ = kct ? variant::PIN_KCT8103L_CTX : variant::PIN_GC1109_CPS;
    pinMode(femTxPin_, OUTPUT);
    digitalWrite(femTxPin_, LOW);
    pinMode(variant::PIN_FEM_ENABLE, OUTPUT);
    digitalWrite(variant::PIN_FEM_ENABLE, HIGH);
    LOG_RADIO("Heltec V4 front end: %s", kct ? "KCT8103L" : "GC1109");
  }
#endif

  void updateRxLed() {
    if constexpr (variant::PIN_LED_RX >= 0) {
      if (rxLedOffMs_ != 0 &&
          static_cast<int32_t>(util::nowMs() - rxLedOffMs_) >= 0) {
        digitalWrite(variant::PIN_LED_RX, LOW);
        rxLedOffMs_ = 0;
      }
    }
  }

  void pulseRxLed() {
    if constexpr (variant::PIN_LED_RX >= 0) {
      digitalWrite(variant::PIN_LED_RX, HIGH);
      rxLedOffMs_ = util::nowMs() + 25;
    }
  }

  void setTxLed(bool on) {
    if constexpr (variant::PIN_LED_TX >= 0) {
      digitalWrite(variant::PIN_LED_TX, on ? HIGH : LOW);
    }
  }

  uint32_t estimateAirtimeMs(size_t len) {
    const RadioLibTime_t airtimeUs = radio_.getTimeOnAir(len);
    const uint32_t airtimeMs = static_cast<uint32_t>((airtimeUs + 999) / 1000);
    return airtimeMs == 0 ? 1 : airtimeMs;
  }

  bool canTransmit(uint32_t now) const {
    if (!dutyCycleEnabled_) return true;
    if (lastTxMs_ == 0) return true;
    const uint32_t minGap = (lastAirTimeMs_ * 1000000UL) / dutyCyclePpm_;
    return util::elapsed(now, lastTxMs_, minGap);
  }

  Module  module_{radioLibPin(variant::PIN_RADIO_CS),
                  radioLibPin(variant::PIN_RADIO_DIO1),
                  radioLibPin(variant::PIN_RADIO_RST),
                  radioLibPin(variant::PIN_RADIO_BUSY)};
  SX1262  radio_{&module_};
  uint32_t lastTxMs_      = 0;
  uint32_t lastAirTimeMs_ = 0;
  uint32_t rxLedOffMs_    = 0;
#if defined(AXLORA_VARIANT_HELTEC_V3)
  static constexpr uint32_t kTxLedHoldMs = 500;
  uint32_t txLedHoldStartedMs_ = 0;
  bool txLedHolding_ = false;
#endif
  bool dutyCycleEnabled_  = true;
  uint32_t dutyCyclePpm_  = variant::DUTY_CYCLE_PPM;
};

Sx1262Driver sx1262Driver;

}  // namespace

Driver& driver() { return sx1262Driver; }

}  // namespace axlora::radio

#endif
