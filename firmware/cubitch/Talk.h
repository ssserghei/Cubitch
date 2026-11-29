// Talking to Claude through the cube: push-to-talk on the cube, speech recognition, Claude and speech synthesis
// on the PC (tools/voice-bridge). The cube only records and plays:
//
//   hold the button (or "Hi ESP" + "ask Claude")  ->  record 16 kHz mono into PSRAM
//   POST <bridge>/talk[?ask=<id>]  (WAV body)     ->  JSON {heard, reply, audio, decision}
//   GET  <bridge><audio>                          ->  /emmc/sounds/_talk/reply.wav  ->  Sound plays it
//
// The bridge announces itself with a "CubitchHello" event on POST /api/claude (same token as the hooks), so the
// cube learns its address without any setting. A permission prompt that may be answered by voice arrives as a
// "CubitchAsk" event (Claude.h keeps its id with the session); the answer is recorded with ask=<id> and the
// bridge decides, the cube never does.
//
// Everything slow (recording, HTTP, file writes) runs in the "talk" task; the main loop only starts, releases
// and reads the state.
#pragma once
#include <Arduino.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <sys/stat.h>
#include "Config.h"
#include "Sound.h"
#include "Settings.h"
#include "Claude.h"

extern Settings settings;  // the token the hooks use also guards the bridge

class Talk {
 public:
  enum State : uint8_t { IDLE, LISTENING, THINKING, SPEAKING, FAILED };
  static constexpr uint32_t MAX_MS = 15000;                  // longest recording
  static constexpr uint32_t MIN_MS = 400;                    // shorter than this = a slip of the finger, dropped
  static constexpr uint32_t BRIDGE_ALIVE_MS = 3UL * 60000;   // the bridge says hello every 20 s
  static constexpr uint32_t OPEN_MS = 25000;                 // after a reply: hold the button to answer
  static constexpr const char *REPLY_DIR = SOUND_ROOT "/_talk";
  static constexpr const char *REPLY_FILE = "reply.wav";

  // mic(true) is called before recording (voice recognition must let go of the microphone), mic(false) after.
  bool begin(Sound &s, void (*mic)(bool)) {
    snd = &s;
    micHook = mic;
    samples = (int16_t *)heap_caps_malloc(44 + MAX_SAMPLES * 2, MALLOC_CAP_SPIRAM);
    if (!samples) { setError("no PSRAM for the recording"); return false; }
    xTaskCreatePinnedToCore(taskEntry, "talk", 8192, this, 2, &task, 0);
    // The last bridge address survives a reboot: right after boot the bridge has not said hello yet (it does every
    // 20 s), and "PC bridge not running" was shown although it was.
    Preferences p;
    if (p.begin("talk", true)) {
      uint32_t ip = p.getUInt("ip", 0);
      uint16_t port = p.getUShort("port", 0);
      p.end();
      if (ip && port) { bridgeIp = IPAddress(ip); bridgePort = port; remembered = true; }
    }
    return true;
  }
  bool ready() const { return samples && task; }

  // ---------- bridge ----------
  void hello(IPAddress ip, uint16_t port, const char *version, uint32_t now) {
    if ((uint32_t)ip != (uint32_t)bridgeIp || port != bridgePort) {  // write flash only when it changes
      Preferences p;
      if (p.begin("talk", false)) { p.putUInt("ip", (uint32_t)ip); p.putUShort("port", port); p.end(); }
    }
    remembered = false;
    bridgeIp = ip;
    bridgePort = port;
    bridgeSeen = now | 1;
    strlcpy(bridgeVersion, version ? version : "", sizeof bridgeVersion);
  }
  // Up = said hello lately, or (after a reboot, before the first hello) the remembered address not yet refused.
  bool bridgeUp(uint32_t now) const { return (bridgeSeen && now - bridgeSeen < BRIDGE_ALIVE_MS) || remembered; }
  String bridgeUrl() const { return bridgePort ? "http://" + bridgeIp.toString() + ":" + String(bridgePort) : ""; }
  const char *version() const { return bridgeVersion; }

  // ---------- from the main loop ----------
  // Starts a recording. ask = id of the permission prompt being answered ("" = a question to Claude).
  // vad = stop by itself after a pause (no button held: wake word, console, web page).
  bool start(const char *ask, bool vad, uint32_t now) {
    if (!ready() || busy()) return false;
    if (!bridgeUp(now)) { setError(ru ? "мост на ПК не отвечает" : "PC bridge not running"); return false; }
    strlcpy(askId, ask ? ask : "", sizeof askId);
    fixedMs = 0;
    autoStop = vad;
    released = false;
    level = 0;
    heard[0] = reply[0] = 0;
    state = LISTENING;
    since = now;
    xTaskNotify(task, JOB_TALK, eSetValueWithOverwrite);
    return true;
  }
  // A plain recording of a fixed length (no voice detection, nothing sent to Claude): the bridge saves it as a file.
  // For checking the microphone; console "rec <seconds>".
  bool record(uint8_t seconds, uint32_t now) {
    if (seconds < 1) seconds = 1;
    if (seconds * 1000UL > MAX_MS) seconds = MAX_MS / 1000;
    if (!start("", false, now)) return false;
    fixedMs = seconds * 1000UL;
    return true;
  }
  void release() { if (!fixedMs) released = true; }  // the button is up: stop recording, send
  // What the last recording got: samples and the time it took (dropped samples show as fewer than 16 per ms).
  size_t lastSamples() const { return gotSamples; }
  uint32_t lastMs() const { return gotMs; }
  // Plays a clip the bridge has ready (the spoken question of a permission prompt).
  bool play(const char *path, const char *caption, uint32_t now) {
    if (!ready() || busy() || !bridgeUp(now) || !path || !*path) return false;
    strlcpy(audio, path, sizeof audio);
    strlcpy(reply, caption ? caption : "", sizeof reply);
    heard[0] = 0;
    state = THINKING;
    since = now;
    xTaskNotify(task, JOB_PLAY, eSetValueWithOverwrite);
    return true;
  }
  void cancel() {
    released = true;
    cancelled = true;
    if (snd) snd->stop();
  }
  // A reply was just spoken: the next long press answers instead of opening the device screen.
  bool open(uint32_t now) const { return state == IDLE && lastReply && now - lastReply < OPEN_MS; }
  void close() { lastReply = 0; }
  bool busy() const { return state == LISTENING || state == THINKING || state == SPEAKING; }
  // The talk screen is shown while busy, after a reply (open) and for a few seconds after a failure.
  bool showing(uint32_t now) const { return busy() || open(now) || (state == FAILED && now - since < 6000); }
  State current() const { return state; }
  uint32_t stateSince() const { return since; }
  const char *heardText() const { return heard; }
  const char *replyText() const { return reply; }
  const char *decision() const { return decided; }
  const char *answering() const { return askId; }
  float micLevel() const { return level; }  // 0..1 while listening, for the ring
  uint32_t count() const { return turns; }
  bool ru = true;

 private:
  static constexpr uint32_t MAX_SAMPLES = Cfg::AUDIO_RATE * MAX_MS / 1000;
  enum Job : uint32_t { JOB_TALK = 1, JOB_PLAY = 2 };
  Sound *snd = nullptr;
  void (*micHook)(bool) = nullptr;
  TaskHandle_t task = nullptr;
  int16_t *samples = nullptr;  // 44-byte WAV header, then the samples
  IPAddress bridgeIp;
  uint16_t bridgePort = 0;
  uint32_t bridgeSeen = 0, lastReply = 0, turns = 0;
  bool remembered = false;  // bridgeIp/Port come from flash, no hello since boot
  char bridgeVersion[16] = "";
  volatile State state = IDLE;
  volatile uint32_t since = 0;
  volatile bool released = false, cancelled = false, autoStop = false;
  volatile uint32_t fixedMs = 0;  // >0: record exactly this long (rec)
  size_t gotSamples = 0;
  uint32_t gotMs = 0;
  volatile float level = 0;
  char askId[24] = "", audio[96] = "", heard[160] = "", reply[400] = "", decided[12] = "";

  void setError(const char *why) {
    strlcpy(reply, why, sizeof reply);
    state = FAILED;
    since = millis();
  }

  static void taskEntry(void *arg) { static_cast<Talk *>(arg)->loop(); }
  void loop() {
    for (;;) {
      uint32_t job = 0;
      xTaskNotifyWait(0, UINT32_MAX, &job, portMAX_DELAY);
      cancelled = false;
      if (job == JOB_TALK) {
        size_t n = record();
        if (cancelled) { state = IDLE; continue; }
        if (n < Cfg::AUDIO_RATE * MIN_MS / 1000) { setError(ru ? "ничего не услышал" : "heard nothing"); continue; }
        state = THINKING;
        since = millis();
        if (!send(n) || cancelled) continue;
        turns++;
      }
      if (!audio[0]) { lastReply = millis() | 1; state = IDLE; continue; }  // a reply with nothing to say aloud
      if (!fetch() || cancelled) continue;
      if (!snd->phrase("_talk", REPLY_FILE)) { setError(ru ? "не могу проиграть ответ" : "cannot play the reply"); continue; }
      state = SPEAKING;
      since = millis();
      uint32_t t = millis();
      while (!snd->speaking() && millis() - t < 1500) vTaskDelay(pdMS_TO_TICKS(20));  // queued behind a beep
      while (snd->speaking() && !cancelled) vTaskDelay(pdMS_TO_TICKS(50));
      lastReply = millis() | 1;
      state = IDLE;
      since = millis();
    }
  }

  // Records until the button is released (or, with autoStop, ~1.2 s of quiet after some speech). Returns samples.
  size_t record() {
    if (micHook) micHook(true);
    I2SClass &i2s = snd->port();
    const bool rx16 = snd->rx16Mode();
    static int32_t buf[256];
    size_t n = 0;
    uint32_t t0 = millis(), quietSince = 0;
    float noise = 0, peakSeen = 0, dc = 0;
    uint32_t tStart = t0;
    bool spoke = false;
    int16_t *out = samples + 22;  // after the 44-byte header
    while (!cancelled && n < MAX_SAMPLES) {
      size_t bytes = i2s.readBytes((char *)buf, sizeof buf);
      size_t frames = bytes / (rx16 ? 4 : 8);
      float sum = 0;
      for (size_t i = 0; i < frames && n < MAX_SAMPLES; i++) {
        int32_t s = rx16 ? ((int16_t *)buf)[i * 2] : buf[i * 2] >> 16;  // left slot = INMP441
        dc += (s - dc) * 0.002f;  // the INMP441 has a DC offset: level and voice detection use the AC part only
        float ac = s - dc;
        out[n++] = (int16_t)s;   // the bridge removes the offset before Whisper
        sum += ac * ac;
      }
      if (millis() - t0 < 120) { n = 0; tStart = millis(); continue; }  // the first DMA buffers hold old data and the button click
      if (fixedMs) {
        if (millis() - tStart >= fixedMs) break;
        continue;
      }
      float rms = frames ? sqrtf(sum / frames) : 0;
      level = rms > 3000 ? 1.0f : rms / 3000;
      if (!autoStop) {
        if (released) break;
        continue;
      }
      // voice activity: a floor learnt from the first half second, speech = well above it
      uint32_t el = millis() - t0;
      if (el < 600) { noise = noise ? noise * 0.9f + rms * 0.1f : rms; continue; }
      if (rms > peakSeen) peakSeen = rms;
      bool loud = rms > noise * 3 + 150;
      if (loud) { spoke = true; quietSince = 0; }
      else if (spoke && !quietSince) quietSince = millis();
      if (spoke && quietSince && millis() - quietSince > 1200) break;
      if (!spoke && el > 6000) { n = 0; break; }  // nobody said anything
      if (released) break;
    }
    if (micHook) micHook(false);
    level = 0;
    gotSamples = n;
    gotMs = millis() - tStart;
    Serial.printf("talk: recorded %u samples in %lu ms (%s), %s\r\n", (unsigned)n, (unsigned long)gotMs,
                  gotMs && n * 1000 / gotMs < Cfg::AUDIO_RATE * 9 / 10 ? "SAMPLES MISSING" : "complete", rx16 ? "16-bit RX (voice on)" : "32-bit RX");
    header(n);
    return n;
  }
  void header(size_t n) {
    uint8_t *h = (uint8_t *)samples;
    uint32_t data = n * 2, rate = Cfg::AUDIO_RATE, byteRate = rate * 2;
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + data); memcpy(h + 8, "WAVEfmt ", 8); put32(h + 16, 16);
    put16(h + 20, 1); put16(h + 22, 1); put32(h + 24, rate); put32(h + 28, byteRate); put16(h + 32, 2); put16(h + 34, 16);
    memcpy(h + 36, "data", 4); put32(h + 40, data);
  }
  static void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
  static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

  bool send(size_t n) {
    HTTPClient http;
    String url = bridgeUrl() + "/talk?lang=" + (ru ? "ru" : "en");
    if (askId[0]) url += String("&ask=") + askId;
    if (fixedMs) url += "&raw=1&ms=" + String(gotMs);
    if (!http.begin(url)) { setError(ru ? "нет связи с мостом" : "bridge unreachable"); return false; }
    // HTTPClient::setTimeout takes a uint16_t: 90000 wrapped to 24 s and slow answers ended in "bridge said -11"
    // (read timeout). 65 s is the most it takes; the bridge stops Claude after think_limit (45 s) to fit.
    http.setTimeout(65000);
    http.addHeader("Content-Type", "audio/wav");
    http.addHeader("X-Cubitch-Token", settings.claudeToken);
    int rc = http.POST((uint8_t *)samples, 44 + n * 2);
    String body = rc > 0 ? http.getString() : "";
    http.end();
    if (rc == HTTPC_ERROR_CONNECTION_REFUSED && remembered) {  // the remembered bridge is gone
      remembered = false;
      setError(ru ? "мост на ПК не отвечает" : "PC bridge not running");
      return false;
    }
    if (rc != 200) {
      char why[64];
      if (rc == 401) snprintf(why, sizeof why, ru ? "мост: неверный токен" : "bridge: wrong token");
      else snprintf(why, sizeof why, ru ? "мост ответил %d" : "bridge said %d", rc);
      setError(why);
      return false;
    }
    ClaudeLink::jsonStr(body, "heard", heard, sizeof heard);
    ClaudeLink::jsonStr(body, "reply", reply, sizeof reply);
    audio[0] = decided[0] = 0;
    ClaudeLink::jsonStr(body, "audio", audio, sizeof audio);
    ClaudeLink::jsonStr(body, "decision", decided, sizeof decided);
    return true;
  }

  // Downloads the clip to the eMMC (Sound plays files from there).
  bool fetch() {
    mkdir(SOUND_ROOT, 0777);
    mkdir(REPLY_DIR, 0777);
    String path = String(REPLY_DIR) + "/" + REPLY_FILE;
    HTTPClient http;
    if (!http.begin(bridgeUrl() + audio)) { setError(ru ? "нет связи с мостом" : "bridge unreachable"); return false; }
    http.setTimeout(20000);
    http.addHeader("X-Cubitch-Token", settings.claudeToken);
    int rc = http.GET();
    if (rc != 200) { http.end(); setError(ru ? "мост не отдал звук" : "no audio from the bridge"); return false; }
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) { http.end(); setError(ru ? "eMMC: не записать ответ" : "eMMC: cannot save the reply"); return false; }
    auto *s = http.getStreamPtr();
    int left = http.getSize();  // -1 = unknown (chunked)
    static uint8_t chunk[2048];
    uint32_t last = millis();
    while (http.connected() && (left > 0 || left == -1) && !cancelled) {
      size_t avail = s->available();
      if (!avail) {
        if (millis() - last > 5000) break;
        vTaskDelay(pdMS_TO_TICKS(5));
        continue;
      }
      int got = s->readBytes(chunk, avail > sizeof chunk ? sizeof chunk : avail);
      if (got <= 0) break;
      fwrite(chunk, 1, got, f);
      if (left > 0) left -= got;
      last = millis();
    }
    fclose(f);
    http.end();
    if (left > 0) { setError(ru ? "звук оборвался" : "audio cut off"); return false; }
    return true;
  }
};
