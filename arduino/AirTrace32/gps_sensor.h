// u-blox NEO-6M (GY-GPS6MV2) NMEA receiver via TinyGPSPlus.
#pragma once

#include <Arduino.h>
#include <TinyGPSPlus.h>

class GpsSensor {
 public:
  void begin(HardwareSerial& port, int rxPin, int txPin, uint32_t baud, size_t rxBufferBytes);

  // Drain the UART into the NMEA decoder. Call on every loop() pass.
  void poll();

  // Location is valid and updated within `maxAgeMs`.
  bool hasFix(uint32_t maxAgeMs) const;
  double lat() const;
  double lng() const;
  uint32_t satellites() const;

  // UTC time from the last RMC/ZDA sentence as Unix seconds, or -1 if the
  // receiver hasn't produced a valid, fresh date and time yet.
  int64_t utcEpoch() const;

  // True if any NMEA characters have been seen (wiring sanity check).
  bool receivingData() const;

 private:
  HardwareSerial* port_ = nullptr;
  // TinyGPSPlus accessors are non-const, hence mutable.
  mutable TinyGPSPlus gps_;
};
