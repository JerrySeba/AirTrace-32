// AirTrace 32 - hyper-local air quality node, Phase 1 firmware.
//
// loop() never blocks: it drains both sensor UARTs on every pass and lets the
// cooperative scheduler run the periodic jobs below.
//
// Serial commands (115200 baud, newline-terminated):
//   status   print sensor, GPS and uplink diagnostics
//   cal      MQ-135 clean-air calibration (outdoors, after warm-up)

#include <Arduino.h>
#include <Wire.h>
#include <sys/time.h>
#include <time.h>

#include "config.h"
#include "display/oled_display.h"
#include "moving_average.h"
#include "net/uplink.h"
#include "scheduler.h"
#if AQ_HAS_DHT22
#include "sensors/dht_sensor.h"
#endif
#include "sensors/gps_sensor.h"
#include "sensors/mq135_sensor.h"
#include "sensors/pms5003_sensor.h"
#include "telemetry.h"

namespace {

Pms5003Sensor pms;
GpsSensor gps;
Mq135Sensor mq135;
#if AQ_HAS_DHT22
DhtSensor dht(PIN_DHT);
float ambientTempC() { return dht.temperatureC(); }
float ambientHumidityPct() { return dht.humidityPct(); }
#else
// No DHT22 fitted: temp/humidity are reported as null and the MQ-135 model
// falls back to its 20 C / 33 % RH reference (see mq135CorrectionFactor).
float ambientTempC() { return NAN; }
float ambientHumidityPct() { return NAN; }
#endif
OledDisplay display;
Uplink uplink;
aq::Scheduler scheduler;

aq::MovingAverage<FILTER_WINDOW> pm1Avg;
aq::MovingAverage<FILTER_WINDOW> pm25Avg;
aq::MovingAverage<FILTER_WINDOW> pm10Avg;

const uint32_t kPmsStaleMs = 10000;  // no frame for 10 s -> report null
const time_t kMinValidEpoch = 1704067200;  // 2024-01-01: earlier means clock unset

char packet[PACKET_SLOT_BYTES];

// ----- clock -----------------------------------------------------------------

// Seeds the system clock from GPS when there is no NTP (e.g. no Wi-Fi at all).
void syncClockFromGps(uint32_t) {
  int64_t gpsNow = gps.utcEpoch();
  if (gpsNow < 0) return;
  time_t sysNow = time(nullptr);
  if (sysNow < kMinValidEpoch || llabs(static_cast<long long>(sysNow) - gpsNow) > 2) {
    timeval tv = {static_cast<time_t>(gpsNow), 0};
    settimeofday(&tv, nullptr);
  }
}

bool currentTimestamp(char* out, size_t n) {
  time_t now = time(nullptr);
  if (now < kMinValidEpoch) return false;
  return aq::formatIso8601Utc(static_cast<int64_t>(now), out, n);
}

// ----- periodic jobs -----------------------------------------------------------

void sampleMq135(uint32_t now) { mq135.sample(now, ambientTempC(), ambientHumidityPct()); }

#if AQ_HAS_DHT22
void readDht(uint32_t now) { dht.read(now); }
#endif

bool pmsFresh(uint32_t now) { return pms.hasData() && now - pms.lastFrameMs() < kPmsStaleMs; }

void refreshDisplay(uint32_t now) {
  bool fresh = pmsFresh(now);
  DisplayState s;
  s.pm2_5 = fresh ? pm25Avg.average() : NAN;
  s.pm10 = fresh ? pm10Avg.average() : NAN;
  s.gasPpm = mq135.ppm();
  s.gasWarmupRemainingMs = mq135.warmupRemainingMs(now);
  s.tempC = ambientTempC();
  s.humidityPct = ambientHumidityPct();
  s.gpsFix = gps.hasFix(GPS_FIX_MAX_AGE_MS);
  s.satellites = gps.satellites();
  s.gpsReceiving = gps.receivingData();
  s.wifiLabel = uplink.label();
  s.queued = uplink.queued();
  display.render(s);
}

void publish(uint32_t now) {
  char ts[24];
  bool haveTime = currentTimestamp(ts, sizeof ts);
  bool fresh = pmsFresh(now);
  bool fix = gps.hasFix(GPS_FIX_MAX_AGE_MS);

  aq::Telemetry t;
  t.deviceId = AQ_DEVICE_ID;
  t.timestampUtc = haveTime ? ts : nullptr;
  t.gpsFix = fix;
  t.lat = fix ? gps.lat() : NAN;
  t.lng = fix ? gps.lng() : NAN;
  t.pm1_0 = fresh ? pm1Avg.average() : NAN;
  t.pm2_5 = fresh ? pm25Avg.average() : NAN;
  t.pm10 = fresh ? pm10Avg.average() : NAN;
  t.mq135Ppm = mq135.ppm();
  t.tempC = ambientTempC();
  t.humidityPct = ambientHumidityPct();
  t.mq135WarmedUp = mq135.warmedUp(now);
  t.sampleWindow = FILTER_WINDOW;
  t.uptimeMs = now;

  if (aq::buildTelemetryJson(t, packet, sizeof packet) < 0) {
    Serial.println(F("[publish] payload too large for PACKET_SLOT_BYTES"));
    return;
  }
  Serial.println(packet);  // also handy for logging to a laptop over USB
  uplink.enqueue(packet);
}

void serviceUplink(uint32_t now) { uplink.service(now); }

// ----- serial console ----------------------------------------------------------

void printStatus(uint32_t now) {
  const aq::Pms5003Parser& p = pms.stats();
  Serial.printf("[status] uptime %lus\n", static_cast<unsigned long>(now / 1000));
  Serial.printf("  PMS5003 frames ok %lu, checksum err %lu, length err %lu, last frame %s\n",
                static_cast<unsigned long>(p.framesOk()),
                static_cast<unsigned long>(p.checksumErrors()),
                static_cast<unsigned long>(p.lengthErrors()), pmsFresh(now) ? "fresh" : "STALE");
  Serial.printf("  MQ-135 adc %.3f V, R0 %.2f kOhm, warm-up left %lus\n", mq135.lastAdcVolts(),
                mq135.r0KOhm(), static_cast<unsigned long>(mq135.warmupRemainingMs(now) / 1000));
#if AQ_HAS_DHT22
  Serial.printf("  DHT22 %s\n", dht.ok() ? "ok" : "NO DATA");
#else
  Serial.println(F("  DHT22 disabled (AQ_HAS_DHT22=0): temp/humidity null, MQ-135 uses 20 C / 33 % RH"));
#endif
  Serial.printf("  GPS %s, fix %s, sats %lu\n", gps.receivingData() ? "receiving" : "SILENT",
                gps.hasFix(GPS_FIX_MAX_AGE_MS) ? "yes" : "no",
                static_cast<unsigned long>(gps.satellites()));
  Serial.printf("  Uplink %s, wifi %s, queued %u, sent %lu, dropped %lu, last HTTP %d\n",
                uplink.enabled() ? "on" : "off (serial-only)",
                uplink.wifiConnected() ? "connected" : "down",
                static_cast<unsigned>(uplink.queued()), static_cast<unsigned long>(uplink.sent()),
                static_cast<unsigned long>(uplink.dropped()), uplink.lastHttpStatus());
  Serial.printf("  OLED %s, free heap %u\n", display.present() ? "ok" : "NOT FOUND",
                static_cast<unsigned>(ESP.getFreeHeap()));
}

void handleCommand(const char* cmd, uint32_t now) {
  if (strcmp(cmd, "status") == 0) {
    printStatus(now);
  } else if (strcmp(cmd, "cal") == 0) {
    if (mq135.calibrate(MQ135_AMBIENT_PPM)) {
      Serial.printf("[cal] R0 = %.2f kOhm saved\n", mq135.r0KOhm());
    } else {
      Serial.println(F("[cal] not ready: wait for warm-up and 10 samples"));
    }
  } else if (cmd[0] != '\0') {
    Serial.println(F("commands: status, cal"));
  }
}

void pollConsole(uint32_t now) {
  static char line[32];
  static size_t len = 0;
  while (Serial.available() > 0) {
    char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      line[len] = '\0';
      handleCommand(line, now);
      len = 0;
    } else if (len < sizeof line - 1) {
      line[len++] = c;
    }
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.println();
  Serial.println(F("AirTrace 32 node " AQ_DEVICE_ID " booting"));

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ);
  if (!display.begin(OLED_I2C_ADDR)) Serial.println(F("[oled] not found at 0x3C, continuing"));

  pms.begin(Serial2, PIN_PMS_RX, PIN_PMS_TX, PMS_BAUD, UART_RX_BUFFER_BYTES);
  gps.begin(Serial1, PIN_GPS_RX, PIN_GPS_TX, GPS_BAUD, UART_RX_BUFFER_BYTES);
#if AQ_HAS_DHT22
  dht.begin();
#endif
  uint32_t now = millis();
  mq135.begin(PIN_MQ135_ADC, now);
  uplink.begin();

#if AQ_HAS_DHT22
  scheduler.add(readDht, DHT_INTERVAL_MS, now);
#endif
  scheduler.add(sampleMq135, MQ135_SAMPLE_INTERVAL_MS, now);
  scheduler.add(syncClockFromGps, 5000UL, now);
  scheduler.add(refreshDisplay, DISPLAY_INTERVAL_MS, now);
  scheduler.add(publish, PUBLISH_INTERVAL_MS, now, false);
  scheduler.add(serviceUplink, UPLINK_INTERVAL_MS, now);

  Serial.println(F("type 'status' for diagnostics"));
}

void loop() {
  if (pms.poll()) {
    const aq::PmsReading& r = pms.latest();
    pm1Avg.add(r.pm1_0_atm);
    pm25Avg.add(r.pm2_5_atm);
    pm10Avg.add(r.pm10_atm);
  }
  gps.poll();

  uint32_t now = millis();
  pollConsole(now);
  scheduler.run(now);
}
