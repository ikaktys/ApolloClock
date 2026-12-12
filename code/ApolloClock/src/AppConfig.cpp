#include "AppConfig.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

namespace {

constexpr char kConfigPath[] = "/config.json";
constexpr char kTempConfigPath[] = "/config.tmp";

bool isTimeString(const String &value) {
  if (value.length() != 5 || value[2] != ':') {
    return false;
  }
  for (uint8_t i = 0; i < value.length(); ++i) {
    if (i == 2) {
      continue;
    }
    if (!isDigit(value[i])) {
      return false;
    }
  }
  const int hour = value.substring(0, 2).toInt();
  const int minute = value.substring(3, 5).toInt();
  return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

bool isDateString(const String &value) {
  if (value.length() != 10 || value[4] != '-' || value[7] != '-') {
    return false;
  }
  for (uint8_t i = 0; i < value.length(); ++i) {
    if (i == 4 || i == 7) {
      continue;
    }
    if (!isDigit(value[i])) {
      return false;
    }
  }
  const int year = value.substring(0, 4).toInt();
  const int month = value.substring(5, 7).toInt();
  const int day = value.substring(8, 10).toInt();
  if (year < 2024 || month < 1 || month > 12 || day < 1) {
    return false;
  }
  const bool leapYear =
      (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  const uint8_t daysInMonth[] = {
      31, static_cast<uint8_t>(leapYear ? 29 : 28), 31, 30, 31, 30,
      31, 31, 30, 31, 30, 31};
  return day <= daysInMonth[month - 1];
}

}  // namespace

AppConfig defaultConfig() {
  AppConfig config;
  config.timezone = "Europe/Berlin";
  config.ntpServer = "pool.ntp.org";
  config.alarmEnabled = false;
  config.alarmMode = AlarmMode::Daily;
  config.alarmTime = "07:00";
  config.alarmDate = "";
  config.weekdaysMask = 0x7F;
  config.alarmDurationSeconds = 60;
  config.brightnessPercent = 100;
  config.fadeDurationMs = 200;
  return config;
}

bool parseAlarmMode(const String &value, AlarmMode &mode) {
  if (value == "once") {
    mode = AlarmMode::Once;
    return true;
  }
  if (value == "daily") {
    mode = AlarmMode::Daily;
    return true;
  }
  if (value == "weekdays") {
    mode = AlarmMode::Weekdays;
    return true;
  }
  return false;
}

const char *alarmModeName(AlarmMode mode) {
  switch (mode) {
    case AlarmMode::Once:
      return "once";
    case AlarmMode::Daily:
      return "daily";
    case AlarmMode::Weekdays:
      return "weekdays";
  }
  return "daily";
}

bool getPosixTimeZone(const String &ianaTimeZone, const char *&posixTimeZone) {
  if (ianaTimeZone == "Europe/Berlin") {
    posixTimeZone = "CET-1CEST,M3.5.0/2,M10.5.0/3";
  } else if (ianaTimeZone == "Europe/London") {
    posixTimeZone = "GMT0BST,M3.5.0/1,M10.5.0";
  } else if (ianaTimeZone == "America/New_York") {
    posixTimeZone = "EST5EDT,M3.2.0/2,M11.1.0/2";
  } else if (ianaTimeZone == "America/Los_Angeles") {
    posixTimeZone = "PST8PDT,M3.2.0/2,M11.1.0/2";
  } else if (ianaTimeZone == "Asia/Tokyo") {
    posixTimeZone = "JST-9";
  } else if (ianaTimeZone == "UTC") {
    posixTimeZone = "UTC0";
  } else {
    return false;
  }
  return true;
}

bool validateConfig(const AppConfig &config, String &error) {
  const char *posixTimeZone = nullptr;
  if (!getPosixTimeZone(config.timezone, posixTimeZone)) {
    error = "Nicht unterstützte Zeitzone.";
    return false;
  }
  if (config.ntpServer.length() == 0 || config.ntpServer.length() > 128 ||
      config.ntpServer.indexOf(' ') >= 0 || config.ntpServer.indexOf('/') >= 0) {
    error = "NTP-Server muss ein gültiger Hostname sein.";
    return false;
  }
  if (!isTimeString(config.alarmTime)) {
    error = "Weckzeit muss im Format HH:MM angegeben werden.";
    return false;
  }
  if (config.alarmMode == AlarmMode::Once && !isDateString(config.alarmDate)) {
    error = "Einmaliger Wecker benötigt ein gültiges Datum.";
    return false;
  }
  if (config.alarmMode == AlarmMode::Weekdays &&
      (config.weekdaysMask == 0 || (config.weekdaysMask & 0x80U) != 0)) {
    error = "Wähle mindestens einen gültigen Wochentag.";
    return false;
  }
  if (config.alarmDurationSeconds < 1 ||
      config.alarmDurationSeconds > 900) {
    error = "Weckdauer muss zwischen 1 und 900 Sekunden liegen.";
    return false;
  }
  if (config.brightnessPercent > 100) {
    error = "Helligkeit muss zwischen 0 und 100 Prozent liegen.";
    return false;
  }
  if (config.fadeDurationMs > 400) {
    error = "Fade-Dauer muss zwischen 0 und 400 Millisekunden liegen.";
    return false;
  }
  return true;
}

bool loadConfig(AppConfig &config, String &error) {
  config = defaultConfig();
  if (!LittleFS.exists(kConfigPath)) {
    return true;
  }

  File file = LittleFS.open(kConfigPath, "r");
  if (!file) {
    error = "Konfigurationsdatei kann nicht geöffnet werden.";
    return false;
  }

  DynamicJsonDocument document(1024);
  const DeserializationError parseError = deserializeJson(document, file);
  file.close();
  if (parseError) {
    error = String("Konfigurationsdatei ist ungültig: ") + parseError.c_str();
    return false;
  }

  if (!document["timezone"].is<const char *>() ||
      !document["ntpServer"].is<const char *>() ||
      !document["alarmEnabled"].is<bool>() ||
      !document["alarmMode"].is<const char *>() ||
      !document["alarmTime"].is<const char *>() ||
      !document["alarmDate"].is<const char *>() ||
      !document["weekdaysMask"].is<uint8_t>() ||
      !document["alarmDurationSeconds"].is<uint32_t>()) {
    error = "Konfigurationsdatei enthält fehlende oder ungültige Felder.";
    return false;
  }

  config.timezone = document["timezone"].as<String>();
  config.ntpServer = document["ntpServer"].as<String>();
  config.alarmEnabled = document["alarmEnabled"].as<bool>();
  config.alarmTime = document["alarmTime"].as<String>();
  config.alarmDate = document["alarmDate"].as<String>();
  config.weekdaysMask = document["weekdaysMask"].as<uint8_t>();
  config.alarmDurationSeconds =
      document["alarmDurationSeconds"].as<uint32_t>();
  if (!document["brightnessPercent"].isNull() &&
      !document["brightnessPercent"].is<uint8_t>()) {
    error = "Konfigurationsdatei enthält einen ungültigen Helligkeitswert.";
    return false;
  }
  if (document["brightnessPercent"].is<uint8_t>()) {
    config.brightnessPercent = document["brightnessPercent"].as<uint8_t>();
  }
  if (!document["fadeDurationMs"].isNull() &&
      !document["fadeDurationMs"].is<uint16_t>()) {
    error = "Konfigurationsdatei enthält eine ungültige Fade-Dauer.";
    return false;
  }
  if (document["fadeDurationMs"].is<uint16_t>()) {
    config.fadeDurationMs = document["fadeDurationMs"].as<uint16_t>();
  }
  if (!document["fadeEnabled"].isNull() &&
      !document["fadeEnabled"].is<bool>()) {
    error = "Konfigurationsdatei enthält einen ungültigen alten Fade-Schalter.";
    return false;
  }
  if (document["fadeEnabled"].is<bool>() &&
      !document["fadeEnabled"].as<bool>()) {
    config.fadeDurationMs = 0;
  }
  if (!parseAlarmMode(document["alarmMode"].as<String>(), config.alarmMode)) {
    error = "Konfigurationsdatei enthält einen unbekannten Weckermodus.";
    return false;
  }
  return validateConfig(config, error);
}

bool saveConfig(const AppConfig &config, String &error) {
  if (!LittleFS.begin()) {
    error = "LittleFS ist nicht verfügbar.";
    return false;
  }

  File file = LittleFS.open(kTempConfigPath, "w");
  if (!file) {
    error = "Temporäre Konfigurationsdatei kann nicht geöffnet werden.";
    return false;
  }
  DynamicJsonDocument document(768);
  document["timezone"] = config.timezone;
  document["ntpServer"] = config.ntpServer;
  document["alarmEnabled"] = config.alarmEnabled;
  document["alarmMode"] = alarmModeName(config.alarmMode);
  document["alarmTime"] = config.alarmTime;
  document["alarmDate"] = config.alarmDate;
  document["weekdaysMask"] = config.weekdaysMask;
  document["alarmDurationSeconds"] = config.alarmDurationSeconds;
  document["brightnessPercent"] = config.brightnessPercent;
  document["fadeDurationMs"] = config.fadeDurationMs;
  const size_t written = serializeJson(document, file);
  file.flush();
  file.close();
  if (written == 0) {
    LittleFS.remove(kTempConfigPath);
    error = "Konfiguration konnte nicht geschrieben werden.";
    return false;
  }

  if (LittleFS.exists(kConfigPath) && !LittleFS.remove(kConfigPath)) {
    LittleFS.remove(kTempConfigPath);
    error = "Alte Konfigurationsdatei kann nicht ersetzt werden.";
    return false;
  }
  if (!LittleFS.rename(kTempConfigPath, kConfigPath)) {
    error = "Neue Konfigurationsdatei kann nicht aktiviert werden.";
    return false;
  }
  return true;
}
