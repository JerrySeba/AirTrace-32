#include "dht_sensor.h"

void DhtSensor::read(uint32_t nowMs) {
  float t = dht_.readTemperature();
  float h = dht_.readHumidity();
  if (!isnan(t) && !isnan(h)) {
    tempC_ = t;
    humidity_ = h;
    lastGoodMs_ = nowMs;
    return;
  }
  if (nowMs - lastGoodMs_ > 30000UL) {
    tempC_ = NAN;
    humidity_ = NAN;
  }
}
