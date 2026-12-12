#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "telemetry.h"

namespace {

aq::Telemetry sample() {
  aq::Telemetry t;
  t.deviceId = "ece_aqi_node_01";
  t.timestampUtc = "2026-12-12T07:15:00Z";
  t.lat = 12.9177;
  t.lng = 77.6238;
  t.gpsFix = true;
  t.pm1_0 = 78;
  t.pm2_5 = 115;
  t.pm10 = 164;
  t.mq135Ppm = 412.5f;
  t.tempC = 24.6f;
  t.humidityPct = 62.1f;
  t.mq135WarmedUp = true;
  t.sampleWindow = 10;
  t.uptimeMs = 123456;
  return t;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_matches_dossier_schema() {
  char out[512];
  aq::Telemetry t = sample();
  int n = aq::buildTelemetryJson(t, out, sizeof out);
  const char* expected =
      "{\"device_id\":\"ece_aqi_node_01\",\"timestamp_utc\":\"2026-12-12T07:15:00Z\","
      "\"location\":{\"lat\":12.917700,\"lng\":77.623800,\"gps_fix\":true},"
      "\"sensors\":{\"pm1_0_ugm3\":78.0,\"pm2_5_ugm3\":115.0,\"pm10_ugm3\":164.0,"
      "\"mq135_ppm\":412.5,\"temp_c\":24.6,\"humidity_pct\":62.1},"
      "\"status\":{\"mq135_warmed_up\":true,\"sample_window\":10,\"uptime_ms\":123456}}";
  TEST_ASSERT_EQUAL_STRING(expected, out);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(strlen(expected)), n);
}

void test_missing_values_are_null() {
  char out[512];
  aq::Telemetry t = sample();
  t.timestampUtc = NULL;
  t.gpsFix = false;
  t.mq135Ppm = NAN;
  t.tempC = NAN;
  t.humidityPct = NAN;
  t.mq135WarmedUp = false;
  TEST_ASSERT_TRUE(aq::buildTelemetryJson(t, out, sizeof out) > 0);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"timestamp_utc\":null"));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"lat\":null,\"lng\":null,\"gps_fix\":false"));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"mq135_ppm\":null,\"temp_c\":null,\"humidity_pct\":null"));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"mq135_warmed_up\":false"));
}

void test_negative_coordinates() {
  char out[512];
  aq::Telemetry t = sample();
  t.lat = -33.8688;
  t.lng = -151.2093;
  aq::buildTelemetryJson(t, out, sizeof out);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"lat\":-33.868800,\"lng\":-151.209300"));
}

void test_escapes_device_id() {
  char out[512];
  aq::Telemetry t = sample();
  t.deviceId = "a\"b\\c\n";
  aq::buildTelemetryJson(t, out, sizeof out);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"device_id\":\"a\\\"b\\\\c\\u000a\""));
}

void test_too_small_buffer_fails_cleanly() {
  char out[64];
  aq::Telemetry t = sample();
  TEST_ASSERT_EQUAL_INT(-1, aq::buildTelemetryJson(t, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
}

// The firmware stores packets in fixed 384-byte slots; the worst case (all
// fields present, max widths) must fit.
void test_worst_case_fits_slot() {
  char out[1024];
  aq::Telemetry t = sample();
  t.deviceId = "ece_aqi_node_99_long_name_x";
  t.lat = -89.999999;
  t.lng = -179.999999;
  t.pm1_0 = t.pm2_5 = t.pm10 = 65535;
  t.mq135Ppm = 99999.9f;
  t.tempC = -40.0f;
  t.humidityPct = 100.0f;
  t.sampleWindow = 65535;
  t.uptimeMs = 4294967295u;
  int n = aq::buildTelemetryJson(t, out, sizeof out);
  TEST_ASSERT_TRUE(n > 0);
  TEST_ASSERT_TRUE(n < 384);
}

void test_iso8601() {
  char buf[32];
  TEST_ASSERT_TRUE(aq::formatIso8601Utc(0, buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING("1970-01-01T00:00:00Z", buf);
  TEST_ASSERT_TRUE(aq::formatIso8601Utc(1797059700LL, buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING("2026-12-12T07:15:00Z", buf);
  TEST_ASSERT_TRUE(aq::formatIso8601Utc(1709164800LL, buf, sizeof buf));  // leap day
  TEST_ASSERT_EQUAL_STRING("2024-02-29T00:00:00Z", buf);
  TEST_ASSERT_TRUE(aq::formatIso8601Utc(4102444799LL, buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING("2099-12-31T23:59:59Z", buf);
  TEST_ASSERT_FALSE(aq::formatIso8601Utc(-1, buf, sizeof buf));
  TEST_ASSERT_FALSE(aq::formatIso8601Utc(0, buf, 20));
}

void test_epoch_from_utc() {
  TEST_ASSERT_EQUAL_INT64(0, aq::epochFromUtc(1970, 1, 1, 0, 0, 0));
  TEST_ASSERT_EQUAL_INT64(1797059700LL, aq::epochFromUtc(2026, 12, 12, 7, 15, 0));
  TEST_ASSERT_EQUAL_INT64(1709164800LL, aq::epochFromUtc(2024, 2, 29, 0, 0, 0));
  TEST_ASSERT_EQUAL_INT64(-1, aq::epochFromUtc(2000, 0, 1, 0, 0, 0));  // TinyGPS "no date"
  TEST_ASSERT_EQUAL_INT64(-1, aq::epochFromUtc(2026, 13, 1, 0, 0, 0));
  // Round trip a range of days through both converters.
  char a[32], b[32];
  for (int64_t t = 1700000000LL; t < 1900000000LL; t += 86400LL * 37 + 3601) {
    aq::formatIso8601Utc(t, a, sizeof a);
    int y, mo, d, h, mi, s;
    sscanf(a, "%d-%d-%dT%d:%d:%dZ", &y, &mo, &d, &h, &mi, &s);
    aq::formatIso8601Utc(aq::epochFromUtc(y, mo, d, h, mi, s), b, sizeof b);
    TEST_ASSERT_EQUAL_STRING(a, b);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_matches_dossier_schema);
  RUN_TEST(test_missing_values_are_null);
  RUN_TEST(test_negative_coordinates);
  RUN_TEST(test_escapes_device_id);
  RUN_TEST(test_too_small_buffer_fails_cleanly);
  RUN_TEST(test_worst_case_fits_slot);
  RUN_TEST(test_iso8601);
  RUN_TEST(test_epoch_from_utc);
  return UNITY_END();
}
