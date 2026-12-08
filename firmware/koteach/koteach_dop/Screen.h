// The round 240x240 GC9A01 of Koteach, driven by DOP. Drawing code taken from Cubitch's Ui.h (Claude screen,
// creature, ring, UTF-8 fonts), always into a frame buffer in PSRAM, so nothing flickers.
#pragma once
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include <Claude.h>
#include <FontU.h>

namespace Pin {
// Display through the flex (X14 on the body, J2 on the head, J3 = the panel's solder fingers); 33R in series on the body
constexpr int TFT_RST = 4;    // Display_RES
constexpr int TFT_MOSI = 5;   // Display_SPI2_MOSI
constexpr int TFT_SCLK = 6;   // Display_SPI2_CLK
constexpr int TFT_DC = 8;     // Display_SPI2_DS
constexpr int TFT_CS = 13;    // Display_SPI2_CS
constexpr int TFT_BL = 9;     // Display_BLK_OUT -> Q1 BC817 on the head; HIGH = backlight on (pulled up on the head)
constexpr int TFT_PWR = 20;   // through JP10 to the gate of Q3 AO3401 (pulled down): LOW = display 3.3 V on
}  // namespace Pin

class Screen {
 public:
  static constexpr uint16_t ORANGE = 0xFC60, BLACK = 0x0000, WHITE = 0xFFFF, GREY = 0x8410, DARK = 0x2104, RED = 0xF9C7,
                            GREEN = 0x3666, CYAN = 0x5F3F, YELLOW = 0xFEA0;
  static constexpr uint32_t SPI_HZ = 27000000;  // the panel sits behind a flex and two boards: not pushed to 40 MHz

  void begin() {
    pinMode(Pin::TFT_PWR, OUTPUT);
    digitalWrite(Pin::TFT_PWR, LOW);
    delay(100);
    spi.begin(Pin::TFT_SCLK, -1, Pin::TFT_MOSI, Pin::TFT_CS);
    tft.begin(SPI_HZ);
    tft.invertDisplay(true);  // ER-TFT1.28-3, as on the cube
    tft.setTextWrap(false);
    tft.fillScreen(BLACK);
    canvas = new GFXcanvas16(240, 240);
    if (!canvas->getBuffer()) { delete canvas; canvas = nullptr; }
    if (canvas) canvas->setTextWrap(false);
    ledcAttach(Pin::TFT_BL, 5000, 8);
    setBrightness(80);
  }
  void setBrightness(uint8_t pct) {
    brightness = pct > 100 ? 100 : pct;
    ledcWrite(Pin::TFT_BL, (uint32_t)brightness * 255 / 100);
  }
  void invalidate() { screen = NONE; }
  // Battery at the top edge of every screen. soc -1 = no gauge (nothing drawn).
  // charge: 0 not charging, 1 pre-charge, 2 charging, 3 full. When charging starts or stops a big notice shows it.
  void setBattery(int soc, int charge, bool usb) {
    if (soc == batSoc && charge == batCharge && usb == batUsb) return;
    bool was = charging(), first = batSoc < 0 && !batUsb;
    batSoc = soc; batCharge = charge; batUsb = usb;
    dirty = true;
    if (!first && soc >= 0 && charging() != was) {
      char b[8];
      snprintf(b, sizeof b, "%d%%", soc);
      notice(charging() ? "CHARGING" : batCharge == 3 ? "CHARGED" : batUsb ? "ON USB" : "ON BATTERY", b, charging() ? CYAN : batCharge == 3 ? GREEN : batColor(), soc);
    }
  }
  // While charging the cells fill up again and again; call every loop pass.
  void tick(uint32_t now) {
    int phase = charging() ? (now / 400) % 6 : -1;
    if (phase != batPhase) { batPhase = phase; dirty = true; }
  }

  // Setup message: a title and one line (Wi-Fi not set up, ...).
  void showMessage(const String &title, const String &line, const String &info) {
    if (screen != MESSAGE || title != mTitle || line != mLine || info != mInfo) {
      screen = MESSAGE;
      mTitle = title; mLine = line; mInfo = info;
      g()->fillScreen(BLACK);
      text("KOTEACH", 30, 2, GREY);
      centreU(FONT_BIG, mTitle.c_str(), 80, 200, ORANGE);
      wrapU(FONT_SMALL, mLine.c_str(), 118, 190, WHITE, 3);
      centreU(FONT_SMALL, mInfo.c_str(), 190, 160, GREY);
    }
    flush();
  }

  // No session needs anything: the creature dozes, the address underneath.
  void showIdle(const ClaudeLink &link, const String &info, uint32_t now) {
    int known = 0;
    for (const ClaudeLink::Session &s : link.sessions) known += s.used;
    if (screen != IDLE || info != mInfo || known != iKnown) {
      screen = IDLE;
      mInfo = info;
      iKnown = known;
      cCrit = -1;
      g()->fillScreen(BLACK);
      text("CLAUDE", 40, 2, GREY);
      char b[32];
      snprintf(b, sizeof b, known ? "%d idle" : "no sessions", known);
      centreU(FONT_SMALL, b, 66, 180, GREY);
      centreU(FONT_SMALL, mInfo.c_str(), 160, 170, DARK + 0x4208);
    }
    critter(ClaudeLink::IDLE, now, 100);
    flush();
  }

  // A big notice over whatever is on screen for a moment: volume, charging started / stopped.
  void showVolume(uint8_t pct) {
    char b[8];
    snprintf(b, sizeof b, "%u%%", pct);
    notice("VOLUME", b, CYAN, pct);
  }
  void notice(const char *title, const char *value, uint16_t color, int pct) {
    nTitle = title; nValue = value; nColor = color; nPct = pct;
    nUntil = millis() + 2000;
    invalidate();
  }
  bool noticeShown(uint32_t now) const { return (int32_t)(nUntil - now) > 0; }
  void drawNotice() {
    if (screen != NOTICE) {
      screen = NOTICE;
      g()->fillScreen(BLACK);
      text(nTitle.c_str(), 70, 2, nColor);
      text(nValue.c_str(), 100, 4, WHITE);
      for (int i = 0; i < 60; i++) ringSeg(i, 60, i < nPct * 60 / 100 ? nColor : DARK);
    }
    flush();
  }

  // Claude Code status, as on the cube. Top: one dot per known session, coloured by state. Middle: the session
  // that matters most - project, state, current tool or message, time in that state. Below: up to two more
  // sessions. Bottom: the creature. The ring spins while it works and blinks while it waits.
  // A short celebration when a session finishes (DONE). Every other one is the creature dancing under a disco ring;
  // in between come confetti, fireworks and a drawn check mark.
  // Call celebrate() on the change, then drawCelebration() every loop pass while celebrating() is true.
  static constexpr uint32_t CEL_MS = 3600;
  void celebrate(const char *project) {
    strlcpy(celProject, project, sizeof celProject);
    celKind = celNext++ % 6;
    celStart = millis();
    celUntil = celStart + (celKind % 2 == 0 ? 4800 : CEL_MS);
    for (int i = 0; i < NP; i++) {
      float a = rnd(0, 359) * PI / 180, v = rnd(25, 80) / 10.0f;
      parts[i] = {v * sinf(a), -v * cosf(a) - 3.0f, hue(rnd(0, 359))};
    }
    for (int i = 0; i < 3; i++) { rocketX[i] = rnd(65, 175); rocketY[i] = rnd(65, 115); rocketC[i] = hue(rnd(0, 359)); }
  }
  bool celebrating(uint32_t now) const { return (int32_t)(celUntil - now) > 0; }
  void drawCelebration(uint32_t now) {
    uint32_t t = now - celStart;
    screen = CELEBRATE;
    g()->fillScreen(BLACK);
    if (celKind % 2 == 0) dancer(t);
    else if (celKind == 1) confetti(t);
    else if (celKind == 3) fireworks(t);
    else checkmark(t);
    int len = fitU(FONT_SMALL, celProject, 150);
    drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, celProject, len) / 2, 196, celProject, len, WHITE);
    flush();
  }

  // Device status (short press on ON), taken from the cube's Ui::showDevice: the address, three gauges on the
  // ring (Wi-Fi cyan, RAM green, battery orange) that fill up, and six facts printed one after another.
  struct DeviceInfo {
    char title[24], ip[20], lines[6][40];
    uint8_t wifiPct, ramPct, batPct;  // 0..100
  };
  void openDevice(const DeviceInfo &di) { dev = di; devStart = millis() | 1; invalidate(); }
  void closeDevice() { devStart = 0; invalidate(); }
  bool deviceShown(uint32_t now) {
    if (devStart && now - devStart > 15000) closeDevice();
    return devStart != 0;
  }
  void drawDevice(uint32_t now) {
    const int SEGS = 60;
    uint32_t t = now - devStart;
    if (screen != DEVICE) {
      screen = DEVICE;
      dPos = -1;
      dSegs = -1;
      g()->fillScreen(BLACK);
      for (int i = 0; i < SEGS; i++) ringSeg(i, SEGS, DARK);
      text(dev.title, 24, 1, GREY);
      int len = fitU(FONT_BIG, dev.ip, 190);
      drawU(FONT_BIG, 120 - widthU(FONT_BIG, dev.ip, len) / 2, 40, dev.ip, len, CYAN);
    }
    // gauges: three arcs of 16 segments each, with gaps; they fill up during the first second
    int grow = t / 10;
    if (grow > 100) grow = 100;
    if (grow != dPos) {
      dPos = grow;
      struct { int from; uint8_t pct; uint16_t color; } arcs[3] = {{42, dev.wifiPct, CYAN}, {2, dev.ramPct, GREEN}, {22, dev.batPct, ORANGE}};
      for (auto &a : arcs) {
        int lit = 16 * (a.pct < grow ? a.pct : grow) / 100;
        for (int i = 0; i < 16; i++) ringSeg((a.from + i) % SEGS, SEGS, i < lit ? a.color : rgb(60, 60, 60));
      }
    }
    // facts, one every 140 ms
    int shown = t / 140;
    if (shown > 6) shown = 6;
    if (shown != dSegs) {
      for (int i = dSegs < 0 ? 0 : dSegs; i < shown; i++) {
        const char *s = dev.lines[i];
        g()->fillRect(116, 72 + i * 19 + 4, 8, 10, BLACK);  // the cursor stood here
        int len = fitU(FONT_SMALL, s, i < 4 ? 196 : 160);
        // a line that describes a gauge has the gauge's colour: Wi-Fi cyan, RAM green, battery orange
        uint16_t color = i == 0 ? CYAN : i == 2 ? GREEN : i == 3 ? ORANGE : i % 2 ? GREY : WHITE;
        drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, s, len) / 2, 72 + i * 19, s, len, color);
      }
      dSegs = shown;
    }
    // a blinking cursor while the list is still printing
    if (shown < 6) g()->fillRect(116, 72 + shown * 19 + 4, 8, 10, (t / 70) % 2 ? GREEN : BLACK);
    flush();
  }

  static uint16_t claudeColor(ClaudeLink::State s) {
    return s == ClaudeLink::WAITING ? ORANGE : s == ClaudeLink::ERROR ? RED : s == ClaudeLink::DONE ? GREEN : s == ClaudeLink::WORKING ? CYAN : GREY;
  }
  static void claudeAge(char *b, size_t n, uint32_t secs) {
    if (secs < 3600) snprintf(b, n, "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    else snprintf(b, n, "%luh%02lu", (unsigned long)(secs / 3600), (unsigned long)(secs / 60 % 60));
  }
  void showClaude(const ClaudeLink &link, const ClaudeLink::Session &cs, uint32_t now) {
    const int SEGS = 60;
    using CL = ClaudeLink;
    uint16_t color = claudeColor(cs.state);
    const CL::Session *others[CL::MAX];
    int nOthers = 0, total = 0;
    for (const CL::Session &s : link.sessions) {
      if (!s.used) continue;
      total++;
      if (&s != &cs && s.state != CL::IDLE) others[nOthers++] = &s;
    }
    for (int i = 0; i < nOthers; i++)
      for (int j = i + 1; j < nOthers; j++)
        if (others[j]->state > others[i]->state) { const CL::Session *t = others[i]; others[i] = others[j]; others[j] = t; }
    bool compact = nOthers > 0;
    const int timeY = compact ? 126 : 152;

    if (screen != CLAUDE || link.version != cVersion || &cs != cShown) {
      screen = CLAUDE;
      cVersion = link.version;
      cShown = &cs;
      cSecs = UINT32_MAX;
      cPos = -1;
      cBlink = 2;
      cCrit = -1;
      g()->fillScreen(BLACK);
      text("CLAUDE", 20, 1, GREY);
      int x = 120 - (total - 1) * 7;
      for (const CL::Session &s : link.sessions) {
        if (!s.used) continue;
        if (&s == &cs) g()->drawCircle(x, 38, 6, WHITE);
        g()->fillCircle(x, 38, 4, claudeColor(s.state));
        x += 14;
      }
      int len = fitU(FONT_BIG, cs.project, 170);
      drawU(FONT_BIG, 120 - widthU(FONT_BIG, cs.project, len) / 2, 48, cs.project, len, WHITE);
      const char *word = cs.state == CL::WAITING ? "NEEDS YOU" : cs.state == CL::ERROR ? "ERROR" : cs.state == CL::DONE ? "DONE" : "WORKING";
      text(word, 76, 3, color);
      const char *line = cs.state == CL::WORKING ? cs.tool : cs.note;
      uint16_t lineColor = cs.state == CL::WORKING ? WHITE : GREY;
      len = compact ? fitU(FONT_SMALL, line, 190) : fitWordsU(FONT_SMALL, line, 190);
      drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, line, len) / 2, 106, line, len, lineColor);
      const char *rest = line + len;
      while (*rest == ' ') rest++;
      if (*rest && !compact) {
        len = fitU(FONT_SMALL, rest, 184);
        drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, rest, len) / 2, 106 + FONT_SMALL.h + 1, rest, len, GREY);
      }
      if (cs.state == CL::DONE || cs.state == CL::ERROR)
        for (int i = 0; i < SEGS; i++) ringSeg(i, SEGS, color);
    }
    uint32_t secs = (now - cs.since) / 1000;
    if (secs != cSecs) {
      cSecs = secs;
      char b[12], t[20];
      claudeAge(b, sizeof b, secs);
      snprintf(t, sizeof t, " %s ", b);
      text(t, timeY, 2, GREY, BLACK);
      if (compact) {
        g()->fillRect(34, 146, 172, 34, BLACK);
        for (int i = 0; i < nOthers && i < 2; i++) {
          const CL::Session &o = *others[i];
          char row[64];
          if (i == 1 && nOthers > 2) snprintf(row, sizeof row, "+%d more", nOthers - 1);
          else {
            claudeAge(b, sizeof b, (now - o.since) / 1000);
            char name[20];
            strlcpy(name, o.project, sizeof name);
            name[fitU(FONT_SMALL, name, 78)] = 0;
            snprintf(row, sizeof row, "%s %s %s", name, CL::stateName(o.state), b);
          }
          int w = widthU(FONT_SMALL, row, strlen(row)), y = 146 + i * 17;
          int x = 120 - (w + 12) / 2;
          if (!(i == 1 && nOthers > 2)) g()->fillCircle(x + 3, y + 8, 3, claudeColor(o.state));
          drawU(FONT_SMALL, x + 12, y, row, strlen(row), i == 1 && nOthers > 2 ? GREY : WHITE);
        }
      }
    }
    critter(cs.state, now, 182);
    if (cs.state == CL::WORKING) {
      int pos = (now / 60) % SEGS;
      if (pos != cPos) {
        for (int i = 0; i < SEGS; i++) ringSeg(i, SEGS, (pos - i + SEGS) % SEGS < 10 ? color : DARK);
        cPos = pos;
      }
    } else if (cs.state == CL::WAITING) {
      int on = (now / 450) % 2;
      if (on != cBlink) {
        cBlink = on;
        for (int i = 0; i < SEGS; i++) ringSeg(i, SEGS, on ? color : DARK);
      }
    }
    flush();
  }

 private:
  enum Kind : uint8_t { NONE, MESSAGE, IDLE, CLAUDE, NOTICE, CELEBRATE, DEVICE };
  DeviceInfo dev = {};
  uint32_t devStart = 0;
  int dPos = -1, dSegs = -1;
  struct Part { float vx, vy; uint16_t c; };
  static constexpr int NP = 90;
  Part parts[NP];
  char celProject[48] = "";
  uint8_t celKind = 0, celNext = 0;
  uint32_t celStart = 0, celUntil = 0;
  int rocketX[3], rocketY[3];
  uint16_t rocketC[3];

  static int rnd(int a, int b) { return a + (int)(esp_random() % (uint32_t)(b - a + 1)); }
  static uint16_t hue(int h) {
    h = ((h % 360) + 360) % 360;
    int f = (h % 60) * 255 / 60;
    switch (h / 60) {
      case 0: return rgb(255, f, 0);
      case 1: return rgb(255 - f, 255, 0);
      case 2: return rgb(0, 255, f);
      case 3: return rgb(0, 255 - f, 255);
      case 4: return rgb(f, 0, 255);
      default: return rgb(255, 0, 255 - f);
    }
  }
  static uint16_t dim(uint16_t c, int k) {  // k 0..256
    if (k <= 0) return BLACK;
    if (k > 256) k = 256;
    return (((c >> 11) * k >> 8) << 11) | ((((c >> 5) & 63) * k >> 8) << 5) | ((c & 31) * k >> 8);
  }
  // The creature, big (7 px cells), dancing to ~100 bpm: sways with one arm up, then both, squats and jumps,
  // winks; disco lights run round the ring and notes float up.
  void dancer(uint32_t t) {
    const int P = 7, beat = t / 300, b8 = beat % 8;
    for (int i = 0; i < 60; i++) ringSeg(i, 60, (i / 4 + beat) % 3 == 0 ? hue(i * 6 + beat * 40) : DARK);
    for (int k = 0; k < 3; k++) {  // notes
      int ph = (t + k * 700) % 2100, x = 50 + k * 70 + lroundf(8 * sinf(ph / 200.0f)), y = 175 - ph * 110 / 2100;
      uint16_t c = dim(hue(k * 120 + t / 5), 256 - ph * 160 / 2100);
      g()->fillCircle(x, y, 3, c);
      g()->drawFastVLine(x + 3, y - 11, 11, c);
      g()->drawLine(x + 3, y - 11, x + 8, y - 6, c);
    }
    // pose per beat: lean (-1 left, 1 right), arms (0 down, 1 out, 2 up), squat / jump
    static const int8_t lean[8] = {-1, 1, -1, 1, 0, 0, 0, 0};
    static const uint8_t armL[8] = {2, 0, 2, 2, 1, 2, 1, 2}, armR[8] = {0, 2, 2, 2, 1, 2, 1, 2};
    bool squat = b8 == 4 || b8 == 6, jump = b8 == 5 || b8 == 7;
    int dx = lean[b8] * P * 2, dy = squat ? P : jump ? -2 * P : 0;
    const int X0 = 120 - 6 * P + dx, Y0 = 86 + dy;
    const uint16_t FUR = rgb(222, 122, 86), INK = rgb(34, 18, 12);
    auto cell = [&](int cx, int cy, uint16_t c) { g()->fillRect(X0 + cx * P, Y0 + cy * P, P, P, c); };
    static const char *const body[6] = {"..o......o..", "..oooooooo..", ".oooooooooo.", ".oooooooooo.", ".oooooooooo.", ".oooooooooo."};
    for (int y = 0; y < 6; y++)
      for (int x = 0; x < 12; x++)
        if (body[y][x] == 'o') cell(x, y, FUR);
    auto arm = [&](int side, int pose) {  // side 0 left, 1 right; x mirrored for the right arm
      auto c = [&](int x, int y) { cell(side ? 11 - x : x, y, FUR); };
      if (pose == 0) c(0, 4);
      else if (pose == 1) { c(0, 3); c(-1, 3); }
      else { c(0, 2); c(-1, 1); c(-1, 0); }
    };
    arm(0, armL[b8]);
    arm(1, armR[b8]);
    if (squat) { cell(1, 6, FUR); cell(2, 6, FUR); cell(9, 6, FUR); cell(10, 6, FUR); }
    else if (jump) { cell(3, 6, FUR); cell(8, 6, FUR); cell(3, 7, FUR); cell(8, 7, FUR); }
    else { cell(2, 6, FUR); cell(9, 6, FUR); cell(1 + (lean[b8] < 0), 7, FUR); cell(2 + (lean[b8] < 0), 7, FUR); cell(9 - (lean[b8] > 0), 7, FUR); cell(10 - (lean[b8] > 0), 7, FUR); }
    for (int e : {3, 8}) {
      if (b8 == 7 && e == 8) { cell(e - 1, 3, INK); cell(e, 3, INK); cell(e + 1, 3, INK); }  // wink
      else { cell(e, 2, INK); cell(e - 1, 3, INK); cell(e + 1, 3, INK); }
    }
    if (jump) { cell(5, 4, INK); cell(6, 4, INK); }  // "yay"
    text("DONE!", 34, 3, hue(t / 3));
  }
  // Confetti bursts out of the centre and falls; "DONE!" in changing colours, the creature hops.
  void confetti(uint32_t t) {
    cCrit = -1;
    critter(ClaudeLink::DONE, t, 140);
    float f = t / 33.0f;
    for (int i = 0; i < NP; i++) {
      int x = 120 + lroundf(parts[i].vx * f), y = 110 + lroundf(parts[i].vy * f + 0.11f * f * f);
      if (x < -4 || x > 244 || y > 244) continue;
      bool flat = ((i + (int)(f / 3)) & 1);
      g()->fillRect(x, y, flat ? 5 : 2, flat ? 2 : 5, parts[i].c);
    }
    int size = (t / 150) % 2 ? 5 : 4;
    text("DONE!", 92 - size * 4, size, hue(t / 4));
  }
  // Three rockets go up one after another and burst into sparks that sink and fade.
  void fireworks(uint32_t t) {
    for (int r = 0; r < 3; r++) {
      if (t < (uint32_t)r * 650) continue;
      uint32_t tt = t - r * 650;
      if (tt < 450) {
        int y = 240 - (240 - rocketY[r]) * (int)tt / 450;
        for (int k = 0; k < 4; k++) g()->fillRect(rocketX[r] - 1, y + k * 6, 3, 3, dim(YELLOW, 256 - k * 60));
        continue;
      }
      uint32_t b = tt - 450;
      if (b > 1700) continue;
      float rad = 75 * (1 - expf(-(float)b / 280));
      int k = 256 - (int)b * 256 / 1700;
      for (int s = 0; s < 36; s++) {
        float a = s * 10 * PI / 180;
        int x = rocketX[r] + lroundf(rad * sinf(a)), y = rocketY[r] - lroundf(rad * cosf(a)) + b * b / 60000;
        g()->fillRect(x - 1, y - 1, 3, 3, dim(s & 1 ? rocketC[r] : WHITE, k));
      }
    }
    text("DONE!", 150, 4, GREEN);
  }
  // The ring fills with a turning rainbow, a fat check mark draws itself, green waves run out from the centre.
  void checkmark(uint32_t t) {
    for (int w = 0; w < 3; w++) {
      if (t < 900 + w * 300u) continue;
      int r = ((t - 900 - w * 300) % 900) * 100 / 900;
      g()->drawCircle(120, 118, r, dim(GREEN, 256 - r * 2));
      g()->drawCircle(120, 118, r + 1, dim(GREEN, 256 - r * 2));
    }
    int n = min(60, (int)(t * 60 / 700));
    for (int i = 0; i < n; i++) ringSeg(i, 60, hue(i * 6 + t / 4));
    const int px[3] = {80, 108, 164}, py[3] = {120, 148, 88};
    float len = constrain(((int)t - 250) / 600.0f, 0.0f, 1.0f) * 123;
    for (int s = 0; s < 2 && len > 0; s++) {
      float seg = hypotf(px[s + 1] - px[s], py[s + 1] - py[s]), part = min(len, seg);
      for (float u = 0; u <= part; u += 2)
        g()->fillCircle(px[s] + (px[s + 1] - px[s]) * u / seg, py[s] + (py[s + 1] - py[s]) * u / seg, 8, GREEN);
      len -= part;
    }
    if (t > 850) text("DONE!", 40, 3, WHITE);
  }
  SPIClass spi{FSPI};
  Adafruit_GC9A01A tft{&spi, Pin::TFT_DC, Pin::TFT_CS, Pin::TFT_RST};
  GFXcanvas16 *canvas = nullptr;
  bool dirty = false;
  Kind screen = NONE;
  uint8_t brightness = 80;
  String nTitle, nValue;
  uint16_t nColor = WHITE;
  int nPct = 0;
  uint32_t nUntil = 0;
  String mTitle, mLine, mInfo;
  int iKnown = -1;
  uint32_t cVersion = 0, cSecs = 0;
  const ClaudeLink::Session *cShown = nullptr;
  int cPos = -1, cBlink = 2, cCrit = -1;

  Adafruit_GFX *g() {
    dirty = true;
    return canvas ? static_cast<Adafruit_GFX *>(canvas) : static_cast<Adafruit_GFX *>(&tft);
  }
  void flush() {
    if (canvas && dirty) {
      drawBattery();
      tft.drawRGBBitmap(0, 0, canvas->getBuffer(), 240, 240);
    }
    dirty = false;
  }
  // The battery and its percentage, centred at the top (the circle is about 85 px wide at y = 8).
  //   charging   : cyan, a yellow lightning bolt in front, the cells fill up again and again
  //   full on USB: green
  //   on battery : white, yellow at 30 % and below, red at 15 % and below, no bolt
  int batSoc = -1, batCharge = 0, batPhase = -1;
  bool batUsb = false;
  bool charging() const { return batCharge == 1 || batCharge == 2; }
  uint16_t batColor() const { return batSoc <= 15 ? RED : batSoc <= 30 ? YELLOW : WHITE; }
  void drawBattery() {
    Adafruit_GFX *t = canvas;
    t->fillRect(80, 5, 80, 15, BLACK);
    if (batSoc < 0) return;
    bool chg = charging();
    uint16_t c = chg ? CYAN : batCharge == 3 ? GREEN : batUsb ? GREEN : batColor();
    char b[8];
    snprintf(b, sizeof b, "%d%%", batSoc);
    const int bolt = chg ? 9 : 0, bw = 22, bh = 11, tw = strlen(b) * 6;
    int x = 120 - (bolt + bw + 2 + 4 + tw) / 2, y = 7;
    if (chg) {  // yellow lightning bolt
      t->fillTriangle(x + 5, y - 1, x, y + 6, x + 4, y + 6, YELLOW);
      t->fillTriangle(x + 3, y + 4, x + 7, y + 4, x + 2, y + 12, YELLOW);
      x += bolt;
    }
    t->drawRect(x, y, bw, bh, c);
    t->fillRect(x + bw, y + 3, 2, bh - 6, c);
    int level = constrain(batSoc, 0, 100);
    if (chg) level = level + (100 - level) * (batPhase < 0 ? 0 : batPhase) / 5;  // filling up
    t->fillRect(x + 2, y + 2, (bw - 4) * level / 100, bh - 4, c);
    t->setTextSize(1);
    t->setTextColor(c);
    t->setCursor(x + bw + 6, y + 2);
    t->print(b);
  }
  void text(const char *s, int y, uint8_t size, uint16_t fg, int32_t bg = -1) {
    g()->setTextSize(size);
    if (bg >= 0) g()->setTextColor(fg, (uint16_t)bg);
    else g()->setTextColor(fg);
    g()->setCursor((240 - (int)strlen(s) * 6 * size) / 2, y);
    g()->print(s);
  }
  void ringSeg(int i, int n, uint16_t color) {
    const float r0 = 105, r1 = 118;
    float a0 = 2 * PI * i / n, a1 = 2 * PI * (i + 1) / n + 0.004f;
    int x0 = 120 + lroundf(r0 * sinf(a0)), y0 = 120 - lroundf(r0 * cosf(a0));
    int x1 = 120 + lroundf(r1 * sinf(a0)), y1 = 120 - lroundf(r1 * cosf(a0));
    int x2 = 120 + lroundf(r0 * sinf(a1)), y2 = 120 - lroundf(r0 * cosf(a1));
    int x3 = 120 + lroundf(r1 * sinf(a1)), y3 = 120 - lroundf(r1 * cosf(a1));
    g()->fillTriangle(x0, y0, x1, y1, x2, y2, color);
    g()->fillTriangle(x1, y1, x2, y2, x3, y3, color);
  }
  static uint16_t rgb(uint8_t r, uint8_t gr, uint8_t b) { return ((r & 0xF8) << 8) | ((gr & 0xFC) << 3) | (b >> 3); }

  // The cube's pixel creature (12 x 8 cells of 4 px); idle = asleep, eyes shut, a slow "z".
  void critter(ClaudeLink::State st, uint32_t now, int y0) {
    int phase = now / 200;
    if (phase == cCrit) return;
    cCrit = phase;
    using CL = ClaudeLink;
    const int P = 4, W = 12, X0 = 120 - W * P / 2, Y0 = y0;
    const uint16_t FUR = st == CL::ERROR ? rgb(150, 112, 100) : rgb(222, 122, 86), INK = rgb(34, 18, 12), SHINE = WHITE, TEAR = rgb(90, 170, 255);
    g()->fillRect(X0 - 6, Y0 - 5, W * P + 30, 8 * P + 8, BLACK);
    static const char *const body[6] = {"..o......o..", "..oooooooo..", ".oooooooooo.", ".oooooooooo.", ".oooooooooo.", ".oooooooooo."};
    int dx = 0, dy = 0;
    bool stepA = (phase / 2) & 1;
    if (st == CL::WORKING) dx = ((phase / 4) & 1) ? 1 : -1;
    else if (st == CL::WAITING) dy = (phase & 3) < 2 ? -4 : 0;
    else if (st == CL::DONE) dy = (phase % 6) == 0 ? -3 : 0;
    else if (st == CL::ERROR) dy = 2;
    else dy = (phase / 8) & 1;  // idle: slow breathing
    auto cell = [&](int cx, int cy, uint16_t color) { g()->fillRect(X0 + dx + cx * P, Y0 + dy + cy * P, P, P, color); };
    for (int y = 0; y < 6; y++)
      for (int x = 0; x < W; x++)
        if (body[y][x] == 'o') cell(x, y, FUR);
    if (st == CL::WAITING) { cell(0, stepA ? 1 : 2, FUR); cell(11, stepA ? 2 : 1, FUR); }
    else { cell(0, 4, FUR); cell(11, 4, FUR); }
    bool apart = st == CL::WORKING ? stepA : st == CL::WAITING ? dy == 0 : true;
    if (st == CL::WORKING && !stepA) { cell(3, 6, FUR); cell(8, 6, FUR); cell(3, 7, FUR); cell(8, 7, FUR); }
    else if (apart) { cell(2, 6, FUR); cell(9, 6, FUR); cell(1, 7, FUR); cell(2, 7, FUR); cell(9, 7, FUR); cell(10, 7, FUR); }
    else { cell(3, 6, FUR); cell(8, 6, FUR); }
    const int L = 3, R = 8;
    if (st == CL::DONE) {
      for (int e : {L, R}) { cell(e, 2, INK); cell(e - 1, 3, INK); cell(e + 1, 3, INK); }
    } else if (st == CL::WAITING) {
      for (int e : {L, R}) { g()->fillRect(X0 + dx + e * P - 1, Y0 + dy + 2 * P, P + 3, P * 2, INK); g()->drawPixel(X0 + dx + e * P, Y0 + dy + 2 * P + 1, SHINE); }
    } else if (st == CL::ERROR) {
      for (int e : {L, R}) cell(e, 3, INK);
      int drop = phase % 5;
      if (drop < 4) g()->fillRect(X0 + dx + L * P + 1, Y0 + dy + (4 + drop) * P, 2, 3, TEAR);
      cell(5, 5, INK); cell(6, 5, INK);
    } else if (st == CL::IDLE) {
      for (int e : {L, R}) { cell(e - 1, 3, INK); cell(e, 3, INK); }
      if ((phase / 5) % 3) { g()->setTextSize(1); g()->setTextColor(GREY); g()->setCursor(X0 + W * P + 2 + (phase / 5) % 3 * 3, Y0 - (phase / 5) % 3 * 3); g()->print('z'); }
    } else if (phase % 17 == 0) {
      for (int e : {L, R}) cell(e, 3, INK);
    } else {
      for (int e : {L, R}) { cell(e, 2, INK); cell(e, 3, INK); }
    }
  }

  // ---- UTF-8 text in the Latin + Cyrillic fonts (FontU.h) ----
  static uint16_t nextCodepoint(const char *&p, const char *end) {
    uint8_t c = *p++;
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0 && p < end) return (c & 0x1F) << 6 | (*p++ & 0x3F);
    if ((c & 0xF0) == 0xE0 && p + 1 < end) { uint16_t r = (c & 0x0F) << 12 | (p[0] & 0x3F) << 6 | (p[1] & 0x3F); p += 2; return r; }
    return '?';
  }
  static int glyphIndex(const FontU &f, uint16_t cp) {
    int lo = 0, hi = f.count - 1;
    while (lo <= hi) {
      int mid = (lo + hi) / 2;
      if (f.glyphs[mid].cp == cp) return mid;
      if (f.glyphs[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
    }
    return cp == '?' ? 0 : glyphIndex(f, '?');
  }
  static int widthU(const FontU &f, const char *s, int len) {
    int w = 0;
    for (const char *p = s, *end = s + len; p < end;) w += f.glyphs[glyphIndex(f, nextCodepoint(p, end))].adv;
    return w;
  }
  void drawU(const FontU &f, int x, int y, const char *s, int len, uint16_t color) {
    Adafruit_GFX *t = g();
    for (const char *p = s, *end = s + len; p < end;) {
      int gi = glyphIndex(f, nextCodepoint(p, end));
      const uint32_t *rows = f.rows + gi * f.h;
      for (int r = 0; r < f.h; r++)
        for (uint32_t bits = rows[r], c = 0; bits; bits <<= 1, c++)
          if (bits & 0x80000000u) t->drawPixel(x + c, y + r, color);
      x += f.glyphs[gi].adv;
    }
  }
  static int fitU(const FontU &f, const char *s, int room) {
    int w = 0;
    const char *p = s, *end = s + strlen(s), *ok = s;
    while (p < end) {
      w += f.glyphs[glyphIndex(f, nextCodepoint(p, end))].adv;
      if (w > room) break;
      ok = p;
    }
    return ok - s;
  }
  static int fitWordsU(const FontU &f, const char *s, int room) {
    int len = fitU(f, s, room);
    if (!s[len]) return len;
    for (int i = len; i > 0; i--) if (s[i] == ' ') return i;
    return len;
  }
  void centreU(const FontU &f, const char *s, int y, int room, uint16_t color) {
    int len = fitU(f, s, room);
    drawU(f, 120 - widthU(f, s, len) / 2, y, s, len, color);
  }
  void wrapU(const FontU &f, const char *s, int y, int room, uint16_t color, int lines) {
    for (int l = 0; l < lines && *s; l++) {
      int len = fitWordsU(f, s, room);
      if (!len) break;
      drawU(f, 120 - widthU(f, s, len) / 2, y + l * (f.h + 2), s, len, color);
      s += len;
      while (*s == ' ') s++;
    }
  }
};
