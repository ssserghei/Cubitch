// Notes on the head's speaker: ES8311 (I2C setup) fed by I2S at 16 kHz, NS4150 amplifier.
// Melodies are queued and synthesised by a task of their own, so the loop never waits for sound.
// Same Note shape as Cubitch's Sound.h, so its melodies can be copied over as they are.
#pragma once
#include <ESP_I2S.h>
#include <Wire.h>
#include "Config.h"
#include "Es8311.h"

class Sound {
 public:
  struct Note { uint16_t hz; uint16_t ms; uint16_t hz2 = 0; uint8_t timbre = 0; };

  // Returns false when the codec does not answer (head not connected) or I2S fails; the rest of the
  // firmware works without sound.
  bool begin(uint8_t volumePct) {
    pinMode(Pin::AMP_EN, OUTPUT);
    digitalWrite(Pin::AMP_EN, LOW);  // amplifier off while the codec starts: no pop
    i2s.setPins(Pin::I2S_BCLK, Pin::I2S_WS, Pin::I2S_DOUT, -1, Pin::I2S_MCLK);
    i2s.setTimeout(100);
    if (!i2s.begin(I2S_MODE_STD, Cfg::AUDIO_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) return false;
    delay(10);  // MCLK running before the codec is set up
    codecOk = codec.begin(Wire, Cfg::ES8311_ADDR);
    if (!codecOk) return false;
    setVolume(volumePct);
    queue = xQueueCreate(48, sizeof(Note));
    xTaskCreatePinnedToCore(taskEntry, "sound", 4096, this, 3, nullptr, 1);
    digitalWrite(Pin::AMP_EN, HIGH);
    ok = true;
    return true;
  }
  bool ready() const { return ok; }
  bool codecFound() const { return codecOk; }
  uint8_t volume() const { return vol; }
  void setVolume(uint8_t pct) {
    vol = pct > 100 ? 100 : pct;
    if (codecOk) codec.setVolume(vol);
  }
  void play(const Note &n) { if (ok) xQueueSend(queue, &n, 0); }
  void play(const Note *seq, size_t count) { for (size_t i = 0; i < count; i++) play(seq[i]); }
  void note(uint16_t hz, uint16_t ms) { play(Note{hz, ms}); }
  void click() { note(1800, 25); }
  void stop() { if (ok) { xQueueReset(queue); abort = true; } }

 private:
  static void taskEntry(void *p) { static_cast<Sound *>(p)->task(); }
  void task() {
    static int16_t buf[2 * 128];
    for (;;) {
      Note n;
      if (xQueueReceive(queue, &n, pdMS_TO_TICKS(50)) != pdTRUE) {
        memset(buf, 0, sizeof buf);  // keep the clocks and the DAC quiet but running
        i2s.write((uint8_t *)buf, sizeof buf);
        continue;
      }
      abort = false;
      const uint32_t total = (uint32_t)n.ms * Cfg::AUDIO_RATE / 1000;
      const uint32_t edge = Cfg::AUDIO_RATE / 200;  // 5 ms fade in and out: no clicks
      float ph1 = 0, ph2 = 0;
      const float d1 = 2 * PI * n.hz / Cfg::AUDIO_RATE, d2 = 2 * PI * n.hz2 / Cfg::AUDIO_RATE;
      for (uint32_t i = 0; i < total && !abort;) {
        size_t k = 0;
        for (; k < 128 && i < total; k++, i++) {
          float env = 1;
          if (i < edge) env = (float)i / edge;
          else if (total - i < edge) env = (float)(total - i) / edge;
          float s = 0;
          if (n.hz) { s += sinf(ph1) * 0.8f + sinf(2 * ph1) * 0.15f; ph1 += d1; if (ph1 > 2 * PI) ph1 -= 2 * PI; }
          if (n.hz2) { s += sinf(ph2) * 0.4f; ph2 += d2; if (ph2 > 2 * PI) ph2 -= 2 * PI; }
          int16_t v = (int16_t)(s * env * 9000);
          buf[2 * k] = buf[2 * k + 1] = v;
        }
        i2s.write((uint8_t *)buf, k * 4);
      }
    }
  }

  I2SClass i2s;
  Es8311 codec;
  QueueHandle_t queue = nullptr;
  volatile bool abort = false;
  bool ok = false, codecOk = false;
  uint8_t vol = 60;
};
