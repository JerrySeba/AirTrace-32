// MQ-135 gas sensor on ADC1 through a 10k/20k divider, with heater warm-up
// gating, DHT22 drift compensation and a 10-sample moving average on Rs.
#pragma once

#include <Arduino.h>

#include "config.h"
#include "moving_average.h"
#include "mq135_model.h"

class Mq135Sensor {
 public:
  void begin(int adcPin, uint32_t nowMs);

  bool warmedUp(uint32_t nowMs) const { return nowMs - bootMs_ >= MQ135_WARMUP_MS; }
  uint32_t warmupRemainingMs(uint32_t nowMs) const;

  // Take one oversampled ADC reading. Samples taken before warm-up are
  // discarded. Pass NaN for temp/humidity if the DHT22 read failed.
  void sample(uint32_t nowMs, float tempC, float humidityPct);

  // Filtered CO2-equivalent ppm, NaN until warmed up and sampled.
  float ppm() const;
  float lastAdcVolts() const { return lastAdcVolts_; }
  float r0KOhm() const { return r0_; }

  // Clean-air calibration: sets R0 so the current filtered reading equals
  // `ambientPpm` and stores it in NVS. Returns false if not ready.
  bool calibrate(float ambientPpm);

 private:
  int pin_ = -1;
  uint32_t bootMs_ = 0;
  float r0_ = MQ135_DEFAULT_R0_KOHM;
  float lastAdcVolts_ = NAN;
  aq::Mq135Config cfg_ = {MQ135_SUPPLY_V, MQ135_LOAD_KOHM, MQ135_DIVIDER_TOP_KOHM,
                          MQ135_DIVIDER_BOTTOM_KOHM};
  aq::MovingAverage<FILTER_WINDOW> rsAvg_;  // corrected Rs, kOhm
};
