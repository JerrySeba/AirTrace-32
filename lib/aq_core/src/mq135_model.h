// MQ-135 resistance / ppm model with DHT22 temperature-humidity compensation.
//
// Curve and correction constants are the widely used ones from the
// GeorgK/MQ135 Arduino library (fitted to the Hanwei datasheet CO2 curve).
// The output is a CO2-equivalent "air quality" ppm: MQ-135 is not selective,
// so treat it as an indicative gas index, not a calibrated CO/NOx/NH3 reading.
#pragma once

namespace aq {

struct Mq135Config {
  float supplyVolts;      // heater / load supply, 5.0 V per the dossier
  float loadKOhm;         // RL on the module (check the SMD marking: 102 = 1k, 103 = 10k)
  float dividerTopKOhm;     // between AO and the ADC pin
  float dividerBottomKOhm;  // from the ADC pin to GND
};

// Sensor AO voltage, reconstructed from the voltage measured at the ADC pin.
float mq135SensorVolts(float adcVolts, const Mq135Config& cfg);

// Effective load on AO: the module's RL in parallel with the divider chain,
// which also runs from AO to GND.
float mq135EffectiveLoadKOhm(const Mq135Config& cfg);

// Sensor resistance Rs in kOhm from the ADC-pin voltage. NaN if out of range.
float mq135ResistanceKOhm(float adcVolts, const Mq135Config& cfg);

// Temperature/humidity correction factor (~1.0 at 20 C / 33 % RH).
// Non-finite inputs fall back to those reference conditions.
float mq135CorrectionFactor(float tempC, float humidityPct);

// Rs / correctionFactor: resistance normalised to reference conditions.
float mq135CorrectedResistanceKOhm(float rsKOhm, float tempC, float humidityPct);

// CO2-equivalent ppm from a corrected Rs and the clean-air baseline R0.
float mq135Ppm(float correctedRsKOhm, float r0KOhm);

// R0 that makes the current corrected Rs read `ambientPpm` (clean-air
// calibration, run outdoors after the 24 h burn-in in Phase 3).
float mq135CalibrateR0(float correctedRsKOhm, float ambientPpm);

}  // namespace aq
