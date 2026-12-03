// Koteach MAIN (U5, ESP32-S3R8 on Cat Body v2.1): pins from the KiCad schematic (sheet "ESP32 Main").
#pragma once
#include <Arduino.h>

namespace Pin {
// Audio: ES8311 codec + NS4150 amplifier on Cat Head v2.0, through the 20-way flex (X14 on the body, J2 on the head)
constexpr int I2S_MCLK = 20;   // AUDIO_I2S_MCLK   X14.14
constexpr int I2S_BCLK = 21;   // AUDIO_I2S_SCLK   X14.17
constexpr int I2S_WS = 38;     // AUDIO_I2S_LRCK   X14.18
constexpr int I2S_DOUT = 19;   // AUDIO_I2S_DSDIN  X14.13 -> ES8311 DSDIN (playback)
constexpr int I2S_DIN = 45;    // AUDIO_I2S_SDOUT  X14.19 <- ES7210 SDOUT (microphones; not used yet. GPIO45 is a strap pin)
constexpr int AMP_EN = 16;     // AUDIO_CE_AMPL    X14.7  -> NS4150 CTRL, pulled up on the head: HIGH = amplifier on
// I2C: charger BQ24296M (0x6B), fuel gauge BQ28Z610 (0x55) on the body; ES8311 (0x18), ES7210 (0x40) on the head
constexpr int I2C_SDA = 18;
constexpr int I2C_SCL = 17;
// Buttons, active LOW (10k pull-ups on the board)
constexpr int BTN_VOL_UP = 8;  // X5
constexpr int BTN_VOL_DN = 5;  // X4
constexpr int BTN_ON = 13;     // X3 through Q2 (the same button also wakes the charger, QON)
constexpr int LED = 4;         // D1 yellow, HIGH = on
// Link to DOP (U6), see KoteachLink.h
constexpr int LINK_TX = 11;    // -> DOP GPIO11
constexpr int LINK_RX = 12;    // <- DOP GPIO10
constexpr int DOP_EN = 14;     // DOP CHIP_PU and the flash mux select; pulled up (R40). LOW = DOP held in reset
constexpr int DOP_BOOT = 15;   // DOP GPIO0; pulled up (R41). LOW during reset = DOP in download mode
}  // namespace Pin

namespace Cfg {
constexpr uint32_t AUDIO_RATE = 16000;
constexpr uint8_t ES8311_ADDR = 0x18;  // CE tied low on the head (R10)
}  // namespace Cfg
