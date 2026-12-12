#pragma once

#include <Arduino.h>

class DisplayDriver {
 public:
  void begin();
  void showTime(uint8_t hours, uint8_t minutes, uint8_t seconds, bool dotsOn);
  void setBrightness(uint8_t percent);

 private:
  void updateOutput();
  void writeRegisters(const uint8_t registers[6]);
  uint8_t desiredRegisters_[6] = {};
  uint8_t brightnessPercent_ = 100;
  bool frameAvailable_ = false;
  bool frameChanged_ = false;
  bool outputLit_ = false;
  bool initialized_ = false;
};
