#include "tnc.h"
#include "console_output.h"
#include "util/log.h"
#include <string.h>
#if defined(AXLORA_VARIANT_RAK3112)
#include "variant/rak3112_sensors.h"
#endif

namespace axlora::tnc {
namespace {
constexpr char signature[] = "AXLoRaTNC";
constexpr size_t headerSize = 15;
constexpr size_t replyCapacity = 2048;
constexpr size_t chunkSize = 240;
constexpr uint8_t errorFlag = 4;

bool allowedCommand(const char* line) {
  char command[24]{}, argument[24]{};
  sscanf(line, "%23s %23s", command, argument);
  if (!strcmp(command, "config")) {
    if (!strcmp(argument, "set") || !strcmp(argument, "import")) {
      char id[24]{}, field[24]{};
      sscanf(line, "%23s %23s %23s %23s", command, argument, id, field);
      if (!strcmp(field, "wifi") || !strcmp(field, "ssid") || !strcmp(field, "password")) return false;
    }
    return !strcmp(argument, "get") || !strcmp(argument, "export") ||
           !strcmp(argument, "defaults") || !strcmp(argument, "monitor") ||
           !strcmp(argument, "set") || !strcmp(argument, "import");
  }
  if (!strcmp(command, "beacon") && !strcmp(argument, "now")) return false;
  if (!strcmp(command, "node") && !strcmp(argument, "broadcast")) return false;
  static constexpr const char* allowed[] = {
    "help", "info", "callsign", "stats", "radio", "duty", "profile",
    "beacon", "mheard", "digi", "digialias", "node", "nodes", "routes",
    "ax25", "manager", "environment", "rtc"
  };
  for (const char* name : allowed) if (!strcmp(command, name)) return true;
  return false;
}
}

void Tnc::replyKissControl(KissSource source, uint8_t operation, uint16_t id,
                          const char* text, size_t len, uint8_t flags) {
  size_t offset = 0;
  uint8_t sequence = 0;
  do {
    ax25::KissFrame frame{};
    frame.command = ax25::KissCommand::AxLoRaControl;
    memcpy(frame.data, signature, sizeof(signature) - 1);
    frame.data[9] = 1;
    frame.data[10] = operation | 0x80;
    frame.data[11] = static_cast<uint8_t>(id);
    frame.data[12] = static_cast<uint8_t>(id >> 8);
    frame.data[13] = sequence++;
    const size_t count = len - offset < chunkSize ? len - offset : chunkSize;
    frame.data[14] = flags | (offset + count < len ? 1 : 0);
    memcpy(frame.data + headerSize, text + offset, count);
    frame.len = headerSize + count;
    uint8_t encoded[2 * (headerSize + chunkSize) + 4]{};
    size_t encodedLen = 0;
    if (!ax25::encodeKiss(frame, encoded, sizeof(encoded), encodedLen)) {
      LOG_ERR("KISS control encoding failed");
      return;
    }
    if (source == KissSource::Serial) {
      size_t sent = 0;
      const uint32_t start = millis();
      while (sent < encodedLen) {
        const int room = Serial.availableForWrite();
        if (room > 0) {
          const size_t count = encodedLen - sent < static_cast<size_t>(room)
              ? encodedLen - sent : static_cast<size_t>(room);
          sent += Serial.write(encoded + sent, count);
        }
        if (static_cast<uint32_t>(millis() - start) >= 2000) {
          ++kissOutPartialWrites_;
          return;
        }
        if (sent < encodedLen) delay(1);
      }
    } else if (source == KissSource::Tcp) {
#if defined(AXLORA_VARIANT_STATION_G2)
      if (!wifiKiss_.active()) return;
      wifiKiss_.sendFrame(encoded, encodedLen);
#endif
    } else {
#if defined(AXLORA_BLE_KISS) && !defined(AXLORA_RELAY)
      if (!bleKiss_.active()) return;
      bleKiss_.sendFrame(encoded, encodedLen);
#endif
    }
    ++kissOutFrames_;
    offset += count;
  } while (offset < len);
}

void Tnc::handleKissControl(const ax25::KissFrame& frame, KissSource source) {
  // Unknown vendors and ports are ignored, never interpreted as radio data.
  if (frame.port != 0 || frame.len < headerSize ||
      memcmp(frame.data, signature, sizeof(signature) - 1) != 0) return;
  const uint8_t operation = frame.data[10];
  if (operation & 0x80) return;
  const uint16_t id = frame.data[11] | (static_cast<uint16_t>(frame.data[12]) << 8);
  auto fail = [&](const char* text) {
    replyKissControl(source, operation, id, text, strlen(text), errorFlag);
  };
  if (frame.data[9] != 1 || frame.data[13] != 0 || frame.data[14] != 0) {
    fail("Unsupported version or invalid request header");
    return;
  }
  if (operation == 1 && frame.len == headerSize) {
    const char* identity =
        "{\"product\":\"AXLoRaTNC\",\"protocol\":1,\"configSchema\":1,"
        "\"maxCommand\":240,\"maxReply\":2048,\"safeConsole\":true}";
    replyKissControl(source, operation, id, identity, strlen(identity));
    return;
  }
  if (operation != 2 || frame.len == headerSize || frame.len - headerSize > 240) {
    fail("Invalid operation or command length");
    return;
  }
  char command[241]{};
  const size_t len = frame.len - headerSize;
  for (size_t i = 0; i < len; ++i) {
    if (frame.data[headerSize + i] < 32 || frame.data[headerSize + i] > 126) {
      fail("Commands must be printable ASCII without line endings");
      return;
    }
  }
  memcpy(command, frame.data + headerSize, len);
  if (command[0] == ' ' || !allowedCommand(command)) {
    fail("Command not permitted over KISS control");
    return;
  }
  if (controlEnvironmentPending_) {
    fail("Busy: environmental reading pending");
    return;
  }
#if defined(AXLORA_VARIANT_RAK3112)
  if (!strncmp(command, "environment", 11) && (command[11] == 0 || command[11] == ' ')) {
    const char* args = command + 11;
    while (*args == ' ') ++args;
    if (*args) {
      fail("usage: environment");
      return;
    }
    const auto result = variant::wisblock::startEnvironment();
    if (result == variant::wisblock::Result::Pending) {
      controlEnvironmentPending_ = true;
      controlEnvironmentSource_ = source;
      controlEnvironmentId_ = id;
    } else {
      fail(result == variant::wisblock::Result::Busy
          ? "environment: already reading" : "environment: sensor unavailable");
    }
    return;
  }
#endif
  char* output = static_cast<char*>(malloc(replyCapacity));
  if (!output) {
    fail("Insufficient memory for console response");
    return;
  }
  const bool logging = util::logEnabled();
  util::setLogEnabled(false);
  consoleOutput().capture(output, replyCapacity);
  handleConsoleLine(command);
  const size_t length = consoleOutput().size();
  const bool truncated = consoleOutput().truncated();
  consoleOutput().release();
  util::setLogEnabled(logging);
  replyKissControl(source, operation, id, output, length, truncated ? 2 : 0);
  free(output);
}

void Tnc::completeKissEnvironment(const char* text) {
  controlEnvironmentPending_ = false;
  if (controlEnvironmentSource_ == KissSource::Serial && serialMode_ != SerialMode::Kiss) return;
  replyKissControl(controlEnvironmentSource_, 2, controlEnvironmentId_, text, strlen(text));
}

}
