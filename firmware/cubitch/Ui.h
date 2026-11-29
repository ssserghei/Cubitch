// UI on the round 240x240 GC9A01. Draws directly (no framebuffer: PSRAM is off), repainting only
// what changed. The app calls one show*() per loop pass; each keeps a small cache of what is on screen.
#pragma once
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include "Config.h"
#include "FontU.h"
#include "Claude.h"
#include "Pomodoro.h"
#include "Weather.h"
#include "Festive.h"
#include "Pet.h"

class Ui {
 public:
  enum Screen : uint8_t { NONE, WEATHER, TIMER, DONE, SLEEP, MESSAGE, CLAUDE, DEVICE, PET, TALK };

  static constexpr uint16_t ORANGE = 0xFC60;
  static constexpr uint16_t BLACK = 0x0000, WHITE = 0xFFFF, GREY = 0x8410, DARK = 0x2104, RED = 0xF9C7, GREEN = 0x3666,
                            BLUE = 0x3D9F, YELLOW = 0xFEA0, CYAN = 0x5F3F;

  void begin(uint8_t brightnessPct, bool blActiveLow) {
    activeLow = blActiveLow;
    pinMode(Pin::TFT_PWR, OUTPUT);
    digitalWrite(Pin::TFT_PWR, LOW);  // display power on
    delay(100);
    spi.begin(Pin::TFT_SCLK, -1, Pin::TFT_MOSI, Pin::TFT_CS);
    tft.begin(Cfg::TFT_SPI_HZ);
    tft.invertDisplay(Cfg::TFT_INVERT);
    tft.setTextWrap(false);
    tft.fillScreen(BLACK);
    if (psramFound()) {  // frame buffer in PSRAM: no flicker, and the web page can show the screen
      canvas = new GFXcanvas16(240, 240);
      if (canvas->getBuffer()) canvas->setTextWrap(false);
      else { delete canvas; canvas = nullptr; }
    }
    pwm = ledcAttach(Pin::TFT_BL, 5000, 8);
#if !CONFIG_SPIRAM
    pwmOld = ledcAttach(Pin::TFT_BL_OLD, 5000, 8);
#endif
    brightness = brightnessPct;
    backlight(true);
  }
  void setBacklightPolarity(bool low) { activeLow = low; backlight(lit); }
  void setBrightness(uint8_t pct) { brightness = pct > 100 ? 100 : pct; backlight(lit); }
  void setRotation(uint8_t r) {
    if ((r & 3) == rotation) return;
    rotation = r & 3;
    tft.setRotation(rotation);
    screen = NONE;  // force a full repaint
  }
  Screen current() const { return screen; }
  Adafruit_GC9A01A &display() { return tft; }  // for the meme player; call invalidate() afterwards
  void wake() { if (!lit) backlight(true); }
  void invalidate() { screen = NONE; }
  // The UI frame as drawn (RGB565, 240x240, not rotated), or nullptr without PSRAM. Memes are not in it.
  const uint16_t *frame() const { return canvas ? canvas->getBuffer() : nullptr; }

  // New Year scene (Festive.h): one frame at t ms since the scene started.
  void drawXmas(uint32_t t, const char *line1, const char *line2, bool fireworks) {
    if (screen != MESSAGE) enter(MESSAGE);
    Xmas::draw(*g(), t, line1, line2, fireworks);
    flush();
  }

  // Demo mode caption: a dimmed band near the bottom edge with a title and a hint (UTF-8, Cyrillic is fine),
  // laid over whatever screen is shown. Empty title = no caption. Needs the PSRAM frame buffer.
  void setCaption(const char *title, const char *hint = "") {
    String t = title ? title : "", h = hint ? hint : "";
    if (t == capTitle && h == capHint) return;
    capTitle = t;
    capHint = h;
    screen = NONE;  // repaint, so the band appears or goes away at once
  }

  void showMessage(const char *l1, const char *l2 = "", uint16_t color = WHITE) {
    enter(MESSAGE);
    g()->fillScreen(BLACK);
    text(l1, 100, 3, color);
    text(l2, 140, 2, GREY);
    flush();
  }

  // Magic 8 Ball, one animation frame at time t (ms since the shake). Like the toy: a window into murky dark-blue
  // liquid with bubbles; the die's triangular face drifts up out of the depth, dim and soft at first, turning
  // and rocking, then settles against the window and the white answer becomes readable; after a while it
  // sinks back. Returns false when the animation is over.
  static constexpr uint32_t BALL_RISE = 3200, BALL_SETTLE = 900, BALL_HOLD = 5200, BALL_SINK = 1500;
  bool drawEightBall(const char *answer, uint32_t t) {
    const uint32_t total = BALL_RISE + BALL_SETTLE + BALL_HOLD + BALL_SINK;
    if (t >= total) return false;
    if (screen != MESSAGE) enter(MESSAGE);
    const int APEX = 14, BASE = 196, HALF = 104, CY = 135;  // resting triangle; CY = its centroid
    const uint16_t LIQUID = rgb(3, 8, 44), MURK = rgb(10, 26, 104), GLOW = rgb(24, 56, 160), BLUE = rgb(34, 72, 228), EDGE = rgb(150, 185, 255);

    // 0..1: how far up the die is, and how much of the scene has faded at the end
    float rise = t < BALL_RISE ? (float)t / BALL_RISE : 1.0f;
    rise = 1.0f - (1.0f - rise) * (1.0f - rise) * (1.0f - rise);  // ease out
    float sink = t > total - BALL_SINK ? (float)(t - (total - BALL_SINK)) / BALL_SINK : 0.0f;
    float depth = (1.0f - rise) + sink;  // 0 = against the window
    if (depth > 1) depth = 1;
    float settle = t < BALL_RISE ? 0.0f : t < BALL_RISE + BALL_SETTLE ? (float)(t - BALL_RISE) / BALL_SETTLE : 1.0f;

    // turning while it comes up, a decaying rock, a little overshoot before it rests
    float sec = t / 1000.0f;
    float angle = (1.0f - rise) * 1.15f + 0.20f * expf(-sec * 1.5f) * sinf(sec * 7.0f) + sink * 0.5f;
    float scale = 0.30f + 0.70f * (1.0f - depth);
    float bob = -5.0f * sinf(settle * PI) * (settle < 1 ? 1 : 0) + 34.0f * depth;

    g()->fillScreen(LIQUID);
    g()->fillCircle(120, 120, 114, MURK);
    // slow clouds in the liquid
    for (int i = 0; i < 5; i++) {
      int x = 120 + (int)(52 * sinf(sec * (0.21f + 0.05f * i) + i * 1.9f));
      int y = 122 + (int)(46 * cosf(sec * (0.17f + 0.04f * i) + i * 2.3f));
      g()->fillCircle(x, y, 38 + 6 * (i % 3), mix(MURK, GLOW, 70 + 28 * i));
    }
    // the die face: soft halo first (looks blurred while deep), then the face itself
    float c = cosf(angle), s = sinf(angle);
    auto tri = [&](float grow, uint16_t color) {
      const float px[3] = {0, -(float)HALF, (float)HALF}, py[3] = {(float)(APEX - CY), (float)(BASE - CY), (float)(BASE - CY)};
      int x[3], y[3];
      for (int k = 0; k < 3; k++) {
        float fx = px[k] * scale * grow, fy = py[k] * scale * grow;
        x[k] = 120 + lroundf(fx * c - fy * s);
        y[k] = CY + lroundf(fx * s + fy * c + bob);
      }
      g()->fillTriangle(x[0], y[0], x[1], y[1], x[2], y[2], color);
    };
    int clear = 255 - (int)(215 * depth);  // 255 = sharp and bright
    uint16_t face = mix(GLOW, BLUE, clear);
    if (depth > 0.04f) {
      tri(1.0f + 0.22f * depth, mix(MURK, face, 60));
      tri(1.0f + 0.11f * depth, mix(MURK, face, 140));
    }
    tri(1.0f, face);
    // Fog: the deeper the die, the more of it is hidden behind an ordered-dither veil of the liquid's colour.
    if (canvas && depth > 0.03f) {
      static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
      int level = (int)(depth * 15.0f);
      uint16_t *fb = canvas->getBuffer();
      for (int y = 8; y < 232; y++) {
        int half = (int)sqrtf(114.0f * 114.0f - (y - 120) * (y - 120));
        uint16_t *row = fb + y * 240;
        for (int x = 120 - half; x < 120 + half; x++)
          if (bayer[y & 3][x & 3] < level) row[x] = MURK;
      }
      dirty = true;
    }
    // bubbles drifting up, in front of everything
    for (int i = 0; i < 14; i++) {
      uint32_t seed = (i + 1) * 2654435761u;
      int x = 30 + (seed >> 8) % 180;
      int speed = 18 + (seed >> 20) % 34;  // px per second
      int y = 236 - (int)((t * speed / 1000 + (seed >> 4) % 240) % 240);
      x += (int)(4 * sinf(sec * 2.2f + i));
      int r = 2 + i % 4, dx = x - 120, dy = y - 120;
      if (dx * dx + dy * dy > 104 * 104) continue;
      // once the die rests against the window, bubbles pass behind it
      if (depth < 0.04f && y > APEX && y < BASE + 4 && abs(dx) < HALF * (y - APEX) / (BASE - APEX) + 5) continue;
      g()->drawCircle(x, y, r, mix(MURK, WHITE, 150));
      g()->drawPixel(x - r / 2, y - r / 2, WHITE);
    }
    if (depth < 0.04f) {  // resting against the window: crisp edge
      g()->drawTriangle(120, APEX + (int)bob, 120 - HALF, BASE + (int)bob, 120 + HALF, BASE + (int)bob, mix(BLUE, EDGE, (int)(255 * settle)));
    }
    // the answer fades in while the die settles
    if (settle > 0 && sink < 0.6f) {
      Seg seg[5];
      const FontU *font = &FONT_BIG;  // the biggest of the three fonts that fits
      int lines = wrapTriangle(*font, answer, seg, 4, APEX, BASE, HALF);
      if (!lines) { font = &FONT_MID; lines = wrapTriangle(*font, answer, seg, 5, APEX, BASE, HALF); }
      if (!lines) { font = &FONT_SMALL; lines = wrapTriangle(*font, answer, seg, 5, APEX, BASE, HALF); }
      if (!lines) { lines = 1; seg[0] = {0, (int)strlen(answer)}; }
      int alpha = (int)(255 * settle) - (int)(425 * sink);
      if (alpha > 0) {
        uint16_t ink = mix(face, WHITE, alpha);
        for (int l = 0; l < lines; l++) {
          int y = BASE - 12 - (lines - l) * (font->h + 3) + (int)bob;
          drawU(*font, 120 - widthU(*font, answer + seg[l].from, seg[l].len) / 2, y, answer + seg[l].from, seg[l].len, ink);
        }
      }
    }
    flush();
    return true;
  }

  // Claude Code status. Top: one dot per known session, coloured by state. Middle: the session that matters
  // most - project, state, current tool or message, time in that state. Below: up to two more sessions as
  // "dot name state time". Bottom: the creature. The ring spins while it works and blinks while it waits.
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
    // the other sessions that are doing something, most important first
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

    if (screen != CLAUDE || link.version != cVersion) {
      enter(CLAUDE);
      cVersion = link.version;
      cSecs = UINT32_MAX;
      cPos = -1;
      cBlink = 2;
      cCrit = -1;
      g()->fillScreen(BLACK);
      text("CLAUDE", 20, 1, GREY);
      int x = 120 - (total - 1) * 7;  // one dot per session, idle ones included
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
      const char *rest = line + len;  // a second line for a long note, when there is room for it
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
      // the list of the other sessions is redrawn every second with its times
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
    critter(cs.state, now);
    if (cs.state == CL::WORKING) {  // a bright arc runs round the ring
      int pos = (now / 60) % SEGS;
      if (pos != cPos) {
        for (int i = 0; i < SEGS; i++) ringSeg(i, SEGS, (pos - i + SEGS) % SEGS < 10 ? color : DARK);
        cPos = pos;
      }
    } else if (cs.state == CL::WAITING) {  // the whole ring blinks
      int on = (now / 450) % 2;
      if (on != cBlink) {
        cBlink = on;
        for (int i = 0; i < SEGS; i++) ringSeg(i, SEGS, on ? color : DARK);
      }
    }
    flush();
  }

  // Talking to Claude (Talk.h): a status word, the text (what was heard / the reply, word-wrapped), a hint at the
  // bottom and the ring: mic level while listening, a running arc while thinking, a slow pulse while speaking.
  // ring: 0 = listening, 1 = thinking, 2 = speaking, 3 = waiting for an answer, 4 = failed.
  void showTalk(int ring, const char *title, const char *body, const char *hint, float level, uint32_t now) {
    const int SEGS = 60;
    enter(TALK);
    g()->fillScreen(BLACK);
    const uint16_t color = ring == 4 ? RED : ring == 0 ? GREEN : ring == 3 ? YELLOW : ORANGE;
    for (int i = 0; i < SEGS; i++) {
      uint16_t c = DARK;
      if (ring == 0) c = i < (int)(SEGS * (0.08f + 0.92f * level)) ? color : DARK;
      else if (ring == 1) c = (int)((now / 40 - i + 10 * SEGS) % SEGS) < 12 ? color : DARK;
      else if (ring == 2) c = mix(DARK, color, 90 + (int)(120 * (0.5f + 0.5f * sinf(now / 260.0f + i * 0.1f))));
      else if (ring == 3) c = mix(DARK, color, 110);
      else c = color;
      ringSeg(i, SEGS, c);
    }
    text("CLAUDE", 22, 1, GREY);
    int len = fitU(FONT_BIG, title, 180);
    drawU(FONT_BIG, 120 - widthU(FONT_BIG, title, len) / 2, 36, title, len, color);
    // body: up to 6 lines, narrower near the top and bottom of the round panel
    static const int room[] = {176, 196, 204, 204, 196, 176};
    const char *p = body ? body : "";
    int y = 74;
    for (int l = 0; l < 6 && *p; l++) {
      while (*p == ' ') p++;
      int n = l == 5 ? fitU(FONT_SMALL, p, room[l] - 14) : fitWordsU(FONT_SMALL, p, room[l]);
      if (!n) break;
      bool more = l == 5 && p[n];
      String line = String(p).substring(0, n) + (more ? "..." : "");
      drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, line.c_str(), line.length()) / 2, y, line.c_str(), line.length(), l == 0 && ring <= 1 ? WHITE : ring == 4 ? WHITE : rgb(225, 225, 225));
      p += n;
      y += FONT_SMALL.h + 2;
    }
    if (hint && *hint) {
      len = fitU(FONT_SMALL, hint, 150);
      drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, hint, len) / 2, 188, hint, len, GREY);
    }
    flush();
  }

  // Device status ("system check"): the address in the middle, facts appearing line by line like a boot
  // console, three gauges sweeping up on the ring: left = Wi-Fi signal, right = free internal RAM, bottom =
  // free eMMC. t = ms since the screen was opened.
  struct DeviceInfo {
    char title[24], ip[20], lines[6][36];
    uint8_t wifiPct, ramPct, emmcPct;  // 0..100, how good / how free
  };
  void showDevice(const DeviceInfo &di, uint32_t t) {
    const int SEGS = 60;
    if (screen != DEVICE) {
      enter(DEVICE);
      cPos = -1;
      cSegs = -1;
      g()->fillScreen(BLACK);
      for (int i = 0; i < SEGS; i++) ringSeg(i, SEGS, DARK);
      text(di.title, 24, 1, GREY);
      int len = fitU(FONT_BIG, di.ip, 190);
      drawU(FONT_BIG, 120 - widthU(FONT_BIG, di.ip, len) / 2, 40, di.ip, len, CYAN);
    }
    // gauges: three arcs of 16 segments each, with gaps; they fill up during the first second
    int grow = t / 10;
    if (grow > 100) grow = 100;
    if (grow != cPos) {
      cPos = grow;
      struct { int from; uint8_t pct; uint16_t color; } arcs[3] = {{42, di.wifiPct, CYAN}, {2, di.ramPct, GREEN}, {22, di.emmcPct, ORANGE}};
      for (auto &a : arcs) {
        int lit = 16 * (a.pct < grow ? a.pct : grow) / 100;
        for (int i = 0; i < 16; i++) ringSeg((a.from + i) % SEGS, SEGS, i < lit ? a.color : rgb(60, 60, 60));
      }
    }
    // facts, one every 140 ms
    int shown = t / 140;
    if (shown > 6) shown = 6;
    if (shown != cSegs) {
      for (int i = cSegs < 0 ? 0 : cSegs; i < shown; i++) {
        const char *s = di.lines[i];
        g()->fillRect(116, 72 + i * 19 + 4, 8, 10, BLACK);  // the cursor stood here
        int len = fitU(FONT_SMALL, s, i < 4 ? 196 : 160);
        // a line that describes a gauge has the gauge's colour: Wi-Fi cyan, RAM green, eMMC orange
        uint16_t color = i == 0 ? CYAN : i == 2 ? GREEN : i == 3 ? ORANGE : i % 2 ? GREY : WHITE;
        drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, s, len) / 2, 72 + i * 19, s, len, color);
      }
      cSegs = shown;
    }
    // a blinking cursor while the list is still printing
    if (shown < 6) g()->fillRect(116, 72 + shown * 19 + 4, 8, 10, (t / 70) % 2 ? GREEN : BLACK);
    flush();
  }

  // Dice: one face of a die, 1..6 pips. 'tilt' shifts it a little while it is still rolling.
  void showDice(int value, int tilt = 0) {
    enter(MESSAGE);
    const uint16_t FELT = rgb(0, 78, 46), FELT2 = rgb(0, 60, 36), INK = rgb(20, 20, 24);
    g()->fillScreen(FELT2);
    g()->fillCircle(120, 120, 112, FELT);
    int cx = 120 + tilt, cy = 120 - tilt / 2;
    g()->fillRoundRect(cx - 72 + 5, cy - 72 + 6, 144, 144, 24, FELT2);  // shadow
    g()->fillRoundRect(cx - 72, cy - 72, 144, 144, 24, WHITE);
    static const int8_t pips[6][6][2] = {
      {{0, 0}}, {{-1, -1}, {1, 1}}, {{-1, -1}, {0, 0}, {1, 1}}, {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}},
      {{-1, -1}, {1, -1}, {0, 0}, {-1, 1}, {1, 1}}, {{-1, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {1, 1}}};
    for (int i = 0; i < value && value <= 6; i++) g()->fillCircle(cx + pips[value - 1][i][0] * 42, cy + pips[value - 1][i][1] * 42, 14, INK);
    flush();
  }

  // Calibration step 2: an arrow that the user must point at the ceiling.
  void showArrow() {
    enter(MESSAGE);
    g()->fillScreen(BLACK);
    g()->fillTriangle(120, 14, 70, 90, 170, 90, YELLOW);
    g()->fillRect(102, 90, 36, 50, YELLOW);
    text("ARROW UP", 152, 3, WHITE);
    text("stand me on a side", 186, 1, GREY);
    text("and hold still", 200, 1, GREY);
    flush();
  }

  void showSleep() {
    if (screen == SLEEP) return;
    screen = SLEEP;
    g()->fillScreen(BLACK);
    flush();
    backlight(false);
  }

  void showDone(uint32_t pomodoros) {
    if (screen == DONE) return;
    enter(DONE);
    g()->fillScreen(GREEN);
    text("DONE!", 84, 5, WHITE, GREEN);
    text("flip me", 140, 2, WHITE, GREEN);
    char b[24];
    snprintf(b, sizeof b, "total: %lu", (unsigned long)pomodoros);
    text(b, 172, 2, WHITE, GREEN);
    flush();
  }

  // isBreak: green ring; caption: task or break reminder (UTF-8) instead of "FOCUS"; dots: focus timers done
  // of the cycle before the long break (dotsOf = 0 hides them).
  void showTimer(const Pomodoro &p, int isBreak = -1, const char *caption = nullptr, int dots = 0, int dotsOf = 0) {
    const int SEGS = 120;
    bool full = screen != TIMER;
    uint16_t color = (isBreak < 0 ? p.totalSeconds() <= 600 : isBreak) ? GREEN : RED;
    if (p.state() == Pomodoro::PAUSED) color = YELLOW;
    if (full) {
      enter(TIMER);
      g()->fillScreen(BLACK);
      char b[16];
      snprintf(b, sizeof b, "%lu min", (unsigned long)(p.totalSeconds() / 60));
      text(b, 58, 2, GREY);
      cSegs = SEGS + 1;
      cSecs = UINT32_MAX;
      cColor = 0;
      cState = 255;
    }
    int segs = (int)ceilf(p.fractionLeft() * SEGS);
    if (color != cColor) {  // state colour changed: repaint the remaining part
      for (int i = 0; i < segs; i++) ringSeg(i, SEGS, color);
      for (int i = segs; i < SEGS && i < cSegs; i++) ringSeg(i, SEGS, DARK);
    } else {
      for (int i = segs; i < cSegs && i < SEGS; i++) ringSeg(i, SEGS, DARK);
    }
    cSegs = segs;
    cColor = color;
    uint32_t s = p.leftSeconds();
    if (s != cSecs) {
      cSecs = s;
      char b[8];
      snprintf(b, sizeof b, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
      text(b, 96, 6, WHITE, BLACK);
    }
    uint32_t key = p.state() * 7919u + dots * 131u + dotsOf;
    for (const char *c = caption; c && *c; c++) key = key * 31 + (uint8_t)*c;
    if (key != cKey || p.state() != cState) {
      cKey = key;
      cState = p.state();
      g()->fillRect(20, 156, 200, 46, BLACK);
      if (p.state() == Pomodoro::PAUSED || !caption) text(p.state() == Pomodoro::PAUSED ? "PAUSED" : isBreak > 0 ? "BREAK" : "FOCUS", 160, 2, color);
      else {
        int len = fitU(FONT_MID, caption, 170);
        drawU(FONT_MID, 120 - widthU(FONT_MID, caption, len) / 2, 156, caption, len, color == RED ? WHITE : color);
      }
      for (int i = 0; i < dotsOf && dotsOf <= 8; i++) {
        int x = 120 + (2 * i - dotsOf + 1) * 8;
        if (i < dots) g()->fillCircle(x, 190, 3, RED); else g()->drawCircle(x, 190, 3, GREY);
      }
    }
    flush();
  }

  // Tamagotchi screen: name and a status line on top, the pet scene (Pet.h), a line it says at the bottom.
  // With 'title' (the DONE screen) the top shows that instead of the name.
  void showPet(const PetArt::View &v, const char *name, const char *status, const char *says, uint32_t t, const char *title = nullptr,
               uint16_t titleColor = GREEN) {
    if (screen != PET) { enter(PET); g()->fillScreen(BLACK); cKey = 0; }
    g()->fillRect(0, 16, 240, 46, BLACK);
    const char *top = title ? title : name;
    int len = fitU(FONT_MID, top, 150);
    drawU(FONT_MID, 120 - widthU(FONT_MID, top, len) / 2, 20, top, len, title ? titleColor : WHITE);
    len = fitU(FONT_SMALL, status, 190);
    drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, status, len) / 2, 42, status, len, GREY);
    PetArt::draw(*g(), v, t);
    g()->fillRect(40, 207, 160, 20, BLACK);
    len = fitU(FONT_SMALL, says, 130);
    drawU(FONT_SMALL, 120 - widthU(FONT_SMALL, says, len) / 2, 208, says, len, v.mood == PetArt::HAPPY || v.mood == PetArt::LOVED ? YELLOW : WHITE);
    flush();
  }

  void showWeather(const WeatherData &w, bool timeValid, const char *netState) {
    bool full = screen != WEATHER || w.updatedMs != cUpdated || w.valid != cValid;
    if (full) {
      enter(WEATHER);
      cUpdated = w.updatedMs;
      cValid = w.valid;
      cMinute = -1;
      cNet = nullptr;
      g()->fillScreen(BLACK);
      g()->drawCircle(120, 120, 119, DARK);
      if (w.valid) {
        text(weatherText(w.code), 24, 2, CYAN);
        icon(w.code, 52, 128);
        char b[40];
        snprintf(b, sizeof b, "%d", (int)lroundf(w.temp));
        int wpx = strlen(b) * 36;
        int x = 96 + (110 - wpx) / 2;
        g()->setTextSize(6);
        g()->setTextColor(WHITE);
        g()->setCursor(x, 104);
        g()->print(b);
        g()->drawCircle(x + wpx + 6, 110, 5, WHITE);
        g()->drawCircle(x + wpx + 6, 110, 4, WHITE);
        snprintf(b, sizeof b, "feels %d  hum %d%%", (int)lroundf(w.feels), w.humidity);
        text(b, 166, 1, GREY);
        snprintf(b, sizeof b, "%d..%d  rain %d%%", (int)lroundf(w.tMin), (int)lroundf(w.tMax), w.precipProb);
        text(b, 182, 2, WHITE);
        snprintf(b, sizeof b, "wind %d km/h", (int)lroundf(w.wind));
        text(b, 206, 1, GREY);
      } else {
        text("no weather yet", 120, 2, GREY);
      }
    }
    struct tm t;
    time_t now = time(nullptr);
    localtime_r(&now, &t);
    int minute = timeValid ? t.tm_hour * 60 + t.tm_min : -2;
    if (minute != cMinute) {
      cMinute = minute;
      char b[8];
      if (timeValid) snprintf(b, sizeof b, "%02d:%02d", t.tm_hour, t.tm_min);
      else strcpy(b, "--:--");
      text(b, 52, 4, WHITE, BLACK);
    }
    if (!w.valid && netState != cNet) {
      cNet = netState;
      g()->fillRect(30, 150, 180, 10, BLACK);
      text(netState, 150, 1, YELLOW);
    }
    flush();
  }

 private:
  SPIClass spi{FSPI};
  Adafruit_GC9A01A tft{&spi, Pin::TFT_DC, Pin::TFT_CS, Pin::TFT_RST};
  GFXcanvas16 *canvas = nullptr;
  bool dirty = false;
  Screen screen = NONE;
  uint8_t rotation = 0, brightness = 80;
  bool pwm = false, pwmOld = false, lit = true, activeLow = false;
  // caches
  int cSegs = 0, cMinute = -1, cPos = -1, cBlink = 2, cCrit = -1;
  uint32_t cVersion = 0, cKey = 0;
  uint32_t cSecs = 0, cUpdated = 0;
  uint16_t cColor = 0;
  uint8_t cState = 255;
  bool cValid = false;
  const char *cNet = nullptr;

  // Drawing target: the frame buffer when there is one, else the panel itself.
  Adafruit_GFX *g() {
    dirty = true;
    return canvas ? static_cast<Adafruit_GFX *>(canvas) : static_cast<Adafruit_GFX *>(&tft);
  }
  void flush() {
    if (canvas && dirty) {
      if (capTitle.length()) flushWithCaption();
      else tft.drawRGBBitmap(0, 0, canvas->getBuffer(), 240, 240);
    }
    dirty = false;
  }
  // The caption is composed in a strip of its own, so the frame buffer (and the screen caches) stay untouched.
  static constexpr int CAP_Y = 174, CAP_H = 46;
  String capTitle, capHint;
  uint16_t *capStrip = nullptr;
  void flushWithCaption() {
    uint16_t *fb = canvas->getBuffer();
    if (!capStrip) capStrip = (uint16_t *)malloc(240 * CAP_H * 2);
    if (!capStrip) { tft.drawRGBBitmap(0, 0, fb, 240, 240); return; }
    for (int i = 0; i < 240 * CAP_H; i++) {  // the picture underneath at a quarter of its brightness
      uint16_t p = fb[CAP_Y * 240 + i];
      capStrip[i] = (p >> 2) & 0x39E7;
    }
    for (int x = 40; x < 200; x++) capStrip[x] = ORANGE;  // a thin accent line on top
    capText(capTitle.c_str(), FONT_MID, 4, WHITE, 196);
    capText(capHint.c_str(), FONT_SMALL, 25, YELLOW, 150);
    tft.drawRGBBitmap(0, 0, fb, 240, CAP_Y);
    tft.drawRGBBitmap(0, CAP_Y, capStrip, 240, CAP_H);
    tft.drawRGBBitmap(0, CAP_Y + CAP_H, fb + (CAP_Y + CAP_H) * 240, 240, 240 - CAP_Y - CAP_H);
  }
  void capText(const char *s, const FontU &font, int y, uint16_t color, int room) {
    const FontU *f = &font;
    if (widthU(*f, s, strlen(s)) > room && f == &FONT_MID) f = &FONT_SMALL;
    int len = fitU(*f, s, room), x = 120 - widthU(*f, s, len) / 2;
    for (const char *p = s, *end = s + len; p < end;) {
      int gi = glyphIndex(*f, nextCodepoint(p, end));
      const uint32_t *rows = f->rows + gi * f->h;
      for (int r = 0; r < f->h && y + r < CAP_H; r++)
        for (uint32_t bits = rows[r], c = 0; bits; bits <<= 1, c++)
          if ((bits & 0x80000000u) && x + (int)c >= 0 && x + (int)c < 240) capStrip[(y + r) * 240 + x + c] = color;
      x += f->glyphs[gi].adv;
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
  // The cube's own little pixel creature under the Claude status. 12 x 8 cells of 4 px:
  //   working: shuffles from foot to foot and blinks      waiting: hops and waves, eyes wide
  //   done:    happy eyes, a small bounce                  error:   droops, a tear rolls down
  void critter(ClaudeLink::State st, uint32_t now) {
    int phase = now / 200;
    if (phase == cCrit) return;
    cCrit = phase;
    using CL = ClaudeLink;
    const int P = 4, W = 12, X0 = 120 - W * P / 2, Y0 = 182;
    const uint16_t FUR = st == CL::ERROR ? rgb(150, 112, 100) : rgb(222, 122, 86), INK = rgb(34, 18, 12), SHINE = WHITE, TEAR = rgb(90, 170, 255);
    g()->fillRect(X0 - 6, Y0 - 5, W * P + 12, 8 * P + 8, BLACK);
    static const char *const body[6] = {
      "..o......o..",  // ears
      "..oooooooo..",
      ".oooooooooo.",
      ".oooooooooo.",
      ".oooooooooo.",
      ".oooooooooo.",
    };
    int dx = 0, dy = 0;
    bool stepA = (phase / 2) & 1;
    if (st == CL::WORKING) dx = ((phase / 4) & 1) ? 1 : -1;
    else if (st == CL::WAITING) dy = (phase & 3) < 2 ? -4 : 0;
    else if (st == CL::DONE) dy = (phase % 6) == 0 ? -3 : 0;
    else if (st == CL::ERROR) dy = 2;
    auto cell = [&](int cx, int cy, uint16_t color) { g()->fillRect(X0 + dx + cx * P, Y0 + dy + cy * P, P, P, color); };
    for (int y = 0; y < 6; y++)
      for (int x = 0; x < W; x++)
        if (body[y][x] == 'o') cell(x, y, FUR);
    // arms: out to the sides, or one of them waving while it waits
    if (st == CL::WAITING) { cell(0, stepA ? 1 : 2, FUR); cell(11, stepA ? 2 : 1, FUR); }
    else { cell(0, 4, FUR); cell(11, 4, FUR); }
    // feet: shuffle while working, together otherwise
    bool apart = st == CL::WORKING ? stepA : st == CL::WAITING ? dy == 0 : true;
    if (st == CL::WORKING && !stepA) { cell(3, 6, FUR); cell(8, 6, FUR); cell(3, 7, FUR); cell(8, 7, FUR); }
    else if (apart) { cell(2, 6, FUR); cell(9, 6, FUR); cell(1, 7, FUR); cell(2, 7, FUR); cell(9, 7, FUR); cell(10, 7, FUR); }
    else { cell(3, 6, FUR); cell(8, 6, FUR); }
    // eyes
    const int L = 3, R = 8;
    if (st == CL::DONE) {  // ^ ^
      for (int e : {L, R}) { cell(e, 2, INK); cell(e - 1, 3, INK); cell(e + 1, 3, INK); }
    } else if (st == CL::WAITING) {  // wide open, with a highlight
      for (int e : {L, R}) { g()->fillRect(X0 + dx + e * P - 1, Y0 + dy + 2 * P, P + 3, P * 2, INK); g()->drawPixel(X0 + dx + e * P, Y0 + dy + 2 * P + 1, SHINE); }
    } else if (st == CL::ERROR) {  // half shut, and a tear
      for (int e : {L, R}) cell(e, 3, INK);
      int drop = phase % 5;
      if (drop < 4) g()->fillRect(X0 + dx + L * P + 1, Y0 + dy + (4 + drop) * P, 2, 3, TEAR);
      cell(5, 5, INK); cell(6, 5, INK);  // a flat little mouth
    } else if (phase % 17 == 0) {  // blink
      for (int e : {L, R}) cell(e, 3, INK);
    } else {
      for (int e : {L, R}) { cell(e, 2, INK); cell(e, 3, INK); }
    }
  }

  // How many bytes of s fit into 'room' pixels (whole characters only).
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
  // Like fitU, but breaks at a space when the text does not fit as a whole.
  static int fitWordsU(const FontU &f, const char *s, int room) {
    int len = fitU(f, s, room);
    if (!s[len]) return len;
    for (int i = len; i > 0; i--) if (s[i] == ' ') return i;
    return len;
  }
  // Wraps text into the lower part of the 8 Ball triangle; returns the line count or 0 when it does not fit.
  struct Seg { int from, len; };
  static int wrapTriangle(const FontU &f, const char *text, Seg *seg, int maxLines, int apex, int base, int half) {
    int total = strlen(text), line = f.h + 3;
    for (int n = 1; n <= maxLines; n++) {
      int pos = 0;
      bool ok = true;
      for (int l = 0; l < n && ok; l++) {
        int top = base - 12 - (n - l) * line;
        int room = 2 * half * (top - apex) / (base - apex) - 12;  // triangle width where the line starts
        int end = pos;
        for (;;) {
          int e = end;
          while (e < total && text[e] == ' ') e++;
          if (e >= total) break;
          while (e < total && text[e] != ' ') e++;
          if (widthU(f, text + pos, e - pos) > room) break;
          end = e;
        }
        if (end == pos && pos < total) ok = false;
        seg[l] = {pos, end - pos};
        pos = end;
        while (pos < total && text[pos] == ' ') pos++;
      }
      if (ok && pos >= total) return n;
    }
    return 0;
  }
  // Blend of two RGB565 colours: k = 0 gives a, 255 gives b.
  static uint16_t mix(uint16_t a, uint16_t b, int k) {
    if (k <= 0) return a;
    if (k >= 255) return b;
    int r = (a >> 11) + (((b >> 11) - (a >> 11)) * k) / 255;
    int gr = (a >> 5 & 63) + (((b >> 5 & 63) - (a >> 5 & 63)) * k) / 255;
    int bl = (a & 31) + (((b & 31) - (a & 31)) * k) / 255;
    return r << 11 | gr << 5 | bl;
  }
  static uint16_t rgb(uint8_t r, uint8_t gr, uint8_t b) { return ((r & 0xF8) << 8) | ((gr & 0xFC) << 3) | (b >> 3); }
  void enter(Screen s) {
    screen = s;
    if (!lit) backlight(true);
  }
  void backlight(bool on) {
    lit = on;
    uint32_t duty = on ? (uint32_t)brightness * 255 / 100 : 0;
    if (activeLow) duty = 255 - duty;
    if (pwm) ledcWrite(Pin::TFT_BL, duty);
    else { pinMode(Pin::TFT_BL, OUTPUT); digitalWrite(Pin::TFT_BL, duty > 127 ? HIGH : LOW); }
    if (pwmOld) ledcWrite(Pin::TFT_BL_OLD, duty);
  }
 public:
  // Colour bars, grey ramp and orientation marks: a quick check of a freshly soldered panel.
  void showTest() {
    enter(MESSAGE);
    const uint16_t c[] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0xFFE0, 0x07FF, 0xF81F, 0x8410};
    for (int i = 0; i < 8; i++) g()->fillRect(i * 30, 0, 30, 120, c[i]);
    for (int x = 0; x < 240; x++) { uint8_t v = x * 255 / 239; g()->drawFastVLine(x, 120, 120, rgb(v, v, v)); }
    g()->drawCircle(120, 120, 119, WHITE);
    g()->fillTriangle(120, 6, 110, 24, 130, 24, WHITE);
    text("TOP", 30, 2, BLACK);
    text("R G B W Y C M", 92, 2, BLACK);
    text("CUBITCH", 150, 3, RED);
    text("BOTTOM", 200, 2, WHITE);
    flush();
  }
 private:
  // Centred text in the built-in 6x8 font scaled by 'size'. With bg the old text is overwritten.
  void text(const char *s, int y, uint8_t size, uint16_t fg, int32_t bg = -1) {
    g()->setTextSize(size);
    if (bg >= 0) g()->setTextColor(fg, (uint16_t)bg);
    else g()->setTextColor(fg);
    g()->setCursor((240 - (int)strlen(s) * 6 * size) / 2, y);
    g()->print(s);
  }
  // One segment of the progress ring; segment 0 starts at 12 o'clock, clockwise.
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
  void cloud(int x, int y, uint16_t c) {
    g()->fillCircle(x - 12, y + 4, 10, c);
    g()->fillCircle(x + 2, y - 4, 14, c);
    g()->fillCircle(x + 16, y + 5, 9, c);
    g()->fillRoundRect(x - 20, y + 4, 44, 11, 5, c);
  }
  void icon(int code, int x, int y) {
    if (code == 0) {  // sun
      g()->fillCircle(x, y, 14, YELLOW);
      for (int k = 0; k < 8; k++) {
        float a = k * PI / 4;
        g()->drawLine(x + 19 * cosf(a), y + 19 * sinf(a), x + 26 * cosf(a), y + 26 * sinf(a), YELLOW);
      }
      return;
    }
    if (code <= 2) { g()->fillCircle(x + 10, y - 10, 11, YELLOW); cloud(x - 2, y + 2, WHITE); return; }
    bool rain = (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
    bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
    cloud(x, y - 6, code >= 95 ? GREY : WHITE);
    if (code == 45 || code == 48)
      for (int k = 0; k < 3; k++) g()->drawFastHLine(x - 20, y + 14 + k * 6, 42, GREY);
    if (rain)
      for (int k = 0; k < 4; k++) g()->drawLine(x - 14 + k * 10, y + 14, x - 18 + k * 10, y + 24, BLUE);
    if (snow)
      for (int k = 0; k < 4; k++) g()->fillCircle(x - 15 + k * 10, y + 16 + (k & 1) * 7, 2, WHITE);
    if (code >= 95) {
      g()->fillTriangle(x, y + 10, x + 8, y + 10, x - 2, y + 22, YELLOW);
      g()->fillTriangle(x + 4, y + 18, x - 4, y + 18, x + 2, y + 30, YELLOW);
    }
  }
};
