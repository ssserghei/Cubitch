// New Year intro: a Christmas tree scene for the round 240x240 screen and "Jingle Bells" (J. Pierpont, 1857,
// public domain) as a music-box melody with an oom-pah bass and a sleigh-bell tick on the off-beats.
//
// No I/O here: Xmas::draw() paints one frame onto any Adafruit_GFX target (the UI frame buffer, or a canvas in the
// host preview tools/xmas_preview), and Xmas::Song hands out notes that the app queues in Sound.
#pragma once
#include <Adafruit_GFX.h>
#include <math.h>
#include "FontU.h"

namespace Xmas {

// ---------------------------------------------------------------- music
struct Step { uint8_t midi, len; };  // midi 0 = rest; len in eighths
constexpr uint16_t EIGHTH_MS = 160;  // quarter = 187 bpm
constexpr uint32_t MUSIC_AT = 1200;  // the melody starts this long after the scene
constexpr uint32_t HOLD_MS = 3500;   // the picture stays this long after the last note

// C major. G4 = 67, C5 = 72, E5 = 76, G5 = 79.
static const Step CHORUS[] = {
  {76, 2}, {76, 2}, {76, 4}, {76, 2}, {76, 2}, {76, 4}, {76, 2}, {79, 2}, {72, 3}, {74, 1}, {76, 8},
  {77, 2}, {77, 2}, {77, 3}, {77, 1}, {77, 2}, {76, 2}, {76, 2}, {76, 1}, {76, 1}, {76, 2}, {74, 2}, {74, 2}, {76, 2}, {74, 4}, {79, 4},
  {76, 2}, {76, 2}, {76, 4}, {76, 2}, {76, 2}, {76, 4}, {76, 2}, {79, 2}, {72, 3}, {74, 1}, {76, 8},
  {77, 2}, {77, 2}, {77, 2}, {77, 2}, {77, 2}, {76, 2}, {76, 2}, {76, 1}, {76, 1}, {79, 2}, {79, 2}, {77, 2}, {74, 2}, {72, 8}};
static const uint8_t CHORUS_BASS[16] = {48, 48, 48, 48, 41, 48, 50, 43, 48, 48, 48, 48, 41, 48, 43, 48};  // root per bar
static const Step VERSE[] = {
  {67, 2}, {76, 2}, {74, 2}, {72, 2}, {67, 6}, {67, 1}, {67, 1}, {67, 2}, {76, 2}, {74, 2}, {72, 2}, {69, 8},
  {69, 2}, {77, 2}, {76, 2}, {74, 2}, {71, 8}, {79, 2}, {79, 2}, {77, 2}, {74, 2}, {76, 8},
  {67, 2}, {76, 2}, {74, 2}, {72, 2}, {67, 8}, {67, 2}, {76, 2}, {74, 2}, {72, 2}, {69, 6}, {69, 2},
  {69, 2}, {77, 2}, {76, 2}, {74, 2}, {79, 2}, {79, 2}, {79, 2}, {79, 2}, {81, 2}, {79, 2}, {77, 2}, {74, 2}, {72, 4}, {79, 4}};
static const uint8_t VERSE_BASS[16] = {48, 48, 48, 41, 38, 43, 43, 48, 48, 48, 48, 41, 38, 43, 43, 48};

struct Section { const Step *steps; uint8_t count; const uint8_t *bass; };
static const Section SONG[] = {{CHORUS, sizeof CHORUS / sizeof CHORUS[0], CHORUS_BASS},
                               {VERSE, sizeof VERSE / sizeof VERSE[0], VERSE_BASS},
                               {CHORUS, sizeof CHORUS / sizeof CHORUS[0], CHORUS_BASS}};
constexpr int SECTIONS = sizeof SONG / sizeof SONG[0];
constexpr uint32_t BAR_MS = 8UL * EIGHTH_MS;
constexpr uint32_t SONG_MS = SECTIONS * 16 * BAR_MS;                  // every section is 16 bars
constexpr uint32_t FINALE_AT = MUSIC_AT + 2 * 16 * BAR_MS;            // fireworks over the last chorus
constexpr uint32_t TOTAL_MS = MUSIC_AT + SONG_MS + HOLD_MS;

static inline uint16_t hz(uint8_t midi) { return midi ? (uint16_t)lroundf(440.0f * powf(2.0f, (midi - 69) / 12.0f)) : 0; }

// Timbre bits for Sound::Note::timbre.
constexpr uint8_t TIMBRE_BELL = 1, TIMBRE_JINGLE = 2;

class Song {
 public:
  void reset() { sec = idx = 0; pos = 0; }
  bool finished() const { return sec >= SECTIONS; }
  // Next note: melody, bass (on the beats: root on 1 and 3, fifth on 2 and 4), timbre bits.
  bool next(uint16_t &melody, uint16_t &ms, uint16_t &bass, uint8_t &timbre) {
    if (finished()) return false;
    const Section &s = SONG[sec];
    const Step &st = s.steps[idx];
    int bar = pos / 8, beat = pos / 2 % 4;
    bool onBeat = pos % 2 == 0;
    melody = hz(st.midi);
    ms = st.len * EIGHTH_MS;
    bass = onBeat ? hz(s.bass[bar & 15] + (beat & 1 ? 7 : 0)) : 0;
    timbre = TIMBRE_BELL | (onBeat && (beat & 1) ? TIMBRE_JINGLE : 0);
    pos += st.len;
    if (++idx >= s.count) { idx = 0; pos = 0; sec++; }
    return true;
  }

 private:
  int sec = 0, idx = 0;
  uint16_t pos = 0;
};

// ---------------------------------------------------------------- picture
static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static inline uint16_t mix(uint16_t a, uint16_t b, int k) {
  if (k <= 0) return a;
  if (k >= 255) return b;
  int r = (a >> 11) + (((b >> 11) - (a >> 11)) * k) / 255;
  int g = (a >> 5 & 63) + (((b >> 5 & 63) - (a >> 5 & 63)) * k) / 255;
  int bl = (a & 31) + (((b & 31) - (a & 31)) * k) / 255;
  return r << 11 | g << 5 | bl;
}
static inline float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static inline float easeOut(float x) { x = clamp01(x); return 1 - (1 - x) * (1 - x) * (1 - x); }
static inline float easeBack(float x) {  // overshoots a little: things pop into place
  x = clamp01(x);
  const float c = 1.9f;
  return 1 + (c + 1) * powf(x - 1, 3) + c * powf(x - 1, 2);
}
static inline uint32_t hash(uint32_t i) {
  i ^= i >> 16; i *= 0x7feb352d; i ^= i >> 15; i *= 0x846ca68b; i ^= i >> 16;
  return i;
}

// UTF-8 text in the FontU fonts.
static inline uint16_t codepoint(const char *&p) {
  uint8_t c = *p++;
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && *p) return (c & 0x1F) << 6 | (*p++ & 0x3F);
  if ((c & 0xF0) == 0xE0 && p[0] && p[1]) { uint16_t r = (c & 0x0F) << 12 | (p[0] & 0x3F) << 6 | (p[1] & 0x3F); p += 2; return r; }
  return '?';
}
static inline int glyph(const FontU &f, uint16_t cp) {
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (f.glyphs[mid].cp == cp) return mid;
    if (f.glyphs[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
  }
  return cp == '?' ? 0 : glyph(f, '?');
}
static inline int textWidth(const FontU &f, const char *s) {
  int w = 0;
  for (const char *p = s; *p;) w += f.glyphs[glyph(f, codepoint(p))].adv;
  return w;
}
static inline void text(Adafruit_GFX &g, const FontU &f, int x, int y, const char *s, uint16_t color) {
  for (const char *p = s; *p;) {
    int gi = glyph(f, codepoint(p));
    const uint32_t *rows = f.rows + gi * f.h;
    for (int r = 0; r < f.h; r++)
      for (uint32_t bits = rows[r], c = 0; bits; bits <<= 1, c++)
        if (bits & 0x80000000u) g.drawPixel(x + c, y + r, color);
    x += f.glyphs[gi].adv;
  }
}
// Centred text with a soft 1-pixel halo, so it reads on the snow and on the sky alike.
static inline void textCentered(Adafruit_GFX &g, const FontU &f, int y, const char *s, uint16_t ink, uint16_t halo, int maxWidth) {
  const FontU *ff = &f;
  if (textWidth(*ff, s) > maxWidth && ff == &FONT_BIG) ff = &FONT_MID;
  if (textWidth(*ff, s) > maxWidth && ff == &FONT_MID) ff = &FONT_SMALL;
  int x = 120 - textWidth(*ff, s) / 2;
  text(g, *ff, x - 1, y, s, halo);
  text(g, *ff, x + 1, y, s, halo);
  text(g, *ff, x, y - 1, s, halo);
  text(g, *ff, x, y + 1, s, halo);
  text(g, *ff, x, y, s, ink);
}

static void star(Adafruit_GFX &g, int cx, int cy, float r, float angle, uint16_t color) {
  float ri = r * 0.42f;
  for (int k = 0; k < 5; k++) {
    float a = angle + k * 2 * (float)M_PI / 5, al = a - (float)M_PI / 5, ar = a + (float)M_PI / 5;
    int ox = cx + (int)lroundf(r * sinf(a)), oy = cy - (int)lroundf(r * cosf(a));
    int lx = cx + (int)lroundf(ri * sinf(al)), ly = cy - (int)lroundf(ri * cosf(al));
    int rx = cx + (int)lroundf(ri * sinf(ar)), ry = cy - (int)lroundf(ri * cosf(ar));
    g.fillTriangle(cx, cy, lx, ly, ox, oy, color);
    g.fillTriangle(cx, cy, ox, oy, rx, ry, color);
  }
}

static void snow(Adafruit_GFX &g, uint32_t t, bool front) {
  const uint16_t FLAKE = rgb(235, 242, 255), FAINT = rgb(150, 165, 210);
  for (int i = front ? 0 : 30; i < (front ? 22 : 70); i++) {
    uint32_t h = hash(i * 7919 + 13);
    int speed = front ? 34 + h % 26 : 14 + h % 16;  // px per second; the near flakes fall faster
    int y = (int)((t * speed / 1000 + (h >> 8) % 260) % 260) - 10;
    int x = (int)((h >> 16) % 240) + (int)lroundf((front ? 9 : 5) * sinf(t / (600.0f + (h & 255)) + i));
    if (front) {
      int r = 1 + (h >> 4) % 2;
      g.fillCircle(x, y, r, FLAKE);
    } else g.drawPixel(x, y, (h & 1) ? FLAKE : FAINT);
  }
}

static void firework(Adafruit_GFX &g, uint32_t age, int cx, int cy, uint16_t color, uint16_t sky, uint32_t seed) {
  const uint32_t LIFE = 1500;
  if (age >= LIFE) return;
  float k = age / (float)LIFE, r = 46 * easeOut(k * 1.4f), sag = 26 * k * k;
  int fade = (int)(255 * k * k * k);
  for (int i = 0; i < 22; i++) {
    float a = i * 2 * (float)M_PI / 22 + (seed % 100) * 0.01f;
    float rr = r * (0.75f + 0.25f * ((hash(seed + i) & 255) / 255.0f));
    int x = cx + (int)(rr * cosf(a)), y = cy + (int)(rr * sinf(a) + sag);
    uint16_t c = mix(i % 3 ? color : 0xFFFF, sky, fade);
    g.fillCircle(x, y, k < 0.6f ? 2 : 1, c);
    for (int j = 1; j <= 3; j++) {  // a short trail towards the centre
      float f = 1 - 0.12f * j;
      g.drawPixel(cx + (int)(rr * f * cosf(a)), cy + (int)(rr * f * sinf(a) + sag * f), mix(c, sky, 60 + 50 * j));
    }
  }
  if (age < 160) g.fillCircle(cx, cy, 4 - age / 40, 0xFFFF);  // the flash
}

struct Light { int8_t row; int8_t col; };

// One frame. t = ms since the scene started (the tree grows in, then the star, lights, presents and the
// greeting appear); a scene that should show everything at once is drawn with t >= Xmas::FULL_MS.
// line1 / line2: the greeting (UTF-8). fireworks: bursts in the sky behind the tree.
constexpr uint32_t FULL_MS = 10500;
static void draw(Adafruit_GFX &g, uint32_t t, const char *line1, const char *line2, bool fireworks) {
  const int CX = 120, BASE = 166;  // tree centre line and the bottom of its lowest layer
  const uint16_t SKY_TOP = rgb(6, 10, 38), SKY_LOW = rgb(40, 28, 86);
  uint32_t beat = t >= MUSIC_AT ? (t - MUSIC_AT) / (2 * EIGHTH_MS) : 0;

  // sky, a soft glow near the horizon
  for (int y = 0; y < 240; y++) g.drawFastHLine(0, y, 240, mix(SKY_TOP, SKY_LOW, y * 255 / 180));
  // stars
  for (int i = 0; i < 26; i++) {
    uint32_t h = hash(i + 101);
    int x = 20 + h % 200, y = 14 + (h >> 8) % 130;
    int tw = (int)(127 + 127 * sinf(t / (300.0f + (h >> 20) % 500) + i));
    uint16_t c = mix(SKY_TOP, 0xFFFF, 60 + tw * 3 / 4);
    g.drawPixel(x, y, c);
    if (i % 5 == 0 && tw > 200) { g.drawPixel(x - 1, y, mix(SKY_TOP, c, 140)); g.drawPixel(x + 1, y, mix(SKY_TOP, c, 140));
                                  g.drawPixel(x, y - 1, mix(SKY_TOP, c, 140)); g.drawPixel(x, y + 1, mix(SKY_TOP, c, 140)); }
  }
  // moon
  const uint16_t MOON = rgb(250, 240, 200);
  g.fillCircle(184, 62, 22, mix(SKY_TOP, MOON, 40));
  g.fillCircle(184, 62, 17, MOON);
  g.fillCircle(178, 57, 3, rgb(226, 214, 170));
  g.fillCircle(190, 68, 4, rgb(226, 214, 170));
  g.fillCircle(186, 54, 2, rgb(226, 214, 170));

  if (fireworks) {
    static const uint16_t FW[] = {rgb(255, 80, 80), rgb(255, 210, 60), rgb(90, 200, 255), rgb(200, 110, 255), rgb(120, 255, 140)};
    const uint32_t EVERY = 700;
    for (int k = 0; k < 3; k++) {
      uint32_t n = t / EVERY - k;
      if ((int32_t)n < 0) continue;
      uint32_t h = hash(n * 31 + 7);
      bool left = h & 1;  // left of the tree, or right of it below the moon
      int x = left ? 46 + (h >> 4) % 34 : 166 + (h >> 4) % 28, y = left ? 40 + (h >> 12) % 56 : 104 + (h >> 12) % 22;
      firework(g, t - n * EVERY, x, y, FW[(h >> 20) % 5], mix(SKY_TOP, SKY_LOW, y * 255 / 180), h);
    }
  }
  snow(g, t, false);

  // snow drift
  const uint16_t SNOW = rgb(228, 236, 255), SNOW_SHADE = rgb(180, 196, 236);
  g.fillCircle(CX, 176 + 250, 252, SNOW_SHADE);
  g.fillCircle(CX + 8, 180 + 250, 252, SNOW);

  // tree: four layers, each a dark triangle with a lighter left half; it grows up from the trunk
  float grow = easeBack((t - 1800) / 2600.0f);
  if (t >= 1800) {
    const float H = 124 * grow, W = grow;
    const uint16_t DARK = rgb(16, 92, 46), LIGHT = rgb(38, 140, 66), TRUNK = rgb(110, 62, 30);
    g.fillRect(CX - 8, BASE - 2, 16, (int)(14 * clamp01(grow * 2)), TRUNK);
    static const float L[4][3] = {{0.48f, 1.00f, 64}, {0.28f, 0.78f, 52}, {0.12f, 0.56f, 40}, {0.00f, 0.33f, 26}};  // top, bottom, half width
    for (auto &l : L) {
      int top = BASE - (int)(H * (1 - l[0])), bot = BASE - (int)(H * (1 - l[1])), hw = (int)(l[2] * W);
      g.fillTriangle(CX, top, CX - hw, bot, CX + hw, bot, DARK);
      g.fillTriangle(CX, top, CX - hw, bot, CX, bot, LIGHT);
      // a frosty rim along the bottom of each layer
      for (int x = CX - hw + 2; x < CX + hw - 2; x += 3) g.drawPixel(x, bot - 1 - (x / 3 % 2), SNOW);
    }

    // garland lights, blinking on the beat
    if (t > 5600) {
      static const uint16_t BULB[] = {rgb(255, 60, 60), rgb(255, 214, 40), rgb(70, 170, 255), rgb(255, 90, 220), rgb(255, 140, 30), rgb(90, 255, 190)};
      int n = 0;
      for (int row = 0; row < 6; row++) {
        float fy = 0.22f + row * 0.135f;  // from the top of the tree
        float hw = 0;                     // half width of the tree at that height
        for (auto &l : L) if (fy >= l[0] && fy <= l[1]) hw = fmaxf(hw, l[2] * (fy - l[0]) / (l[1] - l[0]));
        int count = 2 + row;
        for (int c = 0; c < count; c++, n++) {
          if (t < 5600 + (uint32_t)n * 70) continue;  // switched on one by one
          float fx = (c + 0.5f) / count * 2 - 1;
          int x = CX + (int)(fx * (hw - 6) * W), y = BASE - (int)(H * (1 - fy)) + (int)(3 * fx * fx);
          bool on = ((n + beat) % 3) != 0;
          uint16_t col = BULB[(n + beat / 4) % 6];
          if (on) { g.fillCircle(x, y, 5, mix(DARK, col, 90)); g.fillCircle(x, y, 3, col); g.drawPixel(x - 1, y - 1, 0xFFFF); }
          else g.fillCircle(x, y, 2, mix(col, DARK, 150));
        }
      }
      // baubles
      static const int8_t B[][3] = {{-20, 44, 0}, {22, 66, 1}, {-8, 86, 2}, {30, 104, 0}, {-34, 112, 1}};
      static const uint16_t BC[] = {rgb(214, 30, 50), rgb(250, 196, 40), rgb(60, 120, 255)};
      for (int i = 0; i < 5; i++) {
        int x = CX + (int)(B[i][0] * W), y = BASE - (int)(H) + (int)(B[i][1] * grow);
        g.fillCircle(x, y, 5, BC[B[i][2]]);
        g.drawPixel(x - 2, y - 2, 0xFFFF);
        g.drawPixel(x - 1, y - 2, mix(BC[B[i][2]], 0xFFFF, 160));
      }
    }

    // star on top
    if (t > 4400) {
      int sy = BASE - (int)H - 4;
      float pop = easeBack((t - 4400) / 500.0f), pulse = 0.5f + 0.5f * sinf(t / 180.0f);
      const uint16_t GOLD = rgb(255, 214, 60);
      g.fillCircle(CX, sy, (int)(15 + 4 * pulse), mix(SKY_TOP, GOLD, 50));
      star(g, CX, sy, 13 * pop, t / 1400.0f, GOLD);
      star(g, CX, sy, 6 * pop, t / 1400.0f, rgb(255, 250, 210));
    }
  }

  // presents
  if (t > 7000) {
    float p = easeBack((t - 7000) / 450.0f);
    auto gift = [&](int x, int w, int h, uint16_t box, uint16_t ribbon) {
      int hh = (int)(h * p), y = 180 - hh;
      g.fillRect(x, y, w, hh, box);
      g.fillRect(x, y, w / 5, hh, mix(box, 0, 60));  // shaded side
      g.fillRect(x + w / 2 - 2, y, 4, hh, ribbon);
      g.fillRect(x, y + hh / 3, w, 3, ribbon);
      if (hh > 6) { g.fillCircle(x + w / 2 - 4, y - 2, 3, ribbon); g.fillCircle(x + w / 2 + 4, y - 2, 3, ribbon); }
    };
    gift(58, 30, 22, rgb(206, 28, 46), rgb(255, 214, 60));
    gift(152, 24, 28, rgb(40, 96, 220), rgb(240, 240, 255));
    gift(178, 18, 14, rgb(30, 160, 90), rgb(255, 90, 90));
  }

  snow(g, t, true);

  // greeting
  if (t > 8600) {
    int a = (int)(255 * clamp01((t - 8600) / 900.0f));
    const uint16_t INK = rgb(186, 16, 40), INK2 = rgb(20, 70, 150);
    if (line1 && *line1) textCentered(g, FONT_MID, 183, line1, mix(SNOW, INK, a), mix(SNOW, 0xFFFF, a), 176);
    if (line2 && *line2) textCentered(g, FONT_MID, 204, line2, mix(SNOW, INK2, a), SNOW, 128);
  }
}

}  // namespace Xmas
