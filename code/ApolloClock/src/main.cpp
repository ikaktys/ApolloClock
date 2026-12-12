#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <LittleFS.h>
#include <RTClib.h>
#include <Wire.h>
#include <WiFiManager.h>
#include <coredecls.h>
#include <time.h>

#include "AppConfig.h"
#include "DisplayDriver.h"

namespace {

constexpr uint8_t kBuzzerPin = D3;
constexpr uint8_t kSdaPin = D2;
constexpr uint8_t kSclPin = D1;
constexpr time_t kValidTimeThreshold = 1704067200;  // 2024-01-01 UTC
constexpr uint32_t kWifiRetryIntervalMs = 10000;
constexpr uint32_t kPortalFallbackDelayMs = 45000;
constexpr uint32_t kRtcWriteIntervalMs = 6UL * 60UL * 60UL * 1000UL;
constexpr uint32_t kAlarmBeepPeriodMs = 1000;
constexpr uint32_t kAlarmBeepOnMs = 250;
constexpr uint16_t kOtaPort = 8266;
constexpr uint16_t kAlarmToneHz = 880;
constexpr uint16_t kBootToneHz = 1320;
constexpr uint16_t kBootToneDurationMs = 120;

ESP8266WebServer server(80);
WiFiManager wifiManager;
RTC_DS3231 rtc;
DisplayDriver display;
AppConfig config;
String portalSsid;

bool rtcAvailable = false;
bool webServerStarted = false;
bool webRoutesRegistered = false;
bool mdnsStarted = false;
bool otaStarted = false;
bool wasWifiConnected = false;
bool ntpRequested = false;
bool ntpReady = false;
bool ntpSyncReported = false;
bool alarmRinging = false;
bool buzzerToneOn = false;
uint32_t lastRtcWriteAt = 0;
uint32_t lastWifiRetryAt = 0;
uint32_t disconnectedAt = 0;
uint32_t alarmStartedAt = 0;
int64_t lastProcessedMinute = -1;
int64_t lastFiredAlarmKey = -1;

void stopAlarm();

void startOta() {
  if (otaStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }
  ArduinoOTA.setPort(kOtaPort);
  ArduinoOTA.begin(false);
  otaStarted = true;
  Serial.printf("OTA bereit auf %s (Port %u).\n",
                WiFi.localIP().toString().c_str(), kOtaPort);
}

void stopOta() {
  if (otaStarted) {
    ArduinoOTA.end();
    otaStarted = false;
    Serial.println("OTA pausiert: WLAN getrennt.");
  }
}

void onSystemTimeChanged(bool fromSntp) {
  if (fromSntp) {
    ntpSyncReported = true;
  }
}

String twoDigits(int value) {
  char text[3];
  snprintf(text, sizeof(text), "%02d", value);
  return String(text);
}

bool clockIsValid(time_t value) {
  return value >= kValidTimeThreshold;
}

void applyTimeZone() {
  const char *posixTimeZone = nullptr;
  if (!getPosixTimeZone(config.timezone, posixTimeZone)) {
    Serial.printf("Unsupported timezone in configuration: %s\n",
                  config.timezone.c_str());
    config.timezone = "Europe/Berlin";
    getPosixTimeZone(config.timezone, posixTimeZone);
  }
  setenv("TZ", posixTimeZone, 1);
  tzset();
}

bool writeRtcFromSystemClock() {
  if (!rtcAvailable) {
    return false;
  }
  const time_t epoch = time(nullptr);
  if (!clockIsValid(epoch)) {
    return false;
  }
  rtc.adjust(DateTime(static_cast<uint32_t>(epoch)));
  lastRtcWriteAt = millis();
  Serial.println("RTC updated from system time.");
  return true;
}

void startNtpSync() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }
  applyTimeZone();
  const char *posixTimeZone = nullptr;
  if (!getPosixTimeZone(config.timezone, posixTimeZone)) {
    Serial.println("NTP sync skipped because the configured timezone is invalid.");
    return;
  }
  configTime(posixTimeZone, config.ntpServer, String("pool.ntp.org"),
             String("time.google.com"));
  ntpRequested = true;
  ntpReady = false;
  ntpSyncReported = false;
  Serial.printf("NTP sync requested via %s\n", config.ntpServer.c_str());
}

void registerWebRoutes() {
  server.on("/", HTTP_GET, []() {
    File file = LittleFS.open("/index.html", "r");
    if (!file) {
      server.send(500, "text/plain; charset=utf-8",
                  "Webdatei index.html fehlt im LittleFS.");
      return;
    }
    server.sendHeader("Cache-Control", "no-store");
    server.streamFile(file, "text/html; charset=utf-8");
    file.close();
  });

  server.on("/app.css", HTTP_GET, []() {
    File file = LittleFS.open("/app.css", "r");
    if (!file) {
      server.send(404, "text/plain; charset=utf-8", "CSS-Datei nicht gefunden.");
      return;
    }
    server.sendHeader("Cache-Control", "no-store");
    server.streamFile(file, "text/css; charset=utf-8");
    file.close();
  });

  server.on("/app.js", HTTP_GET, []() {
    File file = LittleFS.open("/app.js", "r");
    if (!file) {
      server.send(404, "text/plain; charset=utf-8",
                  "JavaScript-Datei nicht gefunden.");
      return;
    }
    server.sendHeader("Cache-Control", "no-store");
    server.streamFile(file, "application/javascript; charset=utf-8");
    file.close();
  });

  server.on("/api/status", HTTP_GET, []() {
    DynamicJsonDocument response(1024);
    const time_t now = time(nullptr);
    struct tm localTime;
    char timeText[16] = "--:--:--";
    char dateText[16] = "---- -- --";
    if (localtime_r(&now, &localTime) != nullptr && clockIsValid(now)) {
      strftime(timeText, sizeof(timeText), "%H:%M:%S", &localTime);
      strftime(dateText, sizeof(dateText), "%Y-%m-%d", &localTime);
    }

    response["time"] = timeText;
    response["date"] = dateText;
    response["rtcAvailable"] = rtcAvailable;
    response["clockValid"] = clockIsValid(now);
    response["wifiConnected"] = WiFi.status() == WL_CONNECTED;
    response["wifiSsid"] = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : "";
    response["ip"] = WiFi.status() == WL_CONNECTED
                         ? WiFi.localIP().toString()
                         : String("");
    response["ntpReady"] = ntpReady;
    response["alarmRinging"] = alarmRinging;

    JsonObject settings = response.createNestedObject("settings");
    settings["timezone"] = config.timezone;
    settings["ntpServer"] = config.ntpServer;
    settings["alarmEnabled"] = config.alarmEnabled;
    settings["alarmMode"] = alarmModeName(config.alarmMode);
    settings["alarmTime"] = config.alarmTime;
    settings["alarmDate"] = config.alarmDate;
    settings["weekdaysMask"] = config.weekdaysMask;
    settings["alarmDurationSeconds"] = config.alarmDurationSeconds;
    settings["brightnessPercent"] = config.brightnessPercent;
    settings["fadeDurationMs"] = config.fadeDurationMs;
    String body;
    serializeJson(response, body);
    server.send(200, "application/json; charset=utf-8", body);
  });

  server.on("/api/settings", HTTP_POST, []() {
    DynamicJsonDocument request(1024);
    const DeserializationError parseError =
        deserializeJson(request, server.arg("plain"));
    if (parseError) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Ungültige JSON-Daten.\"}");
      return;
    }

    AppConfig updated = config;
    if (!request["timezone"].is<const char *>() ||
        !request["ntpServer"].is<const char *>() ||
        !request["alarmEnabled"].is<bool>() ||
        !request["alarmMode"].is<const char *>() ||
        !request["alarmTime"].is<const char *>() ||
        !request["alarmDate"].is<const char *>() ||
        !request["weekdays"].is<JsonArray>() ||
        !request["alarmDurationSeconds"].is<uint32_t>()) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Ein oder mehrere Einstellungsfelder fehlen oder haben den falschen Typ.\"}");
      return;
    }

    updated.timezone = request["timezone"].as<String>();
    updated.ntpServer = request["ntpServer"].as<String>();
    updated.alarmEnabled = request["alarmEnabled"].as<bool>();
    updated.alarmTime = request["alarmTime"].as<String>();
    updated.alarmDate = request["alarmDate"].as<String>();
    updated.alarmDurationSeconds =
        request["alarmDurationSeconds"].as<uint32_t>();
    if (!request["brightnessPercent"].isNull()) {
      if (!request["brightnessPercent"].is<int>()) {
        server.send(400, "application/json; charset=utf-8",
                    "{\"error\":\"Helligkeit muss eine ganze Zahl zwischen 0 und 100 sein.\"}");
        return;
      }
      const int brightness = request["brightnessPercent"].as<int>();
      if (brightness < 0 || brightness > 100) {
        server.send(400, "application/json; charset=utf-8",
                    "{\"error\":\"Helligkeit muss zwischen 0 und 100 Prozent liegen.\"}");
        return;
      }
      updated.brightnessPercent = static_cast<uint8_t>(brightness);
    }
    if (!request["fadeDurationMs"].isNull()) {
      if (!request["fadeDurationMs"].is<int>()) {
        server.send(400, "application/json; charset=utf-8",
                    "{\"error\":\"Fade-Dauer muss eine ganze Zahl zwischen 0 und 400 sein.\"}");
        return;
      }
      const int durationMs = request["fadeDurationMs"].as<int>();
      if (durationMs < 0 || durationMs > 400) {
        server.send(400, "application/json; charset=utf-8",
                    "{\"error\":\"Fade-Dauer muss zwischen 0 und 400 Millisekunden liegen.\"}");
        return;
      }
      updated.fadeDurationMs = static_cast<uint16_t>(durationMs);
    }
    if (!parseAlarmMode(request["alarmMode"].as<String>(), updated.alarmMode)) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Unbekannter Weckermodus.\"}");
      return;
    }

    JsonArray days = request["weekdays"].as<JsonArray>();
    if (days.size() > 7) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Es sind höchstens sieben Wochentage zulässig.\"}");
      return;
    }
    updated.weekdaysMask = 0;
    for (JsonVariant day : days) {
      if (!day.is<uint8_t>() || day.as<uint8_t>() > 6) {
        server.send(400, "application/json; charset=utf-8",
                    "{\"error\":\"Wochentage müssen Zahlen von 0 bis 6 sein.\"}");
        return;
      }
      updated.weekdaysMask |= static_cast<uint8_t>(1U << day.as<uint8_t>());
    }

    String validationError;
    if (!validateConfig(updated, validationError)) {
      DynamicJsonDocument response(256);
      response["error"] = validationError;
      String body;
      serializeJson(response, body);
      server.send(400, "application/json; charset=utf-8", body);
      return;
    }
    if (updated.alarmEnabled && updated.alarmMode == AlarmMode::Once) {
      const time_t now = time(nullptr);
      if (clockIsValid(now)) {
        struct tm localTime;
        char currentDate[11];
        char currentTime[6];
        if (localtime_r(&now, &localTime) != nullptr) {
          strftime(currentDate, sizeof(currentDate), "%Y-%m-%d", &localTime);
          strftime(currentTime, sizeof(currentTime), "%H:%M", &localTime);
          const int dateOrder = updated.alarmDate.compareTo(currentDate);
          if (dateOrder < 0 ||
              (dateOrder == 0 &&
               updated.alarmTime.compareTo(currentTime) <= 0)) {
            server.send(400, "application/json; charset=utf-8",
                        "{\"error\":\"Der einmalige Wecktermin muss in der Zukunft liegen.\"}");
            return;
          }
        }
      }
    }

    String saveError;
    if (!saveConfig(updated, saveError)) {
      DynamicJsonDocument response(256);
      response["error"] = saveError;
      String body;
      serializeJson(response, body);
      server.send(500, "application/json; charset=utf-8", body);
      return;
    }

    const bool timeConfigurationChanged =
        config.timezone != updated.timezone ||
        config.ntpServer != updated.ntpServer;
    config = updated;
    display.setBrightness(config.brightnessPercent);
    display.setFadeDuration(config.fadeDurationMs);
    applyTimeZone();
    if (timeConfigurationChanged && WiFi.status() == WL_CONNECTED) {
      startNtpSync();
    }
    if (!config.alarmEnabled && alarmRinging) {
      stopAlarm();
    }
    server.send(200, "application/json; charset=utf-8", "{\"saved\":true}");
  });

  server.on("/api/brightness", HTTP_POST, []() {
    DynamicJsonDocument request(128);
    const DeserializationError parseError =
        deserializeJson(request, server.arg("plain"));
    if (parseError || !request["brightnessPercent"].is<int>()) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Helligkeit muss als ganze Zahl zwischen 0 und 100 angegeben werden.\"}");
      return;
    }

    const int brightness = request["brightnessPercent"].as<int>();
    if (brightness < 0 || brightness > 100) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Helligkeit muss zwischen 0 und 100 Prozent liegen.\"}");
      return;
    }

    const bool persist =
        request["persist"].is<bool>() && request["persist"].as<bool>();
    const uint8_t brightnessPercent = static_cast<uint8_t>(brightness);
    if (persist) {
      AppConfig updated = config;
      updated.brightnessPercent = brightnessPercent;
      String saveError;
      if (!saveConfig(updated, saveError)) {
        DynamicJsonDocument response(256);
        response["error"] = saveError;
        String body;
        serializeJson(response, body);
        server.send(500, "application/json; charset=utf-8", body);
        return;
      }
      config = updated;
    }

    display.setBrightness(brightnessPercent);
    server.send(200, "application/json; charset=utf-8",
                "{\"brightnessPercent\":" + String(brightnessPercent) + "}");
  });

  server.on("/api/fade", HTTP_POST, []() {
    DynamicJsonDocument request(128);
    const DeserializationError parseError =
        deserializeJson(request, server.arg("plain"));
    if (parseError || !request["fadeDurationMs"].is<int>()) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Fade-Dauer fehlt oder ist ungültig.\"}");
      return;
    }

    const int durationMs = request["fadeDurationMs"].as<int>();
    if (durationMs < 0 || durationMs > 400) {
      server.send(400, "application/json; charset=utf-8",
                  "{\"error\":\"Fade-Dauer muss zwischen 0 und 400 Millisekunden liegen.\"}");
      return;
    }

    const bool persist =
        request["persist"].is<bool>() && request["persist"].as<bool>();
    const uint16_t fadeDurationMs = static_cast<uint16_t>(durationMs);
    if (persist) {
      AppConfig updated = config;
      updated.fadeDurationMs = fadeDurationMs;
      String saveError;
      if (!saveConfig(updated, saveError)) {
        DynamicJsonDocument response(256);
        response["error"] = saveError;
        String body;
        serializeJson(response, body);
        server.send(500, "application/json; charset=utf-8", body);
        return;
      }
      config = updated;
    }

    display.setFadeDuration(fadeDurationMs);
    server.send(200, "application/json; charset=utf-8",
                "{\"fadeDurationMs\":" + String(fadeDurationMs) + "}");
  });

  server.on("/api/silence", HTTP_POST, []() {
    if (alarmRinging) {
      stopAlarm();
    }
    server.send(200, "application/json; charset=utf-8", "{\"silenced\":true}");
  });

  server.onNotFound([]() {
    server.send(404, "application/json; charset=utf-8",
                "{\"error\":\"Nicht gefunden.\"}");
  });
  webRoutesRegistered = true;
}

void beginWebServer() {
  if (webServerStarted) {
    return;
  }
  if (!webRoutesRegistered) {
    registerWebRoutes();
  }

  server.begin();
  webServerStarted = true;
  Serial.println("HTTP server started.");
  if (MDNS.begin("apolloclock")) {
    MDNS.addService("http", "tcp", 80);
    mdnsStarted = true;
    Serial.println("mDNS available at http://apolloclock.local/");
  } else {
    Serial.println("mDNS startup failed.");
  }
}

void stopWebServer() {
  if (webServerStarted) {
    server.stop();
    webServerStarted = false;
  }
  if (mdnsStarted) {
    MDNS.end();
    mdnsStarted = false;
  }
}

void startAlarm() {
  if (alarmRinging) {
    return;
  }
  alarmRinging = true;
  alarmStartedAt = millis();
  buzzerToneOn = false;
  noTone(kBuzzerPin);
  digitalWrite(kBuzzerPin, LOW);

  if (config.alarmMode == AlarmMode::Once) {
    config.alarmEnabled = false;
    String error;
    if (!saveConfig(config, error)) {
      Serial.printf("Could not disable one-shot alarm: %s\n", error.c_str());
    }
  }
  Serial.println("Alarm started.");
}

void stopAlarm() {
  alarmRinging = false;
  buzzerToneOn = false;
  noTone(kBuzzerPin);
  digitalWrite(kBuzzerPin, LOW);
  Serial.println("Alarm stopped.");
}

bool alarmMatches(const struct tm &localTime) {
  if (!config.alarmEnabled || !clockIsValid(time(nullptr))) {
    return false;
  }
  const String currentTime =
      twoDigits(localTime.tm_hour) + ":" + twoDigits(localTime.tm_min);
  if (currentTime != config.alarmTime) {
    return false;
  }

  if (config.alarmMode == AlarmMode::Once) {
    char dateText[11];
    strftime(dateText, sizeof(dateText), "%Y-%m-%d", &localTime);
    return config.alarmDate == dateText;
  }
  if (config.alarmMode == AlarmMode::Weekdays) {
    return (config.weekdaysMask & (1U << localTime.tm_wday)) != 0;
  }
  return config.alarmMode == AlarmMode::Daily;
}

void updateAlarm() {
  const time_t now = time(nullptr);
  if (!clockIsValid(now)) {
    return;
  }

  const int64_t currentMinute = static_cast<int64_t>(now / 60);
  if (lastProcessedMinute < 0) {
    lastProcessedMinute = currentMinute;
  } else if (currentMinute != lastProcessedMinute) {
    lastProcessedMinute = currentMinute;
    struct tm localTime;
    if (localtime_r(&now, &localTime) != nullptr && localTime.tm_sec < 5 &&
        alarmMatches(localTime)) {
      const int64_t localAlarmKey =
          (static_cast<int64_t>(localTime.tm_year + 1900) * 366 +
           localTime.tm_yday) *
              1440 +
          localTime.tm_hour * 60 + localTime.tm_min;
      if (localAlarmKey != lastFiredAlarmKey) {
        lastFiredAlarmKey = localAlarmKey;
        startAlarm();
      }
    }
  }

  if (!alarmRinging) {
    return;
  }

  const uint32_t elapsed = millis() - alarmStartedAt;
  if (elapsed >= config.alarmDurationSeconds * 1000UL) {
    stopAlarm();
    return;
  }

  const bool shouldBeep = (elapsed % kAlarmBeepPeriodMs) < kAlarmBeepOnMs;
  if (shouldBeep != buzzerToneOn) {
    buzzerToneOn = shouldBeep;
    if (buzzerToneOn) {
      tone(kBuzzerPin, kAlarmToneHz);
    } else {
      noTone(kBuzzerPin);
      digitalWrite(kBuzzerPin, LOW);
    }
  }
}

void updateDisplay() {
  const time_t now = time(nullptr);
  struct tm localTime;
  if (localtime_r(&now, &localTime) == nullptr) {
    return;
  }

  const bool dotsOn = (millis() / 500U) % 2U == 0;
  display.showTime(localTime.tm_hour, localTime.tm_min, localTime.tm_sec,
                   dotsOn);
}

void handleWifiState() {
  wifiManager.process();
  const bool connected = WiFi.status() == WL_CONNECTED;
  const uint32_t now = millis();

  if (connected) {
    if (!wasWifiConnected) {
      wasWifiConnected = true;
      disconnectedAt = 0;
      Serial.printf("Wi-Fi connected: %s (%s)\n", WiFi.SSID().c_str(),
                    WiFi.localIP().toString().c_str());
      beginWebServer();
      startOta();
      startNtpSync();
    }
    if (ntpRequested && !ntpReady && ntpSyncReported &&
        clockIsValid(time(nullptr))) {
      ntpReady = true;
      writeRtcFromSystemClock();
    } else if (ntpReady &&
               static_cast<uint32_t>(now - lastRtcWriteAt) >=
                   kRtcWriteIntervalMs) {
      writeRtcFromSystemClock();
    }
  } else {
    if (wasWifiConnected) {
      wasWifiConnected = false;
      disconnectedAt = now;
      ntpReady = false;
      stopOta();
      stopWebServer();
      Serial.println("Wi-Fi disconnected; clock continues from RTC/system time.");
    }

    if (!wifiManager.getConfigPortalActive() &&
        static_cast<uint32_t>(now - lastWifiRetryAt) >= kWifiRetryIntervalMs) {
      lastWifiRetryAt = now;
      WiFi.reconnect();
    }

    if (!wifiManager.getConfigPortalActive() && disconnectedAt != 0 &&
        static_cast<uint32_t>(now - disconnectedAt) >=
            kPortalFallbackDelayMs) {
      Serial.println("Starting Wi-Fi setup portal after reconnect timeout.");
      wifiManager.startConfigPortal(portalSsid.c_str());
      disconnectedAt = now;
    }
  }
}

void initializeWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  wifiManager.setConfigPortalBlocking(false);
  wifiManager.setConfigPortalTimeout(0);
  wifiManager.setConnectTimeout(10);
  wifiManager.setCleanConnect(true);

  if (!wifiManager.autoConnect(portalSsid.c_str())) {
    Serial.println("Wi-Fi setup portal started (open, no password).");
  }
}

void printStartupStatus() {
  Serial.println();
  Serial.println("========================================");
  Serial.println(" ApolloUhr - ApolloClock");
  Serial.println("========================================");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WLAN: verbunden");
    Serial.printf("SSID: %s\n", WiFi.SSID().c_str());
    Serial.printf("IP:   %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("WLAN: nicht verbunden");
    Serial.printf("Setup-Access-Point: %s (offen)\n", portalSsid.c_str());
    Serial.println("Portal-IP: 192.168.4.1");
  }

  const time_t now = time(nullptr);
  if (clockIsValid(now)) {
    struct tm localTime;
    char timeText[24];
    if (localtime_r(&now, &localTime) != nullptr &&
        strftime(timeText, sizeof(timeText), "%d.%m.%Y %H:%M:%S",
                 &localTime) > 0) {
      Serial.printf("Uhrzeit: %s (%s)\n", timeText, config.timezone.c_str());
    } else {
      Serial.println("Uhrzeit: konnte nicht formatiert werden");
    }
  } else {
    Serial.println("Uhrzeit: nicht gestellt (RTC-Zeit ungueltig)");
  }
  Serial.printf("DS3231: %s\n", rtcAvailable ? "bereit" : "nicht gefunden");
  Serial.println("========================================");
}

void loadSettings() {
  String error;
  const bool fileExisted = LittleFS.exists("/config.json");
  if (!loadConfig(config, error)) {
    Serial.printf("Configuration load failed: %s\n", error.c_str());
    config = defaultConfig();
    return;
  }
  if (!fileExisted) {
    String saveError;
    if (!saveConfig(config, saveError)) {
      Serial.printf("Could not create default configuration: %s\n",
                    saveError.c_str());
    }
  }
}

}  // namespace

void setup() {
  digitalWrite(kBuzzerPin, LOW);
  pinMode(kBuzzerPin, OUTPUT);

  config = defaultConfig();
  Serial.begin(115200);
  Serial.println();
  Serial.println("ApolloClock starting.");
  ArduinoOTA.setHostname("apolloclock");
  ArduinoOTA.onStart([]() {
    Serial.println("OTA-Update gestartet.");
  });
  ArduinoOTA.onEnd([]() {
    Serial.println("\nOTA-Update abgeschlossen; Neustart folgt.");
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    static unsigned int lastReportedPercent = 0;
    const unsigned int percent = (progress * 100U) / total;
    if (percent >= lastReportedPercent + 10U || percent == 100U) {
      Serial.printf("OTA-Fortschritt: %u%%\n", percent);
      lastReportedPercent = percent;
    }
  });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("OTA-Fehler [%u]: ", error);
    if (error == OTA_AUTH_ERROR) {
      Serial.println("Authentifizierung fehlgeschlagen.");
    } else if (error == OTA_BEGIN_ERROR) {
      Serial.println("Update konnte nicht gestartet werden.");
    } else if (error == OTA_CONNECT_ERROR) {
      Serial.println("Verbindung fehlgeschlagen.");
    } else if (error == OTA_RECEIVE_ERROR) {
      Serial.println("Empfang fehlgeschlagen.");
    } else if (error == OTA_END_ERROR) {
      Serial.println("Update konnte nicht abgeschlossen werden.");
    } else {
      Serial.println("Unbekannter Fehler.");
    }
  });

  display.begin();
  Wire.begin(kSdaPin, kSclPin);
  settimeofday_cb(onSystemTimeChanged);
  if (rtc.begin()) {
    rtcAvailable = true;
  } else {
    Serial.println("DS3231 not found; RTC time unavailable.");
  }

  if (!LittleFS.begin()) {
    Serial.println("LittleFS mount failed.");
  } else {
    loadSettings();
  }
  display.setBrightness(config.brightnessPercent);
  display.setFadeDuration(config.fadeDurationMs);
  applyTimeZone();

  if (rtcAvailable) {
    const DateTime rtcTime = rtc.now();
    struct timeval systemTime;
    systemTime.tv_sec = static_cast<time_t>(rtcTime.unixtime());
    systemTime.tv_usec = 0;
    settimeofday(&systemTime, nullptr);
    Serial.printf("System clock initialized from DS3231: %04u-%02u-%02u %02u:%02u:%02u\n",
                  rtcTime.year(), rtcTime.month(), rtcTime.day(),
                  rtcTime.hour(), rtcTime.minute(), rtcTime.second());
    if (rtc.lostPower()) {
      Serial.println("DS3231 reports lost power; NTP will correct it when available.");
    }
  }

  portalSsid = "ApolloClock-" + String(ESP.getChipId(), HEX);
  initializeWifi();
  Serial.println("Setup complete.");
  printStartupStatus();
  tone(kBuzzerPin, kBootToneHz, kBootToneDurationMs);
}

void loop() {
  handleWifiState();
  if (webServerStarted) {
    server.handleClient();
  }
  if (mdnsStarted) {
    MDNS.update();
  }
  if (otaStarted) {
    ArduinoOTA.handle();
  }
  updateDisplay();
  updateAlarm();
  delay(1);
}
