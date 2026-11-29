// Meme engine: event -> animation from the eMMC.
//
// The eMMC is a FAT volume mounted at /emmc (8-bit bus through ESP-IDF; the Arduino SD_MMC library
// only does 1/4-bit and 4-bit does not work on this board). Animations live in
//   /emmc/memes/<event>/<anything>.cba
// and one of the files in the event's folder is picked at random. Adding a meme = dropping a file
// (tools/cubitch_tool.py converts a GIF and uploads it over Wi-Fi).
//
// .cba file: 16-byte header + frames of raw RGB565, big-endian, row by row.
//   0  char[4] "CBA1"      4  u16 width     6  u16 height
//   8  u16 frames         10  u16 ms per frame        12  u32 reserved
// Frames are streamed to the display in strips, so no frame buffer (and no PSRAM) is needed.
#pragma once
#include <Adafruit_GC9A01A.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "driver/sdmmc_host.h"
#include "esp_heap_caps.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "Config.h"

#define EMMC_MOUNT "/emmc"
#define MEME_ROOT EMMC_MOUNT "/memes"

class Memes {
 public:
  bool begin() {
    pinMode(Pin::EMMC_RST, OUTPUT);
    digitalWrite(Pin::EMMC_RST, LOW); delay(5);
    digitalWrite(Pin::EMMC_RST, HIGH); delay(5);
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = 40000;
    host.flags &= ~SDMMC_HOST_FLAG_DDR;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 8;
    slot.clk = (gpio_num_t)Pin::EMMC_CLK; slot.cmd = (gpio_num_t)Pin::EMMC_CMD;
    slot.d0 = (gpio_num_t)Pin::EMMC_D0; slot.d1 = (gpio_num_t)Pin::EMMC_D1;
    slot.d2 = (gpio_num_t)Pin::EMMC_D2; slot.d3 = (gpio_num_t)Pin::EMMC_D3;
    slot.d4 = (gpio_num_t)Pin::EMMC_D4; slot.d5 = (gpio_num_t)Pin::EMMC_D5;
    slot.d6 = (gpio_num_t)Pin::EMMC_D6; slot.d7 = (gpio_num_t)Pin::EMMC_D7;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_vfs_fat_sdmmc_mount_config_t cfg = {};
    cfg.format_if_mount_failed = allowFormat;  // a blank eMMC gets a FAT32 volume on first boot
    cfg.max_files = 6;  // meme + phrase + upload + 8 Ball list, with room to spare
    cfg.allocation_unit_size = 32 * 1024;
    esp_err_t e = esp_vfs_fat_sdmmc_mount(EMMC_MOUNT, &host, &slot, &cfg, &card);
    if (e != ESP_OK) { err = esp_err_to_name(e); return false; }
    mkdir(MEME_ROOT, 0777);
    mkdir(EMMC_MOUNT "/sounds", 0777);  // voice phrases, see Sound.h
    strip = (uint8_t *)heap_caps_malloc(STRIP_ROWS * 240 * 2, MALLOC_CAP_DMA);
    mounted = strip != nullptr;
    if (!mounted) err = "no RAM for the strip buffer";
    return mounted;
  }
  bool ok() const { return mounted; }
  const char *error() const { return err; }
  bool allowFormat = true;

  bool space(double &totalGb, double &freeGb) {
    uint64_t total = 0, free = 0;
    if (!mounted || esp_vfs_fat_info(EMMC_MOUNT, &total, &free) != ESP_OK) return false;
    totalGb = total / 1e9;
    freeGb = free / 1e9;
    return true;
  }
  void info(Print &out) {
    if (!mounted) { out.printf("eMMC: not mounted (%s)\r\n", err); return; }
    uint64_t total = 0, free = 0;
    esp_vfs_fat_info(EMMC_MOUNT, &total, &free);
    out.printf("eMMC: %s, FAT volume %.2f GB, free %.2f GB\r\n", card->cid.name, total / 1e9, free / 1e9);
  }

  // Lists every event folder with its files.
  void list(Print &out) {
    if (!mounted) { out.print("eMMC not mounted\r\n"); return; }
    DIR *d = opendir(MEME_ROOT);
    if (!d) return;
    int n = 0;
    while (dirent *e = readdir(d)) {
      if (e->d_type != DT_DIR) continue;
      char p[300];
      snprintf(p, sizeof p, MEME_ROOT "/%s", e->d_name);
      DIR *s = opendir(p);
      if (!s) continue;
      out.printf("%s:\r\n", e->d_name);
      while (dirent *f = readdir(s)) {
        char fp[600];
        struct stat st;
        snprintf(fp, sizeof fp, "%s/%s", p, f->d_name);
        if (stat(fp, &st) == 0) { out.printf("  %-28s %8ld KB\r\n", f->d_name, (long)(st.st_size / 1024)); n++; }
      }
      closedir(s);
    }
    closedir(d);
    if (!n) out.print("no memes yet: upload with tools/cubitch_tool.py\r\n");
  }

  // Starts a random animation of the event. popup = slide in from the bottom edge, play, slide out.
  bool trigger(const char *event, bool popup = false) {
    if (!mounted || !enabled) return false;
    char dir[96];
    snprintf(dir, sizeof dir, MEME_ROOT "/%s", event);
    DIR *d = opendir(dir);
    if (!d) return false;
    int count = 0;
    while (dirent *e = readdir(d)) if (isCba(e->d_name)) count++;
    if (!count) { closedir(d); return false; }
    int pick = esp_random() % count;
    rewinddir(d);
    char path[400] = "";
    while (dirent *e = readdir(d))
      if (isCba(e->d_name) && pick-- == 0) { snprintf(path, sizeof path, "%s/%s", dir, e->d_name); break; }
    closedir(d);
    return path[0] && open(path, popup);
  }

  bool open(const char *path, bool popup) {
    stop();
    fd = ::open(path, O_RDONLY);
    if (fd < 0) return false;
    uint8_t h[16];
    if (read(fd, h, 16) != 16 || memcmp(h, "CBA1", 4)) { stop(); return false; }
    w = h[4] | h[5] << 8; hgt = h[6] | h[7] << 8; frames = h[8] | h[9] << 8; frameMs = h[10] | h[11] << 8;
    if (!w || !hgt || w > 240 || hgt > 240 || !frames) { stop(); return false; }
    if (frameMs < 20) frameMs = 20;
    pop = popup;
    frame = 0;
    phase = pop ? SLIDE_IN : PLAY;
    slide = pop ? SLIDE_STEPS : 0;
    started = false;
    nextAt = millis();
    playUntil = 0;
    return true;
  }

  bool playing() const { return fd >= 0; }
  void stop() {
    if (fd >= 0) close(fd);
    fd = -1;
  }

  // Draws the next frame when it is due. Returns false once, when the animation has ended
  // (the caller then repaints its own screen).
  bool update(Adafruit_GC9A01A &tft) {
    if (fd < 0) return false;
    uint32_t now = millis();
    if ((int32_t)(now - nextAt) < 0) return true;
    int x0 = (240 - w) / 2;
    int yRest = pop ? 240 - hgt : (240 - hgt) / 2;  // popups sit on the bottom edge
    if (!started) {
      started = true;
      if (!pop && (w < 240 || hgt < 240)) tft.fillScreen(0);
      playUntil = now + MIN_PLAY_MS;
    }
    int y = yRest + (int)((240 - yRest) * slide / SLIDE_STEPS);
    if (phase == SLIDE_OUT && y > lastY) tft.fillRect(x0, lastY, w, y - lastY, 0);
    if (y < 240) drawFrame(tft, x0, y);
    lastY = y;
    switch (phase) {
      case SLIDE_IN:
        nextAt = now + 25;
        if (--slide <= 0) { slide = 0; phase = PLAY; playUntil = now + MIN_PLAY_MS; }
        break;
      case PLAY:
        nextAt = now + frameMs;
        if (++frame >= frames) {
          frame = 0;
          if ((int32_t)(now - playUntil) >= 0) {
            if (pop) { phase = SLIDE_OUT; frame = frames - 1; } else { stop(); return false; }
          }
        }
        break;
      case SLIDE_OUT:
        nextAt = now + 25;
        if (++slide > SLIDE_STEPS) { stop(); return false; }
        break;
    }
    return true;
  }

  bool enabled = true;

 private:
  enum Phase : uint8_t { SLIDE_IN, PLAY, SLIDE_OUT };
  static constexpr int STRIP_ROWS = 8, SLIDE_STEPS = 10;  // 3.8 KB of DMA-capable (internal) RAM
  static constexpr uint32_t MIN_PLAY_MS = 3000;
  sdmmc_card_t *card = nullptr;
  bool mounted = false;
  const char *err = "not started";
  uint8_t *strip = nullptr;
  int fd = -1;
  uint16_t w = 0, hgt = 0, frames = 0, frameMs = 80, frame = 0;
  bool pop = false, started = false;
  Phase phase = PLAY;
  int slide = 0, lastY = 240;
  uint32_t nextAt = 0, playUntil = 0;

  static bool isCba(const char *n) {
    size_t l = strlen(n);
    return l > 4 && !strcasecmp(n + l - 4, ".cba");
  }
  void drawFrame(Adafruit_GC9A01A &tft, int x0, int y) {
    int rows = hgt;
    if (y + rows > 240) rows = 240 - y;
    if (rows <= 0) return;
    lseek(fd, 16 + (off_t)frame * w * hgt * 2, SEEK_SET);
    tft.startWrite();
    tft.setAddrWindow(x0, y, w, rows);
    while (rows > 0) {
      int n = rows > STRIP_ROWS ? STRIP_ROWS : rows;
      int bytes = n * w * 2;
      if (read(fd, strip, bytes) != bytes) break;
      tft.writePixels((uint16_t *)strip, n * w, true, true);
      rows -= n;
    }
    tft.endWrite();
  }
};
