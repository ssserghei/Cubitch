// Persistent settings in NVS (Preferences).
#pragma once
#include <Preferences.h>
#include "Config.h"

#if __has_include("Secrets.h")
#include "Secrets.h"  // optional, gitignored: #define WIFI_SSID "..." / #define WIFI_PASSWORD "..."
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

struct Settings {
  String ssid = WIFI_SSID, pass = WIFI_PASSWORD;
  float lat = Cfg::DEFAULT_LAT, lon = Cfg::DEFAULT_LON;
  uint8_t volume = 40;      // 0..100
  uint8_t brightness = 80;  // 0..100
  bool blActiveLow = false;  // backlight pin polarity, see Config.h
  // Timer length per face in minutes; 0 = no timer on that face.
  uint16_t faceMinutes[FACE_COUNT] = {0, 0, 25, 5, 15, 45};
  // Screen rotation (0..3) that makes the text upright on each face.
  uint8_t faceRotation[FACE_COUNT] = {0, 0, 0, 2, 3, 1};
  // Accelerometer mounting: board axis for cube X/Y/Z, 1..3 = +x +y +z, negative = inverted.
  int8_t axisMap[3] = {1, 2, 3};
  uint32_t pomodoros = 0;  // finished timers, lifetime

  void load() {
    Preferences p;
    if (!p.begin("cubitch", true)) return;
    ssid = p.getString("ssid", ssid);
    pass = p.getString("pass", pass);
    lat = p.getFloat("lat", lat);
    lon = p.getFloat("lon", lon);
    volume = p.getUChar("vol", volume);
    brightness = p.getUChar("bl", brightness);
    blActiveLow = p.getBool("blpol", blActiveLow);
    p.getBytes("fmin", faceMinutes, sizeof faceMinutes);
    p.getBytes("frot", faceRotation, sizeof faceRotation);
    p.getBytes("axis", axisMap, sizeof axisMap);
    pomodoros = p.getULong("pomo", 0);
    p.end();
  }
  void save() {
    Preferences p;
    if (!p.begin("cubitch", false)) return;
    p.putString("ssid", ssid);
    p.putString("pass", pass);
    p.putFloat("lat", lat);
    p.putFloat("lon", lon);
    p.putUChar("vol", volume);
    p.putUChar("bl", brightness);
    p.putBool("blpol", blActiveLow);
    p.putBytes("fmin", faceMinutes, sizeof faceMinutes);
    p.putBytes("frot", faceRotation, sizeof faceRotation);
    p.putBytes("axis", axisMap, sizeof axisMap);
    p.putULong("pomo", pomodoros);
    p.end();
  }
};

extern Settings settings;
