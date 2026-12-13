#include "DisplayDriver.h"

namespace {

constexpr uint8_t kOutputEnablePin = D6;
constexpr uint8_t kLatchPin = D8;
constexpr uint8_t kClockPin = D5;
constexpr uint8_t kDataPin = D7;
constexpr uint16_t kPwmRange = 1023;
constexpr uint16_t kPwmFrequencyHz = 1000;
constexpr uint32_t kFadePulsePeriodUs = 10000;
constexpr uint8_t kSeparatorDotMask = 0x80;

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
  analogWriteRange(kPwmRange);
  analogWriteFreq(kPwmFrequencyHz);
  analogWrite(kOutputEnablePin, kPwmRange);
  digitalWrite(kLatchPin, LOW);
  pinMode(kLatchPin, OUTPUT);
  digitalWrite(kClockPin, LOW);
  pinMode(kClockPin, OUTPUT);
  digitalWrite(kDataPin, LOW);
  pinMode(kDataPin, OUTPUT);

  const uint8_t blank[6] = {};
  writeRegisters(blank);
  memcpy(lastOutputRegisters_, blank, sizeof(lastOutputRegisters_));
  lastOutputAvailable_ = true;
  initialized_ = true;
  setBrightness(brightnessPercent_);
}

void DisplayDriver::setBrightness(uint8_t percent) {
  brightnessPercent_ = min(percent, static_cast<uint8_t>(100));
  const uint16_t enabledDuty = static_cast<uint16_t>(
      (static_cast<uint32_t>(brightnessPercent_) * kPwmRange) / 100U);
  analogWrite(kOutputEnablePin, kPwmRange - enabledDuty);
  updateOutput();
}

void DisplayDriver::setFadeDuration(uint16_t durationMs) {
  fadeDurationMs_ = min(durationMs, static_cast<uint16_t>(400));
  if (fadeDurationMs_ == 0 && fadeActive_) {
    fadeActive_ = false;
    fadingDigitsMask_ = 0;
  }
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

  bool changed = !frameAvailable_;
  uint8_t changedDigitsMask = 0;
  for (uint8_t i = 0; i < 6; ++i) {
    if (registers[i] != desiredRegisters_[i]) {
      changed = true;
      changedDigitsMask |= static_cast<uint8_t>(1U << i);
    }
  }
  if (changed) {
    if (frameAvailable_ && fadeDurationMs_ > 0 && changedDigitsMask != 0) {
      memcpy(fadeFromRegisters_, desiredRegisters_,
             sizeof(fadeFromRegisters_));
      fadingDigitsMask_ = changedDigitsMask;
      fadeStartedUs_ = micros();
      fadeActive_ = true;
    } else {
      fadeActive_ = false;
      fadingDigitsMask_ = 0;
    }
    memcpy(desiredRegisters_, registers, sizeof(desiredRegisters_));
    frameAvailable_ = true;
  }

  dotsOn_ = dotsOn;
  updateOutput();
}

void DisplayDriver::updateOutput() {
  if (!initialized_ || !frameAvailable_) {
    return;
  }

  const uint32_t nowUs = micros();
  const uint32_t phaseUs = nowUs % kFadePulsePeriodUs;

  bool fadingIn = false;
  uint8_t fadeLevel = 100;
  if (fadeActive_) {
    const uint32_t fadeDurationUs =
        static_cast<uint32_t>(fadeDurationMs_) * 1000U;
    const uint32_t elapsedUs = nowUs - fadeStartedUs_;
    if (elapsedUs >= fadeDurationUs * 2U) {
      fadeActive_ = false;
      fadingDigitsMask_ = 0;
    } else if (elapsedUs < fadeDurationUs) {
      fadeLevel = 100U -
                  static_cast<uint8_t>((elapsedUs * 100U) / fadeDurationUs);
    } else {
      fadingIn = true;
      fadeLevel = static_cast<uint8_t>(
          ((elapsedUs - fadeDurationUs) * 100U) / fadeDurationUs);
    }
  }

  const uint32_t fadingOnTimeUs =
      (kFadePulsePeriodUs * fadeLevel) / 100U;
  const bool fadingLit = phaseUs < fadingOnTimeUs;
  uint8_t outputRegisters[6] = {};

  for (uint8_t i = 0; i < 6; ++i) {
    const bool digitIsFading =
        fadeActive_ && (fadingDigitsMask_ & (1U << i)) != 0;
    if (digitIsFading) {
      if (fadingLit) {
        outputRegisters[i] =
            fadingIn ? desiredRegisters_[i] : fadeFromRegisters_[i];
      }
    } else {
      outputRegisters[i] = desiredRegisters_[i];
    }
  }

  if (dotsOn_) {
    outputRegisters[1] |= kSeparatorDotMask;
    outputRegisters[3] |= kSeparatorDotMask;
  }

  if (!lastOutputAvailable_ ||
      memcmp(outputRegisters, lastOutputRegisters_,
             sizeof(lastOutputRegisters_)) != 0) {
    writeRegisters(outputRegisters);
    memcpy(lastOutputRegisters_, outputRegisters,
           sizeof(lastOutputRegisters_));
    lastOutputAvailable_ = true;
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
