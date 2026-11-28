// UI on the round 240x240 GC9A01. Draws directly (no framebuffer: PSRAM is off), repainting only
// what changed. The app calls one show*() per loop pass; each keeps a small cache of what is on screen.
#pragma once
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include "Config.h"
#include "Pomodoro.h"
#include "Weather.h"

class Ui {
 public:
  enum Screen : uint8_t { NONE, WEATHER, TIMER, DONE, SLEEP, MESSAGE };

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

  void showMessage(const char *l1, const char *l2 = "", uint16_t color = WHITE) {
    enter(MESSAGE);
    g()->fillScreen(BLACK);
    text(l1, 100, 3, color);
    text(l2, 140, 2, GREY);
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

  void showTimer(const Pomodoro &p) {
    const int SEGS = 120;
    bool full = screen != TIMER;
    uint16_t color = p.totalSeconds() <= 600 ? GREEN : RED;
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
    if (p.state() != cState) {
      cState = p.state();
      text(p.state() == Pomodoro::PAUSED ? " PAUSED " : "  FOCUS ", 160, 2, color, BLACK);
    }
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
  int cSegs = 0, cMinute = -1;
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
    if (canvas && dirty) tft.drawRGBBitmap(0, 0, canvas->getBuffer(), 240, 240);
    dirty = false;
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
