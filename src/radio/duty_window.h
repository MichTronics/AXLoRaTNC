#pragma once

#include <stdint.h>

namespace axlora::radio {

// One shared budget for all RF traffic. Group TX completions over at most
// 10 seconds, expiring each group an hour after its LAST completion. This
// bounds RAM even for very short packets and never returns airtime early.
class DutyWindow {
 public:
  static constexpr uint32_t WINDOW_MS = 3600000;
  static constexpr uint32_t GAP_MS = 50;
  static constexpr uint32_t NEVER = UINT32_MAX;

  struct Usage {
    uint64_t usedUs;
    uint64_t remainingUs;
    uint64_t reserveUs;
    uint32_t packets;
    uint32_t lastUs;

    uint64_t dataUs() const { return remainingUs > reserveUs ? remainingUs - reserveUs : 0; }
    double percent() const { return static_cast<double>(usedUs) / 36000000.0; }
  };

  void expire(uint32_t now) {
    while (count_ && now - groups_[head_].endMs >= WINDOW_MS) {
      usedUs_ -= groups_[head_].airtimeUs;
      packets_ -= groups_[head_].packets;
      head_ = (head_ + 1) % CAPACITY;
      --count_;
    }
  }

  Usage usage(uint32_t now, uint32_t ppm) {
    expire(now);
    const uint64_t budget = static_cast<uint64_t>(ppm) * 3600;
    return {usedUs_, usedUs_ < budget ? budget - usedUs_ : 0,
            budget / 20, packets_, lastUs_};
  }

  // The final 5% of the budget is available only to AX.25 control frames.
  // Return the earliest retry time relative to now, or NEVER if even a
  // completely empty window could not accommodate this frame.
  uint32_t waitMs(uint32_t now, uint32_t ppm, uint32_t airtimeUs, bool control) {
    const Usage u = usage(now, ppm);
    const uint64_t limit = static_cast<uint64_t>(ppm) * 3600 - (control ? 0 : u.reserveUs);
    if (!airtimeUs || airtimeUs > limit) return NEVER;
    uint64_t required = u.usedUs + airtimeUs;
    if (required <= limit) return 0;
    for (uint16_t i = 0; i < count_; ++i) {
      const Group& group = groups_[(head_ + i) % CAPACITY];
      required -= group.airtimeUs;
      if (required <= limit) return WINDOW_MS - (now - group.endMs);
    }
    return NEVER;
  }

  void record(uint32_t endMs, uint32_t airtimeUs, bool success) {
    expire(endMs);
    if (!count_ || endMs - groupStartMs_ >= GROUP_MS) {
      groupStartMs_ = endMs;
      groups_[(head_ + count_) % CAPACITY] = {};
      ++count_;
    }
    Group& group = groups_[(head_ + count_ - 1) % CAPACITY];
    group.endMs = endMs;
    group.airtimeUs += airtimeUs;
    usedUs_ += airtimeUs;
    lastUs_ = airtimeUs;
    if (success) {
      ++group.packets;
      ++packets_;
    }
  }

 private:
  static constexpr uint32_t GROUP_MS = 10000;
  static constexpr uint16_t CAPACITY = WINDOW_MS / GROUP_MS + 1;
  struct Group {
    uint32_t endMs;
    uint32_t airtimeUs;
    uint32_t packets;
  };
  Group groups_[CAPACITY]{};
  uint16_t head_ = 0;
  uint16_t count_ = 0;
  uint32_t groupStartMs_ = 0;
  uint64_t usedUs_ = 0;
  uint32_t packets_ = 0;
  uint32_t lastUs_ = 0;
};

}  // namespace axlora::radio
