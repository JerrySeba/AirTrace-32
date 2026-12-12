#include "mq135_sensor.h"

#include <Preferences.h>

namespace {
const char* kPrefsNs = "mq135";
const char* kPrefsR0 = "r0";
}  // namespace

void Mq135Sensor::begin(int adcPin, uint32_t nowMs) {
  pin_ = adcPin;
  bootMs_ = nowMs;
  pinMode(pin_, INPUT);
  // 11 dB attenuation. The classic ESP32 ADC is accurate to about 2.45 V
  // here; the 10k/10k divider keeps a 5 V AO at 2.5 V, so almost the whole
  // range is usable.
  analogSetPinAttenuation(pin_, ADC_11db);

  Preferences prefs;
  if (prefs.begin(kPrefsNs, true)) {
    float stored = prefs.getFloat(kPrefsR0, NAN);
    if (stored > 0.0f) r0_ = stored;
    prefs.end();
  }
}

uint32_t Mq135Sensor::warmupRemainingMs(uint32_t nowMs) const {
  uint32_t elapsed = nowMs - bootMs_;
  return elapsed >= MQ135_WARMUP_MS ? 0 : MQ135_WARMUP_MS - elapsed;
}

void Mq135Sensor::sample(uint32_t nowMs, float tempC, float humidityPct) {
  if (pin_ < 0) return;
  uint32_t sumMv = 0;
  for (int i = 0; i < MQ135_ADC_OVERSAMPLE; ++i) {
    sumMv += analogReadMilliVolts(pin_);  // uses the eFuse ADC calibration
  }
  lastAdcVolts_ = (sumMv / static_cast<float>(MQ135_ADC_OVERSAMPLE)) / 1000.0f;
  if (!warmedUp(nowMs)) return;

  float rs = aq::mq135ResistanceKOhm(lastAdcVolts_, cfg_);
  rsAvg_.add(aq::mq135CorrectedResistanceKOhm(rs, tempC, humidityPct));
}

float Mq135Sensor::ppm() const { return aq::mq135Ppm(rsAvg_.average(), r0_); }

bool Mq135Sensor::calibrate(float ambientPpm) {
  if (!rsAvg_.full()) return false;
  float r0 = aq::mq135CalibrateR0(rsAvg_.average(), ambientPpm);
  if (!(r0 > 0.0f)) return false;
  r0_ = r0;
  Preferences prefs;
  if (prefs.begin(kPrefsNs, false)) {
    prefs.putFloat(kPrefsR0, r0_);
    prefs.end();
  }
  return true;
}
