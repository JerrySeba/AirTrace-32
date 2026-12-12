#include <math.h>
#include <unity.h>

#include "mq135_model.h"

namespace {
const aq::Mq135Config kCfg = {5.0f, 10.0f, 10.0f, 20.0f};
}

void setUp() {}
void tearDown() {}

void test_divider_reconstructs_sensor_voltage() {
  // 10k over 20k: ADC sees 2/3 of AO.
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3.0f, aq::mq135SensorVolts(2.0f, kCfg));
  const aq::Mq135Config halves = {5.0f, 1.0f, 10.0f, 10.0f};
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 4.0f, aq::mq135SensorVolts(2.0f, halves));
}

void test_divider_loads_the_module_resistor() {
  // RL 10k in parallel with the 30k chain = 7.5k
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 7.5f, aq::mq135EffectiveLoadKOhm(kCfg));
  // RL 1k in parallel with 20k = 0.952k
  const aq::Mq135Config halves = {5.0f, 1.0f, 10.0f, 10.0f};
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.952f, aq::mq135EffectiveLoadKOhm(halves));
}

void test_resistance_from_voltage() {
  // AO = 2.5 V with effective load 7.5k -> Rs = 7.5k * (5 - 2.5) / 2.5 = 7.5k
  float adc = 2.5f * 20.0f / 30.0f;
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 7.5f, aq::mq135ResistanceKOhm(adc, kCfg));
}

void test_resistance_out_of_range_is_nan() {
  TEST_ASSERT_TRUE(isnan(aq::mq135ResistanceKOhm(0.0f, kCfg)));
  TEST_ASSERT_TRUE(isnan(aq::mq135ResistanceKOhm(3.4f, kCfg)));  // AO would be 5.1 V
}

void test_correction_is_unity_at_reference() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, aq::mq135CorrectionFactor(20.0f, 33.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, aq::mq135CorrectionFactor(NAN, NAN));
}

void test_correction_lowers_with_heat_and_humidity() {
  // Bengaluru afternoon vs reference: Rs drops, so the factor must be < 1.
  float cf = aq::mq135CorrectionFactor(30.0f, 70.0f);
  TEST_ASSERT_TRUE(cf < 1.0f);
  TEST_ASSERT_TRUE(cf > 0.8f);
}

void test_calibration_round_trip() {
  float rs = 42.0f;
  float r0 = aq::mq135CalibrateR0(rs, 420.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 420.0f, aq::mq135Ppm(rs, r0));
}

void test_ppm_rises_as_resistance_falls() {
  float r0 = 76.63f;
  float clean = aq::mq135Ppm(76.63f, r0);
  float dirty = aq::mq135Ppm(30.0f, r0);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 116.602f, clean);
  TEST_ASSERT_TRUE(dirty > clean);
}

void test_invalid_inputs_are_nan() {
  TEST_ASSERT_TRUE(isnan(aq::mq135Ppm(NAN, 76.0f)));
  TEST_ASSERT_TRUE(isnan(aq::mq135Ppm(10.0f, 0.0f)));
  TEST_ASSERT_TRUE(isnan(aq::mq135CalibrateR0(-1.0f, 420.0f)));
  TEST_ASSERT_TRUE(isnan(aq::mq135CorrectedResistanceKOhm(NAN, 25.0f, 50.0f)));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_divider_reconstructs_sensor_voltage);
  RUN_TEST(test_divider_loads_the_module_resistor);
  RUN_TEST(test_resistance_from_voltage);
  RUN_TEST(test_resistance_out_of_range_is_nan);
  RUN_TEST(test_correction_is_unity_at_reference);
  RUN_TEST(test_correction_lowers_with_heat_and_humidity);
  RUN_TEST(test_calibration_round_trip);
  RUN_TEST(test_ppm_rises_as_resistance_falls);
  RUN_TEST(test_invalid_inputs_are_nan);
  return UNITY_END();
}
