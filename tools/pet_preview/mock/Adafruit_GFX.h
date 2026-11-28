// Host stand-in for Adafruit_GFX: a 240x240 RGB565 canvas with the primitives Festive.h and Pet.h use.
#pragma once
#include "Arduino.h"
#include <cstdlib>

class Adafruit_GFX {
 public:
  uint16_t buf[240 * 240] = {0};
  void drawPixel(int x, int y, uint16_t c) { if (x >= 0 && y >= 0 && x < 240 && y < 240) buf[y * 240 + x] = c; }
  void drawFastHLine(int x, int y, int w, uint16_t c) { for (int i = 0; i < w; i++) drawPixel(x + i, y, c); }
  void drawFastVLine(int x, int y, int h, uint16_t c) { for (int i = 0; i < h; i++) drawPixel(x, y + i, c); }
  void fillRect(int x, int y, int w, int h, uint16_t c) { for (int j = 0; j < h; j++) drawFastHLine(x, y + j, w, c); }
  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) {
    int n = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
    for (int i = 0; i <= n; i++) drawPixel(x0 + (n ? (x1 - x0) * i / n : 0), y0 + (n ? (y1 - y0) * i / n : 0), c);
  }
  void fillScreen(uint16_t c) { fillRect(0, 0, 240, 240, c); }
  void fillCircle(int cx, int cy, int r, uint16_t c) {
    for (int dy = -r; dy <= r; dy++) { int dx = (int)std::sqrt((double)r * r - dy * dy); drawFastHLine(cx - dx, cy + dy, 2 * dx + 1, c); }
  }
  void drawCircle(int cx, int cy, int r, uint16_t c) {
    for (int a = 0; a < 360; a++) drawPixel(cx + (int)lround(r * cos(a * M_PI / 180)), cy + (int)lround(r * sin(a * M_PI / 180)), c);
  }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    int miny = std::min({y0, y1, y2}), maxy = std::max({y0, y1, y2});
    for (int y = miny; y <= maxy; y++) {
      double xs[3]; int n = 0;
      int P[3][2] = {{x0, y0}, {x1, y1}, {x2, y2}};
      for (int i = 0; i < 3; i++) {
        int *a = P[i], *b = P[(i + 1) % 3];
        if (a[1] == b[1]) { if (y == a[1]) { xs[n++ % 3] = a[0]; if (n < 3) xs[n++] = b[0]; } continue; }
        if ((y >= std::min(a[1], b[1])) && (y <= std::max(a[1], b[1])) && n < 3) xs[n++] = a[0] + (double)(y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
      }
      if (!n) continue;
      double lo = *std::min_element(xs, xs + n), hi = *std::max_element(xs, xs + n);
      drawFastHLine((int)lround(lo), y, (int)lround(hi) - (int)lround(lo) + 1, c);
    }
  }
};
