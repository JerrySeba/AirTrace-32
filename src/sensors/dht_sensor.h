// DHT22 / AM2302 temperature and humidity (feeds MQ-135 compensation).
#pragma once

#include <Arduino.h>
#include <DHT.h>

class DhtSensor {
 public:
  explicit DhtSensor(uint8_t pin) : dht_(pin, DHT22) {}

  void begin() { dht_.begin(); }

  // Call no more often than every 2 s. On a failed read the last good values
  // are kept for up to 30 s, then reported as NaN.
  void read(uint32_t nowMs);

  float temperatureC() const { return tempC_; }
  float humidityPct() const { return humidity_; }
  bool ok() const { return !isnan(tempC_) && !isnan(humidity_); }

 private:
  DHT dht_;
  float tempC_ = NAN;
  float humidity_ = NAN;
  uint32_t lastGoodMs_ = 0;
};
