#include "gps_sensor.h"

#include "telemetry.h"

void GpsSensor::begin(HardwareSerial& port, int rxPin, int txPin, uint32_t baud,
                      size_t rxBufferBytes) {
  port_ = &port;
  port_->setRxBufferSize(rxBufferBytes);
  port_->begin(baud, SERIAL_8N1, rxPin, txPin);
}

void GpsSensor::poll() {
  if (port_ == nullptr) return;
  while (port_->available() > 0) gps_.encode(static_cast<char>(port_->read()));
}

bool GpsSensor::hasFix(uint32_t maxAgeMs) const {
  return gps_.location.isValid() && gps_.location.age() <= maxAgeMs;
}

double GpsSensor::lat() const { return gps_.location.lat(); }
double GpsSensor::lng() const { return gps_.location.lng(); }

uint32_t GpsSensor::satellites() const {
  return gps_.satellites.isValid() ? gps_.satellites.value() : 0;
}

int64_t GpsSensor::utcEpoch() const {
  if (!gps_.date.isValid() || !gps_.time.isValid()) return -1;
  if (gps_.time.age() > 2000) return -1;
  // The NEO-6M reports a date of 2000-00-00 (or 2080) until it has almanac
  // time; epochFromUtc rejects month 0, and we reject anything before 2024.
  int64_t t = aq::epochFromUtc(gps_.date.year(), gps_.date.month(), gps_.date.day(),
                               gps_.time.hour(), gps_.time.minute(), gps_.time.second());
  if (t < 1704067200LL || t > 3471292800LL) return -1;  // 2024-01-01 .. 2080-01-01
  // Add the time elapsed since the sentence arrived.
  return t + static_cast<int64_t>(gps_.time.age() / 1000);
}

bool GpsSensor::receivingData() const { return gps_.charsProcessed() > 10; }
