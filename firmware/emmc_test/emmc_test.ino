// Kvadrat 2.0 — eMMC bring-up test (ESP32-S3-WROOM-1-N8R8 + KLM8G1GETF)
// Pins taken from Kvadrat_2.0.kicad_sch netlist.
// Serial (USB-Serial/JTAG) 115200. Send 'r' to rerun the test sweep.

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

static sdmmc_card_t card;

static void emmcReset() {
  pinMode(PIN_RST, OUTPUT);
  digitalWrite(PIN_RST, LOW);
  delay(5);
  digitalWrite(PIN_RST, HIGH);
  delay(5);
}

static bool emmcInit(int width, int freqKhz) {
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.max_freq_khz = freqKhz;
  host.flags &= ~SDMMC_HOST_FLAG_DDR;
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.width = width;
  slot.clk = (gpio_num_t)PIN_CLK;
  slot.cmd = (gpio_num_t)PIN_CMD;
  slot.d0 = (gpio_num_t)PIN_D0;
  slot.d1 = (gpio_num_t)PIN_D1;
  slot.d2 = (gpio_num_t)PIN_D2;
  slot.d3 = (gpio_num_t)PIN_D3;
  slot.d4 = (gpio_num_t)PIN_D4;
  slot.d5 = (gpio_num_t)PIN_D5;
  slot.d6 = (gpio_num_t)PIN_D6;
  slot.d7 = (gpio_num_t)PIN_D7;
  slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

  esp_err_t err = sdmmc_host_init();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
    Serial.printf("  host_init: %s\r\n", esp_err_to_name(err));
    return false;
  }
  err = sdmmc_host_init_slot(host.slot, &slot);
  if (err != ESP_OK) {
    Serial.printf("  init_slot: %s\r\n", esp_err_to_name(err));
    sdmmc_host_deinit();
    return false;
  }
  memset(&card, 0, sizeof(card));
  err = sdmmc_card_init(&host, &card);
  if (err != ESP_OK) {
    Serial.printf("  card_init: %s (0x%x)\r\n", esp_err_to_name(err), err);
    sdmmc_host_deinit();
    return false;
  }
  return true;
}

static void printInfo() {
  uint64_t bytes = (uint64_t)card.csd.capacity * card.csd.sector_size;
  Serial.printf("  type=%s name='%s' mfg=0x%02X oem=0x%04X rev=%d serial=0x%08X date=%d/%d\r\n",
                card.is_mmc ? "MMC" : "SD", card.cid.name, card.cid.mfg_id, card.cid.oem_id,
                card.cid.revision, card.cid.serial, card.cid.date & 0xF, 2013 + (card.cid.date >> 4));
  Serial.printf("  sectors=%u x %u = %.2f GB, bus=%d-bit, freq=%d kHz, ext_csd rev=%d\r\n",
                card.csd.capacity, card.csd.sector_size, bytes / 1e9, 1 << card.log_bus_width,
                card.real_freq_khz, card.ext_csd.rev);
}

// Write/readback test on sectors near the end of the device; restores original data.
static bool rwTest() {
  const size_t N = 8;
  uint8_t *orig = (uint8_t *)heap_caps_malloc(512 * N, MALLOC_CAP_DMA);
  uint8_t *pat = (uint8_t *)heap_caps_malloc(512 * N, MALLOC_CAP_DMA);
  uint8_t *rd = (uint8_t *)heap_caps_malloc(512 * N, MALLOC_CAP_DMA);
  if (!orig || !pat || !rd) { Serial.println("  malloc fail"); return false; }
  size_t base = card.csd.capacity - 1024;
  bool ok = true;
  esp_err_t e = sdmmc_read_sectors(&card, orig, base, N);
  if (e != ESP_OK) { Serial.printf("  read orig: %s\r\n", esp_err_to_name(e)); ok = false; goto out; }
  for (int p = 0; p < 3 && ok; p++) {
    for (size_t i = 0; i < 512 * N; i++)
      pat[i] = p == 0 ? 0x55 : p == 1 ? 0xAA : (uint8_t)(i * 31 + (i >> 9) + 7);
    e = sdmmc_write_sectors(&card, pat, base, N);
    if (e != ESP_OK) { Serial.printf("  write: %s\r\n", esp_err_to_name(e)); ok = false; break; }
    memset(rd, 0, 512 * N);
    e = sdmmc_read_sectors(&card, rd, base, N);
    if (e != ESP_OK) { Serial.printf("  read: %s\r\n", esp_err_to_name(e)); ok = false; break; }
    if (memcmp(pat, rd, 512 * N)) {
      size_t i = 0; while (pat[i] == rd[i]) i++;
      Serial.printf("  MISMATCH pattern %d at byte %u: wrote %02X read %02X\r\n", p, i, pat[i], rd[i]);
      ok = false;
    }
  }
  if (sdmmc_write_sectors(&card, orig, base, N) != ESP_OK) Serial.println("  restore FAILED");
out:
  heap_caps_free(orig); heap_caps_free(pat); heap_caps_free(rd);
  Serial.printf("  R/W pattern test (sectors %u..%u): %s\r\n", base, base + N - 1, ok ? "OK" : "FAIL");
  return ok;
}

static void speedTest() {
  const size_t CH = 64;  // 32 KB per transfer
  const int REP = 64;    // 2 MB total
  uint8_t *buf = (uint8_t *)heap_caps_malloc(512 * CH, MALLOC_CAP_DMA);
  if (!buf) return;
  for (size_t i = 0; i < 512 * CH; i++) buf[i] = i;
  size_t base = card.csd.capacity / 2;
  uint32_t t = micros();
  for (int r = 0; r < REP; r++)
    if (sdmmc_write_sectors(&card, buf, base + r * CH, CH) != ESP_OK) { Serial.println("  speed write err"); goto out; }
  t = micros() - t;
  Serial.printf("  write 2 MB: %.2f MB/s\r\n", 2.0 * 1e6 / t);
  t = micros();
  for (int r = 0; r < REP; r++)
    if (sdmmc_read_sectors(&card, buf, base + r * CH, CH) != ESP_OK) { Serial.println("  speed read err"); goto out; }
  t = micros() - t;
  Serial.printf("  read  2 MB: %.2f MB/s\r\n", 2.0 * 1e6 / t);
out:
  heap_caps_free(buf);
}

static void sweep() {
  struct { int w, f; } modes[] = {{1, 400}, {1, 20000}, {4, 20000}, {4, 40000}, {8, 20000}, {8, 40000}, {8, 52000}};
  Serial.println("\r\n===== Kvadrat eMMC test =====");
  Serial.printf("PSRAM: %u bytes, free heap %u\r\n", ESP.getPsramSize(), ESP.getFreeHeap());
  for (auto &m : modes) {
    Serial.printf("\r\n--- %d-bit @ %d kHz ---\r\n", m.w, m.f);
    emmcReset();
    if (!emmcInit(m.w, m.f)) { Serial.println("  RESULT: INIT FAIL"); continue; }
    printInfo();
    bool ok = rwTest();
    if (ok && m.f >= 1000) speedTest();
    Serial.printf("  RESULT: %s\r\n", ok ? "PASS" : "FAIL");
    sdmmc_host_deinit();
  }
  Serial.println("\r\n===== done =====");
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  delay(500);
  sweep();
}

void loop() {
  if (Serial.available() && Serial.read() == 'r') sweep();
  delay(10);
}
