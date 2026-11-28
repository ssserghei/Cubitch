// I2S sound: MAX98357A (TX) + INMP441 (RX) on one full-duplex port, 32-bit stereo slots,
// same scheme as Home_alarm_ESP32-S3/AudioI2S. Notes are queued and played from a task, so the
// UI never blocks on audio.
#pragma once
#include <ESP_I2S.h>
#include "Config.h"

class Sound {
 public:
  struct Note { uint16_t hz; uint16_t ms; };  // hz = 0 -> pause

  bool begin(uint8_t volumePct) {
    setVolume(volumePct);
    i2s.setPins(Pin::I2S_BCLK, Pin::I2S_WS, Pin::I2S_DOUT, Pin::I2S_DIN, -1);
    i2s.setTimeout(100);
    ok = i2s.begin(I2S_MODE_STD, Cfg::AUDIO_RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    if (!ok) return false;
    queue = xQueueCreate(32, sizeof(Note));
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
  void setVolume(uint8_t pct) { volume = pct > 100 ? 100 : pct; }

  void note(uint16_t hz, uint16_t ms) {
    if (!ok) return;
    Note n{hz, ms};
    xQueueSend(queue, &n, 0);
  }
  void play(const Note *seq, size_t count) { for (size_t i = 0; i < count; i++) note(seq[i].hz, seq[i].ms); }
  void stop() { if (ok) xQueueReset(queue); }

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
    for (int k = 0; k < 14; k++) {
      size_t bytes = i2s.readBytes((char *)buf, rx16 ? sizeof buf / 2 : sizeof buf);
      size_t got = bytes / (rx16 ? 4 : 8);  // stereo frames
      if (k < 2) continue;  // settle
      for (size_t i = 0; i < got; i++) {
        int32_t s = rx16 ? ((int16_t *)buf)[i * 2] : buf[i * 2] >> 8;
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
  QueueHandle_t queue = nullptr;
  bool ok = false, rx16 = false;
  volatile uint8_t volume = 40;

  static void taskEntry(void *arg) { static_cast<Sound *>(arg)->loop(); }
  void loop() {
    static int32_t buf[256 * 2];
    Note n;
    for (;;) {
      if (xQueueReceive(queue, &n, portMAX_DELAY) != pdTRUE) continue;
      uint32_t total = (uint32_t)n.ms * Cfg::AUDIO_RATE / 1000, done = 0;
      const uint32_t fade = Cfg::AUDIO_RATE / 250;  // 4 ms in / out, no clicks
      float amp = 0.5f * volume / 100.0f * 2147483647.0f;
      float w = 2 * PI * n.hz / Cfg::AUDIO_RATE;
      while (done < total) {
        uint32_t cnt = total - done > 256 ? 256 : total - done;
        for (uint32_t i = 0; i < cnt; i++) {
          uint32_t k = done + i;
          float env = k < fade ? (float)k / fade : (total - k) < fade ? (float)(total - k) / fade : 1.0f;
          int32_t s = n.hz ? (int32_t)(amp * env * sinf(w * k)) : 0;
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
