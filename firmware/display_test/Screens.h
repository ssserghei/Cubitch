// Pictures of the display test. No I/O here: every function paints one 240x240 frame onto an Adafruit_GFX target
// (the frame buffer on the cube, a plain array in tools/display_test_preview).
#pragma once
#include <Adafruit_GFX.h>
#include <math.h>
#include "FontU.h"
#include "Festive.h"
#include "Wordmark.h"
#include "Photo.h"

namespace Screens {

using Xmas::mix;
using Xmas::rgb;
constexpr uint16_t BLACK = 0x0000, WHITE = 0xFFFF, RED = 0xF800, GREEN = 0x07E0, BLUE = 0x001F, YELLOW = 0xFFE0, CYAN = 0x07FF, MAGENTA = 0xF81F;

static inline void centered(Adafruit_GFX &g, const FontU &f, int y, const char *s, uint16_t c) {
  Xmas::text(g, f, 120 - Xmas::textWidth(f, s) / 2, y, s, c);
}
static void mask(Adafruit_GFX &g, const Mask4 &m, int x, int y, uint16_t ink, uint16_t paper) {
  for (int r = 0; r < m.h; r++)
    for (int c = 0; c < m.w; c++) {
      uint8_t b = m.px[(r * m.w + c) / 2], a = c & 1 ? b & 15 : b >> 4;
      if (a) g.drawPixel(x + c, y + r, mix(paper, ink, a * 17));
    }
}

// ---------------------------------------------------------------- youtone: "play with music"
// The logo is two reels, a window and four keys. After a still second the tune starts: every note presses its key.
constexpr uint32_t YT_STILL_MS = 1200, YT_STEP_MS = 200, YT_STEPS = 64;
constexpr uint32_t YT_MS = YT_STILL_MS + YT_STEPS * YT_STEP_MS + 800;
static const uint8_t YT_MIDI[4] = {72, 76, 79, 81};  // keys left to right: C5 E5 G5 A5
static const int8_t YT_TUNE[32] = {0, 1, 2, -1, 3, 2, 1, 2, 0, 2, 3, -1, 2, 1, 0, -1, 1, 2, 3, 2, 1, -1, 0, 1, 2, 3, 2, 1, 0, 1, 0, -1};
static const uint8_t YT_BASS[8] = {48, 48, 45, 45, 41, 41, 43, 43};  // one per half bar: C Am F G
// Note number 'step': melody and bass in Hz (0 = silent).
static inline void youtoneNote(int step, uint16_t &melody, uint16_t &bass) {
  int k = YT_TUNE[step & 31];
  melody = k < 0 ? 0 : Xmas::hz(YT_MIDI[k]);
  bass = step & 1 ? 0 : Xmas::hz(YT_BASS[step / 4 & 7] + (step & 2 ? 7 : 0));
}

static void reel(Adafruit_GFX &g, float cx, float cy, float ro, float ri, float angle, bool dots, uint16_t paper) {
  const float dr = (ro + ri) / 2;
  for (int y = (int)(cy - ro) - 1; y <= (int)(cy + ro) + 1; y++)
    for (int x = (int)(cx - ro) - 1; x <= (int)(cx + ro) + 1; x++) {
      float d = hypotf(x - cx, y - cy);
      float a = Xmas::clamp01(ro + 0.5f - d) * Xmas::clamp01(d - ri + 0.5f);  // anti-aliased ring
      if (a <= 0) continue;
      if (dots)  // three holes show that the reel turns
        for (int k = 0; k < 3; k++) {
          float h = angle + k * 2.0944f;
          a *= Xmas::clamp01(hypotf(x - cx - dr * cosf(h), y - cy - dr * sinf(h)) - 2.6f);
        }
      g.drawPixel(x, y, mix(paper, BLACK, (int)(a * 255)));
    }
}

static void youtone(Adafruit_GFX &g, uint32_t t) {
  static const uint16_t KEY[4] = {rgb(255, 70, 90), rgb(255, 176, 0), rgb(0, 178, 120), rgb(40, 110, 255)};
  constexpr float S = 200.0f / 356.0f;  // logo units -> pixels: the logo is 356 wide
  const int X0 = 20, Y0 = 48;
  g.fillScreen(WHITE);
  const bool run = t >= YT_STILL_MS && t < YT_STILL_MS + YT_STEPS * YT_STEP_MS;
  const uint32_t pt = run ? t - YT_STILL_MS : 0, step = pt / YT_STEP_MS, in = pt % YT_STEP_MS;
  const int hit = run ? YT_TUNE[step & 31] : -1;
  const float turn = pt / 420.0f;
  reel(g, X0 + 58.5f * S, Y0 + 58.5f * S, 58.5f * S, 24 * S, turn, run, WHITE);
  reel(g, X0 + 297.5f * S, Y0 + 58.5f * S, 58.5f * S, 24 * S, turn, run, WHITE);
  // window between the reels, a small level meter while playing
  const int wx = X0 + (int)(145 * S), wy = Y0 + (int)(31 * S), ww = (int)(69 * S), wh = (int)(58 * S);
  g.fillRect(wx, wy, ww, wh, BLACK);
  if (run)
    for (int i = 0; i < 5; i++) {
      float v = 0.25f + 0.75f * fabsf(sinf(pt / 170.0f + i * 1.3f)) * (hit < 0 ? 0.35f : 1.0f - 0.5f * in / YT_STEP_MS);
      int h = 2 + (int)((wh - 10) * v);
      g.fillRect(wx + 5 + i * 6, wy + wh - 4 - h, 4, h, KEY[i & 3]);
    }
  // keys
  for (int k = 0; k < 4; k++) {
    int x = X0 + (int)((11.5f + 88 * k) * S), y = Y0 + (int)(135 * S), w = (int)(69 * S), h = (int)(58 * S);
    bool on = k == hit;
    int push = on ? 3 : 0;
    g.fillRect(x, y + push, w, h - push, on ? KEY[k] : BLACK);
  }
  mask(g, WORD_YOUTONE, 120 - WORD_YOUTONE.w / 2, 164, BLACK, WHITE);
  mask(g, WORD_PLAY, 120 - WORD_PLAY.w / 2, 206, rgb(90, 90, 90), WHITE);
}

// The device's own screen, as on the photo: song number, running time, and four tracks, one per key. The red
// playhead stands still, every note starts at it and slides to the left. Same tune as above; the still second at
// the start is the picture from the photo.
static void recorder(Adafruit_GFX &g, uint32_t t) {
  constexpr int HEAD = 120, LEFT = 24, RIGHT = 216, PITCH = 25, NOTE = 18, TOP = 159, GAP = 19;
  constexpr uint32_t CS0 = 2 * 6000 + 24 * 100 + 35;  // 2:24:35 = min:s:1/100
  const uint32_t end = YT_STEPS * YT_STEP_MS;
  const uint32_t pt = t < YT_STILL_MS ? 0 : min<uint32_t>(t - YT_STILL_MS, end);
  const bool run = t >= YT_STILL_MS && pt < end;
  const int step = pt / YT_STEP_MS, last = run ? step : pt ? YT_STEPS - 1 : -1;
  g.fillScreen(BLACK);

  // song number in a rounded box
  const uint16_t GREY = rgb(150, 150, 150);
  g.drawFastHLine(18, 10, 21, GREY);
  g.drawFastHLine(18, 40, 21, GREY);
  g.drawFastVLine(15, 13, 25, GREY);
  g.drawFastVLine(41, 13, 25, GREY);
  for (int k = 0; k < 4; k++) {
    int sx = k & 1 ? 1 : -1, sy = k & 2 ? 1 : -1;
    g.drawPixel(28 + sx * 11, 25 + sy * 14, GREY);
    g.drawPixel(28 + sx * 12, 25 + sy * 13, GREY);
  }
  Xmas::text(g, FONT_BIG, 28 - Xmas::textWidth(FONT_BIG, "3") / 2, 14, "3", WHITE);
  char b[16];
  const uint32_t cs = CS0 + pt / 10;
  snprintf(b, sizeof b, "%u:%02u:%02u", (unsigned)(cs / 6000), (unsigned)(cs / 100 % 60), (unsigned)(cs % 100));
  Xmas::text(g, FONT_BIG, 120 - Xmas::textWidth(FONT_BIG, "0:00:00") / 2, 14, b, WHITE);  // fixed left edge

  // tracks: the highest key on top, the one that plays is lit
  const int playing = last < 0 ? 1 : YT_TUNE[last & 31];
  for (int k = 0; k < 4; k++) g.drawFastHLine(LEFT, TOP + (3 - k) * GAP, RIGHT - LEFT, k == playing ? rgb(170, 170, 170) : rgb(44, 44, 44));
  auto note = [&](int key, int x) {  // x = left edge; cut at the ends of the track and at the playhead
    int x0 = max(x, LEFT), x1 = min(x + NOTE, HEAD);
    if (key >= 0 && x1 > x0) g.fillRect(x0, TOP + (3 - key) * GAP - 3, x1 - x0, 7, WHITE);
  };
  const int shift = pt * PITCH / YT_STEP_MS;
  for (int k = 0; k < 4; k++) note(k, HEAD - 30 - (3 - k) * PITCH - shift);  // the four notes of the photo
  for (int n = last; n >= 0 && n > last - 5; n--) note(YT_TUNE[n & 31], HEAD - (shift - n * PITCH));

  // playhead: the halo swells with every note
  const uint16_t INK = rgb(255, 84, 92);
  float swell = run && playing >= 0 ? 1 - (pt % YT_STEP_MS) / (float)YT_STEP_MS : 0;
  g.fillCircle(HEAD, 108, 19 + (int)(6 * swell), mix(BLACK, INK, 44 + (int)(50 * swell)));
  g.drawFastVLine(HEAD, 108, 130, rgb(200, 66, 72));
  g.fillCircle(HEAD, 108, 5, INK);
}

static void photo(Adafruit_GFX &g) {
  for (int y = 0; y < 240; y++)
    for (int x = 0; x < 240; x++) g.drawPixel(x, y, PHOTO[y * 240 + x]);
}

// ---------------------------------------------------------------- tests
static void frame(Adafruit_GFX &g, int x, int y, int w, int h, uint16_t c) {
  g.drawFastHLine(x, y, w, c);
  g.drawFastHLine(x, y + h - 1, w, c);
  g.drawFastVLine(x, y, h, c);
  g.drawFastVLine(x + w - 1, y, h, c);
}

// The outermost pixels: a missing side means a wrong RAM offset. Each side has its own colour, so a cut or
// shifted picture shows at once which way it moved.
static void geometry(Adafruit_GFX &g, const char *panel, int rotation) {
  g.fillScreen(BLACK);
  for (int i = 30; i < 240; i += 30) {
    g.drawFastHLine(0, i, 240, rgb(40, 40, 40));
    g.drawFastVLine(i, 0, 240, rgb(40, 40, 40));
  }
  g.drawCircle(120, 120, 119, rgb(90, 90, 90));
  g.drawFastHLine(0, 0, 240, RED);
  g.drawFastVLine(239, 0, 240, GREEN);
  g.drawFastHLine(0, 239, 240, rgb(80, 120, 255));
  g.drawFastVLine(0, 0, 240, YELLOW);
  static const uint16_t C[4] = {RED, GREEN, rgb(80, 120, 255), YELLOW};
  for (int k = 0; k < 4; k++) g.fillRect(k == 0 || k == 3 ? 4 : 224, k < 2 ? 4 : 224, 12, 12, C[k]);
  g.fillTriangle(120, 14, 106, 38, 134, 38, RED);
  centered(g, FONT_MID, 44, "ВЕРХ", RED);
  char b[32];
  centered(g, FONT_BIG, 92, panel, WHITE);
  snprintf(b, sizeof b, "240 x 240, rot %d", rotation);
  centered(g, FONT_SMALL, 122, b, CYAN);
  centered(g, FONT_SMALL, 146, "Рамка видна со", rgb(200, 200, 200));
  centered(g, FONT_SMALL, 162, "всех 4 сторон?", rgb(200, 200, 200));
  centered(g, FONT_MID, 204, "НИЗ", rgb(80, 120, 255));
}

// Full-screen colours: channel order, inversion, dead pixels. The name goes away after a moment.
constexpr uint32_t SOLID_MS = 2000;
constexpr int SOLIDS = 5;
static void solid(Adafruit_GFX &g, uint32_t t) {
  static const uint16_t C[SOLIDS] = {RED, GREEN, BLUE, WHITE, BLACK};
  static const char *const N[SOLIDS] = {"КРАСНЫЙ", "ЗЕЛЁНЫЙ", "СИНИЙ", "БЕЛЫЙ", "ЧЁРНЫЙ"};
  int i = t / SOLID_MS % SOLIDS;
  g.fillScreen(C[i]);
  if (t % SOLID_MS < 900) centered(g, FONT_BIG, 108, N[i], i == 1 || i == 3 ? BLACK : WHITE);
}

static void bars(Adafruit_GFX &g) {
  static const uint16_t C[8] = {WHITE, YELLOW, CYAN, GREEN, MAGENTA, RED, BLUE, BLACK};
  for (int i = 0; i < 8; i++) g.fillRect(i * 30, 0, 30, 96, C[i]);
  for (int x = 0; x < 240; x++) {
    uint8_t v = x * 255 / 239;
    g.drawFastVLine(x, 96, 36, rgb(v, 0, 0));
    g.drawFastVLine(x, 132, 36, rgb(0, v, 0));
    g.drawFastVLine(x, 168, 36, rgb(0, 0, v));
    g.drawFastVLine(x, 204, 36, rgb(v, v, v));
  }
}

// One-pixel patterns: a noisy clock line or a speed that is too high shows here first.
static void fine(Adafruit_GFX &g) {
  for (int y = 0; y < 120; y++)
    for (int x = 0; x < 240; x++) g.drawPixel(x, y, (x < 120 ? (x ^ y) & 1 : x & 1) ? WHITE : BLACK);
  for (int y = 120; y < 240; y++)
    for (int x = 0; x < 120; x++) g.drawPixel(x, y, y & 1 ? WHITE : BLACK);
  g.fillRect(120, 120, 120, 120, BLACK);
  Xmas::text(g, FONT_SMALL, 130, 130, "Съешь ещё", WHITE);
  Xmas::text(g, FONT_SMALL, 130, 148, "этих мягких", GREEN);
  Xmas::text(g, FONT_MID, 130, 170, "булочек", YELLOW);
  Xmas::text(g, FONT_BIG, 130, 194, "0123", CYAN);
}

static void motion(Adafruit_GFX &g, uint32_t t, float fps) {
  static const uint16_t C[4] = {rgb(255, 70, 90), rgb(255, 176, 0), rgb(0, 200, 130), rgb(60, 130, 255)};
  g.fillScreen(rgb(8, 10, 24));
  int bx = t / 8 % 280 - 40;
  g.fillRect(bx, 0, 20, 240, rgb(30, 36, 70));  // a moving edge: tearing breaks it into steps
  for (int i = 0; i < 4; i++) {
    int r = 12 + i * 4, span = 240 - 2 * r;
    int px = t * (90 + i * 37) / 1000 % (2 * span), py = t * (130 - i * 23) / 1000 % (2 * span);
    g.fillCircle(r + (px < span ? px : 2 * span - px), r + (py < span ? py : 2 * span - py), r, C[i]);
  }
  char b[24];
  snprintf(b, sizeof b, "%.0f кадр/с", fps);
  centered(g, FONT_BIG, 108, b, WHITE);
}

static void brightness(Adafruit_GFX &g, int pct) {
  g.fillScreen(WHITE);
  centered(g, FONT_BIG, 70, "ПОДСВЕТКА", BLACK);
  g.fillRect(40, 112, 160, 22, BLACK);
  g.fillRect(43, 115, 154, 16, WHITE);
  g.fillRect(43, 115, 154 * pct / 100, 16, rgb(255, 150, 0));
  char b[8];
  snprintf(b, sizeof b, "%d%%", pct);
  centered(g, FONT_BIG, 148, b, BLACK);
}

// ---------------------------------------------------------------- holidays
// The scene of Festive.h, plus a light garland along the top edge that fills the corners of the square panel.
static void holiday(Adafruit_GFX &g, uint32_t t, bool square) {
  constexpr uint32_t SWAP_MS = 8000;  // the two greetings take turns
  uint32_t n = t < 8600 ? 0 : (t - 8600) / SWAP_MS;
  if (n & 1) Xmas::draw(g, t, "С Новым годом!", "2027", t >= Xmas::FINALE_AT);
  else Xmas::draw(g, t, "С Рождеством!", "Мира и добра!", t >= Xmas::FINALE_AT);
  if (!square) return;
  static const uint16_t BULB[] = {rgb(255, 60, 60), rgb(255, 214, 40), rgb(70, 170, 255), rgb(255, 90, 220), rgb(90, 255, 190)};
  uint32_t beat = t / (2 * Xmas::EIGHTH_MS);
  for (int x = 0, prev = 4; x < 240; x++) {  // three swags of wire
    float u = (x % 80) / 80.0f;
    int y = 4 + (int)lroundf(48 * u * (1 - u));
    g.drawFastVLine(x, min(y, prev), abs(y - prev) + 1, rgb(20, 80, 50));
    prev = y;
  }
  for (int i = 0; i < 12; i++) {
    float u = (i % 4 + 0.5f) / 4;
    int x = 10 + i * 20, y = 8 + (int)lroundf(48 * u * (1 - u));
    uint16_t c = BULB[i % 5];
    if ((i + beat) % 3) { g.fillCircle(x, y, 5, mix(rgb(6, 10, 38), c, 80)); g.fillCircle(x, y, 3, c); g.drawPixel(x - 1, y - 1, WHITE); }
    else g.fillCircle(x, y, 2, mix(c, 0, 150));
  }
}

}  // namespace Screens
