#pragma once

#include <RadioLib.h>
#include <type_traits>
#include "radio.h"
#include "util/timer.h"

namespace axlora::radio {

// DIO stays asserted until RadioLib clears the IRQ. Poll the level, so a
// delayed loop or an old TX interrupt cannot be mistaken for an RX packet.
template<class Chip>
class LoRaDriver : public Driver {
  static constexpr bool sx126x = std::is_same<Chip, SX1262>::value;
  static constexpr uint32_t TX_DONE = sx126x ? RADIOLIB_SX126X_IRQ_TX_DONE
                                             : RADIOLIB_SX127X_CLEAR_IRQ_FLAG_TX_DONE;
  uint32_t txStart_ = 0, timeoutMs_ = 0, lastRecovery_ = 0;
  uint32_t detectedAt_ = 0, holdMs_ = 0;
  uint8_t failures_ = 0;
  bool active_ = false;

 protected:
  Module module_;
  Chip radio_;
  explicit LoRaDriver(uint32_t aux)
      : module_(variant::PIN_RADIO_CS, variant::PIN_RADIO_DIO1, variant::PIN_RADIO_RST, aux),
        radio_(&module_) {}

  virtual void setTransmitting(bool enabled) = 0;

  Result armReceive() {
    holdMs_ = 0;
    int16_t state;
    if constexpr (sx126x) {
      // Enable preamble status without mapping it to the packet-done pin.
      state = radio_.startReceive(RADIOLIB_SX126X_RX_TIMEOUT_INF,
          RADIOLIB_IRQ_RX_DEFAULT_FLAGS | (1UL << RADIOLIB_IRQ_PREAMBLE_DETECTED),
          RADIOLIB_IRQ_RX_DEFAULT_MASK, 0);
    } else {
      state = radio_.startReceive();
    }
    if (state != RADIOLIB_ERR_NONE) {
      lastRecovery_ = millis();
      if (failures_ < 255) ++failures_;
      ++stats().rxRestartFailures;
      return Result::HardwareError;
    }
    if (failures_) ++stats().rxRecoveries;
    failures_ = 0;
    return Result::Ok;
  }

  bool packetReady() {
    if (active_) return false;
    if (failures_) {
      if (util::elapsed(millis(), lastRecovery_, 50)) armReceive();
      return false;
    }
    return digitalRead(variant::PIN_RADIO_DIO1);
  }

 private:
  // Keep the receiver running. A separate CAD scan puts the chip in
  // standby first and can destroy a header that is already being decoded.
  bool receiving() {
    if (failures_ || packetReady()) return true;
    if constexpr (!sx126x) {
      // RxOngoing can remain set while continuous RX is idle.
      constexpr uint8_t signalDetectedOrSynchronized = 0x03;
      return (radio_.getModemStatus() & signalDetectedOrSynchronized) || packetReady();
    } else {
      const auto irq = radio_.getIrqFlags();
      if (irq & RADIOLIB_SX126X_IRQ_RX_DONE) return true;
      // Preamble and header flags latch even on noise. Consume each edge
      // once and bound the hold by the current modem's time on air.
      constexpr auto flags = RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED |
                             RADIOLIB_SX126X_IRQ_HEADER_VALID;
      if (irq & flags) {
        radio_.clearIrqFlags(irq & flags);
        const size_t bytes = (irq & RADIOLIB_SX126X_IRQ_HEADER_VALID) ? MAX_LORA_PACKET_BYTES : 0;
        const uint32_t ms = radio_.getTimeOnAir(bytes) / 1000 + 30;
        const uint32_t now = millis();
        if (now - detectedAt_ >= holdMs_ || holdMs_ - (now - detectedAt_) < ms) {
          detectedAt_ = now;
          holdMs_ = ms;
        }
      }
      return !util::elapsed(millis(), detectedAt_, holdMs_) || packetReady();
    }
  }

  void endTx() {
    active_ = false;
    radio_.finishTransmit();
    setTransmitting(false);
    armReceive();
  }

 public:
  bool needsInit() const override { return failures_ >= 4; }

  Result send(const uint8_t* data, size_t len) override {
    if (!data || !len) return Result::Invalid;
    if (len > MAX_LORA_PACKET_BYTES) return Result::TooLarge;
    if (active_ || receiving()) return Result::Busy;

    // Split RadioLib startTransmit at the point where emission becomes possible.
    RadioModeConfig_t cfg{};
    cfg.transmit.data = data;
    cfg.transmit.len = len;
    cfg.transmit.addr = 0;
    if (radio_.stageMode(RADIOLIB_RADIO_MODE_TX, &cfg) != RADIOLIB_ERR_NONE) {
      ++stats().txFail;
      armReceive();
      return Result::StartFailed;
    }
    timeoutMs_ = 100 + 2 * (radio_.getTimeOnAir(len) / 1000);
    setTransmitting(true);
    txStart_ = millis();
    if (radio_.launchMode() != RADIOLIB_ERR_NONE) {
      endTx();
      ++stats().txFail;
      return Result::HardwareError;
    }
    active_ = true;
    return Result::InProgress;
  }

  Result pollTx() override {
    if (!active_) return Result::HardwareError;
    const bool expired = util::elapsed(millis(), txStart_, timeoutMs_);
    if (!expired && !digitalRead(variant::PIN_RADIO_DIO1)) return Result::InProgress;
    const bool sent = radio_.getIrqFlags() & TX_DONE;
    if (!sent && !expired) return Result::InProgress;
    endTx();
    if (sent) {
      ++stats().txOk;
      return Result::Ok;
    }
    ++stats().txTimeouts;
    ++stats().txFail;
    return Result::HardwareError;
  }

  void sleep() override {
    if (active_) setTransmitting(false);
    active_ = false;
    radio_.sleep();
  }
};

}  // namespace axlora::radio
