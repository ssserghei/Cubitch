// Koteach MAIN (U5): the Claude Code companion.
//
// Takes Claude Code hook events over Wi-Fi exactly like the Cubitch cube does (POST /api/claude, token in
// X-Cubitch-Token, project in ?project= or X-Cubitch-Project), keeps the sessions (Claude.h, shared with Cubitch),
// plays a melody for "needs you", "done", "error" and reminders, and sends what to show to DOP (U6), which drives
// the round display, together with the battery state (BQ28Z610 gauge, BQ24296M charger).
// Buttons: VOL+ / VOL- change the volume, any button stops the reminders of a waiting session,
// holding ON for 2 s switches the cat off (charger ship mode; a press on ON switches it on again).
//
// Serial console on UART0 (header X7, 115200): type "help".
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <Update.h>
#include <Wire.h>
#include <Claude.h>
#include <KoteachLink.h>
#include "Config.h"
#include "Sound.h"
#include "Power.h"
#include "Page.h"
#if __has_include("Secrets.h")
#include "Secrets.h"  // optional: #define WIFI_SSID "..." / #define WIFI_PASSWORD "..."
#endif

static Preferences prefs;
static ClaudeLink claude;
static Sound sound;
static Power power;
static WebServer web(80);
static HardwareSerial &dop = Serial1;
static KLink::LineReader dopIn;

static String wifiSsid, wifiPass, token;
static uint8_t volume = 60, brightness = 80;
// Battery saver (on by default, web page): charging stops at SAVER_HIGH % and starts again at SAVER_RESUME %;
// on battery the cat switches itself off at SAVER_LOW %.
static bool saver = true, chargeHeld = false;
static constexpr int SAVER_HIGH = 80, SAVER_RESUME = 75, SAVER_LOW = 10;
static bool webStarted = false;
static bool otaAllowed = false;

static void changeVolume(int delta);
static void setBrightness(int pct);
static bool runTest(const String &what);
static void switchOff();

// ---------- settings ----------
static String unbracket(String v) {
  v.trim();
  if (v.length() >= 2 && v[0] == '<' && v[v.length() - 1] == '>') v = v.substring(1, v.length() - 1);
  return v;
}
static void loadSettings() {
  prefs.begin("koteach", false);
  wifiSsid = unbracket(prefs.getString("ssid", ""));
  wifiPass = unbracket(prefs.getString("pass", ""));
#ifdef WIFI_SSID
  if (wifiSsid.isEmpty()) { wifiSsid = WIFI_SSID; wifiPass = WIFI_PASSWORD; }
#endif
  token = prefs.getString("token", "");
  if (token.isEmpty()) {  // first start: a random token, shown on the console and on the display
    char t[13];
    snprintf(t, sizeof t, "%06lx%06lx", (unsigned long)(esp_random() & 0xFFFFFF), (unsigned long)(esp_random() & 0xFFFFFF));
    token = t;
    prefs.putString("token", token);
  }
  volume = prefs.getUChar("vol", 60);
  brightness = prefs.getUChar("bright", 80);
  saver = prefs.getBool("saver", true);
  claude.ignore = prefs.getString("ignore", "");
  claude.alias = prefs.getString("alias", "");
}

// ---------- link to DOP ----------
static uint32_t lastSnapshot = 0, sentVersion = UINT32_MAX;
static String infoLine, msgTitle, msgLine;

static void sendSnapshot() {
  uint32_t now = millis();
  dop.printf("C\t%lu\n", (unsigned long)claude.version);
  for (const ClaudeLink::Session &s : claude.sessions) {
    if (!s.used) continue;
    dop.printf("S\t%d\t%lu\t%s\t%s\t%s\n", (int)s.state, (unsigned long)((now - s.since) / 1000), KLink::clean(s.project).c_str(),
               KLink::clean(s.tool).c_str(), KLink::clean(s.note).c_str());
  }
  dop.print("E\n");
  lastSnapshot = now;
  sentVersion = claude.version;
}
static void sendInfo(const String &line) {
  infoLine = line;
  dop.printf("I\t%s\n", KLink::clean(line.c_str()).c_str());
}
static void sendMessage(const String &title, const String &line) {
  msgTitle = title;
  msgLine = line;
  dop.printf("M\t%s\t%s\n", KLink::clean(title.c_str()).c_str(), KLink::clean(line.c_str()).c_str());
}
static void sendBattery() {
  const Power::State &b = power.state();
  dop.printf("P\t%d\t%d\t%d\t%d\n", b.gauge ? b.soc : -1, (int)b.charge, b.input ? 1 : 0, b.mv);
}
static void sendAll() {
  dop.printf("B\t%u\n", brightness);
  sendBattery();
  sendMessage(msgTitle, msgLine);
  sendInfo(infoLine);
  sendSnapshot();
}
static void pollDop() {
  while (dop.available()) {
    if (dopIn.feed(dop.read()) && dopIn.line == "R") {
      Serial.println("DOP (re)started");
      sendAll();
    }
  }
  if (claude.version != sentVersion || millis() - lastSnapshot > 2000) sendSnapshot();
}
// Holds DOP in reset for a moment (the flash mux follows EN: while DOP is in reset MAIN owns its flash).
static void resetDop(bool bootloader) {
  pinMode(Pin::DOP_BOOT, OUTPUT);
  digitalWrite(Pin::DOP_BOOT, bootloader ? LOW : HIGH);
  pinMode(Pin::DOP_EN, OUTPUT);
  digitalWrite(Pin::DOP_EN, LOW);
  delay(50);
  pinMode(Pin::DOP_EN, INPUT);  // the pull-up releases it
  delay(100);
  if (!bootloader) pinMode(Pin::DOP_BOOT, INPUT);
}

// ---------- Claude Code ----------
static void claudeSignal(ClaudeLink::Signal sig) {
  // The same melodies as the cube, so the two are told apart by sound the same way: needs you = doorbell and a
  // rising "?", reminder = a soft double knock, done = a bright "ta-da", error = a falling "wah-wah".
  static const Sound::Note needYou[] = {{1568, 220}, {1245, 320}, {0, 140}, {1397, 110}, {1865, 260}};
  static const Sound::Note nudge[] = {{1245, 70}, {0, 80}, {1245, 70}};
  static const Sound::Note finished[] = {{784, 80}, {1047, 80}, {1319, 80}, {1568, 90}, {0, 50}, {2093, 380}};
  static const Sound::Note failed[] = {{494, 220}, {466, 220}, {440, 220}, {415, 520}};
  switch (sig) {
    case ClaudeLink::SIG_WAITING: sound.play(needYou, sizeof needYou / sizeof needYou[0]); break;
    case ClaudeLink::SIG_REMIND: sound.play(nudge, sizeof nudge / sizeof nudge[0]); break;
    case ClaudeLink::SIG_DONE: sound.play(finished, sizeof finished / sizeof finished[0]); break;
    case ClaudeLink::SIG_ERROR: sound.play(failed, sizeof failed / sizeof failed[0]); break;
    default: break;
  }
}

static void handleClaude() {
  if (web.header("X-Cubitch-Token") != token) { web.send(401, "application/json", "{\"error\":\"wrong token\"}"); return; }
  String body = web.arg("plain");
  String project = web.hasArg("project") ? web.arg("project") : web.header("X-Cubitch-Project");
  char event[28] = "";
  ClaudeLink::jsonStr(body, "hook_event_name", event, sizeof event);
  // The cube's voice bridge talks only to the cube; its own events are accepted and ignored here.
  if (!strcmp(event, "CubitchHello") || !strcmp(event, "CubitchSay")) { web.send(200, "application/json", "{\"ok\":true}"); return; }
  claudeSignal(claude.handle(body, millis(), project));
  web.send(200, "application/json", "{\"ok\":true}");
}

static String esc(const char *s) {
  String o;
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') o += '\\';
    if ((uint8_t)*s >= 0x20) o += *s;
  }
  return o;
}
static String statusJson() {
  uint32_t now = millis();
  String o = "{\"device\":\"koteach\",\"ip\":\"" + WiFi.localIP().toString() + "\",\"ssid\":\"" + esc(wifiSsid.c_str()) + "\",\"rssi\":" +
             WiFi.RSSI() + ",\"token\":\"" + token + "\",\"brightness\":" + brightness + ",\"volume\":" + volume + ",\"sound\":" +
             (sound.codecFound() ? "true" : "false") + ",\"battery\":{\"saver\":" + (saver ? "true" : "false") + ",\"held\":" + (chargeHeld ? "true" : "false") + ",\"soc\":" + power.state().soc + ",\"mv\":" + power.state().mv +
             ",\"ma\":" + power.state().ma + ",\"charge\":" + (int)power.state().charge + ",\"usb\":" + (power.state().input ? "true" : "false") +
             "},\"claude\":{\"events\":" + claude.events + ",\"sessions\":[";
  bool first = true;
  for (const ClaudeLink::Session &s : claude.sessions) {
    if (!s.used) continue;
    o += String(first ? "" : ",") + "{\"project\":\"" + esc(s.project) + "\",\"state\":\"" + ClaudeLink::stateName(s.state) +
         "\",\"tool\":\"" + esc(s.tool) + "\",\"note\":\"" + esc(s.note) + "\",\"secs\":" + (now - s.since) / 1000 + "}";
    first = false;
  }
  return o + "]}}";
}

static void startWeb() {
  static const char *headers[] = {"X-Cubitch-Token", "X-Cubitch-Project"};
  web.collectHeaders(headers, 2);
  web.on("/api/claude", HTTP_POST, handleClaude);
  web.on("/api/status", HTTP_GET, [] { web.send(200, "application/json", statusJson()); });
  web.on("/", HTTP_GET, [] { web.send_P(200, "text/html; charset=utf-8", PAGE_HTML); });
  web.on("/api/set", [] {  // ?bright=0..100 &vol=0..100
    if (web.hasArg("bright")) setBrightness(web.arg("bright").toInt());
    if (web.hasArg("saver")) setSaver(web.arg("saver").toInt() != 0);
    if (web.hasArg("vol")) changeVolume(constrain(web.arg("vol").toInt(), 0, 100) - volume);
    web.send(200, "application/json", "{\"ok\":true}");
  });
  web.on("/api/test", HTTP_POST, [] {  // ?event=waiting|done|error|remind|clear
    bool ok = runTest(web.arg("event"));
    web.send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"error\":\"event?\"}");
  });
  web.on("/api/i2c", HTTP_GET, [] {  // which addresses answer: 18 ES8311 and 40..43 ES7210 (head), 55 gauge, 6B charger
    String o = "{\"found\":[";
    for (uint8_t a = 8; a < 0x78; a++) {
      Wire.beginTransmission(a);
      if (Wire.endTransmission() == 0) o += String(o.endsWith("[") ? "" : ",") + "\"0x" + String(a, HEX) + "\"";
    }
    web.send(200, "application/json", o + "],\"codec\":" + (sound.reinit() ? "true" : "false") + "}");
  });
  web.on("/api/clear", HTTP_POST, [] {  // forget all sessions (one stuck on NEEDS YOU); live ones come back with their next event
    claude.clear();
    claudeSignal(ClaudeLink::SIG_CHANGED);
    web.send(200, "application/json", "{\"ok\":true}");
  });
  web.on("/api/off", HTTP_POST, [] {
    web.send(200, "application/json", "{\"ok\":true}");
    delay(100);
    switchOff();
  });
  // Firmware over Wi-Fi: POST /update?token=... with the .bin as multipart "firmware" (the page, or flash.ps1 main <ip>).
  web.on(
      "/update", HTTP_POST,
      [] {
        bool ok = otaAllowed && !Update.hasError();
        web.send(ok ? 200 : 500, "text/plain", ok ? "OK, restarting\n" : otaAllowed ? "update failed\n" : "wrong token\n");
        if (ok) { delay(300); ESP.restart(); }
      },
      [] {
        HTTPUpload &u = web.upload();
        if (u.status == UPLOAD_FILE_START) {
          otaAllowed = web.arg("token") == token;
          if (!otaAllowed) return;
          Serial.printf("OTA: %s\r\n", u.filename.c_str());
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
        } else if (u.status == UPLOAD_FILE_WRITE && otaAllowed) {
          if (Update.write(u.buf, u.currentSize) != u.currentSize) Update.printError(Serial);
        } else if (u.status == UPLOAD_FILE_END && otaAllowed) {
          if (Update.end(true)) Serial.printf("OTA: %u bytes, restarting\r\n", u.totalSize);
          else Update.printError(Serial);
        } else if (u.status == UPLOAD_FILE_ABORTED && otaAllowed) {
          Update.abort();
        }
      });
  web.begin();
  MDNS.begin("koteach");
  MDNS.addService("http", "tcp", 80);
  webStarted = true;
}

// ---------- Wi-Fi ----------
static wl_status_t lastWifi = WL_IDLE_STATUS;
static void wifiBegin() {
  if (wifiSsid.isEmpty()) {
    sendMessage("Wi-Fi", "console: wifi <ssid> <password>");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("koteach");
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
  sendInfo("Wi-Fi " + wifiSsid + "...");
}
static void pollWifi() {
  wl_status_t st = WiFi.status();
  if (st == lastWifi) return;
  lastWifi = st;
  if (st == WL_CONNECTED) {
    Serial.printf("Wi-Fi: %s, http://%s/  token %s\r\n", wifiSsid.c_str(), WiFi.localIP().toString().c_str(), token.c_str());
    if (!webStarted) startWeb();
    sendMessage("", "");
    sendInfo(WiFi.localIP().toString());
  } else if (!wifiSsid.isEmpty()) {
    sendInfo("Wi-Fi " + wifiSsid + "...");
  }
}

// ---------- buttons and LED ----------
struct Button {
  int pin;
  bool down = false;
  uint32_t changed = 0;
  // true once per press, after 30 ms of steady LOW
  bool pressed(uint32_t now) {
    bool d = digitalRead(pin) == LOW;
    if (d != down && now - changed > 30) {
      down = d;
      changed = now;
      return d;
    }
    return false;
  }
};
static Button btnUp{Pin::BTN_VOL_UP}, btnDn{Pin::BTN_VOL_DN};

static void changeVolume(int delta) {
  int v = constrain((int)volume + delta, 0, 100);
  volume = v;
  sound.setVolume(volume);
  prefs.putUChar("vol", volume);
  dop.printf("V\t%u\n", volume);
  sound.click();
}

// Switching off: the charger's ship mode cuts the battery; the ON button switches it back on.
static void switchOff() {
  static const Sound::Note bye[] = {{1568, 90}, {1319, 90}, {1047, 90}, {784, 220}};
  Serial.println("switching off (ship mode)");
  sendMessage("Bye", "");
  sound.play(bye, 4);
  delay(700);
  bool usb = power.state().input;
  power.shipMode([] { digitalWrite(Pin::LED, LOW); Serial.flush(); });
  // Still here: USB keeps the board powered, or the charger did not answer.
  Serial.println(usb ? "still powered from USB: unplug it, then hold ON again" : "ship mode failed (charger not answering?)");
  sendMessage(usb ? "Unplug USB" : "Can't switch off", usb ? "then hold ON for 2 s again" : "charger not answering");
  delay(3000);
  sendMessage("", "");
}

// ---------- device status screen (as on the cube) ----------
static const char *resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "WATCHDOG";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_USB: return "USB";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    default: return "other";
  }
}
static uint32_t statsShown = 0;  // millis() when the status screen was opened, 0 = closed
static void toggleDeviceStatus() {
  uint32_t now = millis();
  if (statsShown && now - statsShown < 15000) { statsShown = 0; dop.print("D\n"); sound.click(); return; }
  bool online = WiFi.isConnected();
  int rssi = online ? WiFi.RSSI() : -100;
  uint32_t ram = heap_caps_get_free_size(MALLOC_CAP_INTERNAL), ramTotal = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
  const Power::State &p = power.state();
  uint32_t up = now / 1000;
  char l[6][40];
  if (online) snprintf(l[0], 40, "%.17s %d dBm", wifiSsid.c_str(), rssi);
  else snprintf(l[0], 40, "Wi-Fi: not connected");
  if (up < 3600) snprintf(l[1], 40, "up %lum %02lus, %s", (unsigned long)(up / 60), (unsigned long)(up % 60), resetReasonText());
  else if (up < 86400) snprintf(l[1], 40, "up %luh %02lum, %s", (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60), resetReasonText());
  else snprintf(l[1], 40, "up %lud %luh, %s", (unsigned long)(up / 86400), (unsigned long)(up / 3600 % 24), resetReasonText());
  snprintf(l[2], 40, "RAM %luK  PSRAM %.1fM free", (unsigned long)(ram / 1024), ESP.getFreePsram() / 1048576.0);
  static const char *chg[] = {"", ", pre-charge", ", charging", ", full"};
  if (p.soc >= 0) snprintf(l[3], 40, "bat %d%% %.2fV %+dmA%s", p.soc, p.mv / 1000.0, p.ma, chg[(int)p.charge & 3]);
  else snprintf(l[3], 40, "battery: no gauge%s", p.input ? ", USB" : "");
  snprintf(l[4], 40, "chip %.0f C, sound %s", temperatureRead(), sound.codecFound() ? "ok" : "no codec");
  snprintf(l[5], 40, "vol %u%% light %u%% ev %lu", (unsigned)volume, (unsigned)brightness, (unsigned long)claude.events);
  String o = "D\tKOTEACH " __DATE__ "\t" + String(online ? WiFi.localIP().toString() : "no network") + "\t" +
             constrain((rssi + 90) * 2, 0, 100) + "\t" + (ramTotal ? ram * 100 / ramTotal : 0) + "\t" + (p.soc < 0 ? 0 : p.soc);
  for (auto &s : l) o += "\t" + KLink::clean(s);
  dop.print(o + "\n");
  statsShown = now | 1;
  sound.click();
}

// ON: released at boot first (the press that switched the cat on must not switch it off), then a short press
// acknowledges a waiting session or opens / closes the status screen, a 2 s hold switches off.
static bool onArmed = false, onDown = false;
static uint32_t onSince = 0;
static bool pollOnButton(uint32_t now) {  // true on a short press
  bool d = digitalRead(Pin::BTN_ON) == LOW;
  if (!onArmed) {
    if (d) onSince = now;
    else if (now - onSince > 250) onArmed = true;
    return false;
  }
  if (d && !onDown) { onDown = true; onSince = now; }
  if (d && onDown && now - onSince >= 2000) { onDown = false; onArmed = false; onSince = now; switchOff(); return false; }
  if (!d && onDown) { onDown = false; return now - onSince > 30; }
  return false;
}
static void pollButtons() {
  uint32_t now = millis();
  bool waiting = claude.count(ClaudeLink::WAITING) > 0;
  bool up = btnUp.pressed(now), dn = btnDn.pressed(now), on = pollOnButton(now);
  if ((up || dn || on) && waiting) {  // "I saw it": stop the reminders, the state stays
    claude.acknowledge(now);
    sound.click();
    return;
  }
  if (up) changeVolume(+10);
  if (dn) changeVolume(-10);
  if (on) toggleDeviceStatus();
}
static void pollBattery() {
  static uint32_t last = 0;
  if (millis() - last < 5000) return;
  last = millis();
  if (power.poll()) sendBattery();
  const Power::State &p = power.state();
  if (!p.charger) return;
  bool hold = chargeHeld;
  if (!saver || p.soc < 0) hold = false;  // no gauge: no saver, charge as usual
  else if (p.soc >= SAVER_HIGH) hold = true;
  else if (p.soc <= SAVER_RESUME) hold = false;
  if (hold != chargeHeld) Serial.printf("battery saver: charging %s at %d%%\r\n", hold ? "paused" : "on", p.soc);
  chargeHeld = hold;
  power.setCharging(!hold);  // every 5 s, so a charger that reset itself is put right again
  static uint32_t lastLow = 0;
  if (saver && p.soc >= 0 && p.soc <= SAVER_LOW && !p.input && (!lastLow || millis() - lastLow > 60000)) {
    lastLow = millis() | 1;
    Serial.printf("battery saver: %d%%, switching off\r\n", p.soc);
    switchOff();
  }
}
static void setSaver(bool on) {
  saver = on;
  prefs.putBool("saver", on);
  Serial.printf("battery saver %s\r\n", on ? "on (charge to 80 %, off at 10 %)" : "off");
}
static void pollLed() {
  uint32_t now = millis();
  const ClaudeLink::Session *t = claude.top(now);
  bool lit = t && (t->state == ClaudeLink::WAITING ? (now / 300) % 2 : t->state == ClaudeLink::ERROR);
  digitalWrite(Pin::LED, lit ? HIGH : LOW);
}

static void setBrightness(int pct) {
  brightness = constrain(pct, 0, 100);
  prefs.putUChar("bright", brightness);
  dop.printf("B\t%u\n", brightness);
}
// Plays an event as if Claude Code sent it (session "koteach-test"); "clear" removes that session again.
static bool runTest(const String &what) {
  if (what == "remind") { claudeSignal(ClaudeLink::SIG_REMIND); return true; }
  String ev = what == "waiting" ? "PermissionRequest\",\"tool_name\":\"Bash" : what == "done" ? "Stop\",\"last_assistant_message\":\"All done." :
              what == "error" ? "StopFailure" : what == "clear" ? "SessionEnd" : "";
  if (!ev.length()) return false;
  claudeSignal(claude.handle("{\"hook_event_name\":\"" + ev + "\",\"session_id\":\"test\",\"cwd\":\"/koteach-test\"}", millis()));
  return true;
}

// ---------- console ----------
static void printStatus() {
  Serial.printf("Koteach MAIN  Wi-Fi %s (%s)  http://%s/  token %s\r\n", wifiSsid.c_str(), WiFi.isConnected() ? "connected" : "not connected",
                WiFi.localIP().toString().c_str(), token.c_str());
  Serial.printf("sound %s (codec %s after %u tries), volume %u%%, backlight %u%%\r\n", sound.ready() ? "ok" : "OFF", sound.codecFound() ? "set up" : "NOT answering", sound.tries(),
                volume, brightness);
  const Power::State &b = power.state();
  static const char *const chargeName[] = {"not charging", "pre-charge", "charging", "full"};
  Serial.printf("battery: %s %d%%, %d mV, %d mA, %.1f C; charger %s: %s%s, fault 0x%02X\r\n", b.gauge ? "gauge ok," : "NO GAUGE,", b.soc, b.mv,
                b.ma, b.tempC, b.charger ? "ok" : "NOT FOUND", chargeName[b.charge], b.input ? ", USB in" : "", b.fault);
  Serial.printf("Claude: %lu events; hidden: %s; renamed: %s\r\n", (unsigned long)claude.events, claude.ignore.c_str(), claude.alias.c_str());
  for (const ClaudeLink::Session &s : claude.sessions)
    if (s.used)
      Serial.printf("  %-10s %-24s %-8s %-14s %lus  %s\r\n", s.id, s.project, ClaudeLink::stateName(s.state), s.tool,
                    (unsigned long)((millis() - s.since) / 1000), s.note);
}
static void command(String line) {
  line.trim();
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp), arg = sp < 0 ? "" : line.substring(sp + 1);
  arg.trim();
  if (cmd == "help" || cmd == "?") {
    Serial.print(
        "  status                      Wi-Fi, address, token, sessions\r\n"
        "  wifi <ssid> <password>      join a network (the ssid must not contain spaces)\r\n"
        "  claude clear                forget the sessions\r\n"
        "  claude token <t>            set the token (the cube's token works: one token= line for both)\r\n"
        "  claude ignore a,b           projects that are never shown\r\n"
        "  claude alias a=Name,b=Other show a project under another name\r\n"
        "  vol <0..100>                volume\r\n"
        "  bright <0..100>             display backlight\r\n"
        "  test waiting|done|error|remind   play an event as if Claude Code sent it\r\n"
        "  sound                       set the codec up again\r\n"
        "  off                         switch off (ship mode; press ON to switch on again)\r\n"
        "  dop reset | dop boot        restart DOP (the display MCU) / restart it into its ROM bootloader\r\n"
        "  reboot\r\n");
  } else if (cmd == "status") {
    printStatus();
  } else if (cmd == "wifi") {
    int s2 = arg.indexOf(' ');
    wifiSsid = unbracket(s2 < 0 ? arg : arg.substring(0, s2));
    wifiPass = unbracket(s2 < 0 ? "" : arg.substring(s2 + 1));
    prefs.putString("ssid", wifiSsid);
    prefs.putString("pass", wifiPass);
    WiFi.disconnect();
    lastWifi = WL_IDLE_STATUS;
    wifiBegin();
  } else if (cmd == "claude") {
    if (arg == "clear") claude.clear();
    else if (arg.startsWith("token ")) { token = arg.substring(6); token.trim(); prefs.putString("token", token); }
    else if (arg.startsWith("ignore")) { claude.ignore = arg.substring(6); claude.ignore.trim(); prefs.putString("ignore", claude.ignore); claude.clear(); }
    else if (arg.startsWith("alias")) { claude.alias = arg.substring(5); claude.alias.trim(); prefs.putString("alias", claude.alias); claude.clear(); }
    printStatus();
  } else if (cmd == "vol") {
    changeVolume(arg.toInt() - volume);
  } else if (cmd == "bright") {
    setBrightness(arg.toInt());
  } else if (cmd == "test") {
    if (!runTest(arg)) Serial.println("test waiting|done|error|remind|clear");
  } else if (cmd == "dop") {
    resetDop(arg == "boot");
    Serial.println(arg == "boot" ? "DOP is in its bootloader: flash it through X11, then 'dop reset'" : "DOP restarted");
  } else if (cmd == "sound") {
    Serial.println(sound.reinit() ? "codec set up" : "codec does not answer");
    sound.click();
  } else if (cmd == "off") {
    switchOff();
  } else if (cmd == "reboot") {
    ESP.restart();
  } else if (cmd.length()) {
    Serial.println("unknown command, try help");
  }
}
static void pollConsole() {
  static String buf;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (buf.length()) { Serial.print("\r\n"); command(buf); }
      buf = "";
    } else if ((c == 8 || c == 127) && buf.length()) {
      buf.remove(buf.length() - 1);
      Serial.print("\b \b");
    } else if (c >= 32 && buf.length() < 200) {
      buf += c;
      Serial.print(c);  // echo: serial monitors do not show what is typed
    }
  }
}

// ---------- main ----------
void setup() {
  Serial.begin(115200);
  pinMode(Pin::LED, OUTPUT);
  pinMode(Pin::BTN_VOL_UP, INPUT_PULLUP);
  pinMode(Pin::BTN_VOL_DN, INPUT_PULLUP);
  pinMode(Pin::BTN_ON, INPUT_PULLUP);
  pinMode(Pin::DOP_EN, INPUT);    // leave DOP running (pull-up R40)
  pinMode(Pin::DOP_BOOT, INPUT);  // normal boot (pull-up R41)
  dop.begin(KLink::BAUD, SERIAL_8N1, Pin::LINK_RX, Pin::LINK_TX);
  loadSettings();
  Wire.begin(Pin::I2C_SDA, Pin::I2C_SCL, 100000);
  power.begin(Wire);
  if (!sound.begin(volume)) Serial.println("sound: ES8311 does not answer yet, retrying every 5 s");
  Serial.printf("\r\nKoteach MAIN, token %s. Type help.\r\n", token.c_str());
  sendAll();
  wifiBegin();
  static const Sound::Note hello[] = {{1047, 70}, {1319, 70}, {1568, 110}};
  sound.play(hello, 3);
}

void loop() {
  uint32_t now = millis();
  pollConsole();
  pollWifi();
  if (webStarted) web.handleClient();
  claudeSignal(claude.tick(millis()));  // fresh: an event handled just above is newer than "now"
  pollButtons();
  pollBattery();
  sound.poll();
  pollLed();
  pollDop();
  delay(2);
}
