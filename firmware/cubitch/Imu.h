// Accelerometer abstraction. The module is not chosen yet, so begin() probes the I2C bus for the
// common ones and picks a driver. With no chip found the cube runs in "simulated" mode: the face is
// set from the serial console ("face N").
#pragma once
#include <Wire.h>
#include "Config.h"

class Imu {
 public:
  enum Chip : uint8_t { NONE, LIS3DH, MPU6050, QMI8658, LSM6DS3, ADXL345 };

  bool begin(TwoWire &bus = Wire) {
    wire = &bus;
    chip = NONE;
    // QMI8658 and LSM6DS3 share 0x6A/0x6B: tell them apart by their ID registers.
    for (uint8_t a : {0x6B, 0x6A}) {
      if (!ack(a)) continue;
      if (rd(a, 0x00) == 0x05) return start(QMI8658, a);
      uint8_t w = rd(a, 0x0F);
      if (w == 0x69 || w == 0x6A || w == 0x6B || w == 0x6C) return start(LSM6DS3, a);
    }
    for (uint8_t a : {0x18, 0x19})
      if (ack(a) && rd(a, 0x0F) == 0x33) return start(LIS3DH, a);
    for (uint8_t a : {0x68, 0x69}) {
      if (!ack(a)) continue;
      uint8_t w = rd(a, 0x75);
      if (w == 0x68 || w == 0x70 || w == 0x71 || w == 0x72 || w == 0x73 || w == 0x98 || w == 0x19) return start(MPU6050, a);
    }
    for (uint8_t a : {0x53, 0x1D})
      if (ack(a) && rd(a, 0x00) == 0xE5) return start(ADXL345, a);
    return false;
  }

  bool present() const { return chip != NONE; }
  uint8_t address() const { return addr; }
  const char *name() const {
    static const char *n[] = {"none (simulated)", "LIS3DH/LIS2DH12", "MPU6050/6500", "QMI8658", "LSM6DS3/DSO", "ADXL345"};
    return n[chip];
  }

  // Acceleration in g, chip axes. Returns false on a bus error or when no chip is present.
  bool read(float g[3]) {
    uint8_t b[6];
    switch (chip) {
      case LIS3DH:
        if (!rdN(0x28 | 0x80, b, 6)) return false;
        for (int i = 0; i < 3; i++) g[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8) / 16 * 0.001f;
        return true;
      case MPU6050:
        if (!rdN(0x3B, b, 6)) return false;
        for (int i = 0; i < 3; i++) g[i] = (int16_t)(b[2 * i] << 8 | b[2 * i + 1]) / 16384.0f;
        return true;
      case QMI8658:
        if (!rdN(0x35, b, 6)) return false;
        for (int i = 0; i < 3; i++) g[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8) / 8192.0f;
        return true;
      case LSM6DS3:
        if (!rdN(0x28, b, 6)) return false;
        for (int i = 0; i < 3; i++) g[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8) * 0.000061f;
        return true;
      case ADXL345:
        if (!rdN(0x32, b, 6)) return false;
        for (int i = 0; i < 3; i++) g[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8) * 0.0039f;
        return true;
      default:
        return false;
    }
  }

  // Prints every I2C address that answers (for bring-up of an unknown module).
  void scan(Print &out) {
    out.print("I2C scan:");
    int n = 0;
    for (uint8_t a = 0x08; a < 0x78; a++)
      if (ack(a)) { out.printf(" 0x%02X", a); n++; }
    out.printf("%s\r\n", n ? "" : " nothing answers (check SDA/SCL, power, pull-ups)");
  }

 private:
  TwoWire *wire = &Wire;
  Chip chip = NONE;
  uint8_t addr = 0;

  bool start(Chip c, uint8_t a) {
    chip = c;
    addr = a;
    switch (c) {
      case LIS3DH: wr(0x20, 0x57); wr(0x23, 0x08); break;   // 100 Hz, XYZ on; high-res, +-2 g
      case MPU6050: wr(0x6B, 0x01); wr(0x1A, 0x04); wr(0x1C, 0x00); break;  // wake, 20 Hz low-pass, +-2 g
      case QMI8658: wr(0x02, 0x40); wr(0x03, 0x16); wr(0x08, 0x01); break;  // auto-inc; +-4 g 125 Hz; accel on
      case LSM6DS3: wr(0x10, 0x40); break;                  // 104 Hz, +-2 g
      case ADXL345: wr(0x31, 0x08); wr(0x2D, 0x08); break;  // full-res +-2 g; measure
      default: break;
    }
    delay(20);
    return true;
  }
  bool ack(uint8_t a) {
    wire->beginTransmission(a);
    return wire->endTransmission() == 0;
  }
  uint8_t rd(uint8_t a, uint8_t reg) {
    wire->beginTransmission(a);
    wire->write(reg);
    if (wire->endTransmission(false) != 0) return 0xFF;
    if (wire->requestFrom(a, (uint8_t)1) != 1) return 0xFF;
    return wire->read();
  }
  bool rdN(uint8_t reg, uint8_t *dst, uint8_t n) {
    wire->beginTransmission(addr);
    wire->write(reg);
    if (wire->endTransmission(false) != 0) return false;
    if (wire->requestFrom(addr, n) != n) return false;
    for (uint8_t i = 0; i < n; i++) dst[i] = wire->read();
    return true;
  }
  void wr(uint8_t reg, uint8_t v) {
    wire->beginTransmission(addr);
    wire->write(reg);
    wire->write(v);
    wire->endTransmission();
  }
};

// Turns acceleration into a debounced cube face.
class Orientation {
 public:
  // g = chip axes. Returns true when the stable face changed.
  bool update(const float g[3], const int8_t axisMap[3], uint32_t now) {
    float c[3];
    for (int i = 0; i < 3; i++) {
      int8_t m = axisMap[i];
      int idx = (m < 0 ? -m : m) - 1;
      if (idx < 0 || idx > 2) idx = i;
      c[i] = m < 0 ? -g[idx] : g[idx];
    }
    // Cube axes: +Z out of the display, X/Y in the display plane. Gravity reads +1 g on the axis pointing up.
    uint8_t f = FACE_UNKNOWN;
    float ax = fabsf(c[0]), ay = fabsf(c[1]), az = fabsf(c[2]);
    if (az >= ax && az >= ay && az > Cfg::FACE_THRESHOLD_G) f = c[2] > 0 ? FACE_UP : FACE_DOWN;
    else if (ax >= ay && ax > Cfg::FACE_THRESHOLD_G) f = c[0] > 0 ? FACE_SIDE_A : FACE_SIDE_B;
    else if (ay > Cfg::FACE_THRESHOLD_G) f = c[1] > 0 ? FACE_SIDE_C : FACE_SIDE_D;
    return candidate(f, now);
  }
  // Takes a face over without reporting a change (used after a dice roll: landing must not start a timer).
  void adopt(const float g[3], const int8_t axisMap[3]) {
    Orientation probe;
    for (int i = 0; i < 2; i++) probe.update(g, axisMap, i * (Cfg::FACE_STABLE_MS + 1));
    if (probe.face() != FACE_UNKNOWN) stable = pending = probe.face();
  }
  // Simulated / forced face (console).
  bool force(uint8_t f) {
    pending = f;
    if (f == stable) return false;
    stable = f;
    return true;
  }
  uint8_t face() const { return stable; }

 private:
  uint8_t stable = FACE_UNKNOWN, pending = FACE_UNKNOWN;
  uint32_t since = 0;
  bool candidate(uint8_t f, uint32_t now) {
    if (f != pending) { pending = f; since = now; return false; }
    if (f == FACE_UNKNOWN || f == stable || now - since < Cfg::FACE_STABLE_MS) return false;
    stable = f;
    return true;
  }
};
