// ES8311 codec on Cat Head v2.0, playback only. I2S slave, MCLK from the MCLK pin (256 x fs), 16-bit I2S.
// Register values as in the bench sketch that was heard working on this board
// (ESP32-S3R8/25_WiFi_Music_Range_Test/audio_hal.h, itself from project 12), which follow Espressif's es8311 driver.
// The clock registers depend only on MCLK/fs = 256, so they are the same at 16 kHz as at 48 kHz there.
#pragma once
#include <Wire.h>

class Es8311 {
 public:
  bool begin(TwoWire &wire, uint8_t addr) {
    w = &wire;
    a = addr;
    ok = true;
    w->beginTransmission(a);
    if (w->endTransmission() != 0) return false;  // not on the bus (yet): head not connected or not powered up
    write(0x00, 0x1F);  // reset
    delay(20);
    write(0x00, 0x00);
    write(0x00, 0x80);  // power-on, slave mode (bit 6 = 0)
    write(0x01, 0x3F);  // clocks on, MCLK from the MCLK pin, not inverted
    write(0x02, 0x00);  // pre_div 1, pre_multi 1
    write(0x03, 0x10);  // ADC OSR
    write(0x04, 0x10);  // DAC OSR
    write(0x05, 0x00);  // ADC / DAC dividers 1
    write(0x06, 0x03);  // BCLK divider (master mode only), SCLK not inverted
    write(0x07, 0x00);
    write(0x08, 0xFF);
    write(0x09, 0x0C);  // serial data in (DAC): I2S, 16 bit
    write(0x0A, 0x0C);  // serial data out (ADC): I2S, 16 bit
    write(0x0B, 0x00);
    write(0x0C, 0x00);
    write(0x0D, 0x01);  // power up analog
    write(0x0E, 0x02);
    write(0x10, 0x1F);
    write(0x11, 0x7F);
    write(0x12, 0x00);  // DAC on
    write(0x13, 0x10);  // output driver on
    write(0x14, 0x1A);
    write(0x1C, 0x6A);
    write(0x37, 0x08);  // DAC: bypass the equaliser
    setVolume(60);
    mute(false);
    return ok;
  }
  // 0..100 %. 0x32: 0.5 dB steps, 0xBF = 0 dB; the top of the range is kept at 0 dB (the amplifier is loud enough).
  void setVolume(uint8_t pct) {
    if (pct > 100) pct = 100;
    write(0x32, pct == 0 ? 0x00 : 0x5F + (uint16_t)pct * (0xBF - 0x5F) / 100);
  }
  void mute(bool on) { write(0x31, on ? (read(0x31) | 0x60) : (read(0x31) & ~0x60)); }
  bool ready() const { return ok; }

 private:
  void write(uint8_t reg, uint8_t v) {
    for (int i = 0; i < 3; i++) {  // the bus runs over the flex to the head: retry a NACK before giving up
      w->beginTransmission(a);
      w->write(reg);
      w->write(v);
      if (w->endTransmission() == 0) return;
      delay(5);
    }
    ok = false;
  }
  uint8_t read(uint8_t reg) {
    w->beginTransmission(a);
    w->write(reg);
    if (w->endTransmission(false) != 0) { ok = false; return 0; }
    if (w->requestFrom(a, (uint8_t)1) != 1) { ok = false; return 0; }
    return w->read();
  }
  TwoWire *w = nullptr;
  uint8_t a = 0;
  bool ok = true;
};
