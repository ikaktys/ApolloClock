#pragma once

#include <Arduino.h>

enum class AlarmMode : uint8_t {
  Once,
  Daily,
  Weekdays,
};

struct AppConfig {
  String timezone;
  String ntpServer;
  bool alarmEnabled;
  AlarmMode alarmMode;
  String alarmTime;
  String alarmDate;
  uint8_t weekdaysMask;
  uint32_t alarmDurationSeconds;
  uint8_t brightnessPercent;
  uint16_t fadeDurationMs;
};

AppConfig defaultConfig();
bool loadConfig(AppConfig &config, String &error);
bool saveConfig(const AppConfig &config, String &error);
bool validateConfig(const AppConfig &config, String &error);
bool parseAlarmMode(const String &value, AlarmMode &mode);
const char *alarmModeName(AlarmMode mode);
bool getPosixTimeZone(const String &ianaTimeZone, const char *&posixTimeZone);
