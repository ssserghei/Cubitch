// Kvadrat storage test: internal SPI flash + eMMC (U2 KLM8G1GETF-B041)
// eMMC test is non-destructive: original sectors are backed up and restored.
#include <Arduino.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"

#define P Serial.printf

// pins from Kvadrat_2.0.kicad_sch
#define EMMC_CLK 6
#define EMMC_CMD 11
#define EMMC_D0 7
#define EMMC_D1 8
#define EMMC_D2 9
#define EMMC_D3 10
#define EMMC_D4 16
#define EMMC_D5 17
#define EMMC_D6 5
#define EMMC_D7 18
#define EMMC_RST 48

static inline uint32_t pat(uint32_t addr, uint32_t seed) {
  uint32_t x = addr * 2654435761u ^ seed; x ^= x >> 13; x *= 0x5bd1e995; x ^= x >> 15; return x;
}
static void fill(uint8_t* b, size_t n, uint32_t base, uint32_t seed) {
  uint32_t* w = (uint32_t*)b; for (size_t i = 0; i < n / 4; i++) w[i] = pat(base + i * 4, seed);
}
static size_t check(const uint8_t* b, size_t n, uint32_t base, uint32_t seed, uint32_t* firstBad) {
  const uint32_t* w = (const uint32_t*)b; size_t bad = 0;
  for (size_t i = 0; i < n / 4; i++) if (w[i] != pat(base + i * 4, seed)) { if (!bad && firstBad) *firstBad = base + i * 4; bad++; }
  return bad;
}
static double mbps(size_t bytes, uint64_t us) { return us ? (bytes / 1048576.0) / (us / 1e6) : 0; }

// ================= SPI flash =================
void spiFlashTest() {
  P("\n===== SPI FLASH TEST =====\n");
  uint32_t id = 0, size = 0; esp_flash_read_id(NULL, &id); esp_flash_get_size(NULL, &size);
  P("JEDEC id 0x%06lX, size %lu MB\n", (unsigned long)id, (unsigned long)(size >> 20));
  const uint32_t START = 0x400000, LEN = 0x400000;  // upper 4 MB, outside the 4 MB partition table
  const size_t CH = 64 * 1024;
  uint8_t* buf = (uint8_t*)heap_caps_malloc(CH, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  P("Region 0x%06lX..0x%06lX (%lu KB)\n", (unsigned long)START, (unsigned long)(START + LEN - 1), (unsigned long)(LEN >> 10));
  uint64_t t = esp_timer_get_time();
  esp_err_t e = esp_flash_erase_region(NULL, START, LEN);
  uint64_t te = esp_timer_get_time() - t;
  P("erase: %s, %.1f s (%.2f MB/s)\n", esp_err_to_name(e), te / 1e6, mbps(LEN, te));
  size_t notBlank = 0;
  for (uint32_t a = START; a < START + LEN; a += CH) { esp_flash_read(NULL, buf, a, CH); for (size_t i = 0; i < CH; i++) if (buf[i] != 0xFF) notBlank++; }
  P("blank check after erase: %u non-FF bytes\n", (unsigned)notBlank);
  uint64_t tw = 0, tr = 0; size_t bad = 0; uint32_t fb = 0; esp_err_t we = ESP_OK;
  for (uint32_t a = START; a < START + LEN; a += CH) {
    fill(buf, CH, a, 0xA5A5F00D); t = esp_timer_get_time();
    esp_err_t r = esp_flash_write(NULL, buf, a, CH); tw += esp_timer_get_time() - t; if (r) we = r;
  }
  for (uint32_t a = START; a < START + LEN; a += CH) {
    t = esp_timer_get_time(); esp_flash_read(NULL, buf, a, CH); tr += esp_timer_get_time() - t;
    uint32_t f = 0; size_t b = check(buf, CH, a, 0xA5A5F00D, &f); if (b && !bad) fb = f; bad += b;
  }
  P("write: %s, %.2f MB/s\n", esp_err_to_name(we), mbps(LEN, tw));
  P("read : %.2f MB/s\n", mbps(LEN, tr));
  P("verify: %u bad words", (unsigned)bad); if (bad) P(", first at 0x%06lX", (unsigned long)fb); P("\n");
  esp_flash_erase_region(NULL, START, LEN);
  P("SPI FLASH RESULT: %s\n", (e == ESP_OK && we == ESP_OK && !bad && !notBlank) ? "PASS" : "FAIL");
  heap_caps_free(buf);
}

// ================= eMMC =================
sdmmc_card_t card;
bool hostUp = false;
bool emmcInit(int width, int khz) {
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.max_freq_khz = khz;
  host.flags &= ~SDMMC_HOST_FLAG_DDR;
  if (width == 4) host.flags &= ~SDMMC_HOST_FLAG_8BIT;
  if (width == 1) host.flags = SDMMC_HOST_FLAG_1BIT;
  sdmmc_slot_config_t s = SDMMC_SLOT_CONFIG_DEFAULT();
  s.width = width;
  s.clk = (gpio_num_t)EMMC_CLK; s.cmd = (gpio_num_t)EMMC_CMD;
  s.d0 = (gpio_num_t)EMMC_D0; s.d1 = (gpio_num_t)EMMC_D1; s.d2 = (gpio_num_t)EMMC_D2; s.d3 = (gpio_num_t)EMMC_D3;
  s.d4 = (gpio_num_t)EMMC_D4; s.d5 = (gpio_num_t)EMMC_D5; s.d6 = (gpio_num_t)EMMC_D6; s.d7 = (gpio_num_t)EMMC_D7;
  s.cd = SDMMC_SLOT_NO_CD; s.wp = SDMMC_SLOT_NO_WP;
  s.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
  if (hostUp) { sdmmc_host_deinit(); hostUp = false; }
  esp_err_t e = sdmmc_host_init(); if (e) { P("host_init: %s\n", esp_err_to_name(e)); return false; }
  hostUp = true;
  e = sdmmc_host_init_slot(SDMMC_HOST_SLOT_1, &s); if (e) { P("init_slot: %s\n", esp_err_to_name(e)); return false; }
  memset(&card, 0, sizeof(card));
  e = sdmmc_card_init(&host, &card);
  P("card_init width=%d max=%d kHz: %s\n", width, khz, esp_err_to_name(e));
  return e == ESP_OK;
}

void printCard() {
  sdmmc_card_t* c = &card;
  uint64_t bytes = (uint64_t)c->csd.capacity * c->csd.sector_size;
  P("type: %s, name '%s', MID 0x%02X, OID 0x%04X, rev %d, serial 0x%08lX\n",
    c->is_mmc ? "MMC/eMMC" : "SD", c->cid.name, c->cid.mfg_id, c->cid.oem_id, c->cid.revision,
    (unsigned long)c->cid.serial);
  P("capacity: %lu sectors x %d = %.2f GB (%.0f MiB)\n", (unsigned long)c->csd.capacity, c->csd.sector_size, bytes / 1e9, bytes / 1048576.0);
  P("bus: width %d, clock %d kHz (real %d kHz), DDR %d, ext_csd rev %d\n", 1 << c->log_bus_width,
    c->max_freq_khz, c->real_freq_khz, c->is_ddr, c->ext_csd.rev);
}

// non-destructive test of nsec sectors at lba using a backup in PSRAM
bool emmcBlockTest(uint32_t lba, uint32_t nsec, uint32_t seed, bool report) {
  const uint32_t CHS = 64;  // 32 KB per transfer
  const size_t CHB = CHS * 512;
  uint8_t* io = (uint8_t*)heap_caps_malloc(CHB, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  uint8_t* bak = (uint8_t*)heap_caps_malloc((size_t)nsec * 512, MALLOC_CAP_SPIRAM);
  if (!io || !bak) { P("alloc failed\n"); heap_caps_free(io); heap_caps_free(bak); return false; }
  esp_err_t e = ESP_OK, er = ESP_OK; uint64_t tw = 0, tr = 0, t; size_t bad = 0; uint32_t fb = 0;
  for (uint32_t i = 0; i < nsec && !e; i += CHS) { e = sdmmc_read_sectors(&card, io, lba + i, CHS); memcpy(bak + (size_t)i * 512, io, CHB); }
  if (e) { P("backup read @%lu: %s (nothing written)\n", (unsigned long)lba, esp_err_to_name(e)); heap_caps_free(io); heap_caps_free(bak); return false; }
  for (uint32_t i = 0; i < nsec && !e; i += CHS) {
    fill(io, CHB, (lba + i) * 512, seed); t = esp_timer_get_time();
    e = sdmmc_write_sectors(&card, io, lba + i, CHS); tw += esp_timer_get_time() - t;
  }
  if (e) P("write @%lu: %s\n", (unsigned long)lba, esp_err_to_name(e));
  for (uint32_t i = 0; i < nsec && !er; i += CHS) {
    t = esp_timer_get_time(); er = sdmmc_read_sectors(&card, io, lba + i, CHS); tr += esp_timer_get_time() - t;
    uint32_t f = 0; size_t b = check(io, CHB, (lba + i) * 512, seed, &f); if (b && !bad) fb = f; bad += b;
  }
  if (er) P("read @%lu: %s\n", (unsigned long)lba, esp_err_to_name(er));
  esp_err_t rs = ESP_OK; size_t rbad = 0;
  for (uint32_t i = 0; i < nsec; i += CHS) { memcpy(io, bak + (size_t)i * 512, CHB); esp_err_t x = sdmmc_write_sectors(&card, io, lba + i, CHS); if (x) rs = x; }
  for (uint32_t i = 0; i < nsec; i += CHS) { sdmmc_read_sectors(&card, io, lba + i, CHS); if (memcmp(io, bak + (size_t)i * 512, CHB)) rbad++; }
  if (rs || rbad) P("RESTORE @%lu: %s, %u chunks differ\n", (unsigned long)lba, esp_err_to_name(rs), (unsigned)rbad);
  if (report) {
    P("  %lu KB @ LBA %lu: write %.2f MB/s, read %.2f MB/s, bad words %u", (unsigned long)(nsec / 2), (unsigned long)lba,
      mbps((size_t)nsec * 512, tw), mbps((size_t)nsec * 512, tr), (unsigned)bad);
    if (bad) P(" (first byte addr 0x%lX)", (unsigned long)fb);
    P("\n");
  } else if (bad) P("  spot LBA %lu: %u bad words\n", (unsigned long)lba, (unsigned)bad);
  heap_caps_free(io); heap_caps_free(bak);
  return !e && !er && !bad && !rs && !rbad;
}

bool emmcSuite(const char* tag) {
  P("-- %s --\n", tag);
  uint32_t cap = card.csd.capacity;
  bool ok = emmcBlockTest(cap / 2, 8192, 0x1234 ^ cap, true);  // 4 MB in the middle
  int spotsOk = 0;
  for (int k = 0; k < 32; k++) {  // 32 spots spread over the whole device (address check)
    uint32_t lba = (uint32_t)(((uint64_t)cap - 64) * k / 31) & ~63u;
    if (emmcBlockTest(lba, 64, 0xBEEF + k, false)) spotsOk++;
  }
  P("  spots across device: %d/32 OK\n", spotsOk);
  return ok && spotsOk == 32;
}

void emmcTest() {
  P("\n===== eMMC TEST =====\n");
  pinMode(EMMC_RST, OUTPUT); digitalWrite(EMMC_RST, LOW); delay(5); digitalWrite(EMMC_RST, HIGH); delay(5);
  int widths[3] = {8, 4, 1}; int okWidth = 0;
  for (int i = 0; i < 3; i++) if (emmcInit(widths[i], 20000)) { okWidth = widths[i]; break; }
  if (!okWidth) { P("eMMC RESULT: FAIL (card does not initialise in any bus width)\n"); return; }
  printCard();
  bool ok = emmcSuite("20 MHz");
  if (emmcInit(okWidth, 40000)) { printCard(); ok &= emmcSuite("40 MHz"); }
  else { P("40 MHz init failed\n"); ok = false; }
  if (okWidth == 8) {  // 4-bit and 1-bit too, to isolate D4..D7 / D1..D3 faults
    int ws[2] = {4, 1};
    for (int i = 0; i < 2; i++) {
      if (emmcInit(ws[i], 20000)) { bool r = emmcBlockTest(card.csd.capacity / 3, 2048, 0x77 + ws[i], true); P("  width %d: %s\n", ws[i], r ? "OK" : "FAIL"); ok &= r; }
      else ok = false;
    }
  }
  P("eMMC RESULT: %s (best width %d)\n", ok ? "PASS" : "FAIL", okWidth);
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis(); while (!Serial && millis() - t0 < 8000) delay(10);
  delay(4000);
  P("\n#### Kvadrat storage test start, PSRAM %u B free ####\n", (unsigned)ESP.getFreePsram());
  spiFlashTest();
  emmcTest();
  P("\n#### DONE ####\n");
}
void loop() { delay(1000); }
