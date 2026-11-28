// Kvadrat 2.0 — GC9A01 240x240 display + eMMC animation player (read-only FAT32).
// Board: ESP32-S3-WROOM-1-N8R8. Serial over native USB, 115200, commands end with newline. Type "help".
//
// IMPORTANT: display CLK/DC/BL are on GPIO37/36/35. On the N8R8 module these pins are wired to the
// in-package octal PSRAM, so this firmware is built with PSRAM DISABLED (PSRAM=disabled).
//
// eMMC is only READ here: no write call exists in this sketch.

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "esp_heap_caps.h"
#include "fat_types.h"

#if CONFIG_SPIRAM
#error "Build with PSRAM disabled: GPIO35/36/37 (display BL/DC/CLK) are octal PSRAM pins on N8R8."
#endif

// ---------- pins (from Kvadrat_2.0.kicad_pcb pad nets) ----------
constexpr int TFT_RST = 4;    // J1.8  Display_RES
constexpr int TFT_MOSI = 21;  // J1.9  Display_SPI2_MOSI
constexpr int TFT_SCLK = 1;   // J1.10 Display_SPI2_CLK: GPIO37 is bodge-wired to IO1 on the board; drive CLK from IO1
constexpr int TFT_SCLK_OLD = 37;  // left as high-Z input
constexpr int TFT_CS = 13;    // J1.11 Display_SPI2_CS
constexpr int TFT_DC = 0;     // J1.12 Display_SPI2_DS (D/C): reworked to IO0 (cut from IO36). IO0 is a strapping pin, fine as output after boot
constexpr int TFT_BL = 35;    // J1.20 Display_BLK_OUT, HIGH = on (head Q1)
constexpr int TFT_PWR = 12;   // 3v3_disp_MC -> Q1 AO3401 gate, LOW = J1.6 3v3_display on
constexpr int LED_G = 2, LED_B = 3;  // red LED (IO1) is now the display CLK
#define PIN_CLK 6
#define PIN_CMD 11
#define PIN_D0 7
#define PIN_D1 8
#define PIN_D2 9
#define PIN_D3 10
#define PIN_D4 16
#define PIN_D5 17
#define PIN_D6 5
#define PIN_D7 18
#define PIN_RST 48

SPIClass displaySPI(FSPI);
Adafruit_GC9A01A hwTft(&displaySPI, TFT_DC, TFT_CS, TFT_RST);
Adafruit_GC9A01A *swTft = nullptr;
Adafruit_GC9A01A *tft = &hwTft;
uint32_t spiHz = 40000000;
uint8_t rotation = 0, backlight = 100;
bool inverted = true, pwmReady = false;

// ---------- LEDs ----------
static void led(int p, bool on) { if (p >= 0) digitalWrite(p, on); }
constexpr int LED_R = -1;
static void blueTick() { static bool b; b = !b; led(LED_B, b); }
static bool errLatched = false;
static void fail(const char *why) { errLatched = true; led(LED_R, 1); Serial.printf("ERROR: %s\r\n", why); }

// ---------- eMMC (read only) ----------
static sdmmc_card_t card;
static bool cardOk = false;
static uint8_t *sec;   // 512 B scratch
static uint8_t *fbuf;  // file buffer (32 KB)
constexpr size_t FBUF = 32768;

static bool emmcInit() {
  pinMode(PIN_RST, OUTPUT);
  digitalWrite(PIN_RST, LOW); delay(5); digitalWrite(PIN_RST, HIGH); delay(5);
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.slot = SDMMC_HOST_SLOT_0;
  host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
  host.flags &= ~SDMMC_HOST_FLAG_DDR;
  sdmmc_slot_config_t sc = SDMMC_SLOT_CONFIG_DEFAULT();
  sc.width = 8;
  sc.clk = (gpio_num_t)PIN_CLK; sc.cmd = (gpio_num_t)PIN_CMD;
  sc.d0 = (gpio_num_t)PIN_D0; sc.d1 = (gpio_num_t)PIN_D1; sc.d2 = (gpio_num_t)PIN_D2; sc.d3 = (gpio_num_t)PIN_D3;
  sc.d4 = (gpio_num_t)PIN_D4; sc.d5 = (gpio_num_t)PIN_D5; sc.d6 = (gpio_num_t)PIN_D6; sc.d7 = (gpio_num_t)PIN_D7;
  sc.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
  if (sdmmc_host_init() != ESP_OK) return false;
  if (sdmmc_host_init_slot(host.slot, &sc) != ESP_OK) { sdmmc_host_deinit(); return false; }
  if (sdmmc_card_init(&host, &card) != ESP_OK) { sdmmc_host_deinit(); return false; }
  return cardOk = true;
}
static bool rd(uint32_t lba, uint8_t *buf, size_t n) {
  blueTick();
  return sdmmc_read_sectors(&card, buf, lba, n) == ESP_OK;
}

// ---------- minimal read-only FAT32 ----------
Fat fs;
static uint32_t fatCacheLba = 0xFFFFFFFF;

static uint16_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static bool fatMount() {
  fs.ok = false;
  if (!rd(0, sec, 1) || sec[510] != 0x55 || sec[511] != 0xAA) return false;
  fs.part = u32(sec + 446 + 8);
  if (!rd(fs.part, sec, 1) || memcmp(sec + 82, "FAT32", 5)) return false;
  if (u16(sec + 11) != 512) return false;
  fs.spc = sec[13];
  fs.fat = fs.part + u16(sec + 14);
  fs.fatSz = u32(sec + 36);
  fs.data = fs.fat + sec[16] * fs.fatSz;
  fs.root = u32(sec + 44);
  fatCacheLba = 0xFFFFFFFF;
  return fs.ok = true;
}
static uint32_t clusLba(uint32_t c) { return fs.data + (c - 2) * fs.spc; }
static uint32_t nextClus(uint32_t c) {
  uint32_t lba = fs.fat + c / 128;
  static uint8_t fsec[512] __attribute__((aligned(4)));
  if (lba != fatCacheLba) { if (!rd(lba, sec, 1)) return 0x0FFFFFFF; memcpy(fsec, sec, 512); fatCacheLba = lba; }
  return u32(fsec + (c % 128) * 4) & 0x0FFFFFFF;
}

// Calls cb for each entry of the directory; stop when cb returns false.
static void fatDir(uint32_t clus, DirCb cb) {
  char lfn[64] = {0};
  uint8_t dsec[512] __attribute__((aligned(4)));  // own buffer: fatDir calls may nest
  while (clus >= 2 && clus < 0x0FFFFFF8) {
    for (uint32_t s = 0; s < fs.spc; s++) {
      if (!rd(clusLba(clus) + s, dsec, 1)) return;
      for (int i = 0; i < 512; i += 32) {
        uint8_t *e = dsec + i;
        if (e[0] == 0) return;
        if (e[0] == 0xE5) { lfn[0] = 0; continue; }
        if (e[11] == 0x0F) {  // long file name piece
          int seq = (e[0] & 0x1F) - 1; if (seq < 0 || seq > 4) continue;
          const int off[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
          if (e[0] & 0x40) memset(lfn, 0, sizeof(lfn));
          for (int k = 0; k < 13; k++) { uint16_t ch = u16(e + off[k]); if (ch && ch != 0xFFFF && seq * 13 + k < 63) lfn[seq * 13 + k] = ch < 128 ? ch : '?'; }
          continue;
        }
        if (e[11] & 0x08) { lfn[0] = 0; continue; }  // volume label
        Entry en;
        if (lfn[0]) strncpy(en.name, lfn, 63);
        else {
          int n = 0;
          for (int k = 0; k < 8 && e[k] != ' '; k++) en.name[n++] = e[k];
          if (e[8] != ' ') { en.name[n++] = '.'; for (int k = 8; k < 11 && e[k] != ' '; k++) en.name[n++] = e[k]; }
          en.name[n] = 0;
        }
        en.name[63] = 0; lfn[0] = 0;
        en.attr = e[11]; en.clus = (uint32_t)u16(e + 20) << 16 | u16(e + 26); en.size = u32(e + 28);
        if (!cb(en)) return;
      }
    }
    clus = nextClus(clus);
  }
}
static bool fatFind(uint32_t dir, const char *name, Entry &out) {
  bool found = false;
  fatDir(dir, [&](const Entry &e) { if (!strcasecmp(e.name, name)) { out = e; found = true; return false; } return true; });
  return found;
}
// Reads a whole file (<= FBUF) into fbuf; clusters are read in one go when contiguous.
static bool fatRead(uint32_t clus, uint32_t size) {
  uint32_t got = 0, csz = fs.spc * 512;
  if (size > FBUF) return false;
  while (got < size && clus >= 2 && clus < 0x0FFFFFF8) {
    uint32_t run = 1;
    while (got + run * csz < size && nextClus(clus + run - 1) == clus + run) run++;
    if (!rd(clusLba(clus), fbuf + got, run * fs.spc)) return false;
    got += run * csz;
    clus = nextClus(clus + run - 1);
  }
  return got >= size;
}

// ---------- animations ----------
struct Anim { char name[32]; uint32_t frames[160]; uint16_t n; };
Anim anims[6]; int animCount = 0;
int curAnim = -1, curFrame = 0, fps = 15;
bool playing = false, playAll = true, nibbleHiFirst = true;
uint32_t lastFrame = 0, statT = 0, statFrames = 0, statRd = 0, statDraw = 0;

static void scanAnims() {
  animCount = 0;
  if (!fs.ok) return;
  fatDir(fs.root, [&](const Entry &e) {
    if ((e.attr & 0x10) && e.name[0] != '.' && animCount < 6) {
      Anim &a = anims[animCount];
      strncpy(a.name, e.name, 31); a.name[31] = 0; a.n = 0;
      // frames are named 0.BIN .. N.BIN; collect into index order
      uint32_t clus[160] = {0}; int maxi = -1;
      fatDir(e.clus, [&](const Entry &f) {
        int idx = atoi(f.name);
        if (strcasestr(f.name, ".BIN") && idx >= 0 && idx < 160 && isdigit(f.name[0])) { clus[idx] = f.clus; if (idx > maxi) maxi = idx; }
        return true;
      });
      for (int i = 0; i <= maxi && clus[i]; i++) a.frames[a.n++] = clus[i];
      if (a.n) animCount++;
    }
    return true;
  });
}

static uint16_t pal565[16];
static uint16_t line[240];
static uint32_t lastHdr[3];

// Frame format (from the files): 12-byte header [u32 magic?][u16 w][u16 h][u32 param], 16 x RGBA palette, w*h/2 bytes 4bpp.
static bool drawFrame(int a, int f) {
  uint32_t t0 = micros();
  if (!fatRead(anims[a].frames[f], 28876)) { fail("frame read"); return false; }
  uint32_t t1 = micros();
  uint16_t w = u16(fbuf + 4), h = u16(fbuf + 6);
  lastHdr[0] = u32(fbuf); lastHdr[1] = w | h << 16; lastHdr[2] = u32(fbuf + 8);
  if (!w || !h || w > 240 || h > 240) { fail("bad frame header"); return false; }
  for (int i = 0; i < 16; i++) { const uint8_t *p = fbuf + 12 + i * 4; pal565[i] = tft->color565(p[0], p[1], p[2]); }
  const uint8_t *px = fbuf + 12 + 64;
  int x0 = (240 - w) / 2, y0 = (240 - h) / 2;
  tft->startWrite();
  tft->setAddrWindow(x0, y0, w, h);
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x += 2) {
      uint8_t b = *px++;
      line[x] = pal565[nibbleHiFirst ? b >> 4 : b & 15];
      line[x + 1] = pal565[nibbleHiFirst ? b & 15 : b >> 4];
    }
    tft->writePixels(line, w);
  }
  tft->endWrite();
  statRd += t1 - t0; statDraw += micros() - t1; statFrames++;
  return true;
}

// ---------- display ----------
static void setBacklight(uint8_t pct) {
  backlight = pct > 100 ? 100 : pct;
  if (pwmReady) ledcWrite(TFT_BL, (uint32_t)backlight * 255 / 100);
  else digitalWrite(TFT_BL, backlight ? HIGH : LOW);
}
static void label(const char *t, int y, uint16_t c = 0xFFFF, uint8_t s = 2) {
  tft->setTextSize(s); tft->setTextColor(c);
  tft->setCursor((240 - (int)strlen(t) * 6 * s) / 2, y); tft->print(t);
}
static void splash() {
  tft->fillScreen(0);
  for (int r = 119; r > 0; r -= 6) tft->drawCircle(120, 120, r, tft->color565(255 - r * 2, r, 128 + r));
  tft->fillRoundRect(40, 92, 160, 60, 10, 0);
  label("KVADRAT", 100, 0x07FF, 3);
  label("display OK", 130, 0xFFE0, 1);
  char b[40];
  snprintf(b, sizeof b, "eMMC %s  anims %d", cardOk ? "OK" : "FAIL", animCount);
  label(b, 160, cardOk ? 0x07E0 : 0xF800, 1);
}
static void pattern(int n) {
  playing = false;
  const uint16_t c[] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000};
  if (n < 5) { tft->fillScreen(c[n]); return; }
  if (n == 5) { const uint16_t b[] = {0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0}; for (int i = 0; i < 8; i++) tft->fillRect(i * 30, 0, 30, 240, b[i]); return; }
  if (n == 6) { for (int y = 0; y < 240; y++) { uint8_t v = y * 255 / 239; tft->drawFastHLine(0, y, 240, tft->color565(v, v, v)); } return; }
  tft->fillScreen(0);
  tft->drawCircle(120, 120, 118, 0xFFFF);
  tft->fillTriangle(120, 28, 109, 47, 131, 47, 0xF800);
  label("TOP", 54, 0xF800); label("GC9A01", 100); label("KVADRAT", 123, 0x07E0); label("BOTTOM", 174, 0x001F);
}
static void displayInit() {
  // Re-route every display pin (pinCheck or soft SPI may have taken them over)
  if (tft == &hwTft) { displaySPI.end(); displaySPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS); }
  pinMode(TFT_DC, OUTPUT); pinMode(TFT_RST, OUTPUT);
  ledcDetach(TFT_BL); pwmReady = ledcAttach(TFT_BL, 5000, 8); setBacklight(backlight);
  pinMode(TFT_PWR, OUTPUT);
  digitalWrite(TFT_PWR, LOW);  // power on
  delay(100);
  tft->begin(spiHz);
  tft->setRotation(rotation);
  tft->invertDisplay(inverted);
  tft->setTextWrap(false);
}

// ---------- commands ----------
static void listFs() {
  if (!fs.ok) { Serial.println("FAT32 not mounted"); return; }
  Serial.printf("FAT32: partition @%u, FAT @%u, data @%u, %u sectors/cluster\r\n", fs.part, fs.fat, fs.data, fs.spc);
  fatDir(fs.root, [](const Entry &e) { Serial.printf("  %s %-20s %8u B\r\n", (e.attr & 0x10) ? "[DIR]" : "     ", e.name, e.size); return true; });
  Serial.println("Animations:");
  for (int i = 0; i < animCount; i++) Serial.printf("  %d: %-14s %3u frames\r\n", i, anims[i].name, anims[i].n);
}
static void play(int a) {
  if (a < 0 || a >= animCount) { Serial.println("no such animation (ls)"); return; }
  curAnim = a; curFrame = 0; playing = true; statT = millis(); statFrames = statRd = statDraw = 0;
  Serial.printf(">> playing '%s' (%u frames) at %d fps\r\n", anims[a].name, anims[a].n, fps);
}
static void status() {
  Serial.printf("SPI %lu Hz CLK=%d MOSI=%d CS=%d DC=%d RST=%d BL=%d PWR=%d | rot %u inv %u bl %u%% | heap %u\r\n", spiHz, TFT_SCLK,
                TFT_MOSI, TFT_CS, TFT_DC, TFT_RST, TFT_BL, TFT_PWR, rotation, inverted, backlight, ESP.getFreeHeap());
  Serial.printf("eMMC %s %s, FAT32 %s, %d animations, playing=%d fps=%d nibble=%s\r\n", cardOk ? "OK" : "FAIL", cardOk ? card.cid.name : "",
                fs.ok ? "OK" : "no", animCount, playing, fps, nibbleHiFirst ? "hi-first" : "lo-first");
  if (lastHdr[1]) Serial.printf("last frame header: %08X  %ux%u  param=%u\r\n", lastHdr[0], lastHdr[1] & 0xFFFF, lastHdr[1] >> 16, lastHdr[2]);
}
static void help() {
  Serial.println("Commands (newline-terminated):");
  Serial.println("  ls                 files and animations on eMMC");
  Serial.println("  play N | play all  play animation N / cycle all     stop");
  Serial.println("  fps 1..60          frame rate                        nib 0|1  nibble order");
  Serial.println("  pattern 0..7       0-4 R G B W K, 5 bars, 6 gray, 7 orientation");
  Serial.println("  bl 0..100  rot 0..3  inv 0|1  freq 1..80 (MHz)  init  splash  status  help");
}
// Pin diagnostics: weak pull-up / pull-down on each display pin as input.
// "float" = nothing external holds it; "held HIGH/LOW" = something drives it (pull resistor, PSRAM, short).
static void pinCheck() {
  const int pins[] = {TFT_RST, TFT_MOSI, TFT_SCLK, TFT_CS, TFT_DC, TFT_BL};
  const char *names[] = {"RST", "MOSI", "CLK", "CS", "DC", "BL"};
  playing = false;
  Serial.println("pin   GPIO  pullup  pulldown  -> verdict   | drive0/1 readback");
  for (int i = 0; i < 6; i++) {
    int g = pins[i];
    pinMode(g, INPUT_PULLUP); delay(5); int up = digitalRead(g);
    pinMode(g, INPUT_PULLDOWN); delay(5); int dn = digitalRead(g);
    gpio_set_direction((gpio_num_t)g, GPIO_MODE_INPUT_OUTPUT);
    gpio_set_level((gpio_num_t)g, 0); delayMicroseconds(50); int r0 = gpio_get_level((gpio_num_t)g);
    gpio_set_level((gpio_num_t)g, 1); delayMicroseconds(50); int r1 = gpio_get_level((gpio_num_t)g);
    Serial.printf("%-5s %4d  %6d  %8d  -> %-9s |   %d / %d %s\r\n", names[i], g, up, dn,
                  up != dn ? "float" : up ? "held HIGH" : "held LOW", r0, r1, (r0 == 0 && r1 == 1) ? "ok" : "STUCK");
  }
  Serial.println("pins changed: send init to restore the display");
}
// Re-init using bit-banged SPI (bypasses the SPI peripheral and GPIO matrix timing).
static void useSoftSpi(bool on) {
  if (on) {
    if (!swTft) swTft = new Adafruit_GC9A01A(TFT_CS, TFT_DC, TFT_MOSI, TFT_SCLK, TFT_RST);
    tft = swTft;
  } else {
    displaySPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
    tft = &hwTft;
  }
  Serial.printf("display bus: %s SPI\r\n", on ? "software (bit-bang)" : "hardware");
}
// Streams every file to the PC: "@@FILE <path> <size>\n" + raw bytes + "\n@@END\n", finally "@@DONE\n".
static void sendFile(const char *path, const Entry &e) {
  Serial.printf("@@FILE %s %u\n", path, e.size);
  if (e.size && fatRead(e.clus, e.size)) Serial.write(fbuf, e.size);
  Serial.print("\n@@END\n");
  Serial.flush();
}
static void dumpAll() {
  playing = false;
  if (!fs.ok) { Serial.println("@@DONE"); return; }
  fatDir(fs.root, [](const Entry &e) {
    if (e.attr & 0x10) {
      if (e.name[0] == '.') return true;
      char dir[64]; strncpy(dir, e.name, 63); dir[63] = 0;
      fatDir(e.clus, [&](const Entry &f) {
        if (!(f.attr & 0x10)) { char p[130]; snprintf(p, sizeof p, "%s/%s", dir, f.name); sendFile(p, f); }
        return true;
      });
    } else sendFile(e.name, e);
    return true;
  });
  Serial.println("@@DONE");
}
static void command(String s) {
  s.trim(); s.toLowerCase();
  if (!s.length()) return;
  int v = s.indexOf(' ') > 0 ? s.substring(s.indexOf(' ') + 1).toInt() : 0;
  if (s == "help") help();
  else if (s == "status") status();
  else if (s == "ls") listFs();
  else if (s == "stop") { playing = false; Serial.println("stopped"); }
  else if (s == "play all") { playAll = true; play(0); }
  else if (s.startsWith("play")) { playAll = false; play(v); }
  else if (s.startsWith("fps")) { fps = constrain(v, 1, 60); Serial.printf("fps %d\r\n", fps); }
  else if (s.startsWith("nib")) { nibbleHiFirst = v; Serial.printf("nibble %s first\r\n", v ? "high" : "low"); }
  else if (s.startsWith("pattern")) pattern(v);
  else if (s.startsWith("bl")) { setBacklight(v); Serial.printf("backlight %u%%\r\n", backlight); }
  else if (s.startsWith("rot")) { rotation = v & 3; tft->setRotation(rotation); }
  else if (s.startsWith("inv")) { inverted = v; tft->invertDisplay(inverted); }
  else if (s.startsWith("freq")) { spiHz = constrain(v, 1, 80) * 1000000UL; tft->setSPISpeed(spiHz); Serial.printf("SPI %lu Hz\r\n", spiHz); }
  else if (s == "init") { displayInit(); splash(); }
  else if (s == "pins") pinCheck();
  else if (s == "dumpall") dumpAll();
  else if (s.startsWith("swspi")) { playing = false; useSoftSpi(v); displayInit(); pattern(0); }
  else if (s == "splash") { playing = false; splash(); }
  else Serial.println("unknown command, try help");
}

void setup() {
  pinMode(TFT_SCLK_OLD, INPUT); pinMode(LED_G, OUTPUT); pinMode(LED_B, OUTPUT);
  digitalWrite(TFT_BL, LOW); pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_PWR, HIGH); pinMode(TFT_PWR, OUTPUT);  // display power off until init
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 2500) delay(10);
  Serial.println("\r\n=== Kvadrat display + eMMC animation player ===");
  sec = (uint8_t *)heap_caps_malloc(512, MALLOC_CAP_DMA);
  fbuf = (uint8_t *)heap_caps_malloc(FBUF, MALLOC_CAP_DMA);
  pwmReady = ledcAttach(TFT_BL, 5000, 8);
  displaySPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  displayInit();
  setBacklight(100);
  tft->fillScreen(0); label("KVADRAT", 110, 0x07FF, 3);
  if (emmcInit()) Serial.printf("eMMC: %s, %u sectors, 8-bit @ %d kHz\r\n", card.cid.name, card.csd.capacity, card.real_freq_khz);
  else fail("eMMC init");
  if (cardOk && fatMount()) { scanAnims(); Serial.println("FAT32 mounted read-only"); } else if (cardOk) fail("FAT32 mount");
  listFs();
  splash();
  help();
  Serial.println("Autoplay is off while the display is being debugged: send 'play all'.");
}

void loop() {
  static String buf;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { command(buf); buf = ""; }
    else if (buf.length() < 40) buf += c;
  }
  uint32_t now = millis();
  static uint32_t hb;
  if (now - hb > 2000 && !errLatched) { hb = now; led(LED_G, 1); delay(30); led(LED_G, 0); }
  if (playing && now - lastFrame >= 1000u / fps) {
    lastFrame = now;
    if (!drawFrame(curAnim, curFrame)) { playing = false; return; }
    if (++curFrame >= anims[curAnim].n) {
      curFrame = 0;
      if (playAll) { curAnim = (curAnim + 1) % animCount; Serial.printf(">> next: '%s'\r\n", anims[curAnim].name); }
    }
    if (now - statT >= 2000 && statFrames) {
      float s = (now - statT) / 1000.0f;
      Serial.printf("  %-12s frame %3d/%-3u | %5.1f fps | eMMC read %4.1f ms | draw %5.1f ms | heap %u\r\n", anims[curAnim].name, curFrame,
                    anims[curAnim].n, statFrames / s, statRd / 1000.0f / statFrames, statDraw / 1000.0f / statFrames, ESP.getFreeHeap());
      statT = now; statFrames = statRd = statDraw = 0;
    }
  }
}
