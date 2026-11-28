// Kvadrat 2.0 — eMMC stress test (ESP32-S3-WROOM-1-N8R8 + KLM8G1GETF)
// Serial over native USB (COM port), 115200. Type 'h' for the menu.
// LEDs: BLUE = I/O activity, GREEN = pass heartbeat, RED = error (latched).
//
// WARNING: tests write to the eMMC. Sector 0..TEST_BASE-1 (first 1 GB) is never touched.
// If a partition table (55AA at sector 0) is found, destructive tests need 'f' first.

#include <Arduino.h>
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "esp_heap_caps.h"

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
#define LED_R 1
#define LED_G 2
#define LED_B 3

#define TEST_BASE (1024ull * 1024 * 1024 / 512)  // start of test area: 1 GB (animation files live in the first ~30 MB)
#define BIG_MB 256
#define CHUNK 128  // sectors per transfer (64 KB)

static sdmmc_card_t card;
static bool cardOk = false, forced = false, hasMbr = false, errLatched = false;
static int curWidth = 8, curFreq = 40000, curSlot = 0;
static uint8_t *bufW, *bufR;
static uint64_t totalErr = 0;

// ---------- LEDs ----------
static void led(int pin, bool on) { digitalWrite(pin, on ? HIGH : LOW); }
static void ledsOff() { led(LED_R, 0); led(LED_G, 0); led(LED_B, 0); }
static void blueTick() { static bool b; b = !b; led(LED_B, b); }
static void fail() { errLatched = true; totalErr++; led(LED_R, 1); }
static void bootShow() {
  int seq[] = {LED_R, LED_G, LED_B};
  for (int k = 0; k < 2; k++)
    for (int p : seq) { led(p, 1); delay(120); led(p, 0); }
}

// ---------- pattern ----------
static inline uint32_t xs(uint32_t x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static void fillPat(uint8_t *b, uint64_t sec, size_t n, uint32_t seed) {
  uint32_t *w = (uint32_t *)b;
  for (size_t s = 0; s < n; s++) {
    uint32_t x = (uint32_t)(sec + s) * 2654435761u ^ seed ^ 0xA5A5F00Du;
    if (!x) x = 1;
    w[s * 128] = (uint32_t)(sec + s);  // first word = LBA, helps spot address errors
    for (int i = 1; i < 128; i++) { x = xs(x); w[s * 128 + i] = x; }
  }
}
static int64_t checkPat(const uint8_t *b, uint64_t sec, size_t n, uint32_t seed) {
  fillPat(bufW, sec, n, seed);
  if (!memcmp(bufW, b, n * 512)) return -1;
  for (size_t i = 0; i < n * 512; i++) if (bufW[i] != b[i]) return i;
  return 0;
}

// ---------- card ----------
static void emmcReset() {
  pinMode(PIN_RST, OUTPUT);
  digitalWrite(PIN_RST, LOW); delay(5);
  digitalWrite(PIN_RST, HIGH); delay(5);
}

static bool cardInit(int width, int freq, int slotNo, bool quiet = false) {
  if (cardOk) { sdmmc_host_deinit(); cardOk = false; }
  emmcReset();
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.slot = slotNo;
  host.max_freq_khz = freq;
  host.flags &= ~SDMMC_HOST_FLAG_DDR;
  sdmmc_slot_config_t sc = SDMMC_SLOT_CONFIG_DEFAULT();
  sc.width = width;
  sc.clk = (gpio_num_t)PIN_CLK; sc.cmd = (gpio_num_t)PIN_CMD;
  sc.d0 = (gpio_num_t)PIN_D0; sc.d1 = (gpio_num_t)PIN_D1; sc.d2 = (gpio_num_t)PIN_D2; sc.d3 = (gpio_num_t)PIN_D3;
  if (width == 8) {
    sc.d4 = (gpio_num_t)PIN_D4; sc.d5 = (gpio_num_t)PIN_D5; sc.d6 = (gpio_num_t)PIN_D6; sc.d7 = (gpio_num_t)PIN_D7;
  } else {
    sc.d4 = sc.d5 = sc.d6 = sc.d7 = GPIO_NUM_NC;
  }
  sc.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
  esp_err_t e = sdmmc_host_init();
  if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) { Serial.printf("  host_init: %s\r\n", esp_err_to_name(e)); return false; }
  e = sdmmc_host_init_slot(host.slot, &sc);
  if (e != ESP_OK) { Serial.printf("  init_slot: %s\r\n", esp_err_to_name(e)); sdmmc_host_deinit(); return false; }
  memset(&card, 0, sizeof(card));
  e = sdmmc_card_init(&host, &card);
  if (e != ESP_OK) {
    if (!quiet) Serial.printf("  card_init: %s\r\n", esp_err_to_name(e));
    sdmmc_host_deinit();
    return false;
  }
  cardOk = true;
  curWidth = width; curFreq = freq; curSlot = slotNo;
  return true;
}

static void printInfo() {
  if (!cardOk) { Serial.println("card not initialised"); return; }
  double gb = (double)card.csd.capacity * card.csd.sector_size / 1e9;
  Serial.println("┌─────────────── eMMC info ───────────────");
  Serial.printf("│ name      : %s (mfg 0x%02X, oem 0x%04X)\r\n", card.cid.name, card.cid.mfg_id, card.cid.oem_id);
  Serial.printf("│ serial    : 0x%08X\r\n", card.cid.serial);
  Serial.printf("│ capacity  : %u sectors = %.2f GB\r\n", card.csd.capacity, gb);
  Serial.printf("│ bus       : %d-bit @ %d kHz (slot %d)\r\n", 1 << card.log_bus_width, card.real_freq_khz, curSlot);
  Serial.printf("│ EXT_CSD   : rev %d, power class %d\r\n", card.ext_csd.rev, card.ext_csd.power_class);
  Serial.printf("│ MBR @0    : %s\r\n", hasMbr ? "present (destructive tests locked, 'f' to unlock)" : "none");
  Serial.println("└─────────────────────────────────────────");
}

static void probeMbr() {
  // Sticky: once a partition table is seen it stays locked, and a failed read counts as "locked" too.
  if (sdmmc_read_sectors(&card, bufR, 0, 1) != ESP_OK) { hasMbr = true; return; }
  if (bufR[510] == 0x55 && bufR[511] == 0xAA) hasMbr = true;
}
static void dumpMbr() {
  if (!cardOk || sdmmc_read_sectors(&card, bufR, 0, 2) != ESP_OK) { Serial.println("read fail"); return; }
  Serial.println("\r\n== Sector 0 partition table ==");
  Serial.printf("  signature %02X%02X\r\n", bufR[510], bufR[511]);
  for (int i = 0; i < 4; i++) {
    uint8_t *e = bufR + 446 + i * 16;
    uint32_t start, size; memcpy(&start, e + 8, 4); memcpy(&size, e + 12, 4);
    if (e[4]) Serial.printf("  #%d boot=%02X type=0x%02X start=%u size=%u (%.1f MB) end=%u\r\n", i, e[0], e[4], start, size,
                            size / 2048.0, start + size - 1);
  }
  Serial.printf("  sector 1 starts with: %.8s\r\n", bufR + 512);
  Serial.print("  sector 0 [0..63]: ");
  for (int i = 0; i < 64; i++) Serial.printf("%02X", bufR[i]);
  Serial.println();
}
static void hexdump(uint64_t lba, int n) {
  if (!cardOk || n < 1 || n > CHUNK || sdmmc_read_sectors(&card, bufR, lba, n) != ESP_OK) { Serial.println("read fail"); return; }
  for (int i = 0; i < n * 512; i += 32) {
    bool z = true; for (int k = 0; k < 32; k++) if (bufR[i + k]) z = false;
    if (z) continue;
    Serial.printf("%9llu+%03X: ", lba + i / 512, i % 512);
    for (int k = 0; k < 32; k++) Serial.printf("%02X", bufR[i + k]);
    Serial.print("  ");
    for (int k = 0; k < 32; k++) { char c = bufR[i + k]; Serial.print(c >= 32 && c < 127 ? c : '.'); }
    Serial.println();
  }
  Serial.println("[end dump]");
}
static uint64_t readNum() {
  String s = Serial.readStringUntil('\n'); s.trim();
  return strtoull(s.c_str(), nullptr, 10);
}
static bool allowed() {
  if (hasMbr && !forced) { Serial.println("!! partition table found on sector 0 — send 'f' to allow writes"); return false; }
  return true;
}

static void bar(const char *tag, uint64_t done, uint64_t total, uint32_t t0) {
  int pct = done * 100 / total;
  int fill = pct / 4;
  char b[26]; for (int i = 0; i < 25; i++) b[i] = i < fill ? '#' : '.'; b[25] = 0;
  float s = (millis() - t0) / 1000.0f;
  Serial.printf("  %s [%s] %3d%%  %4llu/%llu MB  %5.1f MB/s\r\n", tag, b, pct, done >> 20, total >> 20,
                s > 0 ? (done / 1048576.0f) / s : 0);
}

// ---------- tests ----------
static void testSpeed() {
  if (!cardOk || !allowed()) return;
  Serial.println("\r\n== Speed vs transfer size (8 MB per point) ==");
  Serial.println("   block      write MB/s   read MB/s");
  const int sizes[] = {1, 8, 32, 128};
  uint64_t base = TEST_BASE;
  for (int n : sizes) {
    uint64_t total = 8ull * 1024 * 1024 / 512;
    if (n == 1) total = 2048;  // 1 MB for single-sector, it is slow
    fillPat(bufW, base, n, 1);
    uint32_t t = micros();
    for (uint64_t s = 0; s < total; s += n) { if (sdmmc_write_sectors(&card, bufW, base + s, n) != ESP_OK) { fail(); break; } if ((s & 255) == 0) blueTick(); }
    float tw = (micros() - t) / 1e6;
    t = micros();
    for (uint64_t s = 0; s < total; s += n) { if (sdmmc_read_sectors(&card, bufR, base + s, n) != ESP_OK) { fail(); break; } if ((s & 255) == 0) blueTick(); }
    float tr = (micros() - t) / 1e6;
    float mb = total * 512 / 1048576.0f;
    Serial.printf("  %4d x512   %8.2f     %8.2f   ", n, mb / tw, mb / tr);
    int bars = (int)(mb / tr);
    for (int i = 0; i < bars; i++) Serial.print("▇");
    Serial.println();
  }
  led(LED_B, 0);
}

static bool testBig(uint32_t seed) {
  if (!cardOk || !allowed()) return false;
  uint64_t bytes = (uint64_t)BIG_MB << 20, secs = bytes / 512, base = TEST_BASE;
  Serial.printf("\r\n== Sequential write+verify %d MB from LBA %llu (seed %08X) ==\r\n", BIG_MB, base, seed);
  uint32_t t0 = millis(); uint64_t step = secs / 10;
  for (uint64_t s = 0; s < secs; s += CHUNK) {
    fillPat(bufW, base + s, CHUNK, seed);
    if (sdmmc_write_sectors(&card, bufW, base + s, CHUNK) != ESP_OK) { Serial.printf("  WRITE ERROR at LBA %llu\r\n", base + s); fail(); return false; }
    if ((s / CHUNK) % 16 == 0) blueTick();
    if ((s + CHUNK) % step < CHUNK) bar("write ", (s + CHUNK) * 512, bytes, t0);
  }
  t0 = millis(); uint64_t bad = 0;
  for (uint64_t s = 0; s < secs; s += CHUNK) {
    if (sdmmc_read_sectors(&card, bufR, base + s, CHUNK) != ESP_OK) { Serial.printf("  READ ERROR at LBA %llu\r\n", base + s); fail(); return false; }
    int64_t off = checkPat(bufR, base + s, CHUNK, seed);
    if (off >= 0) {
      if (bad < 5) Serial.printf("  MISMATCH LBA %llu byte %lld: exp %02X got %02X\r\n", base + s + off / 512, off % 512, bufW[off], bufR[off]);
      bad++; fail();
    }
    if ((s / CHUNK) % 16 == 0) blueTick();
    if ((s + CHUNK) % step < CHUNK) bar("verify", (s + CHUNK) * 512, bytes, t0);
  }
  led(LED_B, 0);
  Serial.printf("  RESULT: %s (%llu bad chunks)\r\n", bad ? "FAIL" : "PASS", bad);
  return !bad;
}

static bool testRandom(int ops, uint32_t seed, bool verbose) {
  if (!cardOk || !allowed()) return false;
  uint64_t span = card.csd.capacity - TEST_BASE - CHUNK;
  uint32_t r = seed | 1, t0 = millis(); int bad = 0;
  uint32_t hist[8] = {0};
  if (verbose) Serial.printf("\r\n== Random write/verify: %d ops over %.1f GB ==\r\n", ops, span * 512 / 1e9);
  for (int i = 0; i < ops; i++) {
    r = xs(r); uint64_t lba = TEST_BASE + ((uint64_t)r * 7919 + (r >> 7)) % span;
    r = xs(r); int n = 1 << (r % 8);  // 1..128 sectors
    hist[r % 8]++;
    fillPat(bufW, lba, n, seed ^ i);
    uint32_t t = micros();
    if (sdmmc_write_sectors(&card, bufW, lba, n) != ESP_OK || sdmmc_read_sectors(&card, bufR, lba, n) != ESP_OK) {
      Serial.printf("  I/O ERROR op %d LBA %llu n=%d\r\n", i, lba, n); fail(); bad++; continue;
    }
    int64_t off = checkPat(bufR, lba, n, seed ^ i);
    if (off >= 0) { Serial.printf("  MISMATCH op %d LBA %llu n=%d byte %lld\r\n", i, lba, n, off); fail(); bad++; }
    blueTick();
    if (verbose && i % (ops / 8) == 0)
      Serial.printf("  op %4d  LBA %9llu  %3d sect  %5lu us  %s\r\n", i, lba, n, micros() - t, off >= 0 ? "BAD" : "ok");
  }
  led(LED_B, 0);
  float s = (millis() - t0) / 1000.0f;
  if (verbose) {
    Serial.printf("  %d ops in %.1f s = %.0f ops/s, errors: %d\r\n", ops, s, ops / s, bad);
    Serial.print("  block-size histogram: ");
    for (int k = 0; k < 8; k++) Serial.printf("%d:%u ", 1 << k, hist[k]);
    Serial.printf("\r\n  RESULT: %s\r\n", bad ? "FAIL" : "PASS");
  }
  return !bad;
}

static void testBusMatrix() {
  Serial.println("\r\n== Bus width / clock matrix (init + 64 KB R/W check) ==");
  Serial.println("  slot width   clock    init  data");
  const int widths[] = {1, 4, 8}, freqs[] = {400, 10000, 20000, 26000, 40000};
  for (int sl = 0; sl < 2; sl++)
    for (int w : widths)
      for (int f : freqs) {
        if (w == 8 && sl == 1) continue;
        bool ok = cardInit(w, f, sl, true);
        bool data = false;
        if (ok) {
          probeMbr();
          if (hasMbr && !forced) {  // read-only check: read 64 KB twice, compare, and match the 8-bit reference
            data = sdmmc_read_sectors(&card, bufR, 0, CHUNK) == ESP_OK && sdmmc_read_sectors(&card, bufW, 0, CHUNK) == ESP_OK &&
                   !memcmp(bufR, bufW, CHUNK * 512) && bufR[510] == 0x55 && bufR[511] == 0xAA;
          } else {
            fillPat(bufW, TEST_BASE, CHUNK, f + w);
            data = sdmmc_write_sectors(&card, bufW, TEST_BASE, CHUNK) == ESP_OK &&
                   sdmmc_read_sectors(&card, bufR, TEST_BASE, CHUNK) == ESP_OK &&
                   checkPat(bufR, TEST_BASE, CHUNK, f + w) < 0;
          }
        }
        Serial.printf("   %d    %d-bit  %5d kHz  %s  %s\r\n", sl, w, ok ? card.real_freq_khz : f,
                      ok ? " OK " : "FAIL", ok ? (data ? " OK" : "FAIL") : "  -");
        blueTick();
      }
  led(LED_B, 0);
  cardInit(8, 40000, 0);
  probeMbr();
  Serial.println("  (back to 8-bit 40 MHz)");
}

// Read-only: read the whole device, count errors, measure throughput, checksum.
static void testScan() {
  if (!cardOk) return;
  uint64_t secs = card.csd.capacity, bytes = secs * 512, step = secs / 40;
  Serial.printf("\r\n== Full read-only surface scan: %.2f GB ==\r\n", bytes / 1e9);
  uint32_t t0 = millis(), sum = 0, worst = 0; uint64_t errs = 0, zero = 0;
  for (uint64_t s = 0; s < secs; s += CHUNK) {
    int n = (secs - s) < CHUNK ? secs - s : CHUNK;
    uint32_t t = micros();
    if (sdmmc_read_sectors(&card, bufR, s, n) != ESP_OK) { if (errs < 5) Serial.printf("  READ ERROR LBA %llu\r\n", s); errs++; fail(); continue; }
    t = micros() - t; if (t > worst) worst = t;
    uint32_t *w = (uint32_t *)bufR; bool z = true;
    for (int i = 0; i < n * 128; i++) { sum = (sum << 1 | sum >> 31) ^ w[i]; if (w[i]) z = false; }
    if (z) zero += n;
    if ((s / CHUNK) % 32 == 0) blueTick();
    if ((s + CHUNK) % step < CHUNK) bar("scan", (s + n) * 512, bytes, t0);
    if (Serial.available()) { Serial.read(); Serial.println("  aborted"); break; }
  }
  led(LED_B, 0);
  Serial.printf("  errors %llu, empty (all-zero) %.1f%%, worst 64KB read %lu us, checksum %08X\r\n", errs, zero * 100.0 / secs, worst, sum);
  Serial.printf("  RESULT: %s\r\n", errs ? "FAIL" : "PASS");
}

static void soak() {
  Serial.println("\r\n== SOAK: random write/verify forever. Any key stops. ==");
  uint32_t cyc = 0, t0 = millis(), seed = esp_random();
  uint64_t bytes = 0;
  while (!Serial.available()) {
    bool ok = testRandom(200, seed + cyc, false);
    bytes += 200ull * 64 * 512 * 2;  // approx (avg 32 sectors, w+r)
    cyc++;
    led(LED_G, ok); delay(30); led(LED_G, 0);
    float s = (millis() - t0) / 1000.0f;
    Serial.printf("  cycle %5u | %6.1f s | ~%6.0f MB moved | errors %llu | heap %u | %s\r\n", cyc, s, bytes / 1048576.0, totalErr,
                  ESP.getFreeHeap(), ok ? "ok" : "ERROR");
  }
  while (Serial.available()) Serial.read();
  Serial.println("  soak stopped");
}

static void runAll() {
  uint32_t t = millis();
  int pass = 0, n = 0;
  if (!cardOk && !cardInit(8, 40000, 0)) { fail(); return; }
  probeMbr();
  printInfo();
  testSpeed();
  n++; pass += testBig(esp_random());
  n++; pass += testRandom(800, esp_random(), true);
  Serial.printf("\r\n╔══════════════════════════════════╗\r\n║  SUMMARY: %d/%d passed, %5.1f s     ║\r\n╚══════════════════════════════════╝\r\n",
                pass, n, (millis() - t) / 1000.0f);
  if (pass == n) { for (int i = 0; i < 6; i++) { led(LED_G, i % 2 == 0); delay(150); } }
}

static void help() {
  Serial.println("\r\nKvadrat eMMC stress — commands:");
  Serial.println("  a  run all (info, speed, 256 MB verify, random)   i  card info");
  Serial.println("  p  speed table      b  256 MB sequential verify    x  random R/W");
  Serial.println("  m  bus width/clock matrix (incl. 4-bit)            s  soak (endless)");
  Serial.println("  r  full read-only surface scan (safe)              d  partition table");
  Serial.println("  l  LED test         f  allow writes even with MBR  h  help");
}

void setup() {
  pinMode(LED_R, OUTPUT); pinMode(LED_G, OUTPUT); pinMode(LED_B, OUTPUT);
  ledsOff();
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  bootShow();
  bufW = (uint8_t *)heap_caps_malloc(CHUNK * 512, MALLOC_CAP_DMA);
  bufR = (uint8_t *)heap_caps_malloc(CHUNK * 512, MALLOC_CAP_DMA);
  Serial.println("\r\n\r\n  _  __                 _           _   ");
  Serial.println(" | |/ /_   ____ _  __| |_ __ __ _| |_ ");
  Serial.println(" | ' /\\ \\ / / _` |/ _` | '__/ _` | __|");
  Serial.println(" | . \\ \\ V / (_| | (_| | | | (_| | |_ ");
  Serial.println(" |_|\\_\\ \\_/ \\__,_|\\__,_|_|  \\__,_|\\__|  eMMC stress");
  Serial.printf("\r\nESP32-S3 %d MHz, PSRAM %u B, heap %u B\r\n", getCpuFrequencyMhz(), ESP.getPsramSize(), ESP.getFreeHeap());
  if (cardInit(8, 40000, 0)) { probeMbr(); printInfo(); led(LED_G, 1); delay(300); led(LED_G, 0); }
  else fail();
  help();
}

void loop() {
  static uint32_t hb;
  if (millis() - hb > 2000) { hb = millis(); if (!errLatched) { led(LED_G, 1); delay(40); led(LED_G, 0); } }
  if (!Serial.available()) { delay(5); return; }
  char c = Serial.read();
  switch (c) {
    case 'a': runAll(); break;
    case 'i': printInfo(); break;
    case 'd': dumpMbr(); break;
    case 'r': testScan(); break;
    case 'v': { uint64_t lba = readNum(); hexdump(lba, 1); break; }       // v<lba>\r\n
    case 'V': { uint64_t lba = readNum(); hexdump(lba, CHUNK); break; }   // V<lba>\r\n : 64 KB, non-zero lines only
    case 'p': testSpeed(); break;
    case 'b': testBig(esp_random()); break;
    case 'x': testRandom(800, esp_random(), true); break;
    case 'm': testBusMatrix(); break;
    case 's': soak(); break;
    case 'l': for (int p : {LED_R, LED_G, LED_B}) { led(p, 1); delay(400); led(p, 0); } errLatched = false; Serial.println("LEDs R,G,B; error latch cleared"); break;
    case 'f': forced = true; Serial.println("writes allowed"); break;
    case 'h': case '?': help(); break;
    default: return;
  }
  Serial.println("\r\n> ready (h = help)");
}
