#include "DisplayDriver.h"

namespace {

constexpr uint8_t kOutputEnablePin = D6;
constexpr uint8_t kLatchPin = D8;
constexpr uint8_t kClockPin = D5;
constexpr uint8_t kDataPin = D7;
constexpr uint32_t kBrightnessPeriodUs = 10000;

constexpr uint8_t kDigitSegments[] = {
    0x3F,  // 0
    0x06,  // 1
    0x5B,  // 2
    0x4F,  // 3
    0x66,  // 4
    0x6D,  // 5
    0x7D,  // 6
    0x07,  // 7
    0x7F,  // 8
    0x6F,  // 9
};

}  // namespace

void DisplayDriver::begin() {
  digitalWrite(kOutputEnablePin, HIGH);
  pinMode(kOutputEnablePin, OUTPUT);
  digitalWrite(kLatchPin, LOW);
  pinMode(kLatchPin, OUTPUT);
  digitalWrite(kClockPin, LOW);
  pinMode(kClockPin, OUTPUT);
  digitalWrite(kDataPin, LOW);
  pinMode(kDataPin, OUTPUT);

  const uint8_t blank[6] = {};
  writeRegisters(blank);
  digitalWrite(kOutputEnablePin, LOW);
  initialized_ = true;
}

void DisplayDriver::setBrightness(uint8_t percent) {
  brightnessPercent_ = min(percent, static_cast<uint8_t>(100));
  updateOutput();
}

void DisplayDriver::showTime(uint8_t hours, uint8_t minutes, uint8_t seconds,
                             bool dotsOn) {
  uint8_t registers[6] = {};
  registers[0] = kDigitSegments[(hours / 10) % 10];
  registers[1] = kDigitSegments[hours % 10];
  registers[2] = kDigitSegments[(minutes / 10) % 10];
  registers[3] = kDigitSegments[minutes % 10];
  registers[4] = kDigitSegments[(seconds / 10) % 10];
  registers[5] = kDigitSegments[seconds % 10];

  if (dotsOn) {
    registers[1] |= 0x80;
    registers[3] |= 0x80;
  }

  bool changed = !frameAvailable_;
  for (uint8_t i = 0; i < 6; ++i) {
    if (registers[i] != desiredRegisters_[i]) {
      changed = true;
      break;
    }
  }
  if (changed) {
    memcpy(desiredRegisters_, registers, sizeof(desiredRegisters_));
    frameAvailable_ = true;
    frameChanged_ = true;
  }

  updateOutput();
}

void DisplayDriver::updateOutput() {
  if (!initialized_ || !frameAvailable_) {
    return;
  }

  const uint32_t phaseUs = micros() % kBrightnessPeriodUs;
  const uint32_t onTimeUs =
      (kBrightnessPeriodUs * brightnessPercent_) / 100U;
  const bool shouldBeLit = phaseUs < onTimeUs;

  if (shouldBeLit) {
    if (!outputLit_ || frameChanged_) {
      writeRegisters(desiredRegisters_);
      outputLit_ = true;
      frameChanged_ = false;
    }
  } else if (outputLit_) {
    const uint8_t blank[6] = {};
    writeRegisters(blank);
    outputLit_ = false;
  }
}

void DisplayDriver::writeRegisters(const uint8_t registers[6]) {
  digitalWrite(kLatchPin, LOW);
  for (int8_t index = 5; index >= 0; --index) {
    shiftOut(kDataPin, kClockPin, MSBFIRST, registers[index]);
  }
  digitalWrite(kLatchPin, HIGH);
  digitalWrite(kLatchPin, LOW);
}
