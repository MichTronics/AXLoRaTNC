#pragma once
#include "Arduino.h"

constexpr int WIFI_OFF = 0;
constexpr int WIFI_STA = 1;
constexpr int WIFI_AP = 2;
constexpr int WL_CONNECT_FAILED = -1;
constexpr int WL_CONNECTED = 1;

struct TestIpString {
  const char* c_str() const { return "192.0.2.1"; }
};
struct IPAddress {
  IPAddress(int, int, int, int) {}
  bool operator!=(const IPAddress&) const { return true; }
  TestIpString toString() const { return {}; }
};
struct WiFiClient {
  explicit operator bool() const { return false; }
  int fd() const { return -1; }
  int available() const { return 0; }
  int read() const { return -1; }
  void stop() {}
  void setNoDelay(bool) {}
};
struct WiFiServer {
  WiFiServer(int, int) {}
  explicit operator bool() const { return true; }
  void begin() {}
  void end() {}
  WiFiClient available() { return {}; }
};
struct TestWiFi {
  int currentMode = WIFI_OFF;
  unsigned modeCalls = 0;
  void persistent(bool) {}
  bool mode(int value) { currentMode = value; ++modeCalls; return true; }
  int getMode() const { return currentMode; }
  bool softAP(const char*, const char*) { return true; }
  void setAutoReconnect(bool) {}
  int begin(const char*, const char*) { return WL_CONNECTED; }
  int status() const { return WL_CONNECTED; }
  bool reconnect() { return true; }
  IPAddress softAPIP() const { return {192, 0, 2, 1}; }
  IPAddress localIP() const { return {192, 0, 2, 1}; }
};
inline TestWiFi WiFi;
