// Cubitch display test: a separate sketch, it does not touch the main firmware's settings.
// Board: ESP32-S3-WROOM-1-N8R8 (Kvadrat 2.0). Serial over native USB, 115200, type "help".
//
// Panels: ER-TFT1.54-1 (square, ST7789) and ER-TFT1.28-3 (round, GC9A01A), both 240x240 on the same GPIOs.
// The controller is detected by its ID over the SDA line; "panel st7789|gc9a01" sets it by hand.
//
// Loop, about 10 s: youtone "play with music" -> Christmas greeting -> backlight.
// "full 1" switches to the long loop: youtone -> its recorder screen (live) -> its photo -> geometry -> colours -> bars -> fine lines -> motion -> backlight -> holidays.
// Button (IO38): short press = next picture, long press = straight to the Christmas tree.
//
// Wiring, square ER-TFT1.54-1 (its FPC pinout differs from the round one, do NOT plug it into the round socket):
//   1, 5, 6, 12 GND | 2 LEDK | 3 LEDA | 4 VDD 3.3 V | 7 D/C IO0 | 8 CS IO13 | 9 SCL IO1 | 10 SDA IO21 | 11 RESET IO4
//   Backlight as on the round one: LEDK through the MOSFET on IO2, LEDA through the resistor to 3.3 V.

#include <Arduino.h>
#include <SPI.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include <Adafruit_ST7789.h>
#include "Screens.h"
#include "Synth.h"

namespace Pin {  // same pins as firmware/cubitch/Config.h
constexpr int TFT_RST = 4, TFT_MOSI = 21, TFT_SCLK = 1, TFT_CS = 13, TFT_DC = 0, TFT_BL = 2;
constexpr int TFT_PWR = 12;  // Q1 gate, LOW = display 3.3 V on
constexpr int I2S_BCLK = 39, I2S_WS = 40, I2S_DOUT = 41;
constexpr int BUTTON = 38, LED_B = 3;
}  // namespace Pin

enum Panel : uint8_t { AUTO, ST7789, GC9A01 };
struct Short { uint8_t item; uint32_t from, ms; };  // a picture of the short loop
static const char *const PANEL_NAME[] = {"auto", "ST7789", "GC9A01A"};

SPIClass spi(FSPI);
Adafruit_ST7789 st7789(&spi, Pin::TFT_CS, Pin::TFT_DC, Pin::TFT_RST);
Adafruit_GC9A01A gc9a01(&spi, Pin::TFT_DC, Pin::TFT_CS, Pin::TFT_RST);
Adafruit_SPITFT *tft = nullptr;  // null until the display is initialised
GFXcanvas16 canvas(240, 240);
Synth synth;
Preferences prefs;

// Settings of this test, kept in their own NVS namespace "disptest".
struct {
  uint8_t panel = AUTO, rotation = 0, volume = 40, light = 100;
  bool invert = true, activeLow = false;
  uint32_t mhz = 40;
} cfg;
Panel panel = ST7789;  // the one in use

// ---------------------------------------------------------------- display
static void backlight(int pct) {
  int duty = constrain(pct, 0, 100) * 255 / 100;
  ledcWrite(Pin::TFT_BL, cfg.activeLow ? 255 - duty : duty);
}

// D/C and CS must float when nothing drives them. Held low = shorted to ground, which is exactly what happens
// when the square panel sits in the round panel's socket, so the outputs stay off.
static bool heldLow(int pin) {
  pinMode(pin, INPUT_PULLUP);
  delay(5);
  return digitalRead(pin) == LOW;
}
static bool wiringOk() {
  bool dc = heldLow(Pin::TFT_DC), cs = heldLow(Pin::TFT_CS);
  if (dc) Serial.println("STOP: D/C (IO0) is held at GND");
  if (cs) Serial.println("STOP: CS (IO13) is held at GND");
  if (dc || cs) Serial.println("Display is not driven. Check the wiring: on the square panel D/C = 7, CS = 8. (\"force\" skips this check)");
  return !dc && !cs;
}

// Reads the ID (command 04h) by hand: both controllers answer on the SDA line itself.
static uint64_t readId() {
  auto clk = [](bool level) { digitalWrite(Pin::TFT_SCLK, level); delayMicroseconds(2); };
  pinMode(Pin::TFT_SCLK, OUTPUT);
  pinMode(Pin::TFT_MOSI, OUTPUT);
  pinMode(Pin::TFT_DC, OUTPUT);
  pinMode(Pin::TFT_CS, OUTPUT);
  digitalWrite(Pin::TFT_CS, HIGH);
  clk(LOW);
  digitalWrite(Pin::TFT_DC, LOW);
  digitalWrite(Pin::TFT_CS, LOW);
  for (int i = 7; i >= 0; i--) {
    digitalWrite(Pin::TFT_MOSI, 0x04 >> i & 1);
    clk(HIGH);
    if (i == 0) pinMode(Pin::TFT_MOSI, INPUT_PULLUP);  // let go before the falling edge, the panel drives from there
    clk(LOW);
  }
  digitalWrite(Pin::TFT_DC, HIGH);
  uint64_t v = 0;
  for (int i = 0; i < 40; i++) {
    clk(HIGH);
    v = v << 1 | digitalRead(Pin::TFT_MOSI);
    clk(LOW);
  }
  digitalWrite(Pin::TFT_CS, HIGH);
  return v;
}
static Panel detect() {
  uint64_t v = readId();
  Serial.printf("ID bits: %02X %08lX\r\n", (unsigned)(v >> 32), (unsigned long)(v & 0xFFFFFFFF));
  for (int s = 0; s <= 16; s++) {  // the number of dummy clocks before the answer varies
    uint32_t id = v >> s & 0xFFFFFF;
    if (id == 0x858552) return ST7789;
    if (id == 0x009A01) return GC9A01;
  }
  return AUTO;
}

static void hardReset() {
  pinMode(Pin::TFT_RST, OUTPUT);
  digitalWrite(Pin::TFT_RST, LOW);
  delay(20);
  digitalWrite(Pin::TFT_RST, HIGH);
  delay(150);
}

static void displayBegin(bool force = false) {
  tft = nullptr;
  spi.end();
  digitalWrite(Pin::TFT_PWR, LOW);
  delay(100);
  if (!force && !wiringOk()) return;
  hardReset();
  Panel found = detect();
  Serial.printf("Detected: %s\r\n", found == AUTO ? "no known ID" : PANEL_NAME[found]);
  panel = cfg.panel != AUTO ? (Panel)cfg.panel : found != AUTO ? found : ST7789;
  spi.begin(Pin::TFT_SCLK, -1, Pin::TFT_MOSI, Pin::TFT_CS);
  if (panel == ST7789) {
    st7789.init(240, 240, SPI_MODE0);
    tft = &st7789;
  } else {
    gc9a01.begin();
    tft = &gc9a01;
  }
  tft->setSPISpeed(cfg.mhz * 1000000UL);
  tft->setRotation(cfg.rotation);
  tft->invertDisplay(cfg.invert);
  Serial.printf("Display: %s, SPI %lu MHz, rot %u, inv %u\r\n", PANEL_NAME[panel], (unsigned long)cfg.mhz, cfg.rotation, cfg.invert);
}

// ---------------------------------------------------------------- show
enum Item : uint8_t { YOUTONE, RECORDER, PHOTOGRAPH, GEOMETRY, SOLID, BARS, FINE, MOTION, LIGHT, HOLIDAY, ITEMS };
static const char *const ITEM_NAME[ITEMS] = {"youtone", "recorder", "photo", "geometry", "colours", "bars", "fine lines", "motion", "backlight", "holidays"};
static const uint32_t ITEM_MS[ITEMS] = {Screens::YT_MS, Screens::YT_MS, 5000, 7000, Screens::SOLID_MS * Screens::SOLIDS, 6000, 6000, 8000, 8000, Xmas::TOTAL_MS};
// The short loop: pictures join mid-scene, 'from' is where. The greeting starts with everything on screen, on a
// beat, and lasts four bars: "jingle bells, jingle bells, jingle all the way".
static const Short SHORT[] = {{YOUTONE, Screens::YT_STILL_MS - 300, 300 + 12 * Screens::YT_STEP_MS},
                              {HOLIDAY, Xmas::MUSIC_AT + 29 * 2 * Xmas::EIGHTH_MS, 4 * Xmas::BAR_MS},
                              {LIGHT, 0, 2400}};
constexpr int SHORTS = sizeof SHORT / sizeof SHORT[0];
static bool full = false;  // the long loop with every picture
static const Short *shortOf(int i) {
  if (!full) for (auto &s : SHORT) if (s.item == i) return &s;
  return nullptr;
}
static int item = YOUTONE;
static uint32_t itemAt = 0, itemFrom = 0, itemMs = 0;
static bool hold = false;  // stay on one picture
static float fps = 0;
static int ytStep = 0;
static Xmas::Song song;

static void show(int i) {
  item = (i + ITEMS) % ITEMS;
  synth.stop();
  if (item > RECORDER && item != HOLIDAY) synth.play(1320, 60);
  backlight(cfg.light);
  ytStep = 0;
  song.reset();
  const Short *s = shortOf(item);
  itemFrom = s ? s->from : 0;
  itemMs = s ? s->ms : ITEM_MS[item];
  itemAt = millis();
  Serial.printf("> %d %s\r\n", item, ITEM_NAME[item]);
}

static void showNext() {
  if (full) { show(item + 1); return; }
  const Short *s = shortOf(item);
  show(SHORT[s ? (s - SHORT + 1) % SHORTS : 0].item);
}

// Notes are queued a little ahead (at most two), so the picture and the sound stay together.
static void music(uint32_t t) {
  constexpr int QUEUE = 16;
  if (item <= RECORDER && t >= Screens::YT_STILL_MS) {
    while (ytStep < (int)Screens::YT_STEPS && t + Screens::YT_STEP_MS >= Screens::YT_STILL_MS + ytStep * Screens::YT_STEP_MS && synth.room() > 0) {
      uint16_t melody, bass;
      Screens::youtoneNote(ytStep++, melody, bass);
      synth.play(melody, Screens::YT_STEP_MS, bass, Synth::BELL);
    }
  } else if (item == HOLIDAY && t >= Xmas::MUSIC_AT) {
    uint16_t melody, ms, bass;
    uint8_t timbre;
    while (synth.room() > QUEUE - 2 && song.next(melody, ms, bass, timbre)) synth.play(melody, ms, bass, timbre);
  }
}

static void paint(uint32_t t) {
  switch (item) {
    case YOUTONE: Screens::youtone(canvas, t); break;
    case RECORDER: Screens::recorder(canvas, t); break;
    case PHOTOGRAPH: Screens::photo(canvas); break;
    case GEOMETRY: Screens::geometry(canvas, PANEL_NAME[panel], cfg.rotation); break;
    case SOLID: Screens::solid(canvas, t); break;
    case BARS: Screens::bars(canvas); break;
    case FINE: Screens::fine(canvas); break;
    case MOTION: Screens::motion(canvas, t, fps); break;
    case LIGHT: {
      int phase = t * 200 / itemMs % 200, pct = phase < 100 ? 100 - phase : phase - 100;  // 100 -> 0 -> 100 %
      backlight(pct);
      Screens::brightness(canvas, pct);
      break;
    }
    default: Screens::holiday(canvas, t, panel == ST7789, !full || t >= Xmas::FINALE_AT);
  }
  tft->drawRGBBitmap(0, 0, canvas.getBuffer(), 240, 240);
}

// ---------------------------------------------------------------- controls
static void button() {
  static bool was = false, longDone = false;
  static uint32_t since = 0;
  bool down = digitalRead(Pin::BUTTON) == LOW;
  uint32_t now = millis();
  if (down && !was) { since = now; longDone = false; }
  if (down && !longDone && now - since > 800) { longDone = true; show(HOLIDAY); }
  if (!down && was && !longDone && now - since > 30) showNext();
  was = down;
}

static void status() {
  Serial.printf("panel %s (setting: %s)%s | SPI %lu MHz | rot %u | inv %u | bl %u%% blpol %u | vol %u\r\n", PANEL_NAME[panel],
                PANEL_NAME[cfg.panel], tft ? "" : " NOT DRIVEN", (unsigned long)cfg.mhz, cfg.rotation, cfg.invert, cfg.light, cfg.activeLow, cfg.volume);
  Serial.printf("picture %d %s%s | %.1f fps | PSRAM %u | heap %u\r\n", item, ITEM_NAME[item], hold ? " (held)" : "", fps,
                (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFreeHeap());
}
static void help() {
  Serial.print("Commands:\r\n"
               "  next | show 0..9            0 youtone 1 recorder 2 photo 3 geometry 4 colours 5 bars 6 fine 7 motion 8 backlight 9 holidays\r\n"
               "  full 0|1                    0 = short loop (youtone, greeting, backlight), 1 = all pictures\r\n"
               "  hold 0|1                    stay on one picture\r\n"
               "  panel auto|st7789|gc9a01    display type\r\n"
               "  rot 0..3 | inv 0|1          rotation, colour inversion\r\n"
               "  freq 1..80                  SPI clock, MHz\r\n"
               "  bl 0..100 | blpol 0|1       brightness; polarity 0 HIGH = on (MOSFET), 1 LOW = on\r\n"
               "  vol 0..100                  sound volume\r\n"
               "  init | force                restart the display | the same without the wiring check\r\n"
               "  status | help\r\n");
}
static void command(String s) {
  s.trim();
  s.toLowerCase();
  if (!s.length()) return;
  int sp = s.indexOf(' ');
  String cmd = sp < 0 ? s : s.substring(0, sp), arg = sp < 0 ? "" : s.substring(sp + 1);
  arg.trim();
  const int v = arg.toInt();
  const bool num = arg.length() && isDigit(arg[0]);
  if (cmd == "help") help();
  else if (cmd == "status") status();
  else if (cmd == "next") showNext();
  else if (cmd == "full" && num) { full = v; show(YOUTONE); }
  else if (cmd == "show" && num) show(constrain(v, 0, ITEMS - 1));
  else if (cmd == "hold" && num) hold = v;
  else if (cmd == "init") { displayBegin(); show(item); }
  else if (cmd == "force") { displayBegin(true); show(item); }
  else if (cmd == "panel" && (arg == "auto" || arg == "st7789" || arg.startsWith("gc9a01"))) {
    cfg.panel = arg == "auto" ? AUTO : arg == "st7789" ? ST7789 : GC9A01;
    prefs.putUChar("panel", cfg.panel);
    displayBegin();
    show(item);
  } else if (cmd == "rot" && num) {
    cfg.rotation = v & 3;
    prefs.putUChar("rot", cfg.rotation);
    if (tft) tft->setRotation(cfg.rotation);
  } else if (cmd == "inv" && num) {
    cfg.invert = v;
    prefs.putBool("inv", cfg.invert);
    if (tft) tft->invertDisplay(cfg.invert);
  } else if (cmd == "freq" && num) {  // not saved: a clock that is too fast must not survive a restart
    cfg.mhz = constrain(v, 1, 80);
    if (tft) tft->setSPISpeed(cfg.mhz * 1000000UL);
  } else if (cmd == "bl" && num) {
    cfg.light = constrain(v, 0, 100);
    backlight(cfg.light);
  } else if (cmd == "blpol" && num) {
    cfg.activeLow = v;
    prefs.putBool("blpol", cfg.activeLow);
    backlight(cfg.light);
  } else if (cmd == "vol" && num) {
    cfg.volume = constrain(v, 0, 100);
    prefs.putUChar("vol", cfg.volume);
    synth.setVolume(cfg.volume);
  } else { Serial.println("unknown command, try help"); return; }
  if (cmd != "help" && cmd != "status") status();
}

void setup() {
  pinMode(Pin::TFT_PWR, OUTPUT);
  digitalWrite(Pin::TFT_PWR, HIGH);  // display off until its pins are checked
  pinMode(Pin::BUTTON, INPUT_PULLUP);
  pinMode(Pin::LED_B, OUTPUT);
  Serial.begin(115200);
  for (uint32_t t = millis(); !Serial && millis() - t < 1500;) delay(10);
  Serial.println("\r\n=== Cubitch display test ===");

  if (prefs.begin("cubitch", true)) {  // the cube already knows its backlight polarity and volume; read only
    cfg.activeLow = prefs.getBool("blpol", cfg.activeLow);
    cfg.volume = prefs.getUChar("vol", cfg.volume);
    prefs.end();
  }
  prefs.begin("disptest", false);
  cfg.panel = min<uint8_t>(prefs.getUChar("panel", AUTO), GC9A01);
  cfg.rotation = prefs.getUChar("rot", 0) & 3;
  cfg.invert = prefs.getBool("inv", true);
  cfg.activeLow = prefs.getBool("blpol", cfg.activeLow);
  cfg.volume = prefs.getUChar("vol", cfg.volume);

  ledcAttach(Pin::TFT_BL, 5000, 8);
  backlight(0);
  synth.setVolume(cfg.volume);
  if (!synth.begin(Pin::I2S_BCLK, Pin::I2S_WS, Pin::I2S_DOUT)) Serial.println("I2S failed: no sound");
  if (!canvas.getBuffer()) Serial.println("ERROR: no memory for the frame buffer");
  displayBegin();
  help();
  show(YOUTONE);
}

void loop() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { command(line); line = ""; }
    else if (line.length() < 40) line += c;
  }
  button();
  if (!canvas.getBuffer()) { delay(100); return; }
  if (!tft) {  // wiring problem: blink fast, look again every 3 s
    static uint32_t retry = millis();
    digitalWrite(Pin::LED_B, millis() / 120 & 1);
    if (millis() - retry > 3000) {
      displayBegin();
      retry = millis();
      if (tft) show(YOUTONE);
    }
    delay(10);
    return;
  }
  digitalWrite(Pin::LED_B, millis() % 1000 < 40);

  if (millis() - itemAt >= itemMs) {
    if (hold) show(item);
    else showNext();
  }
  uint32_t t = itemFrom + millis() - itemAt;
  music(t);
  uint32_t t0 = micros();
  paint(t);
  float now = 1e6f / (micros() - t0);
  fps = fps ? fps * 0.9f + now * 0.1f : now;
  delay(1);
}
