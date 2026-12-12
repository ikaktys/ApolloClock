#pragma once

#include <Arduino.h>

class DisplayDriver {
 public:
  void begin();
  void showTime(uint8_t hours, uint8_t minutes, uint8_t seconds, bool dotsOn);
  void setBrightness(uint8_t percent);
  void setFadeDuration(uint16_t durationMs);

 private:
  void updateOutput();
  void writeRegisters(const uint8_t registers[6]);
  uint8_t desiredRegisters_[6] = {};
  uint8_t fadeFromRegisters_[6] = {};
  uint8_t lastOutputRegisters_[6] = {};
  uint8_t fadingDigitsMask_ = 0;
  uint8_t brightnessPercent_ = 100;
  uint16_t fadeDurationMs_ = 200;
  uint32_t fadeStartedUs_ = 0;
  bool dotsOn_ = false;
  bool fadeActive_ = false;
  bool frameAvailable_ = false;
  bool lastOutputAvailable_ = false;
  bool initialized_ = false;
};
