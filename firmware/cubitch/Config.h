// Cubitch - board configuration (Kvadrat 2.0, ESP32-S3-WROOM-1-N8R8). See ../../README.md for the pin map.
#pragma once
#include <Arduino.h>

#define CUBITCH_VERSION "0.1.0"

namespace Pin {
// Display GC9A01 (ER-TFT1.28-3). CLK and D/C use the board rework: IO37 -> IO1, IO36 -> IO0.
constexpr int TFT_RST = 4;
constexpr int TFT_MOSI = 21;
constexpr int TFT_SCLK = 1;
constexpr int TFT_CS = 13;
constexpr int TFT_DC = 0;
// Backlight control pin. Polarity is a setting (console: blpol 0|1): 0 = HIGH is on (N-MOSFET on the
// low side of LEDK, the default), 1 = LOW is on (LEDK straight on the pin). Preferred pin: IO2. IO35 (Display_BLK_OUT, an octal-PSRAM pin) is driven as well
// while PSRAM is disabled, so either wiring lights up. With PSRAM=opi only IO2 is used.
constexpr int TFT_BL = 2;
constexpr int TFT_BL_OLD = 35;
constexpr int TFT_PWR = 12;  // Q1 gate, LOW = display 3.3 V on
// I2S: MAX98357A + INMP441 on J4
constexpr int I2S_BCLK = 39;
constexpr int I2S_WS = 40;
constexpr int I2S_DOUT = 41;  // -> MAX98357A DIN
constexpr int I2S_DIN = 42;   // <- INMP441 SD
// Accelerometer (I2C) on J2, INT on J11.5
constexpr int I2C_SDA = 14;
constexpr int I2C_SCL = 15;
constexpr int IMU_INT = 44;
// eMMC KLM8G1GETF, 8-bit
constexpr int EMMC_CLK = 6, EMMC_CMD = 11, EMMC_RST = 48;
constexpr int EMMC_D0 = 7, EMMC_D1 = 8, EMMC_D2 = 9, EMMC_D3 = 10, EMMC_D4 = 16, EMMC_D5 = 17, EMMC_D6 = 5, EMMC_D7 = 18;
// Misc
constexpr int BUTTON = 38;  // SW2, active low (R23 pull-up)
constexpr int LED_B = 3;  // IO1 (red) is the display clock, IO2 (green) the backlight
}  // namespace Pin

namespace Cfg {
constexpr uint32_t TFT_SPI_HZ = 40000000;
constexpr bool TFT_INVERT = true;
constexpr uint32_t AUDIO_RATE = 16000;
constexpr uint32_t WEATHER_PERIOD_MS = 15UL * 60 * 1000;
constexpr uint32_t WEATHER_RETRY_MS = 60UL * 1000;
constexpr float FACE_THRESHOLD_G = 0.75f;   // dominant axis must exceed this
constexpr uint32_t FACE_STABLE_MS = 700;    // and stay dominant this long
constexpr uint32_t DONE_ALARM_PERIOD_MS = 10000;
constexpr uint32_t DONE_ALARM_TOTAL_MS = 60000;
// The "watcher" meme pops up while a timer runs: first after 20..40 s, then every 2..6 min.
constexpr uint32_t PEEK_FIRST_MIN_S = 20, PEEK_FIRST_MAX_S = 40;
constexpr uint32_t PEEK_MIN_S = 120, PEEK_MAX_S = 360;
// Default location: Chisinau. Change with the "loc" console command.
constexpr float DEFAULT_LAT = 47.01f;
constexpr float DEFAULT_LON = 28.86f;
}  // namespace Cfg

// Cube faces, named by where the DISPLAY points.
enum Face : uint8_t {
  FACE_UP = 0,    // display up: weather station / clock
  FACE_DOWN = 1,  // display down: sleep
  FACE_SIDE_A = 2,
  FACE_SIDE_B = 3,
  FACE_SIDE_C = 4,
  FACE_SIDE_D = 5,
  FACE_COUNT = 6,
  FACE_UNKNOWN = 255
};

enum Gesture : uint8_t { GESTURE_NONE, GESTURE_SHAKE, GESTURE_DICE };

static inline const char *faceName(uint8_t f) {
  static const char *n[] = {"UP", "DOWN", "SIDE_A", "SIDE_B", "SIDE_C", "SIDE_D"};
  return f < FACE_COUNT ? n[f] : "?";
}
