// Wi-Fi + weather (Open-Meteo, no API key) + NTP time. Runs in its own task; the UI reads a snapshot.
#pragma once
#include <WiFi.h>
#include <HTTPClient.h>
#include <time.h>
#include "Config.h"
#include "Settings.h"

struct WeatherData {
  bool valid = false;
  float temp = 0, feels = 0, wind = 0, tMin = 0, tMax = 0;
  int humidity = 0, code = -1, precipProb = 0;
  long utcOffset = 0;
  uint32_t updatedMs = 0;
};

// WMO weather code -> short text.
static inline const char *weatherText(int code) {
  if (code == 0) return "Clear";
  if (code <= 2) return "Partly cloudy";
  if (code == 3) return "Overcast";
  if (code == 45 || code == 48) return "Fog";
  if (code >= 51 && code <= 57) return "Drizzle";
  if (code >= 61 && code <= 67) return "Rain";
  if (code >= 71 && code <= 77) return "Snow";
  if (code >= 80 && code <= 82) return "Showers";
  if (code == 85 || code == 86) return "Snow showers";
  if (code >= 95) return "Thunderstorm";
  return "--";
}

class Weather {
 public:
  void begin() {
    lock = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(taskEntry, "weather", 8192, this, 1, nullptr, 0);
  }
  WeatherData get() {
    WeatherData d;
    xSemaphoreTake(lock, portMAX_DELAY);
    d = data;
    xSemaphoreGive(lock);
    return d;
  }
  void refreshNow() { force = true; }
  void reconnect() { rejoin = true; force = true; }
  bool online() const { return WiFi.status() == WL_CONNECTED; }
  const char *state() const { return stateText; }
  bool timeValid() const { return time(nullptr) > 1700000000; }

 private:
  SemaphoreHandle_t lock = nullptr;
  WeatherData data;
  volatile bool force = true, rejoin = true;
  const char *stateText = "starting";

  static void taskEntry(void *arg) { static_cast<Weather *>(arg)->loop(); }

  // Setup access point "Cubitch-Setup" (open, 192.168.4.1): on while there is no working Wi-Fi.
  bool ap = false;
  void setAp(bool on) {
    if (on == ap) return;
    ap = on;
    if (on) { WiFi.mode(WIFI_AP_STA); WiFi.softAP("Cubitch-Setup"); }
    else { WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); }
  }

  // Number after "key": inside json starting at 'from'. Skips an opening '[' (daily arrays).
  static bool num(const String &json, int from, const char *key, float &out) {
    String k = String("\"") + key + "\":";
    int i = json.indexOf(k, from);
    if (i < 0) return false;
    i += k.length();
    if (json[i] == '[') i++;
    out = json.substring(i, i + 16).toFloat();
    return true;
  }

  bool fetch() {
    HTTPClient http;
    char url[320];
    snprintf(url, sizeof url,
             "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m"
             "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max"
             "&timezone=auto&forecast_days=1",
             settings.lat, settings.lon);
    http.setTimeout(8000);
    if (!http.begin(url)) return false;
    int rc = http.GET();
    if (rc != 200) { http.end(); stateText = "HTTP error"; return false; }
    String body = http.getString();
    http.end();
    // "current_units" comes first and has the same keys, so anchor on the objects themselves.
    int cur = body.indexOf("\"current\":{"), day = body.indexOf("\"daily\":{");
    if (cur < 0 || day < 0) { stateText = "bad reply"; return false; }
    WeatherData d;
    float v;
    bool ok = num(body, cur, "temperature_2m", d.temp);
    ok &= num(body, cur, "apparent_temperature", d.feels);
    ok &= num(body, cur, "wind_speed_10m", d.wind);
    if (num(body, cur, "relative_humidity_2m", v)) d.humidity = (int)v;
    if (num(body, cur, "weather_code", v)) d.code = (int)v;
    num(body, day, "temperature_2m_max", d.tMax);
    num(body, day, "temperature_2m_min", d.tMin);
    if (num(body, day, "precipitation_probability_max", v)) d.precipProb = (int)v;
    if (num(body, 0, "utc_offset_seconds", v)) d.utcOffset = (long)v;
    if (!ok) { stateText = "bad reply"; return false; }
    d.valid = true;
    d.updatedMs = millis();
    configTime(d.utcOffset, 0, "pool.ntp.org", "time.google.com");
    xSemaphoreTake(lock, portMAX_DELAY);
    data = d;
    xSemaphoreGive(lock);
    stateText = "ok";
    return true;
  }

  void loop() {
    uint32_t next = 0;
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    uint32_t since = 0;
    for (;;) {
      if (settings.ssid.isEmpty()) { setAp(true); stateText = "setup AP"; vTaskDelay(pdMS_TO_TICKS(500)); rejoin = true; continue; }
      if (rejoin) {
        rejoin = false;
        since = millis();
        stateText = "connecting";
        WiFi.disconnect();
        WiFi.begin(settings.ssid.c_str(), settings.pass.c_str());
      }
      if (WiFi.status() != WL_CONNECTED) {
        // No luck for 20 s: open the setup access point as well and keep trying.
        if (millis() - since > 20000) { since = millis(); setAp(true); stateText = "Wi-Fi failed, setup AP"; WiFi.begin(settings.ssid.c_str(), settings.pass.c_str()); }
        vTaskDelay(pdMS_TO_TICKS(250));
        continue;
      }
      setAp(false);
      if (force || (int32_t)(millis() - next) >= 0) {
        force = false;
        stateText = "fetching";
        next = millis() + (fetch() ? Cfg::WEATHER_PERIOD_MS : Cfg::WEATHER_RETRY_MS);
      }
      vTaskDelay(pdMS_TO_TICKS(250));
    }
  }
};
