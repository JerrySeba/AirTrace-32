#include <math.h>
#include <string.h>
#include <unity.h>

#include "lcd_layout.h"

namespace {

aq::DisplayState base() {
  aq::DisplayState s;
  s.pm2_5 = NAN;
  s.pm10 = NAN;
  s.gasPpm = 432.4f;
  s.gasWarmupRemainingMs = 0;
  s.gpsFix = true;
  s.satellites = 7;
  s.gpsReceiving = true;
  s.wifiLabel = "OFF";
  s.bleConnected = false;
  s.queued = 0;
  return s;
}

// Worst case: every field at its widest.
aq::DisplayState widest() {
  aq::DisplayState s = base();
  s.pm2_5 = 999.0f;
  s.pm10 = 999.0f;
  s.gasPpm = 99999.0f;
  s.satellites = 12;
  s.wifiLabel = "OFF";
  s.bleConnected = true;
  s.queued = 90;
  return s;
}

void assertWidth(aq::LcdLines out, uint8_t rows, uint8_t cols) {
  for (uint8_t r = 0; r < rows; ++r) TEST_ASSERT_EQUAL_UINT(cols, strlen(out[r]));
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_page_count() {
  TEST_ASSERT_EQUAL_UINT8(2, aq::lcdPageCount(2));
  TEST_ASSERT_EQUAL_UINT8(1, aq::lcdPageCount(4));
}

void test_16x2_readings_page() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  aq::layoutLcd(s, 16, 2, 0, out);
  TEST_ASSERT_EQUAL_STRING("Gas 432 ppm     ", out[0]);
  TEST_ASSERT_EQUAL_STRING("P2.5 -- P10 --  ", out[1]);
}

void test_16x2_status_page() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.bleConnected = true;
  s.queued = 3;
  aq::layoutLcd(s, 16, 2, 1, out);
  TEST_ASSERT_EQUAL_STRING("GPS 7sat BT ok  ", out[0]);
  TEST_ASSERT_EQUAL_STRING("WiFi OFF Q3     ", out[1]);
}

void test_warmup_countdown_rounds_up() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.gasWarmupRemainingMs = 118001;
  aq::layoutLcd(s, 16, 2, 0, out);
  TEST_ASSERT_EQUAL_STRING("Gas warmup 119s ", out[0]);
}

void test_gps_without_fix() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.gpsFix = false;
  aq::layoutLcd(s, 16, 2, 1, out);
  TEST_ASSERT_EQUAL_STRING("GPS srch BT --  ", out[0]);
  s.gpsReceiving = false;
  aq::layoutLcd(s, 16, 2, 1, out);
  TEST_ASSERT_EQUAL_STRING("GPS none BT --  ", out[0]);
}

void test_16x2_widest_values_fit() {
  aq::LcdLines out;
  aq::DisplayState s = widest();
  aq::layoutLcd(s, 16, 2, 0, out);
  assertWidth(out, 2, 16);
  TEST_ASSERT_EQUAL_STRING("P2.5 999 P10 999", out[1]);
  aq::layoutLcd(s, 16, 2, 1, out);
  assertWidth(out, 2, 16);
  TEST_ASSERT_EQUAL_STRING("GPS 12sat BT ok ", out[0]);
}

void test_20x4_single_screen() {
  aq::LcdLines out;
  aq::DisplayState s = base();
  s.pm2_5 = 41.6f;
  s.pm10 = 88.0f;
  aq::layoutLcd(s, 20, 4, 0, out);
  TEST_ASSERT_EQUAL_STRING("PM2.5 42  PM10 88   ", out[0]);
  TEST_ASSERT_EQUAL_STRING("Gas 432 ppm         ", out[1]);
  TEST_ASSERT_EQUAL_STRING("BT waiting          ", out[2]);
  TEST_ASSERT_EQUAL_STRING("GPS 7sat  WiFi OFF  ", out[3]);
}

void test_20x4_widest_values_fit() {
  aq::LcdLines out;
  aq::DisplayState s = widest();
  aq::layoutLcd(s, 20, 4, 0, out);
  assertWidth(out, 4, 20);
  TEST_ASSERT_EQUAL_STRING("BT laptop linked Q90", out[2]);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_page_count);
  RUN_TEST(test_16x2_readings_page);
  RUN_TEST(test_16x2_status_page);
  RUN_TEST(test_warmup_countdown_rounds_up);
  RUN_TEST(test_gps_without_fix);
  RUN_TEST(test_16x2_widest_values_fit);
  RUN_TEST(test_20x4_single_screen);
  RUN_TEST(test_20x4_widest_values_fit);
  return UNITY_END();
}
