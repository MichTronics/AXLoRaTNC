#include "lora_driver.h"
#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>
#include "util/timer.h"
#include "util/log.h"

#if defined(AXLORA_VARIANT_DEVKITV1_E22) || defined(AXLORA_VARIANT_HELTEC_V3) || defined(AXLORA_VARIANT_HELTEC_V4) || defined(AXLORA_VARIANT_TBEAM_SUPREME_433) || defined(AXLORA_VARIANT_STATION_G2) || defined(AXLORA_VARIANT_SENSECAP_SOLAR) || defined(AXLORA_VARIANT_HTIT_WB32LAF) || defined(AXLORA_VARIANT_RAK3112)

namespace axlora::radio {
namespace {

constexpr uint32_t radioLibPin(int pin) {
  return pin >= 0 ? static_cast<uint32_t>(pin) : RADIOLIB_NC;
}

class Sx1262Driver final : public LoRaDriver<SX1262> {
 public:
  Sx1262Driver() : LoRaDriver(radioLibPin(variant::PIN_RADIO_BUSY)) {}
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
#if defined(AXLORA_VARIANT_STATION_G2) || defined(AXLORA_VARIANT_SENSECAP_SOLAR) || defined(AXLORA_VARIANT_HELTEC_V4) || defined(AXLORA_VARIANT_RAK3112)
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
#if defined(AXLORA_VARIANT_STATION_G2) || defined(AXLORA_VARIANT_SENSECAP_SOLAR) || defined(AXLORA_VARIANT_HELTEC_V4) || defined(AXLORA_VARIANT_RAK3112)
    configState = radio_.setCRC(true);
    if (configState != RADIOLIB_ERR_NONE) {
      LOG_ERR("SX1262 CRC configuration failed: %d", configState);
      return Result::HardwareError;
    }
#else
    radio_.setCRC(true);
#endif
    return armReceive();
  }

  void setTransmitting(bool enabled) override {
#if defined(AXLORA_VARIANT_HELTEC_V4)
    digitalWrite(femTxPin_, enabled ? HIGH : LOW);
#endif
#if defined(AXLORA_VARIANT_HELTEC_V3)
    txLedHolding_ = !enabled;
    if (!enabled) {
      txLedHoldStartedMs_ = util::nowMs();
      return;
    }
#endif
    setTxLed(enabled);
  }

  Result receive(RxPacket& packet) override {
#if defined(AXLORA_VARIANT_HELTEC_V3)
    if (txLedHolding_ && util::elapsed(util::nowMs(), txLedHoldStartedMs_, kTxLedHoldMs)) {
      setTxLed(false);
      txLedHolding_ = false;
    }
#endif
    updateRxLed();
    if (!packetReady()) return Result::NoPacket;

    packet.len = radio_.getPacketLength();
    if (packet.len == 0 || packet.len > sizeof(packet.data)) {
      armReceive();
      return Result::NoPacket;
    }
    const int16_t state = radio_.readData(packet.data, packet.len);
    if (state == RADIOLIB_ERR_NONE) {
      pulseRxLed();
      packet.rssi = radio_.getRSSI();
      packet.snr  = radio_.getSNR();
      ++stats().rxOk;
      armReceive();
      return Result::Ok;
    }
    if (state == RADIOLIB_ERR_CRC_MISMATCH) {
      ++stats().rxFail;
    }
    armReceive();
    return Result::NoPacket;
  }

  Result setFrequency(float frequencyMHz) override {
    const int16_t s = radio_.setFrequency(frequencyMHz);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    return armReceive();
  }

  Result setFrequencyCorrection(float correctionMHz) override {
    (void)correctionMHz;
    return Result::Ok;
  }

  Result setPower(int8_t powerDbm) override {
    if (powerDbm > variant::MAX_TX_POWER_DBM) powerDbm = variant::MAX_TX_POWER_DBM;
    if (radio_.setOutputPower(powerDbm) != RADIOLIB_ERR_NONE) return Result::HardwareError;
    return armReceive();
  }

  Result setSpreadingFactor(uint8_t sf) override {
    const int16_t s = radio_.setSpreadingFactor(sf);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    return armReceive();
  }

  Result setBandwidth(float bandwidthKhz) override {
    const int16_t s = radio_.setBandwidth(bandwidthKhz);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    return armReceive();
  }

  Result setCodingRate(uint8_t cr) override {
    const int16_t s = radio_.setCodingRate(cr);
    if (s != RADIOLIB_ERR_NONE) return Result::HardwareError;
    return armReceive();
  }

  uint32_t airtimeUs(size_t len) override {
    return radio_.getTimeOnAir(len);
  }

  float getRSSI()   override { return radio_.getRSSI(); }
  float getSNR()    override { return radio_.getSNR(); }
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

  uint32_t rxLedOffMs_    = 0;
#if defined(AXLORA_VARIANT_HELTEC_V3)
  static constexpr uint32_t kTxLedHoldMs = 500;
  uint32_t txLedHoldStartedMs_ = 0;
  bool txLedHolding_ = false;
#endif
};

Sx1262Driver sx1262Driver;

}  // namespace

Driver& driver() { return sx1262Driver; }

}  // namespace axlora::radio

#endif
