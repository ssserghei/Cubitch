// Pomodoro timer state machine. No I/O here: the app feeds it events and reads its state.
#pragma once
#include <Arduino.h>

class Pomodoro {
 public:
  enum State : uint8_t { IDLE, RUNNING, PAUSED, DONE };

  void start(uint16_t minutes, uint32_t now) {
    totalMs = (uint32_t)minutes * 60000UL;
    leftMs = totalMs;
    tick = now;
    st = totalMs ? RUNNING : IDLE;
  }
  void stop() { st = IDLE; leftMs = totalMs = 0; }
  void togglePause(uint32_t now) {
    if (st == RUNNING) st = PAUSED;
    else if (st == PAUSED) { st = RUNNING; tick = now; }
  }
  // Returns true exactly once, when the timer reaches zero.
  bool update(uint32_t now) {
    if (st != RUNNING) return false;
    uint32_t dt = now - tick;
    tick = now;
    if (dt >= leftMs) { leftMs = 0; st = DONE; doneAt = now; return true; }
    leftMs -= dt;
    return false;
  }

  State state() const { return st; }
  uint32_t leftSeconds() const { return (leftMs + 999) / 1000; }
  uint32_t totalSeconds() const { return totalMs / 1000; }
  float fractionLeft() const { return totalMs ? (float)leftMs / totalMs : 0; }
  uint32_t doneSince(uint32_t now) const { return now - doneAt; }
  const char *stateName() const {
    static const char *n[] = {"idle", "running", "paused", "done"};
    return n[st];
  }

 private:
  State st = IDLE;
  uint32_t totalMs = 0, leftMs = 0, tick = 0, doneAt = 0;
};
