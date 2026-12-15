// 0.96" SSD1306 128x64 status screen for outdoor surveys.
#pragma once

#include <Adafruit_SSD1306.h>
#include <Arduino.h>

struct DisplayState {
  float pm2_5;
  float pm10;
  float gasPpm;
  uint32_t gasWarmupRemainingMs;  // > 0 while the MQ-135 heater warms up
  bool gpsFix;
  uint32_t satellites;
  bool gpsReceiving;
  const char* wifiLabel;  // "OK", "--", "OFF"
  bool bleConnected;      // a laptop is connected over Bluetooth
  size_t queued;          // packets waiting in the offline buffer
};

class OledDisplay {
 public:
  OledDisplay();

  // Returns false if no display answered at the I2C address; the node keeps
  // running without it.
  bool begin(uint8_t i2cAddr);
  void render(const DisplayState& s);
  bool present() const { return present_; }

 private:
  Adafruit_SSD1306 oled_;
  bool present_ = false;
};
