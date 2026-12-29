#include "tnc.h"
#include <Arduino.h>
#include <ctype.h>
#include <math.h>
#include <string.h>
#include "console_output.h"
#undef Serial
#define Serial axlora::tnc::consoleOutput()
#if __has_include("axlora_build.h")
#include "axlora_build.h"
#endif
#if defined(NRF52_PLATFORM)
#include "util/nrf_preferences.h"
#else
#include <Preferences.h>
#endif

namespace axlora::tnc {
namespace {
#if defined(NRF52_PLATFORM)
constexpr uint32_t ticksPerSecond = configTICK_RATE_HZ;
#else
constexpr uint32_t ticksPerSecond = 1000;
#endif
constexpr bool sx1276 = variant::RADIO_TYPE == variant::RadioType::SX1276;
constexpr const char* invalid = "Invalid field or value";
constexpr const char* storage = "Settings write failed";
const char* boolean(bool b) { return b ? "true" : "false"; }

// Stream escaped fields, keeping RAM usage independent of the number of stations.
void quoted(const char* text) {
  Serial.print("\"");
  for (; *text; ++text) {
    if (*text == '"' || *text == '\\') Serial.print("\\");
    Serial.write(static_cast<uint8_t>(*text >= 32 && *text <= 126 ? *text : '?'));
  }
  Serial.print("\"");
}

void address(const ax25::Address& addr) {
  char text[12]{};
  ax25::formatAddress(addr, text, sizeof(text));
  quoted(text);
}

bool parseCall(const char* text, ax25::Address& out) {
  const char* p = text;
  while (isalnum(static_cast<unsigned char>(*p))) ++p;
  if (*p && (*p != '-' || !isdigit(p[1]) || (p[2] && (!isdigit(p[2]) || p[3])))) return false;
  return ax25::parseAddress(text, out);
}

// The only accepted string escapes are those produced by JSON.stringify for
// printable ASCII. Reject control characters, partial strings and extra tokens.
bool unquote(char* value) {
  char* dst = value;
  for (char* p = value + 1; *p; ++p) {
    if (*p == '"') {
      if (p[1]) return false;
      *dst = 0;
      return true;
    }
    if (*p == '\\') {
      ++p;
      if (*p != '\\' && *p != '"') return false;
    }
    if (*p < 32 || *p > 126) return false;
    *dst++ = *p;
  }
  return false;
}

struct Settings : Preferences {
  ~Settings() { end(); }
  bool save(const char* key, const char* text) {
    return *text && putString(key, text) == strlen(text);
  }
};
} // namespace

void Tnc::handleConfig(char* args) {
  char* op = strtok(args, " ");
  const char* id = strtok(nullptr, " ");
  if (!id) id = "0";
  if (!op || strlen(id) > 16 || strspn(id, "0123456789abcdefABCDEF") != strlen(id)) {
    Serial.println("usage: config get|defaults|monitor|set <hex id> [field JSON-value]");
    return;
  }
  const char* error = nullptr;
  const bool reboot = !strcmp(op, "reboot");
  if (!strcmp(op, "set") || !strcmp(op, "import")) {
    const char* key = strtok(nullptr, " ");
    char* value = strtok(nullptr, "");
    error = key && value ? setConfig(key, value) : invalid;
  } else if (reboot && transmitting_) {
    error = "TX active";
  }
  Serial.printf("\r\n@AXL %s ", id);
  if (error) {
    Serial.print("{\"error\":"); quoted(error); Serial.println("}");
  } else if (!strcmp(op, "get") || !strcmp(op, "export") || !strcmp(op, "defaults")) {
    printConfig(!strcmp(op, "defaults"));
  } else if (!strcmp(op, "monitor")) {
    printMonitor();
  } else if (!strcmp(op, "set") || !strcmp(op, "import") || reboot) {
    Serial.println("{\"ok\":true}");
    if (reboot) {
      Serial.flush();
#if defined(NRF52_PLATFORM)
      NVIC_SystemReset();
#else
      ESP.restart();
#endif
    }
  } else {
    Serial.println("{\"error\":\"Unknown operation\"}");
  }
}

void Tnc::printConfig(bool defaults) const {
  const auto& r = defaults ? radio::RadioConfig{} : radioConfig_;
  const auto& b = defaults ? BeaconConfig{} : beacon_;
  const auto& d = defaults ? DigipeaterConfig{} : digi_;
  const auto& n = defaults ? NetromConfig{} : netrom_;
  Serial.printf("{\"schema\":1,\"board\":\"%s\",\"chip\":\"%s\",\"maxPower\":%d,\"build\":",
                variant::NAME, sx1276 ? "SX1276" : "SX1262", variant::MAX_TX_POWER_DBM);
#ifdef AXLORA_BUILD
  quoted(AXLORA_BUILD);
#else
  quoted(__DATE__ " " __TIME__);
#endif
#if defined(AXLORA_VARIANT_STATION_G2)
  Serial.printf(",\"hasPassword\":%s", boolean(wifiKiss_.hasPassword()));
#endif
  Serial.print(",\"settings\":{\"callsign\":");
  if (defaults) quoted(variant::DEFAULT_CALLSIGN); else address(local_);
  Serial.printf(",\"frequency\":%.4f,\"bandwidth\":%.2f,\"sf\":%u,\"cr\":%u,\"power\":%d",
                r.frequencyMHz, r.bandwidthKhz, r.spreadingFactor, r.codingRate, r.powerDbm);
  if (sx1276) Serial.printf(",\"correction\":%.1f", r.frequencyCorrectionMHz * 1000.0);
  Serial.printf(",\"guard\":%s,\"duty\":%.4f,\"beacon\":%s,\"interval\":%lu,\"destination\":",
                boolean(defaults || dutyCycleEnabled_), (defaults ? variant::DUTY_CYCLE_PPM : dutyCyclePpm_) / 10000.0,
                boolean(b.enabled), static_cast<unsigned long>(b.intervalMs / 1000));
  if (defaults) quoted("CQ"); else address(b.destination);
  Serial.print(",\"text\":"); quoted(defaults ? "AXLoRaTNC LoRa AX.25" : b.text);
  char path[80]{};
  for (uint8_t i = 0; i < b.pathCount; ++i) {
    if (i) strcat(path, ",");
    ax25::formatAddress(b.path[i], path + strlen(path), sizeof(path) - strlen(path));
  }
  Serial.print(",\"path\":"); quoted(path);
  Serial.printf(",\"digi\":%s,\"mode\":\"%s\",\"wide\":%u,\"digiAlias\":",
                boolean(d.enabled), d.allFrames ? "all" : "ui", d.wide);
  if (d.hasAlias) address(d.alias); else quoted("");
#if defined(AXLORA_RELAY)
  Serial.print(",\"manager\":"); quoted(defaults ? "not configured" : manager_);
#endif
  Serial.printf(",\"node\":%s,\"broadcast\":%lu,\"alias\":", boolean(n.enabled),
                static_cast<unsigned long>(n.broadcastIntervalMs / 1000));
  quoted(defaults ? "AXLORA" : n.alias);
  Serial.print(",\"ident\":"); quoted(defaults ? "AXLoRaTNC NET/ROM node" : n.ident);
#if defined(AXLORA_VARIANT_STATION_G2)
  Serial.print(",\"wifi\":"); quoted(defaults ? "off" : wifiKiss_.modeName());
  Serial.print(",\"ssid\":"); quoted(wifiKiss_.ssid());
#endif
  Serial.println("}}");
}

void Tnc::printMonitor() const {
  Serial.printf("{\"rx\":%lu,\"tx\":%lu,\"bad\":%lu,\"rssi\":%.1f,\"snr\":%.1f,\"heard\":[",
                static_cast<unsigned long>(radioRxFrames_), static_cast<unsigned long>(radioTxDone_),
                static_cast<unsigned long>(radioCrcFail_), lastRssi_, lastSnr_);
  bool comma = false;
  updateUptime();
  for (const auto& e : mheard_) {
    if (!e.active) continue;
    if (comma) Serial.print(",");
    comma = true;
    Serial.print("["); address(e.source); Serial.print(","); address(e.destination);
    Serial.printf(",%lu,%.1f,%.1f,%lu]", static_cast<unsigned long>(e.frames), e.lastRssi, e.lastSnr,
                  static_cast<unsigned long>((uptimeTicks_ - e.lastHeardTicks) / ticksPerSecond));
  }
  Serial.print("],\"routes\":[");
  comma = false;
  for (const auto& r : netromRoutes_) {
    if (!r.active) continue;
    if (comma) Serial.print(",");
    comma = true;
    Serial.print("["); quoted(r.alias); Serial.print(","); address(r.node);
    Serial.print(","); address(r.heardFrom);
    Serial.printf(",%u,%lu]", r.quality, static_cast<unsigned long>((millis() - r.lastHeardMs) / 1000));
  }
  Serial.print("],\"mail\":[");
  comma = false;
  for (uint8_t i = 0; i < mailbox_.maxMessages(); ++i) {
    const auto* msg = mailbox_.get(i);
    if (!msg) continue;
    if (comma) Serial.print(",");
    comma = true;
    Serial.printf("[%u,", i + 1); quoted(msg->from); Serial.print(","); quoted(msg->to);
    Serial.printf(",\"%s\"]", msg->read ? "Read" : "New");
  }
  Serial.println("]}");
}

const char* Tnc::setConfig(const char* key, char* value) {
  auto field = [key](const char* name) { return !strcmp(key, name); };
  Settings prefs;
  if (!prefs.begin("axloratnc", false)) return storage;
  if (*value == '"') {
    if (!unquote(value)) return invalid;
    const size_t len = strlen(value);
    ax25::Address addr{};
    if (field("callsign") || field("destination") || field("digiAlias")) {
      if (field("digiAlias") && !len) {
        if (!prefs.putBool("digi_alias_en", false)) return storage;
        digi_.hasAlias = false;
        return nullptr;
      }
      if (!parseCall(value, addr)) return invalid;
      char call[12]{};
      ax25::formatAddress(addr, call, sizeof(call));
      if (field("callsign")) {
        if (!prefs.save("callsign", call)) return storage;
        strcpy(savedCallsign_, call);
        local_ = addr;
        resetLinksForLocal();
      } else if (field("destination")) {
        if (!prefs.save("bc_dest", call)) return storage;
        beacon_.destination = addr;
      } else {
        if (!prefs.save("digi_alias", call) || !prefs.putBool("digi_alias_en", true)) return storage;
        digi_.hasAlias = true;
        digi_.alias = addr;
      }
    } else if (field("path")) {
      ax25::Address path[ax25::MAX_REPEATERS]{};
      uint8_t count = 0;
      if (len) {
        char* next = value;
        do {
          char* part = next;
          next = strchr(part, ',');
          if (next) *next++ = 0;
          if (count == ax25::MAX_REPEATERS || !parseCall(part, path[count++])) return invalid;
        } while (next);
      }
      for (uint8_t i = 0; i < count; ++i) {
        char name[12]{}, call[12]{};
        snprintf(name, sizeof(name), "bc_p%u", i);
        ax25::formatAddress(path[i], call, sizeof(call));
        if (!prefs.save(name, call)) return storage;
      }
      if (!prefs.putUChar("bc_path_n", count)) return storage;
      memcpy(beacon_.path, path, sizeof(path));
      beacon_.pathCount = count;
    } else if (field("mode")) {
      if (strcmp(value, "ui") && strcmp(value, "all")) return invalid;
      const bool all = !strcmp(value, "all");
      if (!prefs.putBool("digi_all", all)) return storage;
      digi_.allFrames = all;
#if defined(AXLORA_VARIANT_STATION_G2)
    } else if (field("wifi") || field("ssid") || field("password")) {
      char cmd[80]{};
      if (field("wifi")) {
        if (strcmp(value, "off") && strcmp(value, "ap") && strcmp(value, "sta")) return invalid;
        strcpy(cmd, value);
      } else {
        if (len > 63 || (field("password") && len < 8)) return invalid;
        snprintf(cmd, sizeof(cmd), "%s %s", key, value);
      }
      const bool ok = wifiKiss_.command(cmd);
      memset(cmd, 0, sizeof(cmd));
      if (!ok) return "Wi-Fi change failed. Check console and read back settings.";
#endif
    } else {
      auto saveText = [&](const char* name, auto& dest) -> const char* {
        if (!len || len >= sizeof(dest)) return invalid;
        if (!prefs.save(name, value)) return storage;
        strcpy(dest, value);
        return nullptr;
      };
      if (field("text")) return saveText("bc_text", beacon_.text);
      if (field("ident")) return saveText("nr_ident", netrom_.ident);
#if defined(AXLORA_RELAY)
      if (field("manager")) return saveText("manager", manager_);
#endif
      if (!field("alias")) return invalid;
      for (char* p = value; *p; ++p) {
        if (!isalnum(*p)) return invalid;
        *p = static_cast<char>(toupper(*p));
      }
      return saveText("nr_alias", netrom_.alias);
    }
    return nullptr;
  }
  if (!strcmp(value, "true") || !strcmp(value, "false")) {
    const bool enabled = *value == 't';
    auto flag = [&](const char* name, bool& dest) -> const char* {
      if (!prefs.putBool(name, enabled)) return storage;
      dest = enabled;
      return nullptr;
    };
    if (field("digi")) return flag("digi_en", digi_.enabled);
    if (field("beacon")) {
      const auto error = flag("bc_en", beacon_.enabled);
      if (!error && enabled) beacon_.lastTxMs = 0;
      return error;
    }
    if (field("node")) {
      const auto error = flag("nr_en", netrom_.enabled);
      if (!error && enabled) netrom_.lastBroadcastMs = 0;
      return error;
    }
    if (!field("guard")) return invalid;
    if (!prefs.putBool("duty_en", enabled)) return storage;
    dutyCycleEnabled_ = enabled;
  } else {
    char* end = nullptr;
    const double v = strtod(value, &end);
    if (end == value || *end || !isfinite(v) || strspn(value, "-0123456789.") != strlen(value)) return invalid;
    const bool integer = floor(v) == v;
    if (field("interval") || field("broadcast")) {
      const bool bc = field("interval");
      if (!integer || v < (bc ? 10 : 60) || v > 86400) return invalid;
      const auto ms = static_cast<uint32_t>(v * 1000);
      if (!prefs.putULong(bc ? "bc_int" : "nr_int", ms)) return storage;
      (bc ? beacon_.intervalMs : netrom_.broadcastIntervalMs) = ms;
      return nullptr;
    }
    if (field("wide")) {
      if (!integer || v < 0 || v > DigipeaterConfig::MAX_WIDE) return invalid;
      if (!prefs.putUChar("digi_wide", v)) return storage;
      digi_.wide = static_cast<uint8_t>(v);
      return nullptr;
    }
    if (field("duty")) {
      if (v < 0.0001 || v > 100) return invalid;
      const auto ppm = static_cast<uint32_t>(round(v * 10000));
      if (!prefs.putULong("duty_ppm", ppm)) return storage;
      dutyCyclePpm_ = ppm;
    } else {
      if (transmitting_ || !radioConfigApplied_) return "Radio busy or unavailable";
      auto& drv = radio::driver();
      auto change = [&](auto& dest, auto next, auto setter, auto save) -> const char* {
        if ((drv.*setter)(next) != radio::Result::Ok) {
          (drv.*setter)(dest);
          return "Radio rejected setting";
        }
        if (!save(next)) {
          (drv.*setter)(dest);
          return storage;
        }
        dest = next;
        return nullptr;
      };
      auto& r = radioConfig_;
      const char* error = invalid;
      if (field("frequency") && v >= 137 && v <= 1020)
        error = change(r.frequencyMHz, v, &radio::Driver::setFrequency, [&](float x){ return prefs.putFloat("r_freq", x); });
      if (field("correction") && sx1276 && v >= -250 && v <= 250)
        error = change(r.frequencyCorrectionMHz, v / 1000, &radio::Driver::setFrequencyCorrection, [&](float x){ return prefs.putFloat("r_fcorr", x); });
      if (field("bandwidth") && (v == 7.8 || v == 10.4 || v == 15.6 || v == 20.8 || v == 31.25 || v == 62.5 || v == 125 || v == 250 || v == 500))
        error = change(r.bandwidthKhz, v, &radio::Driver::setBandwidth, [&](float x){ return prefs.putFloat("r_bw", x); });
      if (field("sf") && integer && v >= 6 && v <= 12)
        error = change(r.spreadingFactor, v, &radio::Driver::setSpreadingFactor, [&](uint8_t x){ return prefs.putUChar("r_sf", x); });
      if (field("cr") && integer && v >= 5 && v <= 8)
        error = change(r.codingRate, v, &radio::Driver::setCodingRate, [&](uint8_t x){ return prefs.putUChar("r_cr", x); });
      if (field("power") && integer && v >= (sx1276 ? 2 : -9) && v <= variant::MAX_TX_POWER_DBM)
        error = change(r.powerDbm, v, &radio::Driver::setPower, [&](int8_t x){ return prefs.putChar("r_pwr", x); });
      if (error) return error;
    }
  }
  rawTxQueue_.retryDutyNow();
  rawTxPriorityQueue_.retryDutyNow();
  return nullptr;
}
} // namespace axlora::tnc
