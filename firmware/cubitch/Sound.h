// I2S sound: MAX98357A (TX) + INMP441 (RX) on one full-duplex port, 32-bit stereo slots,
// same scheme as Home_alarm_ESP32-S3/AudioI2S. Notes and voice phrases are queued and played from a
// task, so the UI never blocks on audio.
//
// Phrases: recorded clips on the eMMC, one folder per event, a random file is picked:
//   /emmc/sounds/<event>/<anything>.wav
// WAV, PCM 16-bit, mono or stereo, any rate 8..48 kHz (resampled on the fly to the 16 kHz port).
// tools/cubitch_tool.py and the web page convert any audio file (mp3, m4a, ogg, wav) to 16 kHz mono.
#pragma once
#include <ESP_I2S.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include "Config.h"

#define SOUND_ROOT "/emmc/sounds"

class Sound {
 public:
  // hz = 0 -> pause. hz2: a second voice (bass) under the first. timbre: TIMBRE_* bits, 0 = the plain beep.
  struct Note { uint16_t hz; uint16_t ms; uint16_t hz2 = 0; uint8_t timbre = 0; };
  static constexpr uint8_t TIMBRE_BELL = 1;    // music box: overtones, decaying; the second voice decays slower
  static constexpr uint8_t TIMBRE_JINGLE = 2;  // plus a sleigh-bell tick at the start of the note

  bool begin(uint8_t volumePct) {
    setVolume(volumePct);
    i2s.setPins(Pin::I2S_BCLK, Pin::I2S_WS, Pin::I2S_DOUT, Pin::I2S_DIN, -1);
    i2s.setTimeout(100);
    ok = i2s.begin(I2S_MODE_STD, Cfg::AUDIO_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    if (!ok) return false;
    queue = xQueueCreate(32, sizeof(Item));
    xTaskCreatePinnedToCore(taskEntry, "sound", 4096, this, 3, nullptr, 1);
    return true;
  }
  bool ready() const { return ok; }
  I2SClass &port() { return i2s; }
  // ESP-SR wants 16-bit samples: the RX side then delivers the top 16 bits of each 32-bit slot.
  bool setRx16(bool on) {
    if (!ok) return false;
    rx16 = on;
    return i2s.configureRX(Cfg::AUDIO_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO, on ? I2S_RX_TRANSFORM_32_TO_16 : I2S_RX_TRANSFORM_NONE);
  }
  bool rx16Mode() const { return rx16; }
  void setVolume(uint8_t pct) { volume = pct > 100 ? 100 : pct; }

  void note(uint16_t hz, uint16_t ms) {
    if (!ok) return;
    Item it{hz, ms, {0}};
    xQueueSend(queue, &it, 0);
  }
  void play(const Note *seq, size_t count) { for (size_t i = 0; i < count; i++) play(seq[i]); }
  void play(const Note &n) {
    if (!ok) return;
    Item it{n.hz, n.ms, {0}, n.hz2, n.timbre};
    xQueueSend(queue, &it, 0);
  }
  // Free places in the queue: a long tune is fed a few notes at a time from the main loop.
  int room() const { return ok ? (int)uxQueueSpacesAvailable(queue) : 0; }
  // Stops the melody and the phrase that is playing, drops everything queued.
  void stop() {
    if (!ok) return;
    xQueueReset(queue);
    cancel = true;
  }

  // Queues a random phrase of the event (file = a given one instead). False when there is none,
  // so the caller can fall back to a melody:  if (!sound.phrase("timer_done")) sound.timerDone();
  bool phrase(const char *event, const char *file = nullptr) {
    if (!ok || !phrases || !event || !*event) return false;
    Item it{0, 0, {0}};
    if (file && *file) {
      snprintf(it.path, sizeof it.path, SOUND_ROOT "/%s/%s", event, file);
      if (access(it.path, R_OK)) return false;
    } else if (!pick(event, it.path, sizeof it.path)) return false;
    return xQueueSend(queue, &it, 0) == pdTRUE;
  }
  // True while a phrase plays (the UI may want to wait for it).
  bool speaking() const { return talking; }
  bool phrases = true;  // off = melodies only

  void click() { note(1800, 25); }
  void faceChanged() { note(880, 60); note(1320, 80); }
  void timerStart() { static const Note s[] = {{660, 90}, {880, 90}, {1320, 140}}; play(s, 3); }
  void timerPause() { static const Note s[] = {{880, 90}, {660, 140}}; play(s, 2); }
  void timerDone() {
    static const Note s[] = {{1047, 140}, {0, 40}, {1319, 140}, {0, 40}, {1568, 140}, {0, 40}, {2093, 320}, {0, 150}, {1568, 140}, {2093, 400}};
    play(s, sizeof s / sizeof s[0]);
  }

  // Microphone level over ~200 ms: peak and RMS in dBFS (INMP441, 24 bits MSB-aligned, left slot).
  bool micLevel(float &peakDb, float &rmsDb) {
    if (!ok) return false;
    static int32_t buf[512];
    double sum = 0;
    int32_t peak = 0;
    size_t total = 0;
    float dc = 0;  // running mean: the INMP441 has a DC offset that would hide the real level
    for (int k = 0; k < 14; k++) {
      size_t bytes = i2s.readBytes((char *)buf, rx16 ? sizeof buf / 2 : sizeof buf);
      size_t got = bytes / (rx16 ? 4 : 8);  // stereo frames
      if (k < 2) continue;  // settle
      for (size_t i = 0; i < got; i++) {
        int32_t raw = rx16 ? ((int16_t *)buf)[i * 2] : buf[i * 2] >> 8;
        if (!total && !i) dc = raw;
        dc += (raw - dc) * 0.002f;
        int32_t s = raw - (int32_t)dc;
        if (abs(s) > peak) peak = abs(s);
        sum += (double)s * s;
      }
      total += got;
    }
    if (!total) return false;
    const double fs = rx16 ? 32768.0 : 8388608.0;
    peakDb = peak ? 20 * log10(peak / fs) : -120;
    double rms = sqrt(sum / total);
    rmsDb = rms > 0 ? 20 * log10(rms / fs) : -120;
    return true;
  }

 private:
  I2SClass i2s;
  // A queue item is a note (path empty) or a phrase file.
  struct Item { uint16_t hz; uint16_t ms; char path[116]; uint16_t hz2; uint8_t timbre; };
  QueueHandle_t queue = nullptr;
  bool ok = false, rx16 = false;
  volatile bool cancel = false, talking = false;
  volatile uint8_t volume = 40;

  static bool isWav(const char *n) {
    size_t l = strlen(n);
    return l > 4 && n[0] != '.' && !strcasecmp(n + l - 4, ".wav");
  }
  static bool pick(const char *event, char *path, size_t size) {
    char dir[80];
    snprintf(dir, sizeof dir, SOUND_ROOT "/%s", event);
    DIR *d = opendir(dir);
    if (!d) return false;
    int count = 0;
    while (dirent *e = readdir(d)) if (isWav(e->d_name)) count++;
    int choice = count ? esp_random() % count : -1;
    rewinddir(d);
    bool found = false;
    while (dirent *e = readdir(d))
      if (isWav(e->d_name) && choice-- == 0) { snprintf(path, size, "%s/%s", dir, e->d_name); found = true; break; }
    closedir(d);
    return found;
  }

  // Streams a WAV file to the port: 16-bit PCM, mono or stereo (mixed down), linear resampling to AUDIO_RATE.
  void playWav(const char *path, int32_t *out, size_t outFrames) {
    int fd = ::open(path, O_RDONLY);
    if (fd < 0) return;
    uint8_t h[12];
    uint16_t channels = 0, bits = 0, format = 0;
    uint32_t rate = 0, dataLeft = 0;
    if (read(fd, h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { close(fd); return; }
    for (;;) {  // walk the chunks up to "data"
      uint8_t c[8];
      if (read(fd, c, 8) != 8) { close(fd); return; }
      uint32_t len = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
      if (!memcmp(c, "fmt ", 4)) {
        uint8_t f[16];
        if (len < 16 || read(fd, f, 16) != 16) { close(fd); return; }
        format = f[0] | f[1] << 8; channels = f[2] | f[3] << 8;
        rate = f[4] | f[5] << 8 | f[6] << 16 | (uint32_t)f[7] << 24; bits = f[14] | f[15] << 8;
        if (len > 16) lseek(fd, (len - 16 + 1) & ~1u, SEEK_CUR);
      } else if (!memcmp(c, "data", 4)) { dataLeft = len; break; }
      else lseek(fd, (len + 1) & ~1u, SEEK_CUR);
    }
    if ((format != 1 && format != 0xFFFE) || bits != 16 || channels < 1 || channels > 2 || rate < 8000 || rate > 48000) {
      close(fd);
      return;
    }
    talking = true;
    static int16_t in[512 * 2];
    const uint32_t step = (uint64_t)rate * 65536 / Cfg::AUDIO_RATE;  // source frames per output frame, 16.16
    uint32_t pos = 0;                                                // fraction of the way from s0 to s1, 16.16
    int32_t s0 = 0, s1 = 0;
    size_t inCount = 0, inAt = 0;
    bool eof = false;
    auto nextIn = [&](int32_t &v) -> bool {  // next source frame, mono
      if (inAt >= inCount) {
        if (eof || !dataLeft) return false;
        size_t want = sizeof in;
        if (want > dataLeft) want = dataLeft;
        int got = read(fd, in, want);
        if (got <= 0) { eof = true; return false; }
        dataLeft -= got;
        inCount = got / (2 * channels);
        inAt = 0;
        if (!inCount) return false;
      }
      v = channels == 2 ? ((int32_t)in[inAt * 2] + in[inAt * 2 + 1]) / 2 : in[inAt];
      inAt++;
      return true;
    };
    if (!nextIn(s0)) { close(fd); talking = false; return; }
    if (!nextIn(s1)) s1 = s0;
    bool more = true;
    const uint32_t fade = Cfg::AUDIO_RATE / 250;  // 4 ms fade-in, no click on the first sample
    uint32_t k = 0;
    while (more && !cancel) {
      int32_t gain = (int32_t)volume * 65536 / 100;  // full volume = the clip as recorded
      size_t n = 0;
      for (; n < outFrames; n++) {
        while (pos >= 65536) {
          pos -= 65536;
          s0 = s1;
          if (!nextIn(s1)) { more = false; break; }
        }
        if (!more) break;
        int32_t v = s0 + (int32_t)(((int64_t)(s1 - s0) * pos) >> 16);
        if (k < fade) v = v * (int32_t)k / (int32_t)fade;
        k++;
        int32_t o = (int32_t)(((int64_t)v * gain) >> 16) * 65536;  // 16-bit sample into the top of the 32-bit slot
        out[2 * n] = out[2 * n + 1] = o;
        pos += step;
      }
      if (n) i2s.write((uint8_t *)out, n * 8);
    }
    close(fd);
    talking = false;
  }

  static void taskEntry(void *arg) { static_cast<Sound *>(arg)->loop(); }
  void loop() {
    static int32_t buf[256 * 2];
    Item n;
    for (;;) {
      if (xQueueReceive(queue, &n, portMAX_DELAY) != pdTRUE) continue;
      cancel = false;
      if (n.path[0]) {
        playWav(n.path, buf, 256);
        if (!uxQueueMessagesWaiting(queue)) {
          memset(buf, 0, sizeof buf);
          for (int i = 0; i < 4; i++) i2s.write((uint8_t *)buf, sizeof buf);
        }
        continue;
      }
      uint32_t total = (uint32_t)n.ms * Cfg::AUDIO_RATE / 1000, done = 0;
      const uint32_t fade = Cfg::AUDIO_RATE / 250;  // 4 ms in / out, no clicks
      float amp = 0.5f * volume / 100.0f * 2147483647.0f;
      float w = 2 * PI * n.hz / Cfg::AUDIO_RATE, w2 = 2 * PI * n.hz2 / Cfg::AUDIO_RATE;
      // Timbre: running envelopes (multiplied every sample) and the noise state of the sleigh-bell tick.
      const bool bell = n.timbre & TIMBRE_BELL, jingle = n.timbre & TIMBRE_JINGLE;
      const float decay = bell ? expf(-1.0f / (0.30f * Cfg::AUDIO_RATE)) : 1.0f, decay2 = expf(-1.0f / (0.55f * Cfg::AUDIO_RATE)),
                  decayJ = expf(-1.0f / (0.035f * Cfg::AUDIO_RATE));
      float e1 = 1, e2 = 1, eJ = 1, prevNoise = 0;
      uint32_t rnd = esp_random();
      while (done < total) {
        uint32_t cnt = total - done > 256 ? 256 : total - done;
        for (uint32_t i = 0; i < cnt; i++) {
          uint32_t k = done + i;
          float env = k < fade ? (float)k / fade : (total - k) < fade ? (float)(total - k) / fade : 1.0f;
          float v;
          if (!bell && !n.hz2) v = n.hz ? sinf(w * k) : 0;
          else {
            float a = w * k, b = w2 * k;
            float mel = n.hz ? (sinf(a) + 0.35f * sinf(2 * a) + 0.12f * sinf(3 * a)) * e1 : 0;
            float bass = n.hz2 ? (sinf(b) + 0.25f * sinf(2 * b)) * e2 : 0;
            float tick = 0;
            if (jingle && eJ > 0.01f) {  // high-passed noise burst
              rnd = rnd * 1664525u + 1013904223u;
              float x = (int32_t)rnd / 2147483648.0f;
              tick = (x - prevNoise) * eJ;
              prevNoise = x;
              eJ *= decayJ;
            }
            v = 0.42f * mel + 0.30f * bass + 0.16f * tick;
            e1 *= decay;
            e2 *= decay2;
          }
          int32_t s = (int32_t)(amp * env * v);
          buf[2 * i] = buf[2 * i + 1] = s;
        }
        i2s.write((uint8_t *)buf, cnt * 8);
        done += cnt;
      }
      if (!uxQueueMessagesWaiting(queue)) {  // flush silence so the last note is not cut by the DMA buffer
        memset(buf, 0, sizeof buf);
        for (int i = 0; i < 4; i++) i2s.write((uint8_t *)buf, sizeof buf);
      }
    }
  }
};
