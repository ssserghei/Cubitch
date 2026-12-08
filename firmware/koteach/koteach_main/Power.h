// Battery and power on Cat Body v2.1: BQ28Z610 fuel gauge (0x55) and BQ24296M charger (0x6B) on the I2C bus.
//
//   gauge   : RelativeStateOfCharge 0x2C (%), Voltage 0x08 (mV), AverageCurrent 0x14 (mA, signed), Temperature 0x06 (0.1 K)
//   charger : REG08 system status - bits 5:4 charge state (0 not charging, 1 pre-charge, 2 fast charge, 3 done),
//             bit 2 power good (input present); REG09 faults
//   off     : "ship mode" - REG05[5:4] = 0 (I2C watchdog off, so the bit is not reset), then REG07[5] BATFET_DISABLE = 1.
//             The battery is cut off about 60 us later. The ON button (QON) turns it back on. With USB connected
//             the board stays powered (the adapter keeps VSYS up), so the caller is told to unplug it first.
//   charge  : REG01[4] CHG_CONFIG = 1 charge enabled (battery saver turns it off at 80 %). The I2C watchdog is
//             switched off in begin() (REG05[5:4] = 0): when it runs out the charger goes back to its defaults and
//             would start charging again on its own.
// Sequence as in the bench sketch ESP32-S3R8/11_CHG_QON_BQ24296M_Testing, which was tested on this board.
#pragma once
#include <Wire.h>

class Power {
 public:
  static constexpr uint8_t GAUGE = 0x55, CHARGER = 0x6B;
  enum Charge : uint8_t { NOT_CHARGING, PRECHARGE, CHARGING, FULL };

  struct State {
    bool gauge = false, charger = false;  // answered on the bus
    int soc = -1;                         // %, -1 = unknown
    int mv = 0, ma = 0;
    float tempC = 0;
    Charge charge = NOT_CHARGING;
    bool input = false;                   // USB power present
    uint8_t fault = 0;
  };

  void begin(TwoWire &wire) {
    w = &wire;
    uint8_t r05;
    if (reg(0x05, r05) && (r05 & 0x30)) write(0x05, r05 & ~0x30);
    poll();
  }
  // Charging on or off (REG01[4]); written only when it differs. Returns false when the charger does not answer.
  bool setCharging(bool on) {
    uint8_t r01;
    if (!reg(0x01, r01)) return false;
    uint8_t want = on ? (r01 | 0x10) : (r01 & ~0x10);
    want &= ~0x40;  // the watchdog reset bit
    if (want == (r01 & ~0x40)) return true;
    return write(0x01, want);
  }

  // Reads everything; call every few seconds. Returns true when something the display shows has changed.
  bool poll() {
    State n;
    uint16_t v;
    if (word(GAUGE, 0x2C, v)) { n.gauge = true; n.soc = v > 100 ? 100 : v; }
    if (n.gauge && word(GAUGE, 0x08, v)) n.mv = v;
    if (n.gauge && word(GAUGE, 0x14, v)) n.ma = (int16_t)v;
    if (n.gauge && word(GAUGE, 0x06, v)) n.tempC = v / 10.0f - 273.15f;
    uint8_t r;
    if (reg(0x08, r)) {
      n.charger = true;
      n.charge = (Charge)((r >> 4) & 3);
      n.input = r & 0x04;
    }
    if (n.charger && reg(0x09, r)) n.fault = r;
    bool changed = n.soc != s.soc || n.charge != s.charge || n.input != s.input || n.gauge != s.gauge || n.charger != s.charger;
    s = n;
    return changed;
  }
  const State &state() const { return s; }

  // Ship mode. Returns only when it failed (no charger, I2C error) or when the board is still powered from USB.
  // 'beforeCut' runs right before the final write: the last chance to say goodbye.
  bool shipMode(void (*beforeCut)()) {
    uint8_t r05, r07, check;
    if (!reg(0x05, r05)) return false;
    if (!write(0x05, r05 & ~0x30)) return false;
    if (!reg(0x05, check) || (check & 0x30)) return false;
    if (!reg(0x07, r07)) return false;
    if (beforeCut) beforeCut();
    write(0x07, r07 | 0x20);  // the last I2C operation: power goes away here when on battery
    delay(500);
    return false;  // still running: an adapter keeps the system up
  }

 private:
  bool word(uint8_t addr, uint8_t cmd, uint16_t &out) {
    w->beginTransmission(addr);
    w->write(cmd);
    if (w->endTransmission(false) != 0) return false;
    if (w->requestFrom(addr, (uint8_t)2) != 2) { while (w->available()) w->read(); return false; }
    out = w->read();
    out |= (uint16_t)w->read() << 8;
    return true;
  }
  bool reg(uint8_t r, uint8_t &out) {
    w->beginTransmission(CHARGER);
    w->write(r);
    if (w->endTransmission(false) != 0) return false;
    if (w->requestFrom(CHARGER, (uint8_t)1) != 1) return false;
    out = w->read();
    return true;
  }
  bool write(uint8_t r, uint8_t v) {
    w->beginTransmission(CHARGER);
    w->write(r);
    w->write(v);
    return w->endTransmission() == 0;
  }
  TwoWire *w = nullptr;
  State s;
};
