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
  String claudeIgnore, claudeAlias;  // hidden projects "a,b" and renamed ones "a=Label,b=Other"
  String claudeToken;        // shared secret for POST /api/claude (made up on the first boot)
  bool russian = true;       // language of the Magic 8 Ball answers
  bool voice = true;         // offline voice commands (needs PSRAM, the model partition and the microphone)
  bool phrases = true;       // recorded phrases from /emmc/sounds instead of melodies, where an event has them
  // New Year intro (Festive.h): plays on this many more power-ons, then counts down to 0. "xmas left 3" re-arms it.
  uint8_t xmasLeft = 3;
  String xmasLine1, xmasLine2;  // greeting under the tree; empty = "С Новым годом!" / "2027" (English: Happy New Year!)
  // Demo mode: an attract loop through the features. Starts after the intro, and after demoIdleMin minutes of
  // nobody touching the cube (0 = never by itself).
  bool demoAfterIntro = true;
  uint16_t demoIdleMin = 0;
  // Timer length per face in minutes; 0 = no timer on that face.
  uint16_t faceMinutes[FACE_COUNT] = {0, 0, 25, 5, 15, 45};
  // Screen rotation (0..3) that makes the text upright on each face.
  uint8_t faceRotation[FACE_COUNT] = {0, 0, 0, 2, 3, 1};
  // Accelerometer mounting: board axis for cube X/Y/Z, 1..3 = +x +y +z, negative = inverted.
  int8_t axisMap[3] = {1, 2, 3};
  uint32_t pomodoros = 0;  // finished timers, lifetime
  // Gestures ("tune" on the console). Shake = shakeHits jolts of shakeG (g off rest) within 1.2 s -> Magic 8 Ball.
  // Roll = rollFaces face changes within rollWindowMs, then rest -> dice. Toss = free fall of tossMs -> dice.
  float shakeG = 0.7f;
  uint8_t shakeHits = 4;
  uint8_t rollFaces = 3;
  uint16_t rollWindowMs = 2500;
  uint16_t tossMs = 80;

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
    voice = p.getBool("voice", voice);
    phrases = p.getBool("phr", phrases);
    xmasLeft = p.getUChar("xmasN", xmasLeft);
    xmasLine1 = p.getString("xmas1", xmasLine1);
    xmasLine2 = p.getString("xmas2", xmasLine2);
    demoAfterIntro = p.getBool("demoX", demoAfterIntro);
    demoIdleMin = p.getUShort("demoIdle", demoIdleMin);
    russian = p.getBool("ru", russian);
    claudeToken = p.getString("ctoken", claudeToken);
    claudeIgnore = p.getString("cignore", claudeIgnore);
    claudeAlias = p.getString("calias", claudeAlias);
    p.getBytes("fmin", faceMinutes, sizeof faceMinutes);
    p.getBytes("frot", faceRotation, sizeof faceRotation);
    p.getBytes("axis", axisMap, sizeof axisMap);
    pomodoros = p.getULong("pomo", 0);
    shakeG = p.getFloat("shakeG", shakeG);
    shakeHits = p.getUChar("shakeN", shakeHits);
    rollFaces = p.getUChar("rollN", rollFaces);
    rollWindowMs = p.getUShort("rollMs", rollWindowMs);
    tossMs = p.getUShort("tossMs", tossMs);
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
    p.putBool("voice", voice);
    p.putBool("phr", phrases);
    p.putUChar("xmasN", xmasLeft);
    p.putString("xmas1", xmasLine1);
    p.putString("xmas2", xmasLine2);
    p.putBool("demoX", demoAfterIntro);
    p.putUShort("demoIdle", demoIdleMin);
    p.putBool("ru", russian);
    p.putString("ctoken", claudeToken);
    p.putString("cignore", claudeIgnore);
    p.putString("calias", claudeAlias);
    p.putBytes("fmin", faceMinutes, sizeof faceMinutes);
    p.putBytes("frot", faceRotation, sizeof faceRotation);
    p.putBytes("axis", axisMap, sizeof axisMap);
    p.putULong("pomo", pomodoros);
    p.putFloat("shakeG", shakeG);
    p.putUChar("shakeN", shakeHits);
    p.putUChar("rollN", rollFaces);
    p.putUShort("rollMs", rollWindowMs);
    p.putUShort("tossMs", tossMs);
    p.end();
  }
};

extern Settings settings;
