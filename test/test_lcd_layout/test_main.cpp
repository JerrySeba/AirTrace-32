#include <math.h>
#include <string.h>
#include <unity.h>

#include "lcd_layout.h"

namespace {

aq::DisplayState base() {
  aq::DisplayState s;
  s.gasPpm = 432.4f;
  s.gasWarmupRemainingMs = 0;
  s.gpsFix = true;
  s.satellites = 7;
  s.gpsReceiving = true;
  s.bleConnected = false;
  return s;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_16x2_shows_gas_gps_and_bt() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.bleConnected = true;
  aq::layoutLcd(s, 16, 2, out);
  TEST_ASSERT_EQUAL_STRING("Gas 432 ppm     ", out[0]);
  TEST_ASSERT_EQUAL_STRING("GPS 7sat BT ok  ", out[1]);
}

void test_warmup_countdown_rounds_up() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.gasWarmupRemainingMs = 118001;
  aq::layoutLcd(s, 16, 2, out);
  TEST_ASSERT_EQUAL_STRING("Gas warmup 119s ", out[0]);
}

void test_gas_without_reading() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.gasPpm = NAN;
  aq::layoutLcd(s, 16, 2, out);
  TEST_ASSERT_EQUAL_STRING("Gas -- ppm      ", out[0]);
}

void test_gps_without_fix() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.gpsFix = false;
  aq::layoutLcd(s, 16, 2, out);
  TEST_ASSERT_EQUAL_STRING("GPS srch BT --  ", out[1]);
  s.gpsReceiving = false;
  aq::layoutLcd(s, 16, 2, out);
  TEST_ASSERT_EQUAL_STRING("GPS none BT --  ", out[1]);
}

void test_16x2_widest_values_fit() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.gasPpm = 99999.0f;
  s.satellites = 12;
  s.bleConnected = true;
  aq::layoutLcd(s, 16, 2, out);
  TEST_ASSERT_EQUAL_UINT(16, strlen(out[0]));
  TEST_ASSERT_EQUAL_UINT(16, strlen(out[1]));
  TEST_ASSERT_EQUAL_STRING("GPS 12sat BT ok ", out[1]);
}

void test_20x4_layout() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  aq::layoutLcd(s, 20, 4, out);
  TEST_ASSERT_EQUAL_STRING("Gas 432 ppm         ", out[0]);
  TEST_ASSERT_EQUAL_STRING("GPS 7 satellites    ", out[1]);
  TEST_ASSERT_EQUAL_STRING("BT waiting          ", out[2]);
  TEST_ASSERT_EQUAL_STRING("                    ", out[3]);
  s.gpsFix = false;
  s.bleConnected = true;
  aq::layoutLcd(s, 20, 4, out);
  TEST_ASSERT_EQUAL_STRING("GPS searching       ", out[1]);
  TEST_ASSERT_EQUAL_STRING("BT laptop linked    ", out[2]);
}

void test_20x4_widest_values_fit() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.satellites = 12;
  aq::layoutLcd(s, 20, 4, out);
  for (int r = 0; r < 4; ++r) TEST_ASSERT_EQUAL_UINT(20, strlen(out[r]));
  TEST_ASSERT_EQUAL_STRING("GPS 12 satellites   ", out[1]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_16x2_shows_gas_gps_and_bt);
  RUN_TEST(test_warmup_countdown_rounds_up);
  RUN_TEST(test_gas_without_reading);
  RUN_TEST(test_gps_without_fix);
  RUN_TEST(test_16x2_widest_values_fit);
  RUN_TEST(test_20x4_layout);
  RUN_TEST(test_20x4_widest_values_fit);
  return UNITY_END();
}
