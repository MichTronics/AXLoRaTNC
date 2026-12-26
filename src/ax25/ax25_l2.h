#pragma once

#include <stddef.h>
#include <stdint.h>
#include "ax25_addr.h"
#include "ax25_frame.h"
#include "ax25_timers.h"
#include "axlora_config.h"
#include "util/ringbuffer.h"

namespace axlora::ax25 {

enum class LinkState : uint8_t {
  Disconnected,
  Connecting,
  Connected,
  Disconnecting,
  Recovery,
};

struct L2Config {
  Address local{};
  uint32_t t1Ms = 3000;
  uint32_t t2Ms = 500;
  uint32_t t3Ms = 30000;
  uint32_t t4Ms = 60000;  // RNR busy-timeout; 0 = disabled
  uint8_t n2 = 5;
  uint16_t iPollLength = 128;
};

struct L2Stats {
  uint32_t uiRx = 0;
  uint32_t uiTx = 0;
  uint32_t iRx = 0;
  uint32_t iTx = 0;
  uint32_t retries = 0;
  uint32_t t1Expired = 0;
  uint32_t retx = 0;
  uint32_t rrRx = 0;
  uint32_t rrTx = 0;
  uint32_t rejRx = 0;
  uint32_t rejTx = 0;
  uint32_t srejTx = 0;
  uint32_t srejRx = 0;
  uint32_t fcsDrops = 0;
  uint32_t stateChanges = 0;
  uint32_t queued = 0;
  uint32_t queueDrops = 0;
  uint32_t frmrTx = 0;
  uint32_t sabmeRx = 0;
  uint32_t xidRx = 0;
  uint32_t testRx = 0;
  uint32_t nrInvalid = 0;
};

class LinkLayer {
 public:
  using TxCallback = bool (*)(const uint8_t* data, size_t len, void* ctx);
  using DataCallback = bool (*)(const uint8_t* data, size_t len, bool connected, void* ctx);
  using ReadyCallback = bool (*)(void* ctx);

  void begin(const L2Config& config, TxCallback tx, DataCallback data, void* ctx,
             ReadyCallback ready = nullptr, bool asynchronousTx = false);
  void loop();
  bool sendUi(const Address& destination, const uint8_t* data, size_t len,
              const Address* path = nullptr, uint8_t pathCount = 0, bool poll = false,
              const Address* source = nullptr);
  bool connectTo(const Address& destination);
  bool disconnect();
  bool sendConnected(const uint8_t* data, size_t len);
  size_t connectedQueueSize() const { return txQueue_.size(); }
  size_t connectedQueueFree() const { return txQueue_.free(); }
  size_t connectedWindowFree() const {
    const uint8_t outstanding = outstandingCount();
    return outstanding < maxFrame_ ? static_cast<size_t>(maxFrame_ - outstanding) : 0;
  }
  bool connectedPeerBusy() const { return peerBusy_; }
  uint8_t hostState() const;
  uint8_t hostRetryCount() const {
    return state_ == LinkState::Disconnected ? 0 :
        retryCount_ == UINT8_MAX ? UINT8_MAX :
        retryCount_ + (t1_.running() || waitingTx_ ? 1 : 0);
  }
  uint16_t initialRtt() const { return static_cast<uint16_t>(config_.t1Ms / 10); }
  uint8_t retryLimit() const { return config_.n2; }
  uint8_t maxFrame() const { return maxFrame_; }
  void setPath(const Address* repeaters, uint8_t count);
  const Address* path() const { return path_; }
  uint8_t pathCount() const { return pathCount_; }
  uint8_t outstandingFrameCount() const { return outstandingCount(); }
  uint8_t retryCount() const { return retryCount_; }
  uint32_t resetCount() const { return resetCount_; }
  const char* disconnectReason() const { return disconnectReason_; }
  const uint8_t* rejectedFrame() const { return rejectedFrame_; }
  void setTimers(uint32_t t1Ms, uint32_t t2Ms, uint32_t t3Ms, uint32_t t4Ms = 60000);
  void setRetryLimit(uint8_t n2);
  void setIPollLength(uint16_t length) { config_.iPollLength = length; }
  void setMaxFrame(uint8_t maxFrame);
  uint32_t currentTxToken() const { return currentTxToken_; }
  uint32_t currentTxEpoch() const { return currentTxEpoch_; }
  bool txTokenCurrent(uint32_t token) const { return token == 0 || token == waitingTx_; }
  bool txEpochCurrent(uint32_t epoch) const { return epoch == 0 || epoch == txEpoch_; }
  bool txFrameCurrent(const uint8_t* data, size_t len) const;
  void notifyTxSent(uint32_t token, const uint8_t* data, size_t len);
  void notifyTxFailed(uint32_t token, const uint8_t* data, size_t len);
  void receive(const uint8_t* data, size_t len);
  void printStats() const;
  void printStatus() const;
  LinkState state() const { return state_; }
  const Address& peer() const { return peer_; }
  const Address& local() const { return config_.local; }
  const L2Stats& stats() const { return stats_; }
  bool setLocalAddress(const Address& local);

 private:
  struct QueuedInfo {
    uint8_t data[MAX_INFO_LEN]{};
    size_t len = 0;
  };
  struct WindowSlot {
    bool active = false;
    bool sent = false;
    Frame frame{};
  };
  struct ReceiveSlot {
    bool active = false;
    Frame frame{};
  };

  void setState(LinkState state);
  bool transmit(const Frame& frame, bool remember, bool useLinkPath = true, bool timed = false);
  void stopT1();
  void completeTx(uint32_t token, const uint8_t* data, size_t len);
  bool sendNextQueued();
  bool sendIFrame(const uint8_t* data, size_t len);
  void fillWindow();
  void clearWindow();
  bool windowFull() const;
  bool hasOutstanding() const;
  uint8_t outstandingCount() const;
  void retransmitWindow();
  void pollRetry();
  bool retransmitOne(uint8_t nsValue, bool timed = false);
  void storeOutstanding(const Frame& frame);
  void clearReceiveBuffer();
  bool receiveBuffered(uint8_t nsValue, Frame& out);
  bool storeReceiveBuffered(const Frame& frame);
  bool inReceiveWindow(uint8_t nsValue) const;
  bool deliverIFrame(const Frame& frame);
  void deferAck();
  void clearRejPending();
  void requestRej(uint8_t nrValue, bool final);
  bool sendSupervisoryFrame(SFrameType type, uint8_t nrValue, bool pf, bool command);
  bool sendSupervisoryNr(SFrameType type, uint8_t nrValue, bool poll = false);
  bool sendSupervisoryFinal(SFrameType type, uint8_t nrValue);
  bool sendSupervisory(SFrameType type, bool poll = false);
  bool sendUnnumbered(UFrameType type);
  void handleI(const Frame& frame);
  void handleS(const Frame& frame);
  void handleU(const Frame& frame);
  void processAck(uint8_t nrValue);
  bool nrValid(uint8_t nrValue) const;
  void sendFrmr(uint8_t rejectedControl, bool cr, uint8_t reasonBits);
  void sendXidResponse(const Frame& rxFrame);
  bool addressedToLocal(const Frame& frame) const;
  static const char* stateName(LinkState state);

  L2Config config_{};
  TxCallback tx_ = nullptr;
  DataCallback data_ = nullptr;
  ReadyCallback ready_ = nullptr;
  void* ctx_ = nullptr;
  LinkState state_ = LinkState::Disconnected;
  Address peer_{};
  uint8_t vs_ = 0;
  uint8_t va_ = 0;
  uint8_t vr_ = 0;
  uint8_t retryCount_ = 0;
  uint32_t resetCount_ = 0;
  const char* disconnectReason_ = "DISCONNECTED fm";
  uint8_t rejectedFrame_[3]{};
  bool peerBusy_ = false;
  bool localBusy_ = false;
  Address path_[MAX_REPEATERS]{};
  uint8_t pathCount_ = 0;
  static constexpr uint8_t WINDOW_SIZE = 7;
  WindowSlot window_[WINDOW_SIZE]{};
  ReceiveSlot receiveWindow_[WINDOW_SIZE]{};
  bool srejPending_[8]{};
  static constexpr uint32_t REJ_REPEAT_MS = 2000;
  bool rejPending_ = false;
  uint8_t rejNr_ = 0;
  uint32_t rejLastSentMs_ = 0;
  Timer t1_;
  Timer t2_;
  Timer t3_;
  Timer t4_;  // RNR busy-timeout
  bool asynchronousTx_ = false;
  uint32_t nextTxToken_ = 0;
  uint32_t currentTxToken_ = 0;
  uint32_t waitingTx_ = 0;
  uint32_t txEpoch_ = 1;
  uint32_t currentTxEpoch_ = 0;
  bool  t2PendingAck_ = false;
  uint8_t maxFrame_ = WINDOW_SIZE;
  axlora::util::RingBuffer<QueuedInfo, 13> txQueue_;
  L2Stats stats_{};
};

}
