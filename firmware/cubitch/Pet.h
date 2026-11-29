// Tamagotchi: the pixel creature from the Claude screen lives on the cube and feeds on your work.
//   + finished focus timer: a full meal (eaten on the DONE screen), joy, experience
//   + break taken:          joy                      + Claude Code task done: a cookie for later
//   + shake on its screen:  petting (hearts)         + button on its screen: give a cookie
//   - hunger and joy fade with the hours; a weekday without a single focus timer makes it sad;
//     three focus timers without a break make it tired.
// It hatches from an egg with the first focus timer and grows with experience (baby, kid, adult, sage).
// Day streaks unlock hats: bow 2 days, cap 3, party hat 5, top hat 7, crown 14 (Santa hat in the holidays).
// State in NVS namespace "pet". PetArt draws with plain Adafruit_GFX primitives only (host previews, demo).
#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#if !defined(PET_NO_NVS) && !defined(PET_ART_ONLY)
#include <Preferences.h>
#endif

namespace PetArt {
enum Stage : uint8_t { EGG, BABY, KID, ADULT, SAGE };
enum Mood : uint8_t { HAPPY, OK, HUNGRY, TIRED, SAD, SLEEPING, EATING, LOVED, STARVING };
enum Hat : uint8_t { HAT_NONE, HAT_BOW, HAT_CAP, HAT_PARTY, HAT_TOP, HAT_CROWN, HAT_SANTA, HAT_COUNT };

struct View {
  Stage stage = KID;
  Mood mood = OK;
  Hat hat = HAT_NONE;
  uint8_t food = 70, joy = 70, snacks = 0;  // 0..100, cookies in the pantry
  int8_t hatch = 0;  // egg: 0..3 cracks
};

static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static inline const char *hatName(uint8_t h) {
  static const char *n[] = {"none", "bow", "cap", "party", "top", "crown", "santa"};
  return h < HAT_COUNT ? n[h] : "?";
}
static inline const char *stageName(uint8_t s, bool ru) {
  static const char *RU[] = {"яйцо", "малыш", "подросток", "взрослый", "мудрец"}, *EN[] = {"egg", "baby", "kid", "adult", "sage"};
  return s <= SAGE ? (ru ? RU[s] : EN[s]) : "?";
}
static inline const char *moodName(uint8_t m) {
  static const char *n[] = {"happy", "ok", "hungry", "tired", "sad", "sleeping", "eating", "loved", "starving"};
  return m <= STARVING ? n[m] : "?";
}

static inline void tomato(Adafruit_GFX &g, int x, int y, int r) {
  g.fillCircle(x, y, r, rgb(236, 56, 44));
  g.fillCircle(x - r / 3, y - r / 3, r / 4 > 0 ? r / 4 : 1, rgb(255, 150, 130));
  g.fillRect(x - r / 2, y - r - 1, r, 2, rgb(60, 170, 60));
  g.fillRect(x - 1, y - r - 3, 2, 3, rgb(60, 170, 60));
}
static inline void heart(Adafruit_GFX &g, int x, int y, int s, uint16_t c) {
  g.fillCircle(x - s, y, s, c);
  g.fillCircle(x + s, y, s, c);
  g.fillTriangle(x - 2 * s, y + 1, x + 2 * s, y + 1, x, y + 2 * s + 2, c);
}
static inline void cookie(Adafruit_GFX &g, int x, int y, int r) {
  g.fillCircle(x, y, r, rgb(205, 150, 80));
  g.drawPixel(x - 2, y - 1, rgb(80, 45, 20)); g.drawPixel(x + 2, y + 1, rgb(80, 45, 20)); g.drawPixel(x, y + 2, rgb(80, 45, 20));
  g.drawPixel(x + 1, y - 2, rgb(80, 45, 20));
}
static inline void zee(Adafruit_GFX &g, int x, int y, int s, uint16_t c) {
  g.drawFastHLine(x, y, s, c);
  g.drawLine(x + s - 1, y, x, y + s - 1, c);
  g.drawFastHLine(x, y + s - 1, s, c);
}
static inline void bar(Adafruit_GFX &g, int x, int y, int w, int h, int pct, uint16_t c) {
  const uint16_t BG = rgb(40, 42, 48);
  g.fillRect(x, y, w, h, BG);
  int f = w * (pct < 0 ? 0 : pct > 100 ? 100 : pct) / 100;
  if (f) g.fillRect(x, y, f, h, pct < 25 ? rgb(240, 70, 60) : c);
}

// Draws the pet scene into the area between y = 62 and 206 (the text above and below is the caller's).
// t = ms, any running clock.
static inline void draw(Adafruit_GFX &g, const View &v, uint32_t t) {
  const uint16_t BLACK = 0, WHITE = 0xFFFF, INK = rgb(34, 18, 12), PINK = rgb(255, 120, 150), TEAR = rgb(90, 170, 255);
  g.fillRect(0, 60, 240, 148, BLACK);
  int phase = t / 200;
  const int FEET = 172;  // bottom of the feet

  // ---- egg ----
  if (v.stage == EGG) {
    int wob = ((t / 120) % 20) < 4 ? ((t / 120) % 2 ? 3 : -3) : 0;
    int cx = 120 + wob, cy = 128;
    const uint16_t SHELL = rgb(245, 236, 214), SPOT = rgb(222, 122, 86);
    for (int dy = -38; dy <= 38; dy++) {  // egg: wider at the bottom
      float k = dy / 38.0f, w = 30 * sqrtf(1 - k * k) * (1 + 0.12f * k);
      g.drawFastHLine(cx - (int)w + wob * (dy + 38) / 76 - wob, cy + dy, 2 * (int)w + 1, SHELL);
    }
    g.fillCircle(cx - 10, cy - 12, 6, SPOT);
    g.fillCircle(cx + 12, cy + 4, 5, SPOT);
    g.fillCircle(cx - 4, cy + 20, 4, SPOT);
    for (int c = 0; c < v.hatch && c < 3; c++) {  // cracks
      int y = cy - 8 + c * 10;
      for (int i = 0; i < 4; i++) g.drawLine(cx - 18 + i * 9, y + (i & 1) * 5, cx - 9 + i * 9, y + ((i + 1) & 1) * 5, INK);
    }
    g.fillRect(cx - 24, FEET - 4, 48, 3, rgb(40, 42, 48));  // shadow
    return;
  }

  // ---- the creature: 12 x 8 cells, like the Claude critter, bigger as it grows ----
  const int P = v.stage == BABY ? 5 : v.stage == KID ? 7 : v.stage == ADULT ? 8 : 9, W = 12;
  uint16_t FUR = rgb(222, 122, 86);
  if (v.mood == SAD) FUR = rgb(180, 120, 104);
  if (v.mood == STARVING) FUR = rgb(150, 132, 126);
  if (v.stage == SAGE) FUR = rgb(230, 150, 96);
  int dx = 0, dy = 0;
  bool stepA = (phase / 2) & 1;
  switch (v.mood) {
    case HAPPY: dy = (phase % 6) < 2 ? -P : 0; break;
    case LOVED: dy = (phase % 4) < 2 ? -P / 2 : 0; break;
    case EATING: dy = (phase & 1) ? 1 : 0; break;
    case OK: dx = ((phase / 5) & 1) ? 2 : -2; break;
    case SLEEPING: dy = ((t / 900) & 1) ? 1 : 0; break;
    case SAD: case STARVING: dy = P / 2; break;
    default: break;
  }
  const int X0 = 120 - W * P / 2 + dx, Y0 = FEET - 8 * P + dy;
  auto cell = [&](int cx, int cy, uint16_t c) { g.fillRect(X0 + cx * P, Y0 + cy * P, P, P, c); };
  // shadow (stays on the floor while it hops)
  g.fillRect(120 - 4 * P, FEET + 2, 8 * P, 3, rgb(40, 42, 48));
  static const char *const body[6] = {"..o......o..", "..oooooooo..", ".oooooooooo.", ".oooooooooo.", ".oooooooooo.", ".oooooooooo."};
  for (int y = 0; y < 6; y++)
    for (int x = 0; x < W; x++)
      if (body[y][x] == 'o') cell(x, y, FUR);
  if (v.stage == SAGE) { cell(4, 6, rgb(235, 235, 235)); cell(5, 6, rgb(235, 235, 235)); cell(6, 6, rgb(235, 235, 235)); cell(7, 6, rgb(235, 235, 235)); }  // beard
  // arms
  if (v.mood == LOVED || (v.mood == HAPPY && dy)) { cell(0, stepA ? 1 : 2, FUR); cell(11, stepA ? 2 : 1, FUR); }
  else if (v.mood == EATING) { cell(0, 4, FUR); cell(11, 4, FUR); cell(1, 5, FUR); cell(10, 5, FUR); }
  else { cell(0, 4, FUR); cell(11, 4, FUR); }
  // feet
  if (v.mood == OK && stepA) { cell(3, 6, FUR); cell(8, 6, FUR); cell(3, 7, FUR); cell(8, 7, FUR); }
  else { cell(2, 6, FUR); cell(9, 6, FUR); cell(1, 7, FUR); cell(2, 7, FUR); cell(9, 7, FUR); cell(10, 7, FUR); }
  // face
  const int L = 3, R = 8;
  auto smile = [&] { cell(4, 4, INK); cell(7, 4, INK); cell(5, 5, INK); cell(6, 5, INK); };
  switch (v.mood) {
    case HAPPY:
    case LOVED:
      for (int e : {L, R}) { cell(e, 2, INK); cell(e - 1, 3, INK); cell(e + 1, 3, INK); }
      cell(1, 4, PINK); cell(10, 4, PINK);
      smile();
      break;
    case EATING:
      for (int e : {L, R}) { cell(e - 1, 2, INK); cell(e, 2, INK); cell(e + 1, 2, INK); }  // eyes shut with joy
      if (phase & 1) { cell(5, 4, INK); cell(6, 4, INK); cell(5, 5, INK); cell(6, 5, INK); }  // chewing
      else { cell(5, 5, INK); cell(6, 5, INK); }
      break;
    case SLEEPING:
      for (int e : {L, R}) { cell(e - 1, 3, INK); cell(e, 3, INK); }
      cell(5, 5, INK);
      break;
    case TIRED:
      for (int e : {L, R}) { cell(e, 3, INK); cell(e + 1, 3, INK); }
      g.fillRect(X0 + (L - 1) * P, Y0 + 2 * P + P / 2, 3 * P, 2, rgb(150, 70, 50));  // heavy lids
      g.fillRect(X0 + (R - 1) * P, Y0 + 2 * P + P / 2, 3 * P, 2, rgb(150, 70, 50));
      cell(5, 5, INK); cell(6, 5, INK);
      {  // sweat drop
        int d = (phase / 2) % 6;
        g.fillCircle(X0 + 11 * P, Y0 + P + d * 2, P / 2 + 1, TEAR);
      }
      break;
    case SAD:
    case STARVING:
      for (int e : {L, R}) { cell(e, 3, INK); }
      cell(L - 1, 2, INK); cell(R + 1, 2, INK);  // sad brows
      cell(5, 4, INK); cell(6, 4, INK); cell(4, 5, INK); cell(7, 5, INK);  // frown
      if (phase % 6 < 4) g.fillRect(X0 + L * P + 1, Y0 + (4 + phase % 6 / 2) * P, P / 2 + 1, P - 1, TEAR);
      break;
    case HUNGRY:
      for (int e : {L, R}) { cell(e, 2, INK); cell(e, 3, INK); g.fillRect(X0 + e * P + 1, Y0 + 2 * P + 1, P / 3 + 1, P / 3 + 1, WHITE); }
      cell(5, 4, INK); cell(6, 4, INK); cell(5, 5, INK); cell(6, 5, INK);  // "o" mouth
      break;
    default:  // OK, with a blink now and then
      if (phase % 17 == 0) for (int e : {L, R}) cell(e, 3, INK);
      else for (int e : {L, R}) { cell(e, 2, INK); cell(e, 3, INK); g.fillRect(X0 + e * P + 1, Y0 + 2 * P + 1, P / 3 + 1, P / 3 + 1, WHITE); }
      cell(5, 5, INK); cell(6, 5, INK);
      break;
  }

  // ---- hat, on top of rows 0..1 ----
  auto hc = [&](int cx, int cy, uint16_t c) { cell(cx, cy, c); };
  const uint16_t RED = rgb(225, 40, 50), GOLD = rgb(250, 200, 40), BLUEC = rgb(40, 110, 230), DARKH = rgb(70, 70, 82), CREAM = rgb(245, 245, 240);
  switch (v.hat) {
    case HAT_BOW:
      hc(8, -1, RED); hc(10, -1, RED); hc(9, -1, rgb(255, 110, 120)); hc(8, 0, RED); hc(10, 0, RED);
      break;
    case HAT_CAP:
      for (int x = 3; x <= 8; x++) hc(x, 0, BLUEC);
      for (int x = 4; x <= 7; x++) hc(x, -1, BLUEC);
      for (int x = 9; x <= 11; x++) hc(x, 0, rgb(30, 80, 180));  // visor
      hc(5, -2, WHITE);
      break;
    case HAT_PARTY:
      for (int x = 3; x <= 8; x++) hc(x, 0, x & 1 ? rgb(170, 80, 230) : GOLD);
      for (int x = 4; x <= 7; x++) hc(x, -1, x & 1 ? GOLD : rgb(170, 80, 230));
      hc(5, -2, rgb(170, 80, 230)); hc(6, -2, GOLD);
      hc(5, -3, WHITE); hc(6, -3, WHITE);
      break;
    case HAT_TOP:
      for (int x = 2; x <= 9; x++) hc(x, 0, DARKH);
      for (int y = -4; y <= -1; y++) for (int x = 3; x <= 8; x++) hc(x, y, y == -1 ? RED : DARKH);
      g.drawFastVLine(X0 + 3 * P, Y0 - 4 * P, 3 * P, rgb(120, 120, 135));  // shine
      break;
    case HAT_CROWN:
      for (int x = 3; x <= 8; x++) hc(x, 0, GOLD);
      for (int x : {3, 5, 6, 8}) hc(x, -1, GOLD);
      hc(3, -2, GOLD); hc(8, -2, GOLD); hc(5, -2, GOLD); hc(6, -2, GOLD);
      hc(4, 0, RED); hc(7, 0, BLUEC);
      if ((phase % 10) == 0) g.fillRect(X0 + 8 * P + P / 2, Y0 - 3 * P, 2, 2, WHITE);  // glint
      break;
    case HAT_SANTA:
      for (int x = 2; x <= 9; x++) hc(x, 0, CREAM);
      for (int x = 3; x <= 8; x++) hc(x, -1, RED);
      for (int x = 5; x <= 9; x++) hc(x, -2, RED);
      hc(9, -3, RED); hc(10, -3, RED);
      hc(11, -2, CREAM);
      break;
    default: break;
  }
  if (v.stage == SAGE && phase % 8 < 4) {  // a little sparkle around the sage
    int sx = X0 - 2 * P + (phase % 3) * 3, sy = Y0 + P;
    g.drawFastHLine(sx - 3, sy, 7, GOLD); g.drawFastVLine(sx, sy - 3, 7, GOLD);
  }

  // ---- what is going on around it ----
  int topY = Y0 - (v.hat == HAT_TOP ? 5 : v.hat == HAT_NONE || v.hat == HAT_BOW ? 1 : 3) * P;
  if (v.mood == EATING) {  // a tomato gets smaller bite by bite
    int bite = (t / 500) % 4;
    int r = 11 - bite * 3;
    if (r > 0) tomato(g, X0 + 13 * P + 4, Y0 + 4 * P, r);
  } else if (v.mood == LOVED) {
    for (int i = 0; i < 3; i++) {
      int age = (t / 60 + i * 9) % 26;
      heart(g, 120 + (i - 1) * 34 + (age & 4 ? 2 : -2), topY - 4 - age * 2, 4, PINK);
    }
  } else if (v.mood == SLEEPING) {
    for (int i = 0; i < 3; i++) {
      int age = (t / 90 + i * 12) % 36;
      zee(g, X0 + 12 * P + age / 2, Y0 - age, 6 + i * 2, rgb(150, 170, 255));
    }
  } else if (v.mood == HUNGRY || v.mood == STARVING) {  // thinks of a tomato
    int bx = X0 + 12 * P + 16, by = topY - 4;
    if (by < 80) by = 80;
    g.fillCircle(X0 + 11 * P + 4, by + 22, 3, rgb(200, 200, 210));
    g.fillCircle(bx - 6, by + 12, 5, rgb(200, 200, 210));
    g.fillCircle(bx + 8, by - 6, 16, rgb(200, 200, 210));
    tomato(g, bx + 8, by - 5, 8);
  } else if (v.mood == TIRED) {  // wants a break: a little cup
    int bx = X0 - 26, by = Y0 + 3 * P;
    g.fillRect(bx, by, 14, 12, CREAM);
    g.drawCircle(bx + 16, by + 5, 3, CREAM);
    for (int i = 0; i < 2; i++) g.drawFastVLine(bx + 4 + i * 5, by - 7 + ((phase + i) & 1) * 2, 4, rgb(180, 180, 190));
  }

  // ---- food and joy ----
  const int BX = 84, BW = 104;
  tomato(g, BX - 12, 186, 5);
  bar(g, BX, 183, BW, 7, v.food, rgb(236, 90, 60));
  heart(g, BX - 12, 197, 3, PINK);
  bar(g, BX, 196, BW, 7, v.joy, PINK);
  for (int i = 0; i < v.snacks && i < 5; i++) cookie(g, BX + BW + 10 + (i % 3) * 8, 186 + (i / 3) * 10, 3);
}
}  // namespace PetArt

#ifndef PET_ART_ONLY  // host previews build the drawing only
class Pet {
 public:
  using Stage = PetArt::Stage;
  using Mood = PetArt::Mood;

  struct State {
    uint16_t ver = 1;
    float food = 70, joy = 70;
    uint32_t xp = 0, meals = 0, pats = 0, cookies = 0;
    uint8_t snacks = 0;
    int8_t hat = -1;        // -1 = automatic (by the current streak)
    int32_t lastDay = -1;   // for the day roll-over
    uint32_t lastEpoch = 0;
    char name[24] = "";
  } s;

  void begin(bool ru) {
#ifndef PET_NO_NVS
    Preferences p;
    if (p.begin("pet", true)) {
      State t;
      if (p.getBytes("s", &t, sizeof t) == sizeof t && t.ver == 1) s = t;
      p.end();
    }
#endif
    if (!s.name[0]) strlcpy(s.name, ru ? "Кубыш" : "Cubby", sizeof s.name);
    lastTick = millis();
  }
  void save() {
#ifndef PET_NO_NVS
    Preferences p;
    if (!p.begin("pet", false)) return;
    p.putBytes("s", &s, sizeof s);
    p.end();
#endif
    dirtySince = 0;
  }

  // Once in a while: hunger and joy fade (faster while you are awake), the day rolls over.
  // focusYesterday = focus timers of the previous day (from Stats), weekday 0 = Monday.
  void tick(uint32_t now, time_t epoch, int32_t today, uint16_t focusYesterday, int weekday) {
    float hours;
    if (epoch > 1700000000 && s.lastEpoch > 1700000000 && epoch > (time_t)s.lastEpoch) hours = (epoch - s.lastEpoch) / 3600.0f;
    else hours = (now - lastTick) / 3600000.0f;
    if (hours > 72) hours = 72;
    lastTick = now;
    if (epoch > 1700000000) s.lastEpoch = epoch;
    if (stage() != PetArt::EGG && hours > 0) {
      bool night = hourNow() >= 23 || hourNow() < 7;
      s.food -= hours * (night ? 1.0f : 3.5f);
      s.joy -= hours * (night ? 0.5f : 2.5f);
      clamp();
    }
    if (today >= 0 && today != s.lastDay) {
      if (s.lastDay >= 0 && today == s.lastDay + 1 && !focusYesterday && weekday != 5 && weekday != 6 && stage() != PetArt::EGG) {
        // yesterday was a weekday without a single focus timer (today is Tue..Sat => yesterday Mon..Fri)
        s.joy -= 20;
        clamp();
      }
      s.lastDay = today;
      save();
    }
    if (dirtySince && now - dirtySince > 5UL * 60 * 1000) save();
  }

  // ---- what feeds it ----
  void onFocusDone(uint16_t minutes, uint32_t now) {
    float k = minutes / 25.0f;
    if (k < 0.4f) k = 0.4f;
    if (k > 2) k = 2;
    s.food += 30 * k;
    s.joy += 10;
    s.xp += (uint32_t)(10 * k + 0.5f);
    s.meals++;
    clamp();
    save();
  }
  void onBreakDone() { s.joy += 8; s.xp += 2; clamp(); save(); }
  void onClaudeDone(uint32_t now) {
    if (lastClaude && now - lastClaude < 120000) return;
    lastClaude = now;
    if (s.snacks < 9) s.snacks++;
    s.cookies++;
    s.joy += 3;
    s.xp += 2;
    clamp();
    touch(now);
  }
  void eat(uint32_t now, uint32_t ms) { if (stage() != PetArt::EGG) eatUntil = now + ms; }
  bool feed(uint32_t now) {  // a cookie from the pantry
    if (!s.snacks || stage() == PetArt::EGG) return false;
    s.snacks--;
    s.food += 12;
    s.joy += 4;
    clamp();
    eatUntil = now + 4000;
    touch(now);
    return true;
  }
  void pat(uint32_t now) {
    if (stage() == PetArt::EGG) { wobbleUntil = now + 1500; return; }
    if (!lastPat || now - lastPat > 30000) { s.joy += 12; s.pats++; if (s.pats % 5 == 0) s.xp++; clamp(); touch(now); }
    lastPat = now;
    loveUntil = now + 4000;
  }

  // ---- what it looks like ----
  Stage stage() const {
    if (s.xp < 5 && !s.meals) return PetArt::EGG;
    if (s.xp < 80) return PetArt::BABY;
    if (s.xp < 300) return PetArt::KID;
    if (s.xp < 900) return PetArt::ADULT;
    return PetArt::SAGE;
  }
  // focusWithoutBreak from Focus, sleepy = screen down or night.
  Mood mood(uint32_t now, uint8_t focusWithoutBreak) const {
    if ((int32_t)(now - eatUntil) < 0) return PetArt::EATING;
    if ((int32_t)(now - loveUntil) < 0) return PetArt::LOVED;
    int h = hourNow();
    if (h >= 23 || h < 7) return PetArt::SLEEPING;
    if (s.food < 1) return PetArt::STARVING;
    if (focusWithoutBreak >= 3) return PetArt::TIRED;
    if (s.food < 25) return PetArt::HUNGRY;
    if (s.joy < 25) return PetArt::SAD;
    if (s.food >= 60 && s.joy >= 60) return PetArt::HAPPY;
    return PetArt::OK;
  }
  // Does it need you (for the occasional peek on the idle screen)?
  bool needy(uint32_t now, uint8_t focusWithoutBreak) const {
    Mood m = mood(now, focusWithoutBreak);
    return stage() != PetArt::EGG && (m == PetArt::HUNGRY || m == PetArt::STARVING || m == PetArt::SAD || m == PetArt::TIRED);
  }
  // Hat: the chosen one if still unlocked, else the best one the current streak earns; Santa in the holidays.
  static uint8_t hatFor(int streak) {
    return streak >= 14 ? PetArt::HAT_CROWN : streak >= 7 ? PetArt::HAT_TOP : streak >= 5 ? PetArt::HAT_PARTY : streak >= 3 ? PetArt::HAT_CAP
         : streak >= 2 ? PetArt::HAT_BOW : PetArt::HAT_NONE;
  }
  static bool holidays() {
    time_t t = time(nullptr);
    if (t < 1700000000) return false;
    struct tm v;
    localtime_r(&t, &v);
    return (v.tm_mon == 11 && v.tm_mday >= 15) || (v.tm_mon == 0 && v.tm_mday <= 14);
  }
  static bool unlocked(uint8_t hat, int bestStreak) {
    if (hat == PetArt::HAT_SANTA) return holidays();
    return hat == PetArt::HAT_NONE || hat <= hatFor(bestStreak);
  }
  uint8_t hat(int streak, int bestStreak) const {
    if (s.hat >= 0 && unlocked(s.hat, bestStreak)) return s.hat;
    if (holidays()) return PetArt::HAT_SANTA;
    return hatFor(streak);
  }
  PetArt::View view(uint32_t now, uint8_t focusWithoutBreak, int streak, int bestStreak) const {
    PetArt::View v;
    v.stage = stage();
    v.mood = mood(now, focusWithoutBreak);
    v.hat = (PetArt::Hat)hat(streak, bestStreak);
    v.food = (uint8_t)(s.food + 0.5f);
    v.joy = (uint8_t)(s.joy + 0.5f);
    v.snacks = s.snacks;
    v.hatch = (int8_t)((int32_t)(now - wobbleUntil) < 0 ? 1 : 0);
    return v;
  }
  // One line for the bottom of its screen.
  const char *say(uint32_t now, uint8_t focusWithoutBreak, bool ru) const {
    if (stage() == PetArt::EGG) return ru ? "Закончи помидор!" : "Finish a pomodoro!";
    switch (mood(now, focusWithoutBreak)) {
      case PetArt::EATING: return ru ? "Ням-ням!" : "Yum!";
      case PetArt::LOVED: return ru ? "Мурр..." : "Purr...";
      case PetArt::SLEEPING: return ru ? "Сплю..." : "Sleeping...";
      case PetArt::STARVING: return ru ? "Покорми меня..." : "So hungry...";
      case PetArt::TIRED: return ru ? "Сделай перерыв" : "Take a break";
      case PetArt::HUNGRY: return ru ? "Хочу помидорку" : "Want a tomato";
      case PetArt::SAD: return ru ? "Мне скучно" : "I'm bored";
      case PetArt::HAPPY: return ru ? "Мы молодцы!" : "We rock!";
      default: return ru ? "Работаем?" : "Shall we work?";
    }
  }

  // ---- console "pet ..." ----
  bool command(const String &arg, Print &out, uint32_t now, int bestStreak) {
    int sp = arg.indexOf(' ');
    String k = sp < 0 ? arg : arg.substring(0, sp), v = sp < 0 ? "" : arg.substring(sp + 1);
    v.trim();
    if (k == "name" && v.length()) { strlcpy(s.name, v.c_str(), sizeof s.name); save(); }
    else if (k == "hat") {
      int h = -2;
      if (v == "auto") h = -1;
      for (int i = 0; i < PetArt::HAT_COUNT; i++) if (v == PetArt::hatName(i)) h = i;
      if (h == -2) { out.print("pet hat auto|none|bow|cap|party|top|crown|santa\r\n"); return true; }
      if (h >= 0 && !unlocked(h, bestStreak)) { out.printf("%s is locked: bow 2, cap 3, party 5, top 7, crown 14 days in a row; santa in the holidays\r\n", v.c_str()); return true; }
      s.hat = h;
      save();
    } else if (k == "feed") out.print(feed(now) ? "nom\r\n" : "no cookies (a Claude Code task that finishes brings one)\r\n");
    else if (k == "pat") pat(now);
    else if (k == "cookie") { if (s.snacks < 9) s.snacks++; save(); }
    else if (k == "set" && v.length()) {  // pet set food joy [xp]
      float f = s.food, j = s.joy;
      unsigned long x = s.xp;
      sscanf(v.c_str(), "%f %f %lu", &f, &j, &x);
      s.food = f; s.joy = j; s.xp = x;
      clamp();
      save();
    } else if (k == "reset") { char nm[24]; strlcpy(nm, s.name, sizeof nm); s = State(); strlcpy(s.name, nm, sizeof s.name); save(); }
    else if (k.length() && k != "show") { out.print("pet [show|feed|pat|name <name>|hat <hat>|cookie|set <food> <joy> [xp]|reset]\r\n"); return true; }
    print(out, now, 0);
    return true;
  }
  void print(Print &out, uint32_t now, uint8_t focusWithoutBreak) const {
    out.printf("Pet %s: %s, %s, food %.0f, joy %.0f, xp %lu, cookies %u, meals %lu, pats %lu, hat %s\r\n", s.name, PetArt::stageName(stage(), false),
               PetArt::moodName(mood(now, focusWithoutBreak)), s.food, s.joy, (unsigned long)s.xp, s.snacks, (unsigned long)s.meals,
               (unsigned long)s.pats, s.hat < 0 ? "auto" : PetArt::hatName(s.hat));
  }
  String json(uint32_t now, uint8_t focusWithoutBreak, int streak, int bestStreak, bool ru) const {
    String nm = s.name;
    nm.replace("\\", "\\\\");
    nm.replace("\"", "\\\"");
    char b[360];
    snprintf(b, sizeof b,
             "{\"stage\":\"%s\",\"stageRu\":\"%s\",\"mood\":\"%s\",\"say\":\"%s\",\"food\":%.0f,\"joy\":%.0f,\"xp\":%lu,\"next\":%lu,\"cookies\":%u,"
             "\"meals\":%lu,\"pats\":%lu,\"hat\":\"%s\",\"hatSel\":\"%s\",\"unlocked\":[",
             PetArt::stageName(stage(), false), PetArt::stageName(stage(), true), PetArt::moodName(mood(now, focusWithoutBreak)),
             say(now, focusWithoutBreak, ru), s.food, s.joy, (unsigned long)s.xp, (unsigned long)nextXp(), s.snacks, (unsigned long)s.meals,
             (unsigned long)s.pats, PetArt::hatName(hat(streak, bestStreak)), s.hat < 0 ? "auto" : PetArt::hatName(s.hat));
    String o = b;
    bool first = true;
    for (int i = 0; i < PetArt::HAT_COUNT; i++)
      if (unlocked(i, bestStreak)) { o += String(first ? "\"" : ",\"") + PetArt::hatName(i) + "\""; first = false; }
    return o + "],\"name\":\"" + nm + "\"}";
  }
  uint32_t nextXp() const { return s.xp < 5 ? 5 : s.xp < 80 ? 80 : s.xp < 300 ? 300 : s.xp < 900 ? 900 : 0; }

 private:
  uint32_t lastTick = 0, eatUntil = 0, loveUntil = 0, wobbleUntil = 0, lastPat = 0, lastClaude = 0, dirtySince = 0;
  void clamp() {
    if (s.food < 0) s.food = 0;
    if (s.food > 100) s.food = 100;
    if (s.joy < 0) s.joy = 0;
    if (s.joy > 100) s.joy = 100;
  }
  void touch(uint32_t now) { if (!dirtySince) dirtySince = now ? now : 1; }
  static int hourNow() {
    time_t t = time(nullptr);
    if (t < 1700000000) return 12;
    struct tm v;
    localtime_r(&t, &v);
    return v.tm_hour;
  }
};
#endif  // PET_ART_ONLY
