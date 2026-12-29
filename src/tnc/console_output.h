#pragma once

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace axlora::tnc {

// Redirect only synchronous console output; UART input and ordinary output stay unchanged.
template <typename SerialType>
class ConsoleOutput : public Print {
 public:
  explicit ConsoleOutput(SerialType& serial) : serial_(serial) {}
  using Print::write;
  size_t write(uint8_t byte) override { return write(&byte, 1); }
  size_t write(const uint8_t* data, size_t len) override {
    if (!buffer_) return serial_.write(data, len);
    const size_t room = capacity_ - used_;
    const size_t count = len < room ? len : room;
    memcpy(buffer_ + used_, data, count);
    used_ += count;
    truncated_ |= count != len;
    return len;
  }
  size_t printf(const char* format, ...) {
    va_list args, copy;
    va_start(args, format);
    va_copy(copy, args);
    const int length = vsnprintf(nullptr, 0, format, copy);
    va_end(copy);
    char* text = length >= 0 ? static_cast<char*>(malloc(static_cast<size_t>(length) + 1)) : nullptr;
    if (!text) {
      va_end(args);
      truncated_ = true;
      if (!buffer_) serial_.println("console: output formatting failed");
      return 0;
    }
    vsnprintf(text, static_cast<size_t>(length) + 1, format, args);
    va_end(args);
    const size_t result = write(reinterpret_cast<const uint8_t*>(text), length);
    free(text);
    return result;
  }
  void capture(char* buffer, size_t capacity) {
    buffer_ = buffer;
    capacity_ = capacity;
    used_ = 0;
    truncated_ = false;
  }
  void release() { buffer_ = nullptr; }
  size_t size() const { return used_; }
  bool truncated() const { return truncated_; }
  int available() { return serial_.available(); }
  int availableForWrite() { return serial_.availableForWrite(); }
  int read() { return serial_.read(); }
  void flush() { if (!buffer_) serial_.flush(); }
  void updateBaudRate(uint32_t rate) { serial_.updateBaudRate(rate); }
  void begin(uint32_t rate) { serial_.begin(rate); }
  void setPins(int rx, int tx, int cts, int rts) { serial_.setPins(rx, tx, cts, rts); }
  template <typename Mode>
  void setHwFlowCtrlMode(Mode mode, int threshold) { serial_.setHwFlowCtrlMode(mode, threshold); }

 private:
  SerialType& serial_;
  char* buffer_ = nullptr;
  size_t capacity_ = 0;
  size_t used_ = 0;
  bool truncated_ = false;
};

inline ConsoleOutput<decltype(Serial)>& consoleOutput() {
  static ConsoleOutput<decltype(Serial)> output(Serial);
  return output;
}

}
