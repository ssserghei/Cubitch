// Note player for the display test: the synthesis of firmware/cubitch/Sound.h without phrases and microphone.
// MAX98357A on IO39 / IO40 / IO41. Without an amplifier the test simply runs silent.
#pragma once
#include <Arduino.h>
#include <ESP_I2S.h>

class Synth {
 public:
  static constexpr uint8_t BELL = 1, JINGLE = 2;  // same bits as Xmas::TIMBRE_*
  static constexpr uint32_t RATE = 16000;

  bool begin(int bclk, int ws, int dout) {
    i2s.setPins(bclk, ws, dout, -1, -1);
    if (!i2s.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO)) return false;
    queue = xQueueCreate(16, sizeof(Note));
    ok = queue && xTaskCreatePinnedToCore([](void *a) { static_cast<Synth *>(a)->loop(); }, "synth", 4096, this, 3, nullptr, 0) == pdPASS;
    return ok;
  }
  void setVolume(uint8_t pct) { volume = pct > 100 ? 100 : pct; }
  int room() const { return ok ? (int)uxQueueSpacesAvailable(queue) : 0; }
  void play(uint16_t hz, uint16_t ms, uint16_t hz2 = 0, uint8_t timbre = 0) {
    Note n{hz, ms, hz2, timbre};
    if (ok) xQueueSend(queue, &n, 0);
  }
  void stop() {
    if (!ok) return;
    xQueueReset(queue);
    cancel = true;
  }

 private:
  struct Note { uint16_t hz, ms, hz2; uint8_t timbre; };
  I2SClass i2s;
  QueueHandle_t queue = nullptr;
  bool ok = false;
  volatile bool cancel = false;
  volatile uint8_t volume = 40;

  void loop() {
    static int32_t buf[256 * 2];
    Note n;
    uint32_t rnd = esp_random();
    for (;;) {
      if (xQueueReceive(queue, &n, portMAX_DELAY) != pdTRUE) continue;
      cancel = false;
      const uint32_t total = (uint32_t)n.ms * RATE / 1000, fade = RATE / 250;  // 4 ms in / out, no clicks
      const float amp = 0.5f * volume / 100.0f * 2147483647.0f;
      const float w = 2 * PI * n.hz / RATE, w2 = 2 * PI * n.hz2 / RATE;
      const float decay = n.timbre & BELL ? expf(-1.0f / (0.30f * RATE)) : 1.0f, decay2 = expf(-1.0f / (0.55f * RATE)),
                  decayJ = expf(-1.0f / (0.035f * RATE));
      float e1 = 1, e2 = 1, eJ = n.timbre & JINGLE ? 1 : 0, prevNoise = 0;
      for (uint32_t done = 0; done < total && !cancel;) {
        uint32_t cnt = min<uint32_t>(total - done, 256);
        for (uint32_t i = 0; i < cnt; i++) {
          uint32_t k = done + i;
          float env = k < fade ? (float)k / fade : total - k < fade ? (float)(total - k) / fade : 1.0f;
          float a = w * k, b = w2 * k, tick = 0;
          float mel = n.hz ? (sinf(a) + 0.35f * sinf(2 * a) + 0.12f * sinf(3 * a)) * e1 : 0;
          float bass = n.hz2 ? (sinf(b) + 0.25f * sinf(2 * b)) * e2 : 0;
          if (eJ > 0.01f) {  // sleigh bell: a high-passed noise burst
            rnd = rnd * 1664525u + 1013904223u;
            float x = (int32_t)rnd / 2147483648.0f;
            tick = (x - prevNoise) * eJ;
            prevNoise = x;
            eJ *= decayJ;
          }
          buf[2 * i] = buf[2 * i + 1] = (int32_t)(amp * env * (0.42f * mel + 0.30f * bass + 0.16f * tick));
          e1 *= decay;
          e2 *= decay2;
        }
        i2s.write((uint8_t *)buf, cnt * 8);
        done += cnt;
      }
      if (!uxQueueMessagesWaiting(queue)) {  // push the last note out of the DMA buffers
        memset(buf, 0, sizeof buf);
        for (int i = 0; i < 4; i++) i2s.write((uint8_t *)buf, sizeof buf);
      }
    }
  }
};
