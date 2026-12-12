#include "oled_display.h"

#include <Wire.h>

#include "config.h"

OledDisplay::OledDisplay() : oled_(OLED_WIDTH, OLED_HEIGHT, &Wire, -1) {}

bool OledDisplay::begin(uint8_t i2cAddr) {
  // Wire.begin() is done in main with the pins and clock from config.h.
  present_ = oled_.begin(SSD1306_SWITCHCAPVCC, i2cAddr, false, false);
  if (!present_) return false;
  oled_.clearDisplay();
  oled_.setTextColor(SSD1306_WHITE);
  oled_.setTextSize(1);
  oled_.setCursor(0, 0);
  oled_.println(F("AirTrace 32"));
  oled_.println(F("Starting sensors..."));
  oled_.display();
  return true;
}

namespace {
void printValue(Adafruit_SSD1306& d, float v, int decimals) {
  if (isnan(v)) {
    d.print(F("--"));
  } else {
    d.print(v, decimals);
  }
}
}  // namespace

void OledDisplay::render(const DisplayState& s) {
  if (!present_) return;
  oled_.clearDisplay();

  // Big PM2.5 readout: the number people care about in the field.
  oled_.setTextSize(1);
  oled_.setCursor(0, 0);
  oled_.print(F("PM2.5 ug/m3"));
  oled_.setTextSize(2);
  oled_.setCursor(0, 10);
  printValue(oled_, s.pm2_5, 0);

  oled_.setTextSize(1);
  oled_.setCursor(72, 0);
  oled_.print(F("PM10"));
  oled_.setCursor(72, 10);
  printValue(oled_, s.pm10, 0);

  oled_.setCursor(0, 30);
  oled_.print(F("Gas "));
  if (s.gasWarmupRemainingMs > 0) {
    oled_.print(F("warmup "));
    oled_.print((s.gasWarmupRemainingMs + 999) / 1000);
    oled_.print('s');
  } else {
    printValue(oled_, s.gasPpm, 0);
    oled_.print(F(" ppm"));
  }

  oled_.setCursor(0, 40);
  printValue(oled_, s.tempC, 1);
  oled_.print(F("C  "));
  printValue(oled_, s.humidityPct, 0);
  oled_.print(F("%RH"));

  oled_.setCursor(0, 54);
  oled_.print(F("GPS "));
  if (s.gpsFix) {
    oled_.print(s.satellites);
    oled_.print(F("sat"));
  } else {
    oled_.print(s.gpsReceiving ? F("srch") : F("none"));
  }
  oled_.print(F(" WiFi "));
  oled_.print(s.wifiLabel);
  if (s.queued > 0) {
    oled_.print(F(" Q"));
    oled_.print(static_cast<unsigned>(s.queued));
  }

  oled_.display();
}
