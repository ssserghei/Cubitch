// Offline voice commands with ESP-SR (Arduino ESP_SR library): wake word "Hi ESP" (WakeNet 9), then one
// English command (MultiNet 7). The models live in the "model" flash partition (see partitions.csv) and
// run from PSRAM. The microphone is the INMP441 on the shared I2S port; Sound hands over its RX channel.
//
// The recogniser runs in its own tasks. Its callback only records what happened; the app polls it from
// the main loop and turns command ids into the same actions the console has.
#pragma once
#include <ESP_SR.h>
#include <esp_partition.h>
#include "Config.h"

namespace VoiceCmd {
enum : int { START_25, START_5, START_15, START_45, STOP, PAUSE, RESUME, WEATHER, LOUDER, QUIETER, BRIGHTER, DARKER, MEME, DICE, BALL, TALK, COUNT };
}

class Voice {
 public:
  enum Event : uint8_t { NONE, WAKE, COMMAND, TIMEOUT };

  // Needs PSRAM and the model partition; returns false (and stays off) without them.
  bool begin(I2SClass &i2s) {
    if (running) return true;
    if (!psramFound()) { why = "no PSRAM"; return false; }
    if (!esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model")) { why = "no model partition"; return false; }
    static const sr_cmd_t commands[] = {
      {VoiceCmd::START_25, "start timer"}, {VoiceCmd::START_25, "start focus"}, {VoiceCmd::START_25, "twenty five minutes"},
      {VoiceCmd::START_5, "five minutes"}, {VoiceCmd::START_5, "short break"},
      {VoiceCmd::START_15, "fifteen minutes"}, {VoiceCmd::START_15, "long break"},
      {VoiceCmd::START_45, "forty five minutes"}, {VoiceCmd::START_45, "deep work"},
      {VoiceCmd::STOP, "stop timer"}, {VoiceCmd::STOP, "cancel timer"},
      {VoiceCmd::PAUSE, "pause timer"}, {VoiceCmd::PAUSE, "wait a minute"},
      {VoiceCmd::RESUME, "resume timer"}, {VoiceCmd::RESUME, "continue"},
      {VoiceCmd::WEATHER, "show weather"}, {VoiceCmd::WEATHER, "what is the weather"},
      {VoiceCmd::LOUDER, "volume up"}, {VoiceCmd::LOUDER, "louder"},
      {VoiceCmd::QUIETER, "volume down"}, {VoiceCmd::QUIETER, "quieter"},
      {VoiceCmd::BRIGHTER, "brighter"}, {VoiceCmd::BRIGHTER, "more light"},
      {VoiceCmd::DARKER, "darker"}, {VoiceCmd::DARKER, "less light"},
      {VoiceCmd::MEME, "show me a meme"}, {VoiceCmd::MEME, "hello monkey"},
      {VoiceCmd::DICE, "roll the dice"}, {VoiceCmd::DICE, "throw the dice"},
      {VoiceCmd::BALL, "magic ball"}, {VoiceCmd::BALL, "ask the ball"},
      {VoiceCmd::TALK, "ask claude"}, {VoiceCmd::TALK, "talk to claude"}, {VoiceCmd::TALK, "hey claude"},  // Talk.h
    };
    self = this;
    ESP_SR.onEvent(onEvent);
    // INMP441 sits in the left slot of a stereo frame: "MN" = microphone + unused channel.
    running = ESP_SR.begin(i2s, commands, sizeof commands / sizeof commands[0], SR_CHANNELS_STEREO, SR_MODE_WAKEWORD, "MN");
    if (!running) why = "ESP_SR.begin failed";
    listening = false;
    return running;
  }
  void end() {
    if (!running) return;
    ESP_SR.end();
    running = false;
    listening = false;
    why = "switched off";
  }
  // Recognition is suspended while something else needs the microphone stream.
  void pause() { if (running) ESP_SR.pause(); }
  void resume() { if (running) ESP_SR.resume(); }

  bool on() const { return running; }
  bool isListening() const { return listening; }
  const char *reason() const { return why; }
  const char *state() const { return !running ? "off" : listening ? "listening for a command" : "waiting for \"Hi ESP\""; }
  uint32_t wakes() const { return wakeCount; }

  // Call from the main loop. COMMAND fills 'command' with a VoiceCmd id.
  Event poll(int &command) {
    Event e = pending;
    if (e == NONE) return NONE;
    command = pendingCmd;
    pending = NONE;
    return e;
  }

  static const char *commandName(int id) {
    static const char *n[] = {"start 25", "start 5", "start 15", "start 45", "stop", "pause", "resume", "weather", "louder", "quieter", "brighter", "darker", "meme", "dice", "8 ball", "talk to claude"};
    return id >= 0 && id < VoiceCmd::COUNT ? n[id] : "?";
  }

 private:
  static inline Voice *self = nullptr;
  bool running = false;
  volatile bool listening = false;
  volatile Event pending = NONE;
  volatile int pendingCmd = -1;
  volatile uint32_t wakeCount = 0;
  const char *why = "not started";

  // Runs in the recogniser's task: keep it short.
  static void onEvent(sr_event_t event, int commandId, int phraseId) {
    Voice *v = self;
    if (!v) return;
    switch (event) {
      case SR_EVENT_WAKEWORD:
      case SR_EVENT_WAKEWORD_CHANNEL:
        if (!v->listening) {
          v->listening = true;
          v->wakeCount++;
          v->pending = WAKE;
          ESP_SR.setMode(SR_MODE_COMMAND);
        }
        break;
      case SR_EVENT_COMMAND:
        v->pendingCmd = commandId;
        v->pending = COMMAND;
        v->listening = false;
        ESP_SR.setMode(SR_MODE_WAKEWORD);  // one command per wake word
        break;
      case SR_EVENT_TIMEOUT:
        v->pending = TIMEOUT;
        v->listening = false;
        ESP_SR.setMode(SR_MODE_WAKEWORD);
        break;
      default: break;
    }
  }
};
