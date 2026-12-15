#include "mq135_model.h"

#include <math.h>

namespace aq {

namespace {
// ppm = A * (Rs/R0)^-B
const float kCurveA = 116.6020682f;
const float kCurveB = 2.769034857f;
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

float mq135Ppm(float rsKOhm, float r0KOhm) {
  if (!(rsKOhm > 0.0f) || !(r0KOhm > 0.0f)) return NAN;
  return kCurveA * powf(rsKOhm / r0KOhm, -kCurveB);
}

float mq135CalibrateR0(float rsKOhm, float ambientPpm) {
  if (!(rsKOhm > 0.0f) || !(ambientPpm > 0.0f)) return NAN;
  return rsKOhm * powf(ambientPpm / kCurveA, 1.0f / kCurveB);
}

}  // namespace aq
