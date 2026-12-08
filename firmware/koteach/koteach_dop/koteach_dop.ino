// Koteach DOP (U6): draws the Claude Code status on the round display.
//
// Everything it shows comes from MAIN over the UART link (KoteachLink.h): MAIN holds the sessions and sends a
// snapshot whenever something changes and every 2 s; DOP rebuilds the same ClaudeLink table (Claude.h, shared with
// Cubitch) and draws it with the cube's screen code. DOP itself has no Wi-Fi antenna (its LNA_IN is not connected).
//
// Debug output on UART0 (header X11, 115200).
#include <Claude.h>
#include <KoteachLink.h>
#include "Screen.h"

namespace Pin {
constexpr int LINK_RX = 11;  // <- MAIN GPIO11
constexpr int LINK_TX = 10;  // -> MAIN GPIO12
}  // namespace Pin

static Screen screen;
static HardwareSerial &main_ = Serial1;
static KLink::LineReader in;
static ClaudeLink table;      // a copy of MAIN's table, filled from the snapshots
static ClaudeLink::Session incoming[ClaudeLink::MAX];
static int nIncoming = 0;
static uint32_t lastSnapshot = 0, lastHash = 0;
static String msgTitle, msgLine, info = "starting...";

static uint32_t fnv(const String &s, uint32_t h) {
  for (size_t i = 0; i < s.length(); i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
  return h;
}

static void onLine(const String &line) {
  static uint32_t hash = 2166136261u;
  String f[12];
  int n = KLink::split(line, f, 12);
  if (!n || f[0].length() != 1) return;
  uint32_t now = millis();
  switch (f[0][0]) {
    case 'C':
      nIncoming = 0;
      hash = 2166136261u;
      break;
    case 'S': {
      if (n < 6 || nIncoming >= ClaudeLink::MAX) break;
      ClaudeLink::Session &s = incoming[nIncoming++];
      memset(&s, 0, sizeof s);
      s.used = true;
      s.state = (ClaudeLink::State)constrain(f[1].toInt(), 0, 4);
      uint32_t age = f[2].toInt() * 1000UL;
      s.since = s.updated = s.reminded = now - age;
      strlcpy(s.project, f[3].c_str(), sizeof s.project);
      strlcpy(s.tool, f[4].c_str(), sizeof s.tool);
      strlcpy(s.note, f[5].c_str(), sizeof s.note);
      snprintf(s.id, sizeof s.id, "%d", nIncoming);
      hash = fnv(f[1] + f[3] + f[4] + f[5], hash);  // the age is left out: a new snapshot with the same content is no change
      break;
    }
    case 'E': {
      // Keep the slots in place when nothing but the times changed, so the screen does not repaint every 2 s.
      bool changed = hash != lastHash;
      // A session that has just become DONE gets a celebration (not the ones already done when DOP starts).
      if (changed && lastSnapshot)
        for (int i = 0; i < nIncoming; i++) {
          if (incoming[i].state != ClaudeLink::DONE) continue;
          bool was = false;
          for (const ClaudeLink::Session &o : table.sessions)
            if (o.used && o.state == ClaudeLink::DONE && !strcmp(o.project, incoming[i].project)) was = true;
          if (!was) screen.celebrate(incoming[i].project);
        }
      for (int i = 0; i < ClaudeLink::MAX; i++) {
        if (i < nIncoming) {
          if (changed) table.sessions[i] = incoming[i];
          else { table.sessions[i].since = incoming[i].since; table.sessions[i].updated = incoming[i].updated; }
        } else table.sessions[i].used = false;
      }
      if (changed) table.version++;
      lastHash = hash;
      lastSnapshot = now;
      break;
    }
    case 'M':
      msgTitle = n > 1 ? f[1] : "";
      msgLine = n > 2 ? f[2] : "";
      break;
    case 'I':
      info = n > 1 ? f[1] : "";
      break;
    case 'B':
      screen.setBrightness(f[1].toInt());
      break;
    case 'V':
      screen.showVolume(f[1].toInt());
      break;
    case 'D':
      if (n < 12) screen.closeDevice();
      else {
        Screen::DeviceInfo di;
        strlcpy(di.title, f[1].c_str(), sizeof di.title);
        strlcpy(di.ip, f[2].c_str(), sizeof di.ip);
        di.wifiPct = f[3].toInt(); di.ramPct = f[4].toInt(); di.batPct = f[5].toInt();
        for (int i = 0; i < 6; i++) strlcpy(di.lines[i], f[6 + i].c_str(), sizeof di.lines[i]);
        screen.openDevice(di);
      }
      break;
    case 'P':
      if (n >= 4) screen.setBattery(f[1].toInt(), f[2].toInt(), f[3].toInt() != 0);
      break;
  }
}

void setup() {
  Serial.begin(115200);
  main_.begin(KLink::BAUD, SERIAL_8N1, Pin::LINK_RX, Pin::LINK_TX);
  screen.begin();
  Serial.printf("Koteach DOP, PSRAM %s\r\n", psramFound() ? "ok" : "MISSING (the screen will flicker)");
  main_.print("R\n");  // MAIN sends everything again
}

void loop() {
  while (main_.available())
    if (in.feed(main_.read())) onLine(in.line);
  uint32_t now = millis();  // after the lines: their times must not lie in the future of "now"
  // MAIN silent for long (not started yet, restarted, link broken): ask again now and then
  static uint32_t lastAsk = 0;
  if (now - lastSnapshot > 5000 && now - lastAsk > 3000) {
    lastAsk = now;
    main_.print("R\n");
    if (now > 8000) info = "no link to MAIN";
  }
  screen.tick(now);
  if (screen.celebrating(now)) screen.drawCelebration(now);
  else if (screen.noticeShown(now)) screen.drawNotice();
  else if (screen.deviceShown(now)) screen.drawDevice(now);
  else if (const ClaudeLink::Session *top = table.top(now)) screen.showClaude(table, *top, now);
  else if (msgTitle.length()) screen.showMessage(msgTitle, msgLine, info);
  else screen.showIdle(table, info, now);
  delay(10);
}
