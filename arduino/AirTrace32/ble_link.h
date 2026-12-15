// Bluetooth Low Energy link to a laptop (classic ESP32, NimBLE stack).
//
// The node is a BLE peripheral called BLE_DEVICE_NAME with one GATT service.
// Its telemetry characteristic carries the same JSON packet that is printed to
// Serial:
//
//   READ    the latest whole packet (Web Bluetooth does long reads, <= 512 B)
//   NOTIFY  every new packet, split into MTU-sized pieces and ended with '\n';
//           the client joins the pieces until it sees the newline
//
// The dashboard page reads it with Web Bluetooth in Chrome or Edge
// (dashboard/static/live.js) and saves each packet to the Google Sheet. No
// pairing PIN: Chrome's device chooser is the "pairing" step.
//
// The UUIDs below must match BLE_SERVICE_UUID / BLE_TELEMETRY_UUID in live.js.
#pragma once

#include <Arduino.h>

#define AQ_BLE_SERVICE_UUID "4fc40001-42e0-47d1-baa9-d6aa65a07eb1"
#define AQ_BLE_TELEMETRY_UUID "4fc40002-42e0-47d1-baa9-d6aa65a07eb1"

class BleLink {
 public:
  void begin(const char* deviceName);

  // Publish a new packet: becomes the READ value and is queued for NOTIFY.
  void publish(const char* json);

  // Send queued notification pieces. Call on every loop() pass; it sends at
  // most a few pieces each time so it never blocks the sensor UARTs.
  void service();

  bool connected() const;
  uint16_t mtu() const;
  uint32_t sent() const { return sent_; }

 private:
  char pending_[400];
  size_t pendingLen_ = 0;
  size_t pendingPos_ = 0;
  uint32_t sent_ = 0;
};
