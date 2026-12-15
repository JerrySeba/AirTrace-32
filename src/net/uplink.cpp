#include "uplink.h"

#include "config.h"

#if AQ_ENABLE_WIFI

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "packet_buffer.h"

namespace {

// ~34 KB in .bss; see OFFLINE_BUFFER_PACKETS in config.h.
aq::PacketBuffer<OFFLINE_BUFFER_PACKETS, PACKET_SLOT_BYTES> gQueue;

const uint32_t kServerBackoffMs = 10000;

bool isHttps(const char* url) { return strncmp(url, "https://", 8) == 0; }

}  // namespace

void Uplink::begin() {
  enabled_ = strlen(WIFI_SSID) > 0 && strlen(INGEST_URL) > 0;
  if (!enabled_) {
    Serial.println(F("[uplink] serial-only mode (set WIFI_SSID and INGEST_URL in secrets.h)"));
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);  // modem sleep between packets to save power-bank charge
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  wifiStarted_ = true;
  lastWifiAttemptMs_ = millis();
  Serial.printf("[uplink] connecting to \"%s\", posting to %s\n", WIFI_SSID, INGEST_URL);
}

bool Uplink::wifiConnected() const { return wifiStarted_ && WiFi.status() == WL_CONNECTED; }

size_t Uplink::queued() const { return gQueue.size(); }
uint32_t Uplink::dropped() const { return gQueue.dropped(); }

const char* Uplink::label() const {
  if (!enabled_) return "OFF";
  return wifiConnected() ? "OK" : "--";
}

void Uplink::enqueue(const char* json) {
  if (!enabled_) return;
  if (!gQueue.push(json)) {
    Serial.println(F("[uplink] packet larger than PACKET_SLOT_BYTES, not queued"));
  }
}

void Uplink::manageWifi(uint32_t nowMs) {
  if (wifiConnected()) {
    if (!ntpStarted_) {
      // SNTP runs in the background and keeps the system clock in UTC; GPS
      // time (set in main) covers the case where there is no Wi-Fi at all.
      configTime(0, 0, "pool.ntp.org", "time.google.com");
      ntpStarted_ = true;
    }
    return;
  }
  // Auto-reconnect usually handles drops; this nudges it if it gives up.
  if (nowMs - lastWifiAttemptMs_ >= WIFI_RETRY_INTERVAL_MS) {
    lastWifiAttemptMs_ = nowMs;
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

bool Uplink::post(const char* json) {
  HTTPClient http;
  WiFiClient plain;
  WiFiClientSecure secure;
  bool ok;
  if (isHttps(INGEST_URL)) {
    // No CA pinning yet: the payload is not secret, but the server is not
    // authenticated. Pin the server's root CA with setCACert() for production.
    secure.setInsecure();
    ok = http.begin(secure, INGEST_URL);
  } else {
    ok = http.begin(plain, INGEST_URL);
  }
  if (!ok) return false;
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.addHeader("Content-Type", "application/json");
  if (strlen(INGEST_API_KEY) > 0) http.addHeader("X-API-Key", INGEST_API_KEY);
  lastHttpStatus_ = http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(json)), strlen(json));
  http.end();
  return lastHttpStatus_ >= 200 && lastHttpStatus_ < 300;
}

void Uplink::service(uint32_t nowMs) {
  if (!enabled_) return;
  manageWifi(nowMs);
  if (!wifiConnected() || gQueue.empty()) return;
  if (static_cast<int32_t>(nowMs - backoffUntilMs_) < 0) return;

  if (post(gQueue.peek())) {
    gQueue.pop();
    ++sent_;
  } else if (lastHttpStatus_ == 400 || lastHttpStatus_ == 413 || lastHttpStatus_ == 422) {
    // The server says this packet itself is bad; retrying won't help, so drop
    // it rather than block the queue. Other errors (401/403 wrong key, 5xx,
    // timeouts) keep the packet and retry after a pause.
    Serial.printf("[uplink] server rejected packet (HTTP %d), dropping it\n", lastHttpStatus_);
    gQueue.pop();
  } else {
    Serial.printf("[uplink] POST failed (%d), will retry\n", lastHttpStatus_);
    backoffUntilMs_ = nowMs + kServerBackoffMs;
  }
}

#else  // !AQ_ENABLE_WIFI: Bluetooth/USB only, no Wi-Fi code in the image

void Uplink::begin() {
  Serial.println(F("[uplink] Wi-Fi off (no secrets.h); data goes out over Bluetooth and USB"));
}
void Uplink::service(uint32_t) {}
void Uplink::enqueue(const char*) {}
bool Uplink::wifiConnected() const { return false; }
size_t Uplink::queued() const { return 0; }
uint32_t Uplink::dropped() const { return 0; }
const char* Uplink::label() const { return "OFF"; }

#endif  // AQ_ENABLE_WIFI
