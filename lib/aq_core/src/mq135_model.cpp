#include "mq135_model.h"

#include <math.h>

namespace aq {

namespace {
// ppm = A * (Rs/R0)^-B
const float kCurveA = 116.6020682f;
const float kCurveB = 2.769034857f;
// Correction factor fit
const float kCorA = 0.00035f;
const float kCorB = 0.02718f;
const float kCorC = 1.39538f;
const float kCorD = 0.0018f;
const float kCorE = -0.003333333f;
const float kCorF = -0.001923077f;
const float kCorG = 1.130128205f;
}  // namespace

float mq135SensorVolts(float adcVolts, const Mq135Config& cfg) {
  return adcVolts * (cfg.dividerTopKOhm + cfg.dividerBottomKOhm) / cfg.dividerBottomKOhm;
}

float mq135EffectiveLoadKOhm(const Mq135Config& cfg) {
  float chain = cfg.dividerTopKOhm + cfg.dividerBottomKOhm;
  if (!(chain > 0.0f)) return cfg.loadKOhm;
  return cfg.loadKOhm * chain / (cfg.loadKOhm + chain);
}

float mq135ResistanceKOhm(float adcVolts, const Mq135Config& cfg) {
  float vout = mq135SensorVolts(adcVolts, cfg);
  // Rs and the load form a divider from Vc: Vout = Vc * RL / (Rs + RL).
  if (!(vout > 0.0f) || vout >= cfg.supplyVolts) return NAN;
  return mq135EffectiveLoadKOhm(cfg) * (cfg.supplyVolts - vout) / vout;
}

float mq135CorrectionFactor(float tempC, float humidityPct) {
  if (!isfinite(tempC)) tempC = 20.0f;
  if (!isfinite(humidityPct)) humidityPct = 33.0f;
  if (tempC < 20.0f) {
    return kCorA * tempC * tempC - kCorB * tempC + kCorC - (humidityPct - 33.0f) * kCorD;
  }
  return kCorE * tempC + kCorF * humidityPct + kCorG;
}

float mq135CorrectedResistanceKOhm(float rsKOhm, float tempC, float humidityPct) {
  float cf = mq135CorrectionFactor(tempC, humidityPct);
  if (!isfinite(rsKOhm) || !(cf > 0.0f)) return NAN;
  return rsKOhm / cf;
}

float mq135Ppm(float correctedRsKOhm, float r0KOhm) {
  if (!(correctedRsKOhm > 0.0f) || !(r0KOhm > 0.0f)) return NAN;
  return kCurveA * powf(correctedRsKOhm / r0KOhm, -kCurveB);
}

float mq135CalibrateR0(float correctedRsKOhm, float ambientPpm) {
  if (!(correctedRsKOhm > 0.0f) || !(ambientPpm > 0.0f)) return NAN;
  return correctedRsKOhm * powf(ambientPpm / kCurveA, 1.0f / kCurveB);
}

}  // namespace aq
