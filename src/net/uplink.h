// Wi-Fi connection manager + HTTP POST uplink with offline buffering.
//
// Every packet goes through the RAM ring buffer, so a dropped connection
// during a field walk just lets packets pile up; they are flushed
// oldest-first, one per service() call, once Wi-Fi and the server are back.
#pragma once

#include <Arduino.h>

class Uplink {
 public:
  void begin();

  // Non-blocking except for the HTTP POST itself (bounded by HTTP_TIMEOUT_MS).
  void service(uint32_t nowMs);

  // Queue a packet for upload. No-op in serial-only mode.
  void enqueue(const char* json);

  bool enabled() const { return enabled_; }
  bool wifiConnected() const;
  size_t queued() const;
  uint32_t dropped() const;
  uint32_t sent() const { return sent_; }
  int lastHttpStatus() const { return lastHttpStatus_; }

  // Short label for the OLED: "OK", "--" (connecting), "OFF" (serial-only).
  const char* label() const;

 private:
  void manageWifi(uint32_t nowMs);
  bool post(const char* json);

  bool enabled_ = false;
  bool wifiStarted_ = false;
  bool ntpStarted_ = false;
  uint32_t lastWifiAttemptMs_ = 0;
  uint32_t backoffUntilMs_ = 0;
  uint32_t sent_ = 0;
  int lastHttpStatus_ = 0;
};
