// Cubitch - desk cube: weather station + flip-to-start Pomodoro timer.
// Board: Kvadrat 2.0 (ESP32-S3-WROOM-1-N8R8). Architecture: ../../ARCHITECTURE.md
//
// Build:  arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB,PSRAM=opi,FlashMode=qio firmware/cubitch
// Serial: native USB, 115200, newline-terminated commands, "help" lists them.

#include <Arduino.h>
#include <Wire.h>
#include <StreamString.h>
#include "Config.h"
#include "Settings.h"
#include "Imu.h"
#include "Pomodoro.h"
#include "Sound.h"
#include "Weather.h"
#include "Ui.h"
#include "Memes.h"
#include "Web.h"

Settings settings;
static Imu imu;
static Orientation orient;
static Pomodoro pomo;
static Sound sound;
static Weather weather;
static Ui ui;
static Memes memes;
static Web web(memes);

static uint32_t lastAlarm = 0, nextPeek = 0, holdUntil = 0;

// ---------- memes ----------
// Events (folder names under /emmc/memes): boot, wake, timer_start, break_start, timer_peek, timer_pause,
// timer_done, weather_clear, weather_cloudy, weather_fog, weather_rain, weather_snow, weather_storm.
static bool meme(const char *event, bool popup = false) {
  if (orient.face() == FACE_DOWN) return false;
  if (!memes.trigger(event, popup)) return false;
  ui.wake();
  Serial.printf("meme: %s\r\n", event);
  return true;
}
static void schedulePeek(bool first) {
  uint32_t lo = first ? Cfg::PEEK_FIRST_MIN_S : Cfg::PEEK_MIN_S, hi = first ? Cfg::PEEK_FIRST_MAX_S : Cfg::PEEK_MAX_S;
  nextPeek = millis() + (lo + esp_random() % (hi - lo + 1)) * 1000UL;
}
static const char *weatherEvent(int code) {
  if (code == 0) return "weather_clear";
  if (code <= 3) return "weather_cloudy";
  if (code == 45 || code == 48) return "weather_fog";
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "weather_snow";
  if (code >= 95) return "weather_storm";
  return "weather_rain";
}
static void pollWeatherMeme() {
  static const char *last = nullptr;
  static uint32_t seen = 0;
  WeatherData w = weather.get();
  if (!w.valid || w.updatedMs == seen) return;
  seen = w.updatedMs;
  const char *ev = weatherEvent(w.code);
  if (ev != last && pomo.state() == Pomodoro::IDLE && meme(ev)) last = ev;  // only when the kind of weather changes
}

// ---------- face handling ----------
static void onFace(uint8_t f) {
  if (f >= FACE_COUNT) return;
  Serial.printf("face -> %s (%u min)\r\n", faceName(f), settings.faceMinutes[f]);
  static uint8_t prev = FACE_UNKNOWN;
  bool woke = prev == FACE_DOWN;
  prev = f;
  ui.setRotation(settings.faceRotation[f]);
  sound.stop();
  memes.stop();
  ui.invalidate();
  if (f == FACE_DOWN) { pomo.stop(); return; }
  if (settings.faceMinutes[f]) {
    pomo.start(settings.faceMinutes[f], millis());
    sound.timerStart();
    meme(settings.faceMinutes[f] <= 10 ? "break_start" : "timer_start");
    schedulePeek(true);
  } else {
    pomo.stop();
    sound.faceChanged();
    if (woke) meme("wake");
  }
}

// ---------- accelerometer ----------
static float gSmooth[3] = {0, 0, 0};  // low-passed acceleration, chip axes
static uint8_t calStep = 0;           // 0 = off, 1 = waiting for "screen up", 2 = waiting for "arrow up"
static int8_t calZ = 0, calLast = 0;
static uint32_t calSince = 0, calStarted = 0;

static void calibrateStart() {
  calStep = 1;
  calLast = 0;
  calStarted = millis();
  pomo.stop();
  memes.stop();
  sound.stop();
  ui.setRotation(0);
  ui.showMessage("SCREEN UP", "lay me flat, hold still", Ui::YELLOW);
}
static void calibrateEnd(const char *l1, const char *l2, uint16_t color) {
  calStep = 0;
  ui.showMessage(l1, l2, color);
  holdUntil = millis() + 2500;
  orient.force(FACE_UNKNOWN);  // the next stable reading reports the face again
}
// Two poses give the whole mounting: which chip axis is the display normal, and which one is "up" at rotation 0.
static void calibratePoll() {
  if (millis() - calStarted > 90000) { calibrateEnd("TIMEOUT", "calibration cancelled", Ui::RED); return; }
  int dom = 0;
  for (int i = 1; i < 3; i++) if (fabsf(gSmooth[i]) > fabsf(gSmooth[dom])) dom = i;
  bool clean = fabsf(gSmooth[dom]) > 0.8f;
  for (int i = 0; i < 3; i++) if (i != dom && fabsf(gSmooth[i]) > 0.45f) clean = false;
  int8_t a = clean ? (gSmooth[dom] > 0 ? dom + 1 : -(dom + 1)) : 0;
  if (a != calLast) { calLast = a; calSince = millis(); return; }
  if (!a || millis() - calSince < 1500) return;
  if (calStep == 1) {
    calZ = a;
    calStep = 2;
    calLast = 0;
    sound.click();
    ui.showArrow();
    return;
  }
  if (abs(a) == abs(calZ)) return;  // still lying flat
  int zi = abs(calZ) - 1, ui_ = abs(a) - 1, vi = 3 - zi - ui_;
  int sign = ((ui_ - zi + 3) % 3 == 1 ? 1 : -1) * (calZ > 0 ? 1 : -1) * (a > 0 ? 1 : -1);  // V = Z x U
  settings.axisMap[0] = a;                      // cube X = "up" at rotation 0
  settings.axisMap[1] = sign * (vi + 1);        // cube Y = Z x X
  settings.axisMap[2] = calZ;                   // cube Z = out of the display
  const uint8_t rot[FACE_COUNT] = {0, 0, 0, 2, 3, 1};  // checked on the panel: +Y up needs 270, -Y up needs 90
  memcpy(settings.faceRotation, rot, sizeof rot);
  settings.save();
  Serial.printf("calibrated: axis map %d %d %d\r\n", settings.axisMap[0], settings.axisMap[1], settings.axisMap[2]);
  sound.timerStart();
  calibrateEnd("CALIBRATED", "now flip me around", Ui::GREEN);
}

static void pollImu() {
  static uint32_t last = 0;
  if (!imu.present() || millis() - last < 50) return;
  last = millis();
  float g[3];
  if (!imu.read(g)) return;
  for (int i = 0; i < 3; i++) gSmooth[i] += 0.35f * (g[i] - gSmooth[i]);
  if (calStep) { calibratePoll(); return; }
  if (orient.update(gSmooth, settings.axisMap, millis())) onFace(orient.face());
}

static void pollButton() {
  static bool was = false;
  static uint32_t since = 0;
  bool down = digitalRead(Pin::BUTTON) == LOW;
  if (down != was && millis() - since > 40) {
    was = down;
    since = millis();
    if (!down) return;
    if (pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED) {
      pomo.togglePause(millis());
      if (pomo.state() == Pomodoro::PAUSED) { sound.timerPause(); meme("timer_pause", true); }
      else { sound.click(); memes.stop(); ui.invalidate(); schedulePeek(false); }
    } else if (pomo.state() == Pomodoro::DONE) {
      pomo.stop();
      sound.stop();
    } else {
      weather.refreshNow();
      sound.click();
    }
  }
}

static void render() {
  static uint32_t last = 0;
  if (millis() - last < 100) return;
  last = millis();
  if (calStep) return;  // the calibration wizard owns the screen
  if (orient.face() == FACE_DOWN) { ui.showSleep(); return; }
  if (memes.playing()) return;  // the meme player owns the screen (see loop)
  if (holdUntil) {                // test pattern stays up
    if ((int32_t)(millis() - holdUntil) < 0) return;
    holdUntil = 0;
    ui.invalidate();
  }
  switch (pomo.state()) {
    case Pomodoro::RUNNING:
    case Pomodoro::PAUSED: ui.showTimer(pomo); break;
    case Pomodoro::DONE: ui.showDone(settings.pomodoros); break;
    default: ui.showWeather(weather.get(), weather.timeValid(), weather.state()); break;
  }
}

// ---------- console ----------
static void printStatus(Print &out) {
  WeatherData w = weather.get();
  out.printf("Cubitch %s | heap %u (internal %u) | PSRAM %u of %u free | uptime %lu s\r\n", CUBITCH_VERSION, ESP.getFreeHeap(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), ESP.getFreePsram(), ESP.getPsramSize(), millis() / 1000);
  out.printf("IMU: %s", imu.name());
  if (imu.present()) out.printf(" @0x%02X", imu.address());
  out.printf(" | face %s | axis map %d %d %d\r\n", faceName(orient.face()), settings.axisMap[0], settings.axisMap[1], settings.axisMap[2]);
  out.printf("Timer: %s, %lu / %lu s | finished total %lu\r\n", pomo.stateName(), (unsigned long)pomo.leftSeconds(),
                (unsigned long)pomo.totalSeconds(), (unsigned long)settings.pomodoros);
  out.printf("Wi-Fi: '%s' %s", settings.ssid.c_str(), weather.online() ? "connected " : "offline ");
  if (weather.online()) out.printf("%s RSSI %d", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  out.printf(" | weather task: %s\r\n", weather.state());
  if (w.valid)
    out.printf("Weather (%.2f, %.2f): %s, %.1f C (feels %.1f), hum %d%%, wind %.0f km/h, %.0f..%.0f, rain %d%%, %lu s ago\r\n",
                  settings.lat, settings.lon, weatherText(w.code), w.temp, w.feels, w.humidity, w.wind, w.tMin, w.tMax, w.precipProb,
                  (unsigned long)((millis() - w.updatedMs) / 1000));
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  if (weather.timeValid()) out.printf("Time: %04d-%02d-%02d %02d:%02d:%02d\r\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
  out.printf("Sound: %s, volume %u%% | brightness %u%%\r\n", sound.ready() ? "I2S ok" : "I2S FAILED", settings.volume, settings.brightness);
  memes.info(out);
  out.print("Faces:");
  for (int f = 0; f < FACE_COUNT; f++) out.printf("  %d %s=%umin/rot%u", f, faceName(f), settings.faceMinutes[f], settings.faceRotation[f]);
  out.print("\r\n");
}

static void help(Print &out) {
  out.print(
    "Commands:\r\n"
    "  status                      everything at a glance\r\n"
    "  wifi <ssid> <password>      store Wi-Fi and connect\r\n"
    "  loc <lat> <lon>             weather location (decimal degrees)\r\n"
    "  weather                     fetch the weather now\r\n"
    "  face <0..5>                 simulate a flip (0 UP, 1 DOWN, 2..5 sides)\r\n"
    "  min <face> <minutes>        timer length for a face (0 = none)\r\n"
    "  rot <face> <0..3>           screen rotation for a face\r\n"
    "  axis <a> <b> <c>            accelerometer mounting, e.g. 'axis 1 2 3' or 'axis -2 1 3'\r\n"
    "  imu                         I2C scan + raw acceleration\r\n"
    "  calibrate [cancel]          on-screen wizard: screen up, then arrow up; sets axis and rot\r\n"
    "  rotswap                     swap the rotation of the two sides that show upside down\r\n"
    "  start <minutes>             start a timer without flipping\r\n"
    "  pause | stop                timer control (the button pauses too)\r\n"
    "  vol <0..100>  bl <0..100>   volume / backlight\r\n"
    "  blpol 0|1                   backlight polarity: 0 HIGH = on (transistor), 1 LOW = on\r\n"
    "  test                        display test pattern for 15 s\r\n"
    "  beep | alarm | mic          sound tests\r\n"
    "  memes                       eMMC info and the meme files\r\n"
    "  memes on|off                enable / disable meme playback\r\n"
    "  play <event> [pop]          play an event's meme now, e.g. 'play timer_peek pop'\r\n");
}

static void handleLine(String line, Print &out) {
  line.trim();
  if (line.isEmpty()) return;
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? "" : line.substring(sp + 1);
  arg.trim();
  int a = 0, b = 0, c = 0;
  float x = 0, y = 0;
  if (cmd == "help" || cmd == "?") help(out);
  else if (cmd == "status") printStatus(out);
  else if (cmd == "wifi") {
    int s2 = arg.indexOf(' ');
    settings.ssid = s2 < 0 ? arg : arg.substring(0, s2);
    settings.pass = s2 < 0 ? "" : arg.substring(s2 + 1);
    settings.save();
    weather.reconnect();
    out.printf("Wi-Fi set to '%s', connecting\r\n", settings.ssid.c_str());
  } else if (cmd == "loc" && sscanf(arg.c_str(), "%f %f", &x, &y) == 2) {
    settings.lat = x; settings.lon = y; settings.save(); weather.refreshNow();
    out.printf("location %.4f %.4f\r\n", x, y);
  } else if (cmd == "weather") { weather.refreshNow(); out.print("refreshing\r\n"); }
  else if (cmd == "face" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 0 && a < FACE_COUNT) {
    if (orient.force(a)) onFace(a); else out.print("already on that face\r\n");
  } else if (cmd == "min" && sscanf(arg.c_str(), "%d %d", &a, &b) == 2 && a >= 0 && a < FACE_COUNT && b >= 0 && b <= 600) {
    settings.faceMinutes[a] = b; settings.save(); out.printf("%s = %d min\r\n", faceName(a), b);
  } else if (cmd == "rot" && sscanf(arg.c_str(), "%d %d", &a, &b) == 2 && a >= 0 && a < FACE_COUNT && b >= 0 && b <= 3) {
    settings.faceRotation[a] = b; settings.save();
    if (orient.face() == a) ui.setRotation(b);
    out.printf("%s rotation %d\r\n", faceName(a), b);
  } else if (cmd == "axis" && sscanf(arg.c_str(), "%d %d %d", &a, &b, &c) == 3 && abs(a) >= 1 && abs(a) <= 3 && abs(b) >= 1 && abs(b) <= 3 && abs(c) >= 1 && abs(c) <= 3) {
    settings.axisMap[0] = a; settings.axisMap[1] = b; settings.axisMap[2] = c; settings.save();
    out.printf("axis map %d %d %d\r\n", a, b, c);
  } else if (cmd == "calibrate") {
    if (arg == "cancel") { if (calStep) calibrateEnd("CANCELLED", "", Ui::RED); out.print("calibration cancelled\r\n"); }
    else if (!imu.present()) out.print("no accelerometer found\r\n");
    else { calibrateStart(); out.print("calibration: 1) lay the cube flat, screen up; 2) when the arrow appears, stand the cube so the arrow points up\r\n"); }
  } else if (cmd == "rotswap") {
    uint8_t t = settings.faceRotation[FACE_SIDE_C];
    settings.faceRotation[FACE_SIDE_C] = settings.faceRotation[FACE_SIDE_D];
    settings.faceRotation[FACE_SIDE_D] = t;
    settings.save();
    if (orient.face() < FACE_COUNT) ui.setRotation(settings.faceRotation[orient.face()]);
    out.print("rotation of SIDE_C and SIDE_D swapped\r\n");
  } else if (cmd == "imu") {
    imu.scan(out);
    if (!imu.present() && imu.begin(Wire)) out.printf("found %s\r\n", imu.name());
    float g[3];
    if (imu.read(g)) out.printf("%s: x %+.2f  y %+.2f  z %+.2f g (smoothed %+.2f %+.2f %+.2f) -> face %s\r\n", imu.name(), g[0], g[1], g[2],
                                gSmooth[0], gSmooth[1], gSmooth[2], faceName(orient.face()));
    else out.print("no accelerometer driver active: use 'face N' to simulate\r\n");
  } else if (cmd == "pause") { pomo.togglePause(millis()); out.printf("timer %s\r\n", pomo.stateName()); }
  else if (cmd == "start" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 1 && a <= 600) {
    memes.stop();
    ui.invalidate();
    pomo.start(a, millis());
    sound.timerStart();
    meme(a <= 10 ? "break_start" : "timer_start");
    schedulePeek(true);
    out.printf("timer started: %d min\r\n", a);
  } else if (cmd == "stop") { pomo.stop(); sound.stop(); out.print("timer stopped\r\n"); }
  else if (cmd == "vol" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 0 && a <= 100) {
    settings.volume = a; settings.save(); sound.setVolume(a); sound.click();
  } else if (cmd == "bl" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 0 && a <= 100) {
    settings.brightness = a; settings.save(); ui.setBrightness(a);
  } else if (cmd == "beep") sound.timerStart();
  else if (cmd == "alarm") sound.timerDone();
  else if (cmd == "mic") {
    float pk, rms;
    if (sound.micLevel(pk, rms)) out.printf("mic: peak %.1f dBFS, rms %.1f dBFS%s\r\n", pk, rms, pk < -110 ? "  (no signal: check SD / VDD / L-R)" : "");
    else out.print("mic: I2S not running\r\n");
  } else if (cmd == "blpol" && (arg == "0" || arg == "1")) {
    settings.blActiveLow = arg == "1";
    settings.save();
    ui.setBacklightPolarity(settings.blActiveLow);
    out.print(settings.blActiveLow ? "backlight: LOW = on\r\n" : "backlight: HIGH = on\r\n");
  } else if (cmd == "test") {
    memes.stop();
    ui.showTest();
    holdUntil = millis() + 15000;
    out.print("test pattern for 15 s: colour bars on top, grey ramp below, white arrow at the top\r\n");
  } else if (cmd == "memes") {
    if (arg == "on" || arg == "off") { memes.enabled = arg == "on"; out.printf("memes %s\r\n", arg.c_str()); }
    else {
      memes.info(out);
      memes.list(out);
      if (weather.online()) out.printf("web interface: http://%s/ or http://cubitch.local/\r\n", WiFi.localIP().toString().c_str());
    }
  } else if (cmd == "play" && arg.length()) {
    int s2 = arg.indexOf(' ');
    String ev = s2 < 0 ? arg : arg.substring(0, s2);
    if (!meme(ev.c_str(), s2 > 0)) out.printf("nothing to play in %s/%s\r\n", MEME_ROOT, ev.c_str());
  } else out.print("unknown command or bad arguments, try help\r\n");
}

// ---------- web hooks ----------
static String webStatus() {
  WeatherData w = weather.get();
  double total = 0, free = 0;
  bool emmc = memes.space(total, free);
  char clock[8] = "";
  if (weather.timeValid()) {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    snprintf(clock, sizeof clock, "%02d:%02d", t.tm_hour, t.tm_min);
  }
  String ssid = settings.ssid;
  ssid.replace("\\", "");
  ssid.replace("\"", "");
  char b[1100];
  int n = snprintf(b, sizeof b,
    "{\"ver\":\"%s\",\"heap\":%u,\"uptime\":%lu,\"face\":%u,\"faceName\":\"%s\",\"imu\":\"%s\","
    "\"timer\":{\"state\":\"%s\",\"left\":%lu,\"total\":%lu},\"pomodoros\":%lu,\"time\":\"%s\","
    "\"wifi\":{\"ssid\":\"%s\",\"online\":%s,\"ip\":\"%s\",\"rssi\":%d,\"ap\":%s,\"state\":\"%s\"},"
    "\"weather\":{\"valid\":%s,\"text\":\"%s\",\"temp\":%.1f,\"feels\":%.1f,\"hum\":%d,\"wind\":%.1f,\"tmin\":%.1f,\"tmax\":%.1f,\"rain\":%d,\"age\":%lu},"
    "\"vol\":%u,\"bl\":%u,\"lat\":%.4f,\"lon\":%.4f,\"memes\":%s,\"emmc\":{\"ok\":%s,\"total\":%.2f,\"free\":%.2f},\"faces\":[",
    CUBITCH_VERSION, ESP.getFreeHeap(), millis() / 1000, orient.face(), faceName(orient.face()), imu.name(),
    pomo.stateName(), (unsigned long)pomo.leftSeconds(), (unsigned long)pomo.totalSeconds(), (unsigned long)settings.pomodoros, clock,
    ssid.c_str(), weather.online() ? "true" : "false", weather.online() ? WiFi.localIP().toString().c_str() : "", weather.online() ? WiFi.RSSI() : 0,
    (WiFi.getMode() & WIFI_AP) ? "true" : "false", weather.state(),
    w.valid ? "true" : "false", weatherText(w.code), w.temp, w.feels, w.humidity, w.wind, w.tMin, w.tMax, w.precipProb,
    (unsigned long)((millis() - w.updatedMs) / 1000),
    settings.volume, settings.brightness, settings.lat, settings.lon, memes.enabled ? "true" : "false", emmc ? "true" : "false", total, free);
  String out(b, n < (int)sizeof b ? n : (int)sizeof b - 1);
  for (int f = 0; f < FACE_COUNT; f++) {
    snprintf(b, sizeof b, "%s{\"name\":\"%s\",\"min\":%u,\"rot\":%u}", f ? "," : "", faceName(f), settings.faceMinutes[f], settings.faceRotation[f]);
    out += b;
  }
  return out + "]}";
}
static String webCommand(const String &line) {
  StreamString out;
  handleLine(line, out);
  return out;
}
static void webWifi(const String &ssid, const String &pass) {
  settings.ssid = ssid;
  settings.pass = pass;
  settings.save();
  weather.reconnect();
}

static void pollConsole() {
  static String line;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { handleLine(line, Serial); line = ""; }
    else if (line.length() < 120) line += ch;
  }
}

// ---------- Arduino ----------
void setup() {
  Serial.begin(115200);
  pinMode(Pin::BUTTON, INPUT_PULLUP);
  pinMode(Pin::LED_B, OUTPUT);
  digitalWrite(Pin::LED_B, LOW);
  settings.load();

  ui.begin(settings.brightness, settings.blActiveLow);
  ui.showMessage("CUBITCH", "v" CUBITCH_VERSION, Ui::CYAN);

  bool haveEmmc = memes.begin();  // formats a blank eMMC on the first boot (takes a while)
  web.status = webStatus;
  web.command = webCommand;
  web.wifi = webWifi;
  web.frame = [] { return ui.frame(); };

  Wire.begin(Pin::I2C_SDA, Pin::I2C_SCL, 400000);
  bool haveImu = imu.begin(Wire);
  bool haveSound = sound.begin(settings.volume);
  weather.begin();

  uint32_t t = millis();
  while (!Serial && millis() - t < 1500) delay(10);
  Serial.printf("\r\n=== Cubitch %s ===\r\n", CUBITCH_VERSION);
  Serial.printf("IMU: %s%s\r\n", imu.name(), haveImu ? "" : " - flips are simulated with 'face N'");
  Serial.printf("Sound: %s\r\n", haveSound ? "I2S ok" : "I2S init FAILED");
  if (haveEmmc) memes.info(Serial);
  else Serial.printf("eMMC: mount FAILED (%s) - memes are off\r\n", memes.error());
  if (settings.ssid.isEmpty()) Serial.print("Wi-Fi not configured: join the access point Cubitch-Setup and open http://192.168.4.1/ (or: wifi <ssid> <password>)\r\n");
  if (!haveImu) orient.force(FACE_UP);
  sound.faceChanged();
  if (!meme("boot")) delay(800);
}

void loop() {
  pollConsole();
  pollImu();
  pollButton();
  if (pomo.update(millis())) {
    settings.pomodoros++;
    settings.save();
    lastAlarm = millis();
    sound.timerDone();
    meme("timer_done");
    Serial.printf("timer done, total %lu\r\n", (unsigned long)settings.pomodoros);
  }
  if (pomo.state() == Pomodoro::DONE && pomo.doneSince(millis()) < Cfg::DONE_ALARM_TOTAL_MS &&
      millis() - lastAlarm > Cfg::DONE_ALARM_PERIOD_MS) {
    lastAlarm = millis();
    sound.timerDone();
  }
  if (pomo.state() == Pomodoro::RUNNING && !memes.playing() && (int32_t)(millis() - nextPeek) >= 0) {
    meme("timer_peek", true);  // the watcher pops up from the bottom edge
    schedulePeek(false);
  }
  if (memes.playing() && !memes.update(ui.display())) ui.invalidate();
  pollWeatherMeme();
  web.loop();
  render();
  delay(5);
}
