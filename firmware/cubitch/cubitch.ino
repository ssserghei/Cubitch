// Cubitch - desk cube: weather station + flip-to-start Pomodoro timer.
// Board: Kvadrat 2.0 (ESP32-S3-WROOM-1-N8R8). Architecture: ../../ARCHITECTURE.md
//
// Build:  arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB,PSRAM=opi,FlashMode=qio firmware/cubitch
// Serial: native USB, 115200, newline-terminated commands, "help" lists them.

#include <Arduino.h>
#include <Wire.h>
#include <StreamString.h>
#include <esp_core_dump.h>
#include "Config.h"
#include "Settings.h"
#include "Imu.h"
#include "Pomodoro.h"
#include "Sound.h"
#include "Weather.h"
#include "Ui.h"
#include "Memes.h"
#include "Web.h"
#include "Voice.h"
#include "EightBall.h"
#include "Demo.h"
#include "Stats.h"
#include "Focus.h"
#include "FocusPage.h"
#include "Talk.h"

Settings settings;
static Imu imu;
static Orientation orient;
static Pomodoro pomo;
static Sound sound;
static Weather weather;
static Ui ui;
static Memes memes;
static Web web(memes);
static Voice voice;
static ClaudeLink claude;
static Talk talk;     // talking to Claude through the voice bridge on the PC (Talk.h)
static bool pttHeld = false;  // the button is held for push-to-talk
static Demo demo;
static Stats stats;   // pomodoros per day on the eMMC
static Focus focus;   // long breaks, task, reminders, do-not-disturb, Slack/Telegram
static Pet pet;       // the tamagotchi (Pet.h)
static uint32_t petUntil = 0, petPeek = 0;  // its screen is open until petUntil; next peek of a needy pet

static uint32_t lastAlarm = 0, nextPeek = 0, holdUntil = 0;
static const char *ballMeme = nullptr;  // meme of the last 8 Ball answer, played a moment later
static uint32_t ballMemeAt = 0, shakeFreeze = 0, ballStart = 0;
static uint32_t deviceShown = 0;  // millis() when the device status screen was opened, 0 = closed
static Ui::DeviceInfo deviceInfo;
static String ballText;       // answer being animated
static bool ballActive = false;
static uint32_t lastTouch = 0;  // last time someone flipped, shook or pressed: the idle demo waits for this
static void touch() { lastTouch = millis(); }

// New Year intro (Festive.h): the Christmas tree and Jingle Bells on the first power-ons, then the demo.
static bool introOn = false, introCounted = false, introSpoke = false;
static uint32_t introStart = 0;
static Xmas::Song song;
static void demoStart();
static void demoStop(const char *why);

// ---------- memes ----------
// Events (folder names under /emmc/memes): boot, wake, timer_start, break_start, timer_peek, timer_pause,
// timer_done, weather_clear, weather_cloudy, weather_fog, weather_rain, weather_snow, weather_storm.
static bool meme(const char *event, bool popup = false) {
  if (orient.face() == FACE_DOWN || introOn || demo.active() || talk.busy()) return false;  // the intro, the demo and a talk own the screen
  if (!memes.trigger(event, popup)) return false;
  ui.wake();
  Serial.printf("meme: %s\r\n", event);
  return true;
}
// ---------- voice phrases ----------
// Recorded clips in /emmc/sounds/<event>/*.wav (see Sound.h). An event with clips speaks a random one
// instead of its melody; an event without clips keeps the melody. Events: boot, wake, sleep, timer_start,
// break_start, timer_pause, timer_resume, timer_stop, timer_peek, timer_done, timer_remind, 8ball_yes,
// 8ball_maybe, 8ball_no, dice, dice_1 .. dice_6, claude_waiting, claude_remind, claude_done, claude_error,
// voice_wake, weather_clear .. weather_storm (same names as the weather memes).
static bool say(const char *event) {
  if (introOn || talk.busy() || !sound.phrase(event)) return false;  // nothing talks over the song or a conversation
  Serial.printf("phrase: %s\r\n", event);
  return true;
}
static void schedulePeek(bool first) {
  uint32_t lo = first ? Cfg::PEEK_FIRST_MIN_S : Cfg::PEEK_MIN_S, hi = first ? Cfg::PEEK_FIRST_MAX_S : Cfg::PEEK_MAX_S;
  nextPeek = millis() + (lo + esp_random() % (hi - lo + 1)) * 1000UL;
}
static const char *weatherEvent(int code) {
  if (code == 0) return "weather_clear";
  if (code <= 3) return "weather_cloudy";
  if (code == 45 || code == 48) return "weather_fog";
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "weather_snow";
  if (code >= 95) return "weather_storm";
  return "weather_rain";
}
static void pollWeatherMeme() {
  static const char *last = nullptr;
  static uint32_t seen = 0;
  WeatherData w = weather.get();
  if (!w.valid || w.updatedMs == seen) return;
  seen = w.updatedMs;
  const char *ev = weatherEvent(w.code);
  if (ev == last || pomo.state() != Pomodoro::IDLE || orient.face() == FACE_DOWN) return;  // only when the kind of weather changes
  bool shown = meme(ev), spoken = say(ev);
  if (shown || spoken) last = ev;
}

// ---------- timers ----------
// Every timer start goes through here: Focus decides focus / break / long break and the real length.
static void startTimer(uint16_t minutes, bool silent = false) {
  if (pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED) focus.cancelled(millis());
  memes.stop();
  ui.invalidate();
  petUntil = 0;
  minutes = focus.plan(minutes, millis());
  pomo.start(minutes, millis());
  Serial.printf("timer: %s %u min%s\r\n", Focus::kindName(focus.current()), minutes, silent ? " (silent, screen down)" : "");
  if (silent) return;
  if (!say(focus.isBreak() ? "break_start" : "timer_start")) sound.timerStart();
  meme(focus.isBreak() ? "break_start" : "timer_start");
  schedulePeek(true);
}
static void stopTimer() {
  if (pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED) focus.cancelled(millis());
  pomo.stop();
}
static void openPet(uint32_t ms = 30000) {
  if (orient.face() == FACE_DOWN || introOn || demo.active()) return;
  memes.stop();
  ui.wake();
  petUntil = millis() + ms;
}
static void petTick() {
  int32_t today = Stats::today();
  pet.tick(millis(), time(nullptr), today, today >= 0 ? stats.focusOn(today - 1) : 1, today >= 0 ? Stats::weekday(today) : 0);
}

// ---------- face handling ----------
static void onFace(uint8_t f) {
  if (f >= FACE_COUNT) return;
  Serial.printf("face -> %s (%u min)\r\n", faceName(f), settings.faceMinutes[f]);
  static uint8_t prev = FACE_UNKNOWN;
  bool first = prev == FACE_UNKNOWN, woke = prev == FACE_DOWN;
  prev = f;
  // The intro plays on whichever side is up (it is a present: people turn it in their hands), so a flip only
  // turns the picture. The first reading after power-on is not a flip either.
  if (introOn || (demo.active() && first)) {
    ui.setRotation(settings.faceRotation[f]);
    ui.invalidate();
    return;
  }
  demoStop("flip");
  touch();
  ui.setRotation(settings.faceRotation[f]);
  sound.stop();
  memes.stop();
  ui.invalidate();
  holdUntil = 0;
  ballMeme = nullptr;
  ballActive = false;
  deviceShown = 0;
  petUntil = 0;
  if (f == FACE_DOWN) {
    // Screen down inside the focus hours = do not disturb; in "timer" mode a running focus timer goes on
    // silently, or a silent one starts. Outside the hours (or with DND off) it is plain sleep as before.
    bool focusOn = (pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED) && !focus.isBreak();
    if (!focusOn) stopTimer();
    if (focus.screenDown(true) && focus.dnd == Focus::DND_TIMER) {
      if (!focusOn) startTimer(focus.dndMinutes, true);
      else if (pomo.state() == Pomodoro::PAUSED) pomo.togglePause(millis());
      Serial.print("do not disturb: on\r\n");
      return;
    }
    if (focusOn) stopTimer();
    if (focus.dndOn()) Serial.print("do not disturb: on\r\n");
    else say("sleep");
    return;
  }
  if (woke && focus.dndOn()) {
    if (pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED) stopTimer();  // posts "available" while DND is still on
    focus.screenDown(false);
    Serial.print("do not disturb: off\r\n");
  }
  if (settings.faceMinutes[f]) {
    startTimer(settings.faceMinutes[f]);
  } else {
    stopTimer();
    if (!(woke && say("wake"))) sound.faceChanged();
    if (woke) meme("wake");
  }
}

// ---------- accelerometer ----------
static float gSmooth[3] = {0, 0, 0};  // low-passed acceleration, chip axes
static uint8_t calStep = 0;           // 0 = off, 1 = waiting for "screen up", 2 = waiting for "arrow up"
static int8_t calZ = 0, calLast = 0;
static uint32_t calSince = 0, calStarted = 0;

static void calibrateStart() {
  calStep = 1;
  calLast = 0;
  calStarted = millis();
  pomo.stop();
  memes.stop();
  sound.stop();
  ui.setRotation(0);
  ui.showMessage("SCREEN UP", "lay me flat, hold still", Ui::YELLOW);
}
static void calibrateEnd(const char *l1, const char *l2, uint16_t color) {
  calStep = 0;
  ui.showMessage(l1, l2, color);
  holdUntil = millis() + 2500;
  orient.force(FACE_UNKNOWN);  // the next stable reading reports the face again
}
// Two poses give the whole mounting: which chip axis is the display normal, and which one is "up" at rotation 0.
static void calibratePoll() {
  if (millis() - calStarted > 90000) { calibrateEnd("TIMEOUT", "calibration cancelled", Ui::RED); return; }
  int dom = 0;
  for (int i = 1; i < 3; i++) if (fabsf(gSmooth[i]) > fabsf(gSmooth[dom])) dom = i;
  bool clean = fabsf(gSmooth[dom]) > 0.8f;
  for (int i = 0; i < 3; i++) if (i != dom && fabsf(gSmooth[i]) > 0.45f) clean = false;
  int8_t a = clean ? (gSmooth[dom] > 0 ? dom + 1 : -(dom + 1)) : 0;
  if (a != calLast) { calLast = a; calSince = millis(); return; }
  if (!a || millis() - calSince < 1500) return;
  if (calStep == 1) {
    calZ = a;
    calStep = 2;
    calLast = 0;
    sound.click();
    ui.showArrow();
    return;
  }
  if (abs(a) == abs(calZ)) return;  // still lying flat
  int zi = abs(calZ) - 1, ui_ = abs(a) - 1, vi = 3 - zi - ui_;
  int sign = ((ui_ - zi + 3) % 3 == 1 ? 1 : -1) * (calZ > 0 ? 1 : -1) * (a > 0 ? 1 : -1);  // V = Z x U
  settings.axisMap[0] = a;                      // cube X = "up" at rotation 0
  settings.axisMap[1] = sign * (vi + 1);        // cube Y = Z x X
  settings.axisMap[2] = calZ;                   // cube Z = out of the display
  const uint8_t rot[FACE_COUNT] = {0, 0, 0, 2, 3, 1};  // checked on the panel: +Y up needs 270, -Y up needs 90
  memcpy(settings.faceRotation, rot, sizeof rot);
  settings.save();
  Serial.printf("calibrated: axis map %d %d %d\r\n", settings.axisMap[0], settings.axisMap[1], settings.axisMap[2]);
  sound.timerStart();
  calibrateEnd("CALIBRATED", "now flip me around", Ui::GREEN);
}

// ---------- Magic 8 Ball ----------
static void eightBall() {
  if (orient.face() == FACE_DOWN || calStep || introOn) return;
  demoStop("shake");
  touch();
  EightBall::Kind kind;
  String answer = EightBall::pick(settings.russian, kind);
  Serial.printf("8 ball: %s\r\n", answer.c_str());
  memes.stop();
  ui.wake();
  static const Sound::Note chime[] = {{392, 90}, {523, 90}, {659, 90}, {784, 220}};
  sound.play(chime, 4);
  say(EightBall::memeEvent(kind));  // the answer read out after the chime: 8ball_yes, 8ball_maybe, 8ball_no
  ballText = EightBall::upper(answer);
  ballStart = millis();
  ballActive = true;
  holdUntil = 0;
  ballMeme = EightBall::memeEvent(kind);
  ballMemeAt = millis() + 5000;
}
// ---------- dice ----------
static void rollDice() {
  if (calStep || introOn) return;
  demoStop("dice");
  touch();
  int value = 1 + esp_random() % 6;
  Serial.printf("dice: %d\r\n", value);
  memes.stop();
  ui.wake();
  ballActive = false;
  for (int i = 0; i < 9; i++) {  // it keeps tumbling for a second
    ui.showDice(1 + esp_random() % 6, (i % 2 ? 6 : -6) * (9 - i) / 9);
    sound.note(900 + 60 * (esp_random() % 6), 20);
    delay(60 + i * 12);
  }
  ui.showDice(value);
  static char ev[] = "dice_0";
  ev[5] = '0' + value;
  static const Sound::Note fanfare[] = {{784, 80}, {1047, 160}};
  if (!say(ev) && !say("dice")) sound.play(fanfare, 2);
  holdUntil = millis() + 8000;
  ballMeme = ev;  // optional meme per number: events dice_1 .. dice_6
  ballMemeAt = millis() + 3500;
}

// ---------- New Year intro ----------
static String xmasLine(int n) {
  const String &s = n == 1 ? settings.xmasLine1 : settings.xmasLine2;
  if (s.length()) return s;
  return n == 1 ? (settings.russian ? "С Новым годом!" : "Happy New Year!") : "2027";
}
// manual = started from the console or the web page: it does not count as one of the power-on intros.
static void introBegin(bool manual) {
  demoStop("intro");
  memes.stop();
  sound.stop();
  ballActive = false;
  ballMeme = nullptr;
  holdUntil = 0;
  calStep = 0;
  ui.setCaption("");
  ui.invalidate();
  ui.wake();
  voice.pause();  // the song would wake it up
  song.reset();
  introOn = true;
  introCounted = manual;
  introSpoke = false;
  introStart = millis();
  Serial.printf("New Year intro%s, %u more at power-on\r\n", manual ? " (manual)" : "", settings.xmasLeft);
}
static void introCount() {
  if (introCounted) return;
  introCounted = true;
  if (settings.xmasLeft) { settings.xmasLeft--; settings.save(); }
}
static void introEnd(bool thenDemo) {
  if (!introOn) return;
  introCount();
  introOn = false;
  sound.stop();
  voice.resume();
  ui.invalidate();
  if (orient.face() < FACE_COUNT) ui.setRotation(settings.faceRotation[orient.face()]);
  touch();
  Serial.print("New Year intro over\r\n");
  if (thenDemo) demoStart();
}
static void pollIntro() {
  if (!introOn) return;
  uint32_t t = millis() - introStart;
  if (t >= 10000) introCount();  // seen long enough: one of the power-on intros is used up
  if (t >= Xmas::MUSIC_AT) {
    // A few notes at a time: the sound queue is short, the song has some 150 notes.
    while (!song.finished() && sound.room() > 2) {
      Sound::Note n;
      song.next(n.hz, n.ms, n.hz2, n.timbre);
      sound.play(n);
    }
  }
  // A recorded greeting after the song, if there is one: /emmc/sounds/new_year/*.wav
  if (!introSpoke && t >= Xmas::MUSIC_AT + Xmas::SONG_MS + 300) {
    introSpoke = true;
    if (sound.phrase("new_year")) Serial.print("phrase: new_year\r\n");
  }
  if (t >= Xmas::TOTAL_MS && !sound.speaking()) introEnd(settings.demoAfterIntro);
}

// ---------- demo mode ----------
static Pomodoro demoPomo;  // the timer scene runs a pretend timer 40 times faster than real time
static String demoBall;
static int demoRoll = -1, demoValue = 1;
static uint32_t demoFrame = 0;
static bool demoMemeTried = false, demoNoMemes = false;

static void demoScene() {
  const char *title, *hint;
  Demo::Scene sc = demo.scene();
  if (sc == Demo::MEME && demoNoMemes) { demo.update(millis(), true); sc = demo.scene(); }
  Demo::caption(sc, settings.russian, title, hint);
  memes.stop();
  ui.setCaption(title, hint);
  ui.invalidate();
  Serial.printf("demo: %s\r\n", Demo::name(sc));
  switch (sc) {
    case Demo::TIMER: demoPomo.start(25, 0); break;
    case Demo::BALL: { EightBall::Kind k; demoBall = EightBall::upper(EightBall::pick(settings.russian, k)); break; }
    case Demo::DICE: demoRoll = -1; break;
    case Demo::VOICE: ui.showMessage("HI ESP!", "voice commands", Ui::CYAN); break;
    case Demo::MEME: demoMemeTried = false; ui.showMessage("MEMES", "from the eMMC", Ui::ORANGE); break;
    default: break;
  }
}
static void demoStart() {
  if (introOn) return;
  memes.stop();
  ballActive = false;
  ballMeme = nullptr;
  holdUntil = 0;
  ui.wake();
  demo.start(millis());
  demoScene();
}
static void demoStop(const char *why) {
  if (!demo.active()) return;
  demo.stop();
  memes.stop();
  ui.setCaption("");
  ui.invalidate();
  if (orient.face() < FACE_COUNT) ui.setRotation(settings.faceRotation[orient.face()]);
  touch();
  Serial.printf("demo off (%s)\r\n", why);
}
static void pollDemo() {
  uint32_t now = millis();
  if (demo.active()) {
    if (demo.update(now)) demoScene();
    return;
  }
  // By itself after a while of nobody touching the cube, when it would only show the weather.
  if (settings.demoIdleMin && !introOn && !deviceShown && (int32_t)(now - petUntil) >= 0 && !calStep && !ballActive && !holdUntil && !memes.playing() && pomo.state() == Pomodoro::IDLE &&
      orient.face() == FACE_UP && !claude.top(now) && now - lastTouch > settings.demoIdleMin * 60000UL)
    demoStart();
}
static void renderDemo(uint32_t now) {
  uint32_t e = demo.elapsed(now);
  switch (demo.scene()) {
    case Demo::WEATHER: {
      WeatherData w = weather.get();
      if (!w.valid) {  // no Wi-Fi yet: a winter day as a sample
        w.valid = true; w.temp = -4; w.feels = -9; w.wind = 12; w.tMin = -7; w.tMax = -2; w.humidity = 86; w.code = 73; w.precipProb = 70;
        w.updatedMs = 1;
      }
      ui.showWeather(w, weather.timeValid(), weather.state());
      break;
    }
    case Demo::TIMER:
      demoPomo.update(e * 40);
      ui.showTimer(demoPomo);
      break;
    case Demo::PET: {  // the real pet, dressed for the holidays; eating for the second half of the scene
      bool ru = settings.russian;
      PetArt::View v = pet.view(now, focus.focusWithoutBreak(), stats.streak(), stats.best());
      v.hat = PetArt::HAT_SANTA;
      if (v.stage == PetArt::EGG) v.stage = PetArt::BABY;
      v.mood = e < 4500 ? PetArt::HAPPY : PetArt::EATING;
      ui.showPet(v, pet.s.name, ru ? "кормится помидорами" : "lives on pomodoros", e < 4500 ? (ru ? "С праздником!" : "Happy holidays!") : (ru ? "Ням!" : "Yum!"), now);
      break;
    }
    case Demo::BALL: ui.drawEightBall(demoBall.c_str(), e); break;
    case Demo::DICE: {  // two throws: tumbling for 1.2 s, then the result
      int roll = e < 4500 ? 0 : 1;
      uint32_t r = e - roll * 4500;
      if (roll != demoRoll) { demoRoll = roll; demoValue = 1 + esp_random() % 6; demoFrame = 0; }
      if (r < 1200) {
        if (now - demoFrame >= 90) { demoFrame = now; ui.showDice(1 + esp_random() % 6, (r / 90 % 2 ? 6 : -6) * (int)(1200 - r) / 1200); }
      } else if (demoFrame) { demoFrame = 0; ui.showDice(demoValue); }
      break;
    }
    case Demo::CLAUDE: {  // a pretend session: working on something, then done
      static ClaudeLink demoLink;  // its own link, so the real sessions are not shown or touched
      ClaudeLink::Session &s = demoLink.sessions[0];
      bool done = e >= 5500;
      memset(&s, 0, sizeof s);
      s.used = true;
      s.state = done ? ClaudeLink::DONE : ClaudeLink::WORKING;
      strcpy(s.id, "demo");
      strcpy(s.project, "Cubitch");
      strcpy(s.tool, done ? "" : "Edit");
      strncpy(s.note, done ? (settings.russian ? "Ёлка наряжена!" : "The tree is decorated!") : "Festive.h", sizeof s.note - 1);
      s.since = s.updated = now - e + (done ? 5500 : 0);
      demoLink.version = 0xDE30 + done;  // a full redraw when it turns DONE
      ui.showClaude(demoLink, s, now);
      break;
    }
    case Demo::MEME:
      if (memes.playing()) break;
      if (!demoMemeTried && e >= 2500) {
        demoMemeTried = true;
        static const char *const EV[] = {"timer_peek", "timer_done", "timer_start", "break_start", "wake", "boot"};
        bool ok = false;
        for (int i = 0, k = esp_random() % 6; i < 6 && !ok; i++) ok = memes.trigger(EV[(k + i) % 6]);
        if (ok) { ui.setCaption(""); break; }
        demoNoMemes = true;  // nothing on the eMMC: the scene is left out from now on
      }
      if (demoMemeTried) {  // the meme is over (or there was none)
        demo.update(now, true);
        demoScene();
      }
      break;
    case Demo::XMAS: ui.drawXmas(Xmas::FULL_MS + e, xmasLine(1).c_str(), xmasLine(2).c_str(), true); break;
    default: break;
  }
}

// ---------- gestures: shake, roll, toss ----------
// Works on the chip's own axes, so it needs no calibration.
//   shake : settings.shakeHits jolts of settings.shakeG off rest within 1.2 s, the face staying put -> 8 Ball
//   roll  : settings.rollFaces changes of the upper face within settings.rollWindowMs, then rest     -> dice
//   toss  : free fall (under 0.3 g) for settings.tossMs, then rest                                   -> dice
// A single change of face followed by rest is an ordinary flip and is left to Orientation (timers).
static Gesture gestureDetect(const float g[3], uint32_t now) {
  static uint32_t jolts[8] = {0}, changes[8] = {0}, lastJolt = 0, lastChange = 0, fallStart = 0, cooldown = 0;
  static uint8_t ji = 0, ci = 0, quick = 255;
  static bool tossed = false;
  static float fast[3] = {0, 0, 0};
  float m = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
  for (int i = 0; i < 3; i++) fast[i] += 0.5f * (g[i] - fast[i]);

  // upper face right now, without the debounce
  int dom = 0;
  for (int i = 1; i < 3; i++) if (fabsf(fast[i]) > fabsf(fast[dom])) dom = i;
  if (fabsf(fast[dom]) > 0.6f) {
    uint8_t q = dom * 2 + (fast[dom] < 0);
    if (q != quick) {
      if (quick != 255) { changes[ci++ & 7] = now; lastChange = now; }
      quick = q;
    }
  }
  int recentChanges = 0;
  for (uint32_t t : changes) if (t && now - t < settings.rollWindowMs) recentChanges++;

  // free fall
  if (m < 0.3f) { if (!fallStart) fallStart = now; }
  else { if (fallStart && now - fallStart >= settings.tossMs) tossed = true; fallStart = 0; }

  // jolts
  bool jolt = fabsf(m - 1.0f) > settings.shakeG;
  if (fabsf(m - 1.0f) > 0.35f) lastJolt = now;
  if (jolt && (!jolts[(ji - 1) & 7] || now - jolts[(ji - 1) & 7] > 60)) jolts[ji++ & 7] = now;
  int recentJolts = 0;
  for (uint32_t t : jolts) if (t && now - t < 1200) recentJolts++;

  bool moving = now - lastJolt < 500 || now - lastChange < 600 || fallStart;
  if (recentChanges >= 2 || tossed || recentJolts >= 2) shakeFreeze = now + 900;  // no timer flips while this goes on
  if (now < cooldown) return GESTURE_NONE;

  Gesture result = GESTURE_NONE;
  if ((recentChanges >= settings.rollFaces || tossed) && !moving) result = GESTURE_DICE;
  else if (recentJolts >= settings.shakeHits && recentChanges < 2 && !tossed) result = GESTURE_SHAKE;
  if (result != GESTURE_NONE) {
    memset(jolts, 0, sizeof jolts);
    memset(changes, 0, sizeof changes);
    tossed = false;
    cooldown = now + 2500;
  } else if (tossed && !moving) tossed = false;
  return result;
}

static void pollImu() {
  static uint32_t last = 0;
  if (!imu.present() || millis() - last < 25) return;
  last = millis();
  float g[3];
  if (!imu.read(g)) return;
  for (int i = 0; i < 3; i++) gSmooth[i] += 0.2f * (g[i] - gSmooth[i]);
  if (calStep) { calibratePoll(); return; }
  switch (gestureDetect(g, millis())) {
    case GESTURE_SHAKE:
      if ((int32_t)(millis() - petUntil) < 0) { pet.pat(millis()); petUntil = millis() + 30000; sound.note(1568, 40); sound.note(2093, 60); }
      else eightBall();
      return;
    case GESTURE_DICE:
      rollDice();
      orient.adopt(gSmooth, settings.axisMap);  // wherever it landed, no timer starts
      if (orient.face() < FACE_COUNT) ui.setRotation(settings.faceRotation[orient.face()]);
      shakeFreeze = millis() + 600;
      return;
    default: break;
  }
  if ((int32_t)(millis() - shakeFreeze) < 0) return;
  if (orient.update(gSmooth, settings.axisMap, millis())) onFace(orient.face());
}

// ---------- device status screen ----------
static const char *resetReasonText();
static void showDeviceStatus() {
  Ui::DeviceInfo &di = deviceInfo;
  memset(&di, 0, sizeof di);
  snprintf(di.title, sizeof di.title, "CUBITCH %s", CUBITCH_VERSION);
  bool online = weather.online();
  strlcpy(di.ip, online ? WiFi.localIP().toString().c_str() : (WiFi.getMode() & WIFI_AP) ? "192.168.4.1" : "no network", sizeof di.ip);
  int rssi = online ? WiFi.RSSI() : -100;
  di.wifiPct = constrain((rssi + 90) * 2, 0, 100);  // -90 dBm = 0, -40 dBm = 100
  uint32_t ram = heap_caps_get_free_size(MALLOC_CAP_INTERNAL), ramTotal = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
  di.ramPct = ramTotal ? ram * 100 / ramTotal : 0;
  double total = 0, free = 0;
  bool emmc = memes.space(total, free);
  di.emmcPct = emmc && total > 0 ? (uint8_t)(free * 100 / total) : 0;
  uint32_t up = millis() / 1000;
  if (online) snprintf(di.lines[0], 36, "%.17s %d dBm", settings.ssid.c_str(), rssi);
  else snprintf(di.lines[0], 36, (WiFi.getMode() & WIFI_AP) ? "setup AP: Cubitch-Setup" : "Wi-Fi: not connected");
  if (up < 3600) snprintf(di.lines[1], 36, "up %lum %02lus, %s", (unsigned long)(up / 60), (unsigned long)(up % 60), resetReasonText());
  else snprintf(di.lines[1], 36, "up %luh %02lum, %s", (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60), resetReasonText());
  snprintf(di.lines[2], 36, "RAM %luK  PSRAM %.1fM free", (unsigned long)(ram / 1024), ESP.getFreePsram() / 1048576.0);
  if (emmc) snprintf(di.lines[3], 36, "eMMC %.1f of %.1f GB free", free, total);
  else snprintf(di.lines[3], 36, "eMMC: not mounted");
  snprintf(di.lines[4], 36, "chip %.0f C, %s", temperatureRead(), imu.present() ? "IMU ok" : "no IMU");
  snprintf(di.lines[5], 36, "vol %u%%, voice %s", (unsigned)settings.volume, voice.on() ? "on" : "off");
  memes.stop();
  ui.wake();
  ui.invalidate();
  deviceShown = millis() | 1;
  static const Sound::Note blip[] = {{1200, 40}, {0, 30}, {1600, 40}, {0, 30}, {2000, 60}};
  sound.play(blip, 5);
}

// ---------- talking to Claude (Talk.h, tools/voice-bridge) ----------
// Push-to-talk by the button is the only way to answer a permission prompt: whoever answers is at the cube.
// The wake word ("Hi ESP", "ask Claude") and the console / web page start a question to Claude, never an answer.
static bool talkPushToTalk() {
  if (!talk.ready() || !talk.bridgeUp(millis()) || talk.busy()) return false;
  const ClaudeLink::Session *a = claude.askable(millis());
  if (!a && !talk.open(millis())) return false;
  sound.stop();
  if (!talk.start(a ? a->ask : "", false, millis())) return false;
  claude.acknowledge(millis());  // no reminders into the microphone
  pttHeld = true;
  memes.stop();
  sound.note(1568, 60);  // "speak now"
  Serial.printf("talk: push-to-talk%s%s\r\n", a ? ", answering " : "", a ? a->ask : "");
  return true;
}
static bool talkStart(Print &out) {
  demoStop("talk");
  touch();
  memes.stop();
  if (!talk.start("", true, millis())) { out.printf("talk: %s\r\n", talk.replyText()); sound.click(); return false; }
  sound.note(1568, 60);
  out.print("talk: listening, speak now (stops after a pause)\r\n");
  return true;
}
static void renderTalk(uint32_t now) {
  bool ru = settings.russian;
  const ClaudeLink::Session *a = claude.askable(now);
  const char *title = "", *body = "", *hint = "";
  int ring = 0;
  String ask;
  switch (talk.current()) {
    case Talk::LISTENING:
      ring = 0;
      title = ru ? "Слушаю" : "Listening";
      if (talk.answering()[0] && a) { ask = a->note; body = ask.c_str(); hint = ru ? "скажи: да или нет" : "say yes or no"; }
      else hint = pttHeld ? (ru ? "отпусти - отправить" : "release to send") : (ru ? "говори" : "speak");
      break;
    case Talk::THINKING: ring = 1; title = ru ? "Думаю..." : "Thinking..."; body = talk.heardText()[0] ? talk.heardText() : talk.replyText(); break;
    case Talk::SPEAKING: ring = 2; title = ru ? "Claude" : "Claude"; body = talk.replyText(); hint = ru ? "кнопка - стоп" : "press = stop"; break;
    case Talk::FAILED: ring = 4; title = ru ? "Не вышло" : "Failed"; body = talk.replyText(); break;
    default:
      ring = 3;
      title = !strcmp(talk.decision(), "allow") ? (ru ? "Разрешено" : "Allowed") : !strcmp(talk.decision(), "deny") ? (ru ? "Отклонено" : "Denied") : "Claude";
      body = talk.replyText();
      hint = ru ? "держи кнопку - ответить" : "hold the button to reply";
      break;
  }
  ui.showTalk(ring, title, body, hint, talk.micLevel(), now);
}

// ---------- button (IO38) ----------
//   short press : close the device screen / "I saw it" for a waiting Claude session / pause or resume the timer /
//                 clear a finished timer / cookie or close on the pet screen / open the pet - whichever applies first
//   long press  : device status screen (hold for 0.7 s)
//                 push-to-talk instead (beep, speak, release) while a NEEDS YOU prompt can be answered by voice or right
//                 after Claude has answered aloud (Talk.h); a short press then stops / closes the conversation
static void buttonShort() {
  if (introOn) { introEnd(settings.demoAfterIntro); sound.click(); return; }  // skip the song
  if (demo.active()) { demoStop("button"); sound.click(); return; }
  touch();
  if (talk.busy()) { talk.cancel(); ui.invalidate(); sound.click(); return; }
  if (talk.open(millis())) { talk.close(); ui.invalidate(); sound.click(); return; }
  if (deviceShown) { deviceShown = 0; ui.invalidate(); sound.click(); return; }
  if (claude.count(ClaudeLink::WAITING)) { claude.acknowledge(millis()); sound.click(); return; }  // stop the reminders
  if (pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED) {
    pomo.togglePause(millis());
    if (pomo.state() == Pomodoro::PAUSED) { if (!say("timer_pause")) sound.timerPause(); meme("timer_pause", true); }
    else { if (!say("timer_resume")) sound.click(); memes.stop(); ui.invalidate(); schedulePeek(false); }
  } else if (pomo.state() == Pomodoro::DONE) {
    pomo.stop();
    sound.stop();
  } else if ((int32_t)(millis() - petUntil) < 0) {  // on the pet's screen: give it a cookie, or close
    if (pet.feed(millis())) { petUntil = millis() + 30000; static const Sound::Note nom[] = {{660, 50}, {0, 40}, {660, 50}}; sound.play(nom, 3); }
    else { petUntil = 0; ui.invalidate(); sound.click(); }
  } else {  // idle: open the pet's screen (the weather refreshes by itself)
    openPet();
    sound.click();
  }
}
static void pollButton() {
  static bool was = false, longDone = false;
  static uint32_t since = 0;
  bool down = digitalRead(Pin::BUTTON) == LOW;
  uint32_t now = millis();
  if (down != was && now - since > 40) {
    was = down;
    uint32_t held = now - since;
    since = now;
    if (down) longDone = false;
    else if (pttHeld) { pttHeld = false; talk.release(); }
    else if (!longDone && held < 700) buttonShort();
  }
  if (down && was && !longDone && now - since >= 700) {
    longDone = true;
    if (introOn) return;  // the intro only knows a short press (skip)
    demoStop("button");
    touch();
    if (talkPushToTalk()) return;
    showDeviceStatus();
  }
}

static void render() {
  static uint32_t last = 0;
  if (introOn || demo.active()) {  // about 30 fps
    if (millis() - last < 33) return;
    last = millis();
    if (introOn) {
      uint32_t t = millis() - introStart;
      ui.drawXmas(t, xmasLine(1).c_str(), xmasLine(2).c_str(), t >= Xmas::FINALE_AT);
    } else renderDemo(millis());
    return;
  }
  if (ballActive && !calStep && orient.face() != FACE_DOWN && !memes.playing()) {  // Magic 8 Ball: every frame, about 25 fps
    if (millis() - last < 30) return;
    last = millis();
    if (!ui.drawEightBall(ballText.c_str(), millis() - ballStart)) { ballActive = false; ui.invalidate(); }
    return;
  }
  if (millis() - last < 100) return;
  last = millis();
  if (calStep) return;  // the calibration wizard owns the screen
  if (deviceShown) {  // device status: stays for 15 s or until a short press
    if (millis() - deviceShown > 15000) { deviceShown = 0; ui.invalidate(); }
    else { ui.showDevice(deviceInfo, millis() - deviceShown); return; }
  }
  if (orient.face() == FACE_DOWN) { ui.showSleep(); return; }
  if (memes.playing()) return;  // the meme player owns the screen (see loop)
  if (holdUntil) {                // test pattern stays up
    if ((int32_t)(millis() - holdUntil) < 0) return;
    holdUntil = 0;
    ui.invalidate();
  }
  // Claude Code: a session that needs the user, failed or has just finished takes the screen even from a
  // running timer (the timer keeps counting); a working session replaces only the idle weather screen.
  if (talk.showing(millis())) { renderTalk(millis()); return; }
  if (ui.current() == Ui::TALK) ui.invalidate();
  const ClaudeLink::Session *cs = claude.top(millis());
  bool timerOn = pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED;
  bool urgent = cs && (cs->state == ClaudeLink::WAITING || cs->state == ClaudeLink::ERROR ||
                       (cs->state == ClaudeLink::DONE && millis() - cs->since < ClaudeLink::DONE_FRESH_MS));
  if (cs && (urgent || (!timerOn && pomo.state() != Pomodoro::DONE))) {
    ui.showClaude(claude, *cs, millis());
    return;
  }
  bool ru = settings.russian;
  static bool doneSeen = false;
  if (pomo.state() != Pomodoro::DONE) doneSeen = false;
  switch (pomo.state()) {
    case Pomodoro::RUNNING:
    case Pomodoro::PAUSED:
      ui.showTimer(pomo, focus.isBreak(), focus.caption(pomo.fractionLeft(), ru), focus.isBreak() ? 0 : focus.cycleDone(),
                   focus.isBreak() ? 0 : focus.longEvery);
      break;
    case Pomodoro::DONE: {  // the pet eats the tomato you have just earned
      bool wasFocus = !focus.isBreak();
      if (!doneSeen) { doneSeen = true; if (wasFocus) pet.eat(millis(), 6000); }
      char st[48];
      snprintf(st, sizeof st, ru ? "сегодня %u, серия %d" : "today %u, streak %d", stats.todayFocus(), stats.streak());
      const char *says = pet.mood(millis(), focus.focusWithoutBreak()) == PetArt::EATING ? pet.say(millis(), 0, ru) : ru ? "Переверни меня" : "Flip me";
      const char *title = wasFocus ? (ru ? "Готово! +1" : "Done! +1") : (ru ? "Перерыв всё" : "Break over");
      ui.showPet(pet.view(millis(), focus.focusWithoutBreak(), stats.streak(), stats.best()), pet.s.name, st, says, millis(), title);
      break;
    }
    default:
      if ((int32_t)(millis() - petUntil) < 0) {
        char st[48];
        snprintf(st, sizeof st, ru ? "%s, серия %d" : "%s, streak %d", PetArt::stageName(pet.stage(), ru), stats.streak());
        ui.showPet(pet.view(millis(), focus.focusWithoutBreak(), stats.streak(), stats.best()), pet.s.name, st,
                   pet.say(millis(), focus.focusWithoutBreak(), ru), millis());
        break;
      }
      if (ui.current() == Ui::PET) ui.invalidate();
      ui.showWeather(weather.get(), weather.timeValid(), weather.state());
      break;
  }
}

// ---------- console ----------
// ---------- boot log ----------
// Every start is written to /emmc/boot.log: why it restarted, how long the previous run lasted, how low the
// internal heap got and what the cube was doing. If the previous run crashed, the core dump kept in flash is
// summarised (task, program counter, backtrace) and then erased. "bootlog" on the console prints the file.
#define BOOT_LOG EMMC_MOUNT "/boot.log"
RTC_NOINIT_ATTR static struct { uint32_t magic, uptime, minHeap; char doing[20]; } lastRun;  // survives a reset, not a power cut
static const uint32_t LAST_RUN_MAGIC = 0xC0B17C4A;
static const char *resetReasonText();

static void bootLogWrite(const String &line) {
  struct stat st;
  if (stat(BOOT_LOG, &st) == 0 && st.st_size > 64 * 1024) unlink(BOOT_LOG);  // start over rather than grow for ever
  int fd = ::open(BOOT_LOG, O_WRONLY | O_CREAT | O_APPEND, 0666);
  if (fd < 0) return;
  write(fd, line.c_str(), line.length());
  write(fd, "\n", 1);
  close(fd);
}
static void bootLogStart() {
  char b[200];
  String line = String("boot ") + CUBITCH_VERSION + " (" + __DATE__ + " " + __TIME__ + "), reset: " + resetReasonText();
  if (lastRun.magic == LAST_RUN_MAGIC && esp_reset_reason() != ESP_RST_POWERON) {
    lastRun.doing[sizeof lastRun.doing - 1] = 0;
    snprintf(b, sizeof b, "; previous run %lu s, lowest internal heap %lu B, was: %s", (unsigned long)lastRun.uptime,
             (unsigned long)lastRun.minHeap, lastRun.doing);
    line += b;
  }
  if (esp_core_dump_image_check() == ESP_OK) {
    esp_core_dump_summary_t *sum = (esp_core_dump_summary_t *)malloc(sizeof(esp_core_dump_summary_t));
    if (sum && esp_core_dump_get_summary(sum) == ESP_OK) {
      snprintf(b, sizeof b, "\n  CRASH in task '%s', pc 0x%08lx, cause %lu, backtrace:", sum->exc_task, (unsigned long)sum->exc_pc,
               (unsigned long)sum->ex_info.exc_cause);
      line += b;
      for (uint32_t i = 0; i < sum->exc_bt_info.depth && i < 16; i++) { snprintf(b, sizeof b, " 0x%08lx", (unsigned long)sum->exc_bt_info.bt[i]); line += b; }
    } else line += "\n  CRASH: a core dump was stored but could not be read";
    free(sum);
    esp_core_dump_image_erase();
  }
  Serial.println(line);
  bootLogWrite(line);
  lastRun.magic = LAST_RUN_MAGIC;
  lastRun.uptime = 0;
  lastRun.minHeap = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  strcpy(lastRun.doing, "starting");
}
static void bootLogPrint(Print &out) {
  int fd = ::open(BOOT_LOG, O_RDONLY);
  if (fd < 0) { out.print("no boot log (eMMC not mounted?)\r\n"); return; }
  off_t size = lseek(fd, 0, SEEK_END);
  lseek(fd, size > 3000 ? size - 3000 : 0, SEEK_SET);  // the last few starts
  char buf[256];
  int n;
  while ((n = read(fd, buf, sizeof buf)) > 0)
    for (int i = 0; i < n; i++) { if (buf[i] == '\n') out.print('\r'); out.print(buf[i]); }
  close(fd);
}

// Why the cube last restarted: tells a crash or a watchdog from a power cycle.
static const char *resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "WATCHDOG";
    case ESP_RST_BROWNOUT: return "BROWNOUT (supply dipped)";
    case ESP_RST_USB: return "USB";
    default: return "other";
  }
}

static void printStatus(Print &out) {
  WeatherData w = weather.get();
  out.printf("Cubitch %s built %s %s | heap %u (internal %u) | PSRAM %u of %u free | uptime %lu s | last reset: %s\r\n", CUBITCH_VERSION, __DATE__, __TIME__, ESP.getFreeHeap(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), ESP.getFreePsram(), ESP.getPsramSize(), millis() / 1000, resetReasonText());
  out.printf("IMU: %s", imu.name());
  if (imu.present()) out.printf(" @0x%02X", imu.address());
  out.printf(" | face %s | axis map %d %d %d\r\n", faceName(orient.face()), settings.axisMap[0], settings.axisMap[1], settings.axisMap[2]);
  out.printf("Timer: %s, %lu / %lu s | finished total %lu\r\n", pomo.stateName(), (unsigned long)pomo.leftSeconds(),
                (unsigned long)pomo.totalSeconds(), (unsigned long)settings.pomodoros);
  out.printf("Wi-Fi: '%s' %s", settings.ssid.c_str(), weather.online() ? "connected " : "offline ");
  if (weather.online()) out.printf("%s RSSI %d", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  out.printf(" | weather task: %s\r\n", weather.state());
  if (w.valid)
    out.printf("Weather (%.2f, %.2f): %s, %.1f C (feels %.1f), hum %d%%, wind %.0f km/h, %.0f..%.0f, rain %d%%, %lu s ago\r\n",
                  settings.lat, settings.lon, weatherText(w.code), w.temp, w.feels, w.humidity, w.wind, w.tMin, w.tMax, w.precipProb,
                  (unsigned long)((millis() - w.updatedMs) / 1000));
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  if (weather.timeValid()) out.printf("Time: %04d-%02d-%02d %02d:%02d:%02d\r\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
  out.printf("Sound: %s, volume %u%% | brightness %u%% | voice: %s\r\n", sound.ready() ? "I2S ok" : "I2S FAILED", settings.volume,
             settings.brightness, voice.on() ? voice.state() : voice.reason());
  memes.info(out);
  printClaude(out);
  stats.print(out);
  focus.print(out);
  pet.print(out, millis(), focus.focusWithoutBreak());
  out.print("Faces:");
  for (int f = 0; f < FACE_COUNT; f++) out.printf("  %d %s=%umin/rot%u", f, faceName(f), settings.faceMinutes[f], settings.faceRotation[f]);
  out.print("\r\n");
}

static void help(Print &out) {
  out.print(
    "Commands:\r\n"
    "  status                      everything at a glance\r\n"
    "  wifi <ssid> <password>      store Wi-Fi and connect\r\n"
    "  loc <lat> <lon>             weather location (decimal degrees)\r\n"
    "  weather                     fetch the weather now\r\n"
    "  face <0..5>                 simulate a flip (0 UP, 1 DOWN, 2..5 sides)\r\n"
    "  min <face> <minutes>        timer length for a face (0 = none)\r\n"
    "  rot <face> <0..3>           screen rotation for a face\r\n"
    "  axis <a> <b> <c>            accelerometer mounting, e.g. 'axis 1 2 3' or 'axis -2 1 3'\r\n"
    "  imu                         I2C scan + raw acceleration\r\n"
    "  device                      device status screen (also: hold the button)\r\n"
    "  bootlog                     the last starts: reset reason, previous run, crash backtrace if any\r\n"
    "  claude [clear|token <t>]    Claude Code sessions seen through the hooks / forget them / set the token\r\n"
    "  claude ignore a,b           projects (folder names) that are never shown; empty list = show all\r\n"
    "  claude alias a=Name,b=Other show a project under another name\r\n"
    "  talk [stop|status]          ask Claude by voice through the PC bridge (stops after a pause)\r\n"
    "  rec [seconds]               record the mic for that long (default 6) and save it on the PC as a WAV (bridge)\r\n"
    "  dice                        roll the dice (same as rolling or tossing the cube)\r\n"
    "  tune [name value]           gesture thresholds: shake_g, shake_hits, roll_faces, roll_window, toss_ms\r\n"
    "  8ball | lang ru|en          ask the Magic 8 Ball (same as shaking) / language of its answers\r\n"
    "  calibrate [cancel]          on-screen wizard: screen up, then arrow up; sets axis and rot\r\n"
    "  rotswap                     swap the rotation of the two sides that show upside down\r\n"
    "  start <minutes>             start a timer without flipping (a break after 4 focus timers becomes the long one)\r\n"
    "  task <text> | task -        what you work on: shown on the timer, logged in the statistics\r\n"
    "  preset 25|50                25/5 or 50/10 on sides A/B, long break 15 or 30 min\r\n"
    "  focus [...]                 long breaks, reminders, screen-down do-not-disturb, Slack/Telegram ('focus ?')\r\n"
    "  stats [reset|add Y-M-D n m] pomodoros per day, week, streak\r\n"
    "  pet [show|feed|pat|name|hat|set|reset]  the tamagotchi (button on the idle screen opens it)\r\n"
    "  pause | stop                timer control (the button pauses too)\r\n"
    "  vol <0..100>  bl <0..100>   volume / backlight\r\n"
    "  blpol 0|1                   backlight polarity: 0 HIGH = on (transistor), 1 LOW = on\r\n"
    "  test                        display test pattern for 15 s\r\n"
    "  beep | alarm | mic          sound tests\r\n"
    "  voice [on|off]              offline voice commands: state and the phrase list\r\n"
    "  memes                       eMMC info and the meme files\r\n"
    "  memes on|off                enable / disable meme playback\r\n"
    "  play <event> [pop]          play an event's meme now, e.g. 'play timer_peek pop'\r\n"
    "  say <event> [file]          play a voice phrase now, e.g. 'say timer_done'\r\n"
    "  phrases [on|off]            recorded phrases instead of melodies (files in /emmc/sounds/<event>/)\r\n"
    "  xmas [stop]                 New Year intro: play now / stop (status without 'play': just 'xmas ?')\r\n"
    "  xmas left <n>               play the intro on the next n power-ons (3 for a fresh present)\r\n"
    "  xmas text <line1>|<line2>   greeting under the tree; 'xmas text' alone = default\r\n"
    "  demo [off]                  demo mode: start / stop (the button, a flip or a shake stop it too)\r\n"
    "  demo idle <min>             start the demo after this many idle minutes, 0 = never\r\n"
    "  demo intro on|off           start the demo after the New Year intro\r\n");
}

static void handleLine(String line, Print &out) {
  line.trim();
  if (line.isEmpty()) return;
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? "" : line.substring(sp + 1);
  arg.trim();
  int a = 0, b = 0, c = 0;
  float x = 0, y = 0;
  if (cmd != "help" && cmd != "?" && cmd != "status" && cmd != "xmas" && cmd != "demo" && cmd != "memes") {
    demoStop("command");  // doing anything else with the cube ends the demo
    touch();
  }
  if (cmd == "help" || cmd == "?") help(out);
  else if (cmd == "status") printStatus(out);
  else if (cmd == "xmas") {
    if (arg.isEmpty() || arg == "play") introBegin(true);
    else if (arg == "stop") { if (introOn) introEnd(false); }
    else if (arg.startsWith("left") && sscanf(arg.c_str() + 4, "%d", &a) == 1 && a >= 0 && a <= 20) { settings.xmasLeft = a; settings.save(); }
    else if (arg == "text" || arg.startsWith("text ")) {
      String v = arg.substring(4);
      v.trim();
      int bar = v.indexOf('|');
      settings.xmasLine1 = bar < 0 ? v : v.substring(0, bar);
      settings.xmasLine2 = bar < 0 ? "" : v.substring(bar + 1);
      settings.xmasLine1.trim();
      settings.xmasLine2.trim();
      settings.save();
    } else if (arg != "?") { out.print("xmas | xmas stop | xmas left <n> | xmas text <line1>|<line2>\r\n"); return; }
    out.printf("New Year intro: %s, plays on %u more power-on(s) | greeting: %s / %s\r\n", introOn ? "playing" : "off", settings.xmasLeft,
               xmasLine(1).c_str(), xmasLine(2).c_str());
  } else if (cmd == "demo") {
    if (arg.isEmpty() || arg == "on" || arg == "start") demoStart();
    else if (arg == "off" || arg == "stop") demoStop("command");
    else if (arg.startsWith("idle") && sscanf(arg.c_str() + 4, "%d", &a) == 1 && a >= 0 && a <= 1440) { settings.demoIdleMin = a; settings.save(); touch(); }
    else if (arg == "intro on" || arg == "intro off") { settings.demoAfterIntro = arg == "intro on"; settings.save(); }
    else if (arg != "?") { out.print("demo | demo off | demo idle <min> | demo intro on|off\r\n"); return; }
    out.printf("demo: %s%s | after the intro: %s | by itself after %u idle min (0 = never)\r\n", demo.active() ? "on, " : "off",
               demo.active() ? Demo::name(demo.scene()) : "", settings.demoAfterIntro ? "yes" : "no", settings.demoIdleMin);
  }
  else if (cmd == "pet") {
    if (arg.isEmpty() || arg == "show") openPet();
    pet.command(arg, out, millis(), stats.best());
  } else if (cmd == "stats") {
    int y, m, d;
    if (arg == "reset") { stats.reset(); out.print("statistics wiped\r\n"); }
    else if (sscanf(arg.c_str(), "add %d-%d-%d %d %d", &y, &m, &d, &a, &b) == 5) stats.addDay(Stats::civil(y, m, d), a, b);
    stats.print(out);
  } else if (focus.command(cmd, arg, out, settings.faceMinutes, FACE_SIDE_A, FACE_SIDE_B, [] { settings.save(); })) {
  } else if (cmd == "wifi") {
    int s2 = arg.indexOf(' ');
    settings.ssid = s2 < 0 ? arg : arg.substring(0, s2);
    settings.pass = s2 < 0 ? "" : arg.substring(s2 + 1);
    settings.save();
    weather.reconnect();
    out.printf("Wi-Fi set to '%s', connecting\r\n", settings.ssid.c_str());
  } else if (cmd == "loc" && sscanf(arg.c_str(), "%f %f", &x, &y) == 2) {
    settings.lat = x; settings.lon = y; settings.save(); weather.refreshNow();
    out.printf("location %.4f %.4f\r\n", x, y);
  } else if (cmd == "weather") { weather.refreshNow(); out.print("refreshing\r\n"); }
  else if (cmd == "face" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 0 && a < FACE_COUNT) {
    if (orient.force(a)) onFace(a); else out.print("already on that face\r\n");
  } else if (cmd == "min" && sscanf(arg.c_str(), "%d %d", &a, &b) == 2 && a >= 0 && a < FACE_COUNT && b >= 0 && b <= 600) {
    settings.faceMinutes[a] = b; settings.save(); out.printf("%s = %d min\r\n", faceName(a), b);
  } else if (cmd == "rot" && sscanf(arg.c_str(), "%d %d", &a, &b) == 2 && a >= 0 && a < FACE_COUNT && b >= 0 && b <= 3) {
    settings.faceRotation[a] = b; settings.save();
    if (orient.face() == a) ui.setRotation(b);
    out.printf("%s rotation %d\r\n", faceName(a), b);
  } else if (cmd == "axis" && sscanf(arg.c_str(), "%d %d %d", &a, &b, &c) == 3 && abs(a) >= 1 && abs(a) <= 3 && abs(b) >= 1 && abs(b) <= 3 && abs(c) >= 1 && abs(c) <= 3) {
    settings.axisMap[0] = a; settings.axisMap[1] = b; settings.axisMap[2] = c; settings.save();
    out.printf("axis map %d %d %d\r\n", a, b, c);
  } else if (cmd == "device") {
    showDeviceStatus();
    out.print("device status on the screen for 15 s (same as a long press of the button)\r\n");
  } else if (cmd == "bootlog") {
    bootLogPrint(out);
  } else if (cmd == "rec") {
    int secs = arg.length() ? arg.toInt() : 6;
    memes.stop();
    if (talk.record(secs, millis())) { sound.note(1568, 60); out.printf("rec: recording %d s, speak now\r\n", secs); }
    else out.printf("rec: %s\r\n", talk.replyText());
  } else if (cmd == "talk") {
    if (arg == "stop") { talk.cancel(); talk.close(); ui.invalidate(); out.print("talk: stopped\r\n"); }
    else if (arg == "status") {
      static const char *st[] = {"idle", "listening", "thinking", "speaking", "failed"};
      out.printf("talk: %s, %lu turns, bridge %s\r\n  heard: %s\r\n  reply: %s\r\n", st[talk.current()], (unsigned long)talk.count(),
                 talk.bridgeUp(millis()) ? talk.bridgeUrl().c_str() : "not seen", talk.heardText(), talk.replyText());
    } else talkStart(out);
  } else if (cmd == "claude") {
    if (arg == "clear") claude.clear();
    else if (arg.startsWith("token ") && arg.length() > 9) { settings.claudeToken = arg.substring(6); settings.claudeToken.trim(); settings.save(); }
    else if (arg == "ignore" || arg.startsWith("ignore ") || arg == "alias" || arg.startsWith("alias ")) {
      bool ig = arg[0] == 'i';
      String v = arg.substring(ig ? 6 : 5);
      v.trim();
      v.replace("\"", "");
      (ig ? settings.claudeIgnore : settings.claudeAlias) = v;
      settings.save();
      claude.ignore = settings.claudeIgnore;
      claude.alias = settings.claudeAlias;
      claude.clear();  // sessions come back under the new rules with their next event
    }
    printClaude(out);
  } else if (cmd == "dice") {
    rollDice();
    out.print("rolled\r\n");
  } else if (cmd == "tune") {
    float v = 0;
    char name[16] = "";
    if (sscanf(arg.c_str(), "%15s %f", name, &v) == 2) {
      String n = name;
      if (n == "shake_g" && v >= 0.2f && v <= 1.5f) settings.shakeG = v;
      else if (n == "shake_hits" && v >= 2 && v <= 8) settings.shakeHits = v;
      else if (n == "roll_faces" && v >= 2 && v <= 8) settings.rollFaces = v;
      else if (n == "roll_window" && v >= 500 && v <= 10000) settings.rollWindowMs = v;
      else if (n == "toss_ms" && v >= 40 && v <= 1000) settings.tossMs = v;
      else { out.print("unknown name or value out of range\r\n"); return; }
      settings.save();
    }
    out.printf("shake_g %.2f  shake_hits %u  roll_faces %u  roll_window %u ms  toss_ms %u\r\n", settings.shakeG, settings.shakeHits,
               settings.rollFaces, settings.rollWindowMs, settings.tossMs);
  } else if (cmd == "8ball") {
    eightBall();
    out.print("asked the ball\r\n");
  } else if (cmd == "lang" && (arg == "ru" || arg == "en")) {
    settings.russian = arg == "ru";
    talk.ru = settings.russian;
    settings.save();
    out.printf("8 ball answers: %s\r\n", settings.russian ? "Russian" : "English");
  } else if (cmd == "calibrate") {
    if (arg == "cancel") { if (calStep) calibrateEnd("CANCELLED", "", Ui::RED); out.print("calibration cancelled\r\n"); }
    else if (!imu.present()) out.print("no accelerometer found\r\n");
    else { calibrateStart(); out.print("calibration: 1) lay the cube flat, screen up; 2) when the arrow appears, stand the cube so the arrow points up\r\n"); }
  } else if (cmd == "rotswap") {
    uint8_t t = settings.faceRotation[FACE_SIDE_C];
    settings.faceRotation[FACE_SIDE_C] = settings.faceRotation[FACE_SIDE_D];
    settings.faceRotation[FACE_SIDE_D] = t;
    settings.save();
    if (orient.face() < FACE_COUNT) ui.setRotation(settings.faceRotation[orient.face()]);
    out.print("rotation of SIDE_C and SIDE_D swapped\r\n");
  } else if (cmd == "imu") {
    imu.scan(out);
    if (!imu.present() && imu.begin(Wire)) out.printf("found %s\r\n", imu.name());
    float g[3];
    if (imu.read(g)) out.printf("%s: x %+.2f  y %+.2f  z %+.2f g (smoothed %+.2f %+.2f %+.2f) -> face %s\r\n", imu.name(), g[0], g[1], g[2],
                                gSmooth[0], gSmooth[1], gSmooth[2], faceName(orient.face()));
    else out.print("no accelerometer driver active: use 'face N' to simulate\r\n");
  } else if (cmd == "pause") { pomo.togglePause(millis()); out.printf("timer %s\r\n", pomo.stateName()); }
  else if (cmd == "start" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 1 && a <= 600) {
    startTimer(a);
    out.printf("timer started: %s %lu min\r\n", Focus::kindName(focus.current()), (unsigned long)(pomo.totalSeconds() / 60));
  } else if (cmd == "stop") { stopTimer(); sound.stop(); out.print("timer stopped\r\n"); }
  else if (cmd == "vol" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 0 && a <= 100) {
    settings.volume = a; settings.save(); sound.setVolume(a); sound.click();
  } else if (cmd == "bl" && sscanf(arg.c_str(), "%d", &a) == 1 && a >= 0 && a <= 100) {
    settings.brightness = a; settings.save(); ui.setBrightness(a);
  } else if (cmd == "beep") sound.timerStart();
  else if (cmd == "alarm") sound.timerDone();
  else if (cmd == "voice") {
    if (arg == "on" || arg == "off") {
      settings.voice = arg == "on";
      settings.save();
      if (settings.voice) voiceStart(); else voiceStop();
    }
    out.printf("voice: %s%s%s, wake words heard: %lu\r\n", voice.state(), voice.on() ? "" : " - ", voice.on() ? "" : voice.reason(), (unsigned long)voice.wakes());
    if (voice.on() && arg.isEmpty())
      out.print("say \"Hi ESP\", then: start timer | five minutes | fifteen minutes | forty five minutes | stop timer | pause timer |\r\n"
                "resume timer | show weather | volume up | volume down | brighter | darker | show me a meme\r\n");
  } else if (cmd == "mic") {
    voice.pause();
    struct Resume { ~Resume() { voice.resume(); } } resumeLater;
    float pk, rms;
    if (sound.micLevel(pk, rms)) out.printf("mic: peak %.1f dBFS, rms %.1f dBFS%s\r\n", pk, rms, pk < -110 ? "  (no signal: check SD / VDD / L-R)" : "");
    else out.print("mic: I2S not running\r\n");
  } else if (cmd == "blpol" && (arg == "0" || arg == "1")) {
    settings.blActiveLow = arg == "1";
    settings.save();
    ui.setBacklightPolarity(settings.blActiveLow);
    out.print(settings.blActiveLow ? "backlight: LOW = on\r\n" : "backlight: HIGH = on\r\n");
  } else if (cmd == "test") {
    memes.stop();
    ui.showTest();
    holdUntil = millis() + 15000;
    out.print("test pattern for 15 s: colour bars on top, grey ramp below, white arrow at the top\r\n");
  } else if (cmd == "memes") {
    if (arg == "on" || arg == "off") { memes.enabled = arg == "on"; out.printf("memes %s\r\n", arg.c_str()); }
    else {
      memes.info(out);
      memes.list(out);
      if (weather.online()) out.printf("web interface: http://%s/ or http://cubitch.local/\r\n", WiFi.localIP().toString().c_str());
    }
  } else if (cmd == "play" && arg.length()) {
    int s2 = arg.indexOf(' ');
    String ev = s2 < 0 ? arg : arg.substring(0, s2);
    if (!meme(ev.c_str(), s2 > 0)) out.printf("nothing to play in %s/%s\r\n", MEME_ROOT, ev.c_str());
  } else if (cmd == "say" && arg.length()) {  // say <event> [file]
    int s2 = arg.indexOf(' ');
    String ev = s2 < 0 ? arg : arg.substring(0, s2), file = s2 < 0 ? "" : arg.substring(s2 + 1);
    sound.stop();
    bool was = sound.phrases;
    sound.phrases = true;  // a test from the console plays even with phrases off
    bool ok = sound.phrase(ev.c_str(), file.c_str());
    sound.phrases = was;
    if (ok) out.printf("saying %s %s\r\n", ev.c_str(), file.c_str());
    else out.printf("no phrase in %s/%s\r\n", SOUND_ROOT, ev.c_str());
  } else if (cmd == "phrases") {
    if (arg == "on" || arg == "off") {
      settings.phrases = sound.phrases = arg == "on";
      settings.save();
    }
    out.printf("phrases: %s (folders in %s, one per event)\r\n", settings.phrases ? "on" : "off", SOUND_ROOT);
  } else out.print("unknown command or bad arguments, try help\r\n");
}

// ---------- voice ----------
static void voiceStart() {
  if (!settings.voice || !sound.ready()) return;
  sound.setRx16(true);
  if (!voice.begin(sound.port())) sound.setRx16(false);
}
static void voiceStop() {
  voice.end();
  sound.setRx16(false);
}
static void voiceCommand(int id) {
  Serial.printf("voice: %s\r\n", Voice::commandName(id));
  demoStop("voice");
  touch();
  switch (id) {
    case VoiceCmd::START_25: startTimer(25); break;
    case VoiceCmd::START_5: startTimer(5); break;
    case VoiceCmd::START_15: startTimer(15); break;
    case VoiceCmd::START_45: startTimer(45); break;
    case VoiceCmd::STOP: stopTimer(); sound.stop(); memes.stop(); if (!say("timer_stop")) sound.timerPause(); break;
    case VoiceCmd::PAUSE: if (pomo.state() == Pomodoro::RUNNING) { pomo.togglePause(millis()); if (!say("timer_pause")) sound.timerPause(); } break;
    case VoiceCmd::RESUME: if (pomo.state() == Pomodoro::PAUSED) { pomo.togglePause(millis()); if (!say("timer_resume")) sound.click(); schedulePeek(false); } break;
    case VoiceCmd::WEATHER: weather.refreshNow(); sound.click(); break;
    case VoiceCmd::LOUDER: settings.volume = min(100, settings.volume + 20); settings.save(); sound.setVolume(settings.volume); sound.faceChanged(); break;
    case VoiceCmd::QUIETER: settings.volume = max(0, settings.volume - 20); settings.save(); sound.setVolume(settings.volume); sound.faceChanged(); break;
    case VoiceCmd::BRIGHTER: settings.brightness = min(100, settings.brightness + 25); settings.save(); ui.setBrightness(settings.brightness); break;
    case VoiceCmd::DARKER: settings.brightness = max(10, settings.brightness - 25); settings.save(); ui.setBrightness(settings.brightness); break;
    case VoiceCmd::DICE: rollDice(); break;
    case VoiceCmd::BALL: eightBall(); break;
    case VoiceCmd::MEME: if (!meme("voice_meme") && !meme("timer_peek", true)) sound.click(); break;
    case VoiceCmd::TALK: talkStart(Serial); break;
    default: break;
  }
}
static void pollVoice() {
  int id = -1;
  switch (voice.poll(id)) {
    case Voice::WAKE:
      Serial.print("voice: wake word\r\n");
      if (!say("voice_wake")) sound.note(1320, 70);
      if (orient.face() != FACE_DOWN && !calStep && !meme("voice_wake", true)) {
        memes.stop();
        ui.showMessage("YES?", "say a command", Ui::CYAN);
        holdUntil = millis() + 7000;
      }
      break;
    case Voice::COMMAND:
      holdUntil = holdUntil ? 1 : 0;  // drop the "YES?" screen
      ui.invalidate();
      voiceCommand(id);
      break;
    case Voice::TIMEOUT:
      Serial.print("voice: nothing recognised\r\n");
      holdUntil = holdUntil ? 1 : 0;
      break;
    default: break;
  }
}

// ---------- Claude Code ----------
static void claudeSignal(ClaudeLink::Signal sig) {
  if (sig == ClaudeLink::SIG_NONE || sig == ClaudeLink::SIG_CHANGED) return;
  if (sig == ClaudeLink::SIG_DONE) pet.onClaudeDone(millis());  // a cookie for the pet
  if (introOn) return;  // the session is still recorded; nothing interrupts the song
  if (sig != ClaudeLink::SIG_REMIND) demoStop("claude");
  if (focus.dndOn()) return;  // do not disturb: the screen shows it later, no sound now
  if (talk.busy() && sig == ClaudeLink::SIG_REMIND) return;  // nothing beeps into the microphone
  if (orient.face() != FACE_DOWN) ui.wake();
  // Melodies when there is no spoken phrase for the event (tools/claude_phrases.py makes those). Each one has its
  // own shape so they are told apart without looking: needs you = a doorbell "ding-dong" and a rising "?",
  // reminder = a soft double knock, done = a bright rising "ta-da", error = a sad falling "wah-wah".
  static const Sound::Note needYou[] = {{1568, 220}, {1245, 320}, {0, 140}, {1397, 110}, {1865, 260}};
  static const Sound::Note nudge[] = {{1245, 70}, {0, 80}, {1245, 70}};
  static const Sound::Note finished[] = {{784, 80}, {1047, 80}, {1319, 80}, {1568, 90}, {0, 50}, {2093, 380}};
  static const Sound::Note failed[] = {{494, 220}, {466, 220}, {440, 220}, {415, 520}};
  switch (sig) {
    case ClaudeLink::SIG_WAITING: if (!say("claude_waiting")) sound.play(needYou, sizeof needYou / sizeof needYou[0]); if (!calStep) meme("claude_waiting", true); break;
    case ClaudeLink::SIG_REMIND: if (!say("claude_remind")) sound.play(nudge, sizeof nudge / sizeof nudge[0]); if (!calStep) meme("claude_waiting", true); break;
    case ClaudeLink::SIG_DONE: if (!say("claude_done")) sound.play(finished, sizeof finished / sizeof finished[0]); if (!calStep) meme("claude_done", true); break;
    case ClaudeLink::SIG_ERROR: if (!say("claude_error")) sound.play(failed, sizeof failed / sizeof failed[0]); if (!calStep) meme("claude_error", true); break;
    default: break;
  }
}
static int webClaude(const String &body, const String &token, const String &project, IPAddress from) {
  if (token != settings.claudeToken) return 401;
  char event[24] = "";
  ClaudeLink::jsonStr(body, "hook_event_name", event, sizeof event);
  if (!strcmp(event, "CubitchHello")) {  // the voice bridge: its port; the address is where the request came from
    char port[8] = "8765", ver[16] = "";
    ClaudeLink::jsonStr(body, "port", port, sizeof port);
    ClaudeLink::jsonStr(body, "version", ver, sizeof ver);
    bool first = !talk.bridgeUp(millis());
    talk.hello(from, atoi(port), ver, millis());
    if (first) Serial.printf("talk: voice bridge at %s\r\n", talk.bridgeUrl().c_str());
    return 200;
  }
  if (!strcmp(event, "CubitchSay")) {  // the bridge speaks on its own: tools/voice-bridge --say / --ask (works without a microphone)
    char audio[96] = "", text[160] = "";
    ClaudeLink::jsonStr(body, "audio", audio, sizeof audio);
    ClaudeLink::jsonStr(body, "text", text, sizeof text);
    demoStop("talk");
    memes.stop();
    ui.wake();
    return talk.play(audio, text, millis()) ? 200 : 409;
  }
  ClaudeLink::Signal sig = claude.handle(body, millis(), project);
  claudeSignal(sig);
  if (!strcmp(event, "CubitchAsk") && !focus.dndOn() && !introOn) {  // read the question out after the NEEDS YOU sound
    char audio[96] = "", summary[96] = "";
    ClaudeLink::jsonStr(body, "audio", audio, sizeof audio);
    ClaudeLink::jsonStr(body, "summary", summary, sizeof summary);
    if (audio[0] && orient.face() != FACE_DOWN) talk.play(audio, summary, millis());
  }
  return 200;
}
static void printClaude(Print &out) {
  out.printf("Claude Code: %lu events (%lu from hidden projects), token %s\r\n", (unsigned long)claude.events, (unsigned long)claude.ignored,
             settings.claudeToken.c_str());
  out.printf("  hidden: %s | renamed: %s\r\n", settings.claudeIgnore.length() ? settings.claudeIgnore.c_str() : "-",
             settings.claudeAlias.length() ? settings.claudeAlias.c_str() : "-");
  for (const ClaudeLink::Session &s : claude.sessions)
    if (s.used)
      out.printf("  %-10s %-24s %-8s %-14s %lus  %s%s%s\r\n", s.id, s.project, ClaudeLink::stateName(s.state), s.tool,
                 (unsigned long)((millis() - s.since) / 1000), s.note, s.ask[0] ? "  [voice: " : "", s.ask[0] ? s.ask : "");
  out.printf("  voice bridge: %s\r\n", talk.bridgeUp(millis()) ? (talk.bridgeUrl() + " v" + talk.version()).c_str() : "not seen (start tools/voice-bridge)");
}

// ---------- web hooks ----------
static String jsonEsc(const char *t) {
  String r;
  for (; *t; t++) { if (*t == '"' || *t == '\\') r += '\\'; if ((uint8_t)*t >= 0x20) r += *t; }
  return r;
}
static String webStatus() {
  WeatherData w = weather.get();
  double total = 0, free = 0;
  bool emmc = memes.space(total, free);
  char clock[8] = "";
  if (weather.timeValid()) {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    snprintf(clock, sizeof clock, "%02d:%02d", t.tm_hour, t.tm_min);
  }
  String ssid = settings.ssid;
  ssid.replace("\\", "");
  ssid.replace("\"", "");
  char b[1100];
  int n = snprintf(b, sizeof b,
    "{\"ver\":\"%s\",\"heap\":%u,\"uptime\":%lu,\"face\":%u,\"faceName\":\"%s\",\"imu\":\"%s\","
    "\"timer\":{\"state\":\"%s\",\"left\":%lu,\"total\":%lu},\"pomodoros\":%lu,\"time\":\"%s\","
    "\"wifi\":{\"ssid\":\"%s\",\"online\":%s,\"ip\":\"%s\",\"rssi\":%d,\"ap\":%s,\"state\":\"%s\"},"
    "\"weather\":{\"valid\":%s,\"text\":\"%s\",\"temp\":%.1f,\"feels\":%.1f,\"hum\":%d,\"wind\":%.1f,\"tmin\":%.1f,\"tmax\":%.1f,\"rain\":%d,\"age\":%lu},"
    "\"vol\":%u,\"bl\":%u,\"lat\":%.4f,\"lon\":%.4f,\"lang\":\"%s\",\"memes\":%s,\"phrases\":%s,\"emmc\":{\"ok\":%s,\"total\":%.2f,\"free\":%.2f},\"faces\":[",
    CUBITCH_VERSION, ESP.getFreeHeap(), millis() / 1000, orient.face(), faceName(orient.face()), imu.name(),
    pomo.stateName(), (unsigned long)pomo.leftSeconds(), (unsigned long)pomo.totalSeconds(), (unsigned long)settings.pomodoros, clock,
    ssid.c_str(), weather.online() ? "true" : "false", weather.online() ? WiFi.localIP().toString().c_str() : "", weather.online() ? WiFi.RSSI() : 0,
    (WiFi.getMode() & WIFI_AP) ? "true" : "false", weather.state(),
    w.valid ? "true" : "false", weatherText(w.code), w.temp, w.feels, w.humidity, w.wind, w.tMin, w.tMax, w.precipProb,
    (unsigned long)((millis() - w.updatedMs) / 1000),
    settings.volume, settings.brightness, settings.lat, settings.lon, settings.russian ? "ru" : "en", memes.enabled ? "true" : "false", settings.phrases ? "true" : "false", emmc ? "true" : "false", total, free);
  String out(b, n < (int)sizeof b ? n : (int)sizeof b - 1);
  out.remove(out.length() - 10);  // drop ,"faces":[ - the Claude block goes in front of it
  out += ",\"claude\":{\"events\":" + String(claude.events) + ",\"token\":\"" + settings.claudeToken + "\",\"ignore\":\"" + settings.claudeIgnore +
         "\",\"alias\":\"" + settings.claudeAlias + "\",\"sessions\":[";
  bool first = true;
  for (const ClaudeLink::Session &cs : claude.sessions) {
    if (!cs.used) continue;
    auto esc = [](const char *t) { String r; for (; *t; t++) { if (*t == '"' || *t == '\\') r += '\\'; if ((uint8_t)*t >= 0x20) r += *t; } return r; };
    out += String(first ? "" : ",") + "{\"project\":\"" + esc(cs.project) + "\",\"state\":\"" + ClaudeLink::stateName(cs.state) + "\",\"tool\":\"" +
           esc(cs.tool) + "\",\"note\":\"" + esc(cs.note) + "\",\"secs\":" + String((millis() - cs.since) / 1000) + "}";
    first = false;
  }
  out += "]},\"xmas\":{\"on\":" + String(introOn ? "true" : "false") + ",\"left\":" + String(settings.xmasLeft) + ",\"l1\":\"" +
         jsonEsc(settings.xmasLine1.c_str()) + "\",\"l2\":\"" + jsonEsc(settings.xmasLine2.c_str()) + "\"},\"demo\":{\"on\":" +
         (demo.active() ? "true" : "false") + ",\"scene\":\"" + Demo::name(demo.scene()) + "\",\"intro\":" +
         (settings.demoAfterIntro ? "true" : "false") + ",\"idle\":" + String(settings.demoIdleMin);
  out += "},\"faces\":[";
  for (int f = 0; f < FACE_COUNT; f++) {
    snprintf(b, sizeof b, "%s{\"name\":\"%s\",\"min\":%u,\"rot\":%u}", f ? "," : "", faceName(f), settings.faceMinutes[f], settings.faceRotation[f]);
    out += b;
  }
  return out + "]}";
}
static String webCommand(const String &line) {
  StreamString out;
  handleLine(line, out);
  return out;
}
static void webWifi(const String &ssid, const String &pass) {
  settings.ssid = ssid;
  settings.pass = pass;
  settings.save();
  weather.reconnect();
}

static void pollConsole() {
  static String line;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { handleLine(line, Serial); line = ""; }
    else if (line.length() < 120) line += ch;
  }
}

// ---------- Arduino ----------
void setup() {
  heap_caps_malloc_extmem_enable(256);  // anything bigger than 256 bytes goes to PSRAM: internal RAM is for Wi-Fi and ESP-SR
  Serial.begin(115200);
  pinMode(Pin::BUTTON, INPUT_PULLUP);
  pinMode(Pin::LED_B, OUTPUT);
  digitalWrite(Pin::LED_B, LOW);
  settings.load();
  claude.ignore = settings.claudeIgnore;
  claude.alias = settings.claudeAlias;
  if (settings.claudeToken.isEmpty()) {
    char t[13];
    snprintf(t, sizeof t, "%08lx%04x", (unsigned long)esp_random(), (unsigned)(esp_random() & 0xFFFF));
    settings.claudeToken = t;
    settings.save();
  }

  ui.begin(settings.brightness, settings.blActiveLow);
  ui.showMessage("CUBITCH", "v" CUBITCH_VERSION, Ui::CYAN);

  bool haveEmmc = memes.begin();  // formats a blank eMMC on the first boot (takes a while)
  bootLogStart();
  if (haveEmmc) stats.begin();
  focus.load();
  pet.begin(settings.russian);
  web.extra = [](WebServer &srv) {
    focusPageRoutes(srv, []() -> String {
      return "{\"stats\":" + stats.json() + ",\"focus\":" + focus.json() + ",\"pet\":" +
             pet.json(millis(), focus.focusWithoutBreak(), stats.streak(), stats.best(), settings.russian) +
             ",\"faces\":[" + String(settings.faceMinutes[FACE_SIDE_A]) + "," + String(settings.faceMinutes[FACE_SIDE_B]) + "," +
             String(settings.faceMinutes[FACE_SIDE_C]) + "," + String(settings.faceMinutes[FACE_SIDE_D]) + "]}";
    });
  };
  web.status = webStatus;
  web.command = webCommand;
  web.wifi = webWifi;
  web.frame = [] { return ui.frame(); };
  web.claude = webClaude;
  web.soundStop = [] { sound.stop(); };
  web.ballGet = [] { return EightBall::list(settings.russian); };
  web.ballSet = [](const String &text) { return EightBall::save(settings.russian, text); };

  Wire.begin(Pin::I2C_SDA, Pin::I2C_SCL, 400000);
  bool haveImu = imu.begin(Wire);
  bool haveSound = sound.begin(settings.volume);
  sound.phrases = settings.phrases;
  weather.begin();
  voiceStart();
  talk.ru = settings.russian;
  talk.begin(sound, [](bool take) { if (take) voice.pause(); else voice.resume(); });

  uint32_t t = millis();
  while (!Serial && millis() - t < 1500) delay(10);
  Serial.printf("\r\n=== Cubitch %s ===\r\n", CUBITCH_VERSION);
  Serial.printf("IMU: %s%s\r\n", imu.name(), haveImu ? "" : " - flips are simulated with 'face N'");
  Serial.printf("Sound: %s\r\n", haveSound ? "I2S ok" : "I2S init FAILED");
  Serial.printf("Voice: %s%s%s\r\n", voice.state(), voice.on() ? "" : " - ", voice.on() ? "" : voice.reason());
  if (haveEmmc) memes.info(Serial);
  else Serial.printf("eMMC: mount FAILED (%s) - memes are off\r\n", memes.error());
  if (settings.ssid.isEmpty()) Serial.print("Wi-Fi not configured: join the access point Cubitch-Setup and open http://192.168.4.1/ (or: wifi <ssid> <password>)\r\n");
  if (!haveImu) orient.force(FACE_UP);
  touch();
  if (settings.xmasLeft) introBegin(false);  // a present: the New Year intro on the first power-ons
  else {
    if (!say("boot")) sound.faceChanged();
    if (!meme("boot")) delay(800);
  }
}

void loop() {
  pollConsole();
  pollImu();
  pollButton();
  if (pomo.update(millis())) {
    settings.pomodoros++;
    settings.save();
    uint16_t minutes = pomo.totalSeconds() / 60;
    if (focus.finished(millis()) == Focus::FOCUS) { stats.addFocus(minutes, focus.task); pet.onFocusDone(minutes, millis()); }
    else { stats.addBreak(); pet.onBreakDone(); }
    lastAlarm = millis();
    if (orient.face() == FACE_DOWN) sound.note(880, 120);  // do not disturb: one soft beep
    else { if (!say("timer_done")) sound.timerDone(); meme("timer_done"); }
    Serial.printf("timer done, total %lu, today %u\r\n", (unsigned long)settings.pomodoros, stats.todayFocus());
  }
  {  // a timer that went away without finishing (stop from anywhere), reminders during breaks, the pet's clock
    static bool active = false;
    bool now = pomo.state() == Pomodoro::RUNNING || pomo.state() == Pomodoro::PAUSED;
    if (active && pomo.state() == Pomodoro::IDLE) focus.cancelled(millis());
    active = now;
    if (pomo.state() == Pomodoro::RUNNING && focus.remindDue(pomo.fractionLeft()) && orient.face() != FACE_DOWN) {
      static const Sound::Note ding[] = {{1319, 70}, {0, 30}, {1760, 120}};
      if (pomo.fractionLeft() < 0.98f) sound.play(ding, 3);  // the start of the break already has its own sound
      ui.wake();
    }
    static uint32_t t = 0;
    if (millis() - t > 60000 || !t) {
      t = millis();
      stats.flush();
      petTick();
      // a hungry, sad or tired pet peeks out of the idle screen now and then
      if (pomo.state() == Pomodoro::IDLE && orient.face() != FACE_DOWN && !memes.playing() && !claude.top(millis()) &&
          pet.needy(millis(), focus.focusWithoutBreak()) && (int32_t)(millis() - petPeek) >= 0) {
        petPeek = millis() + 20UL * 60 * 1000;
        openPet(8000);
      }
    }
  }
  if (pomo.state() == Pomodoro::DONE && orient.face() != FACE_DOWN && pomo.doneSince(millis()) < Cfg::DONE_ALARM_TOTAL_MS &&
      millis() - lastAlarm > Cfg::DONE_ALARM_PERIOD_MS) {
    lastAlarm = millis();
    if (!say("timer_remind")) sound.timerDone();  // the repeats every 10 s for a minute
  }
  if (pomo.state() == Pomodoro::RUNNING && !memes.playing() && (int32_t)(millis() - nextPeek) >= 0) {
    meme("timer_peek", true);  // the watcher pops up from the bottom edge
    say("timer_peek");
    schedulePeek(false);
  }
  if (memes.playing() && !memes.update(ui.display())) ui.invalidate();
  if (ballMeme && (int32_t)(millis() - ballMemeAt) >= 0) {
    meme(ballMeme, true);
    ballMeme = nullptr;
  }
  {  // remember what was going on, for the boot log of the next start
    static uint32_t t = 0;
    static bool stamped = false;
    if (millis() - t > 2000) {
      t = millis();
      lastRun.uptime = millis() / 1000;
      lastRun.minHeap = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
      const char *doing = memes.playing() ? "meme" : ballActive ? "8 ball" : calStep ? "calibration" : talk.busy() ? "talk" : voice.isListening() ? "voice command" :
                          claude.top(millis()) ? "claude screen" : pomo.state() == Pomodoro::RUNNING ? "timer" : "idle";
      strlcpy(lastRun.doing, doing, sizeof lastRun.doing);
      if (!stamped && weather.timeValid() && weather.get().valid) {  // clock and time zone are known after the first weather reply
        stamped = true;
        time_t now = time(nullptr) - millis() / 1000;
        struct tm tmv;
        localtime_r(&now, &tmv);
        char b[48];
        strftime(b, sizeof b, "  started at %Y-%m-%d %H:%M:%S", &tmv);
        bootLogWrite(b);
      }
    }
  }
  pollWeatherMeme();
  pollIntro();
  pollDemo();
  pollVoice();
  { static uint32_t t = 0; if (millis() - t > 250) { t = millis(); claudeSignal(claude.tick(millis())); } }
  // Blue LED: blinks while a Claude Code session waits for the user (also with the display face down)
  digitalWrite(Pin::LED_B, claude.count(ClaudeLink::WAITING) && (millis() / 350) % 2);
  web.loop();
  render();
  delay(5);
}
