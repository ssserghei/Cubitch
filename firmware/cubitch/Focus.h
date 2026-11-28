// Focus routine around the Pomodoro timer: what kind of timer a flip starts (focus, break, long break after
// every N focus timers), the current task, break reminders (water, stretching), "do not disturb" while the
// cube lies screen-down, and status messages to Slack / Telegram / any webhook.
// Settings live in their own NVS namespace "focus", so Settings.h stays as it is.
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

class Focus {
 public:
  enum Kind : uint8_t { FOCUS, BREAK, LONG_BREAK };
  enum DndMode : uint8_t { DND_OFF, DND_MUTE, DND_TIMER };   // screen-down: nothing / mute / mute + silent focus timer
  enum Notify : uint8_t { NOTIFY_OFF, NOTIFY_DND, NOTIFY_ALL };  // when to post: never / screen-down only / every focus timer

  // ---- settings ----
  uint8_t longEvery = 4;        // focus timers per cycle; 0 = no long breaks
  uint8_t longMinutes = 15;
  uint8_t breakMax = 10;        // a timer up to this many minutes counts as a break
  bool remind = true;           // water / stretch reminders during breaks
  uint8_t dnd = DND_MUTE;
  uint8_t dndMinutes = 25;      // length of the silent focus timer in DND_TIMER mode
  uint8_t dndFrom = 8, dndTo = 20;  // screen-down means "focus" only between these hours; outside it is plain sleep
  uint8_t notify = NOTIFY_ALL;
  String task;                  // what the user is working on (shown on the timer, logged with each focus timer)
  String hookUrl;               // generic webhook (Slack incoming webhook, Discord, Make, n8n...): POST JSON
  String slackToken;            // Slack user token (xoxp-...): sets the status and snoozes notifications
  String tgToken, tgChat;       // Telegram bot token and chat id

  void load() {
    Preferences p;
    if (!p.begin("focus", true)) return;
    longEvery = p.getUChar("longN", longEvery);
    longMinutes = p.getUChar("longMin", longMinutes);
    breakMax = p.getUChar("brkMax", breakMax);
    remind = p.getBool("remind", remind);
    dnd = p.getUChar("dnd", dnd);
    dndMinutes = p.getUChar("dndMin", dndMinutes);
    dndFrom = p.getUChar("dndFrom", dndFrom);
    dndTo = p.getUChar("dndTo", dndTo);
    notify = p.getUChar("notify", notify);
    task = p.getString("task", task);
    hookUrl = p.getString("hook", hookUrl);
    slackToken = p.getString("slack", slackToken);
    tgToken = p.getString("tgTok", tgToken);
    tgChat = p.getString("tgChat", tgChat);
    cycle = p.getUChar("cycle", 0);
    p.end();
  }
  void save() {
    Preferences p;
    if (!p.begin("focus", false)) return;
    p.putUChar("longN", longEvery);
    p.putUChar("longMin", longMinutes);
    p.putUChar("brkMax", breakMax);
    p.putBool("remind", remind);
    p.putUChar("dnd", dnd);
    p.putUChar("dndMin", dndMinutes);
    p.putUChar("dndFrom", dndFrom);
    p.putUChar("dndTo", dndTo);
    p.putUChar("notify", notify);
    p.putString("task", task);
    p.putString("hook", hookUrl);
    p.putString("slack", slackToken);
    p.putString("tgTok", tgToken);
    p.putString("tgChat", tgChat);
    p.putUChar("cycle", cycle);
    p.end();
  }

  // ---- timers ----
  // A timer of 'minutes' is asked for (flip, console, voice, web). Decides the kind and the real length:
  // a break after a full cycle of focus timers becomes the long break.
  uint16_t plan(uint16_t minutes, uint32_t now) {
    kind = minutes <= breakMax ? BREAK : FOCUS;
    if (kind == BREAK && longEvery && cycle >= longEvery) { kind = LONG_BREAK; minutes = longMinutes; }
    if (kind == FOCUS && now - lastActive > 20UL * 60 * 1000) noBreak = 0;  // a pause of 20 min counts as a break too
    plannedMin = minutes;
    startedAt = now;
    remindStage = 0;
    running = true;
    if (kind == FOCUS && (notify == NOTIFY_ALL || dndActive)) post(true, minutes);
    return minutes;
  }
  // The running timer finished. Returns the kind that finished.
  Kind finished(uint32_t now) {
    running = false;
    lastActive = now;
    if (kind == FOCUS) {
      if (cycle < 250) cycle++;
      if (noBreak < 250) noBreak++;
      if (notify == NOTIFY_ALL || dndActive) post(false, 0);
    } else {
      noBreak = 0;
      if (kind == LONG_BREAK) cycle = 0;
    }
    save();
    return kind;
  }
  // The timer was stopped or flipped away before it finished.
  void cancelled(uint32_t now) {
    if (!running) return;
    running = false;
    lastActive = now;
    if (kind == FOCUS && (notify == NOTIFY_ALL || dndActive)) post(false, 0);
  }
  bool isBreak() const { return kind != FOCUS; }
  Kind current() const { return kind; }
  uint8_t cycleDone() const { return longEvery ? (cycle > longEvery ? longEvery : cycle) : 0; }
  uint8_t focusWithoutBreak() const { return noBreak; }
  static const char *kindName(Kind k) { static const char *n[] = {"focus", "break", "long break"}; return n[k]; }

  // Caption under the clock of a running timer: the task during focus, reminders during breaks.
  // Returns nullptr for the plain default. 'frac' = fraction of the timer that is left.
  const char *caption(float frac, bool ru) const {
    if (kind == FOCUS) return task.length() ? task.c_str() : nullptr;
    if (!remind) return kind == LONG_BREAK ? (ru ? "Большой перерыв" : "Long break") : (ru ? "Перерыв" : "Break");
    if (frac > 0.5f) return ru ? "Попей воды" : "Drink some water";
    if (kind == LONG_BREAK && frac < 0.25f) return ru ? "Прогуляйся" : "Take a walk";
    return ru ? "Разомнись" : "Stretch a bit";
  }
  // True once per reminder (start of the break, half way), for a soft chime.
  bool remindDue(float frac) {
    if (kind == FOCUS || !remind || !running) return false;
    uint8_t stage = frac > 0.5f ? 1 : (kind == LONG_BREAK && frac < 0.25f) ? 3 : 2;
    if (stage == remindStage) return false;
    remindStage = stage;
    return true;
  }

  // ---- presets ----
  // 25/5 or 50/10 on the first two sides (SIDE_A focus, SIDE_B break) and the matching long break.
  bool preset(int focusMin, uint16_t faceMinutes[], int faceA, int faceB) {
    if (focusMin == 25) { faceMinutes[faceA] = 25; faceMinutes[faceB] = 5; longMinutes = 15; }
    else if (focusMin == 50) { faceMinutes[faceA] = 50; faceMinutes[faceB] = 10; longMinutes = 30; }
    else return false;
    if (breakMax < faceMinutes[faceB]) breakMax = faceMinutes[faceB];
    save();
    return true;
  }

  // ---- do not disturb ----
  // Screen-down: inside the focus hours this is "do not disturb" (and maybe a silent focus timer), outside plain sleep.
  bool screenDown(bool down) {
    bool want = down && dnd != DND_OFF && inHours();
    if (want == dndActive) return dndActive;
    dndActive = want;
    if (notify != NOTIFY_OFF && dnd != DND_TIMER) post(want, 0);  // in timer mode plan() / finished() post
    return dndActive;
  }
  bool dndOn() const { return dndActive; }
  bool inHours() const {
    time_t t = time(nullptr);
    if (t < 1700000000) return true;
    struct tm v;
    localtime_r(&t, &v);
    return dndFrom <= dndTo ? v.tm_hour >= dndFrom && v.tm_hour < dndTo : v.tm_hour >= dndFrom || v.tm_hour < dndTo;
  }

  // ---- console: "focus ...", "task ...", "preset ..." ----
  bool command(const String &cmd, const String &arg, Print &out, uint16_t faceMinutes[], int faceA, int faceB, void (*saveFaces)()) {
    int a = 0, b = 0;
    if (cmd == "task") {
      if (arg.length()) { task = arg == "-" ? String() : arg.substring(0, 60); save(); }
      out.printf("task: %s\r\n", task.length() ? task.c_str() : "(none)");
      return true;
    }
    if (cmd == "preset") {
      if (!preset(arg.toInt(), faceMinutes, faceA, faceB)) { out.print("preset 25 | preset 50\r\n"); return true; }
      saveFaces();
      out.printf("preset %d/%d, long break %u min after %u\r\n", faceMinutes[faceA], faceMinutes[faceB], longMinutes, longEvery);
      return true;
    }
    if (cmd != "focus") return false;
    int sp = arg.indexOf(' ');
    String k = sp < 0 ? arg : arg.substring(0, sp), v = sp < 0 ? "" : arg.substring(sp + 1);
    v.trim();
    if (k == "long" && sscanf(v.c_str(), "%d %d", &a, &b) == 2 && a >= 0 && a <= 12 && b >= 1 && b <= 90) { longEvery = a; longMinutes = b; }
    else if (k == "break" && sscanf(v.c_str(), "%d", &a) == 1 && a >= 1 && a <= 30) breakMax = a;
    else if (k == "remind" && (v == "on" || v == "off")) remind = v == "on";
    else if (k == "dnd" && (v == "off" || v == "mute" || v == "timer")) dnd = v == "off" ? DND_OFF : v == "mute" ? DND_MUTE : DND_TIMER;
    else if (k == "dndmin" && sscanf(v.c_str(), "%d", &a) == 1 && a >= 1 && a <= 180) dndMinutes = a;
    else if (k == "hours" && sscanf(v.c_str(), "%d %d", &a, &b) == 2 && a >= 0 && a <= 24 && b >= 0 && b <= 24) { dndFrom = a; dndTo = b; }
    else if (k == "notify" && (v == "off" || v == "dnd" || v == "all")) notify = v == "off" ? NOTIFY_OFF : v == "dnd" ? NOTIFY_DND : NOTIFY_ALL;
    else if (k == "hook") hookUrl = v == "-" ? String() : v;
    else if (k == "slack") slackToken = v == "-" ? String() : v;
    else if (k == "telegram") {
      int s2 = v.indexOf(' ');
      if (v == "-") tgToken = tgChat = "";
      else if (s2 > 0) { tgToken = v.substring(0, s2); tgChat = v.substring(s2 + 1); tgChat.trim(); }
      else { out.print("focus telegram <bot token> <chat id>   (or - to remove)\r\n"); return true; }
    } else if (k == "test") { post(true, 25, true); out.print("test message queued\r\n"); return true; }
    else if (k == "cycle") { cycle = 0; noBreak = 0; }
    else if (k.length()) { out.print("focus long <every> <min> | break <max min> | remind on|off | dnd off|mute|timer | dndmin <min> |\r\n"
                                     "      hours <from> <to> | notify off|dnd|all | hook <url>|- | slack <xoxp token>|- |\r\n"
                                     "      telegram <token> <chat>|- | test | cycle (start a new cycle)\r\n"); return true; }
    if (k.length()) save();
    print(out);
    return true;
  }
  void print(Print &out) const {
    out.printf("Focus: long break %u min after %u focus timers (done %u), breaks up to %u min, reminders %s, task '%s'\r\n", longMinutes,
               longEvery, cycle, breakMax, remind ? "on" : "off", task.c_str());
    static const char *dn[] = {"off", "mute", "mute + timer"}, *nn[] = {"off", "screen-down only", "every focus timer"};
    out.printf("  screen-down DND: %s (%u min), %02u..%02u h, now %s | notify: %s | webhook %s, Slack %s, Telegram %s | last post: %s\r\n",
               dn[dnd % 3], dndMinutes, dndFrom, dndTo, dndActive ? "ON" : "off", nn[notify % 3], hookUrl.length() ? "set" : "-",
               slackToken.length() ? "set" : "-", tgToken.length() ? "set" : "-", lastPost);
  }
  String json() const {
    String t = task;
    t.replace("\\", "\\\\");
    t.replace("\"", "\\\"");
    char b[400];
    snprintf(b, sizeof b,
             "{\"kind\":\"%s\",\"running\":%s,\"cycle\":%u,\"longEvery\":%u,\"longMin\":%u,\"breakMax\":%u,\"remind\":%s,\"dnd\":%u,"
             "\"dndMin\":%u,\"from\":%u,\"to\":%u,\"dndOn\":%s,\"notify\":%u,\"hook\":%s,\"slack\":%s,\"tg\":%s,\"noBreak\":%u,\"last\":\"%s\",\"task\":\"",
             kindName(kind), running ? "true" : "false", cycle, longEvery, longMinutes, breakMax, remind ? "true" : "false", dnd, dndMinutes,
             dndFrom, dndTo, dndActive ? "true" : "false", notify, hookUrl.length() ? "true" : "false", slackToken.length() ? "true" : "false",
             tgToken.length() ? "true" : "false", noBreak, lastPost);
    return String(b) + t + "\"}";
  }

 private:
  Kind kind = FOCUS;
  bool running = false, dndActive = false;
  uint8_t cycle = 0, noBreak = 0, remindStage = 0;
  uint16_t plannedMin = 0;
  uint32_t startedAt = 0, lastActive = 0;
  char lastPost[48] = "-";

  // ---- status messages, sent from a background task (HTTPS takes a second or two) ----
  struct Msg { bool focus, test; uint16_t minutes; };
  QueueHandle_t q = nullptr;
  static inline Focus *self = nullptr;

  void post(bool focus, uint16_t minutes, bool test = false) {
    if (!(hookUrl.length() || slackToken.length() || tgToken.length())) return;
    if (!q) {
      q = xQueueCreate(4, sizeof(Msg));
      self = this;
      xTaskCreatePinnedToCore([](void *) { for (;;) { Msg m; if (xQueueReceive(self->q, &m, portMAX_DELAY)) self->send(m); } },
                              "notify", 8192, nullptr, 1, nullptr, 0);
    }
    Msg m{focus, test, minutes};
    xQueueSend(q, &m, 0);
  }
  static String urlEnc(const String &s) {
    String o;
    const char *hex = "0123456789ABCDEF";
    for (uint8_t c : s) {
      if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
      else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
  }
  static String jsonEsc(const String &s) { String o = s; o.replace("\\", "\\\\"); o.replace("\"", "\\\""); return o; }
  String text(const Msg &m) const {
    String s;
    if (m.focus) {
      s = "🍅 Focus";
      if (m.minutes) {
        time_t end = time(nullptr) + m.minutes * 60;
        struct tm v;
        localtime_r(&end, &v);
        char b[24];
        if (end > 1700000000) snprintf(b, sizeof b, " until %02d:%02d", v.tm_hour, v.tm_min);
        else snprintf(b, sizeof b, " for %u min", m.minutes);
        s += b;
      }
      if (task.length()) s += ": " + task;
    } else s = "✅ Available";
    if (m.test) s += " (Cubitch test)";
    return s;
  }
  int request(const String &url, const char *method, const String &body, const char *auth = nullptr) {
    WiFiClientSecure tls;
    WiFiClient plain;
    tls.setInsecure();  // no CA bundle on the cube; the messages are not secret
    HTTPClient http;
    http.setTimeout(6000);
    bool ok = url.startsWith("https") ? http.begin(tls, url) : http.begin(plain, url);
    if (!ok) return -1;
    if (auth) http.addHeader("Authorization", auth);
    int rc;
    if (!strcmp(method, "GET")) rc = http.GET();
    else { http.addHeader("Content-Type", "application/json; charset=utf-8"); rc = http.POST(body); }
    http.end();
    return rc;
  }
  void send(const Msg &m) {
    if (WiFi.status() != WL_CONNECTED) { strlcpy(lastPost, "offline, not sent", sizeof lastPost); return; }
    String t = text(m);
    int rc = 0;
    if (hookUrl.length()) {
      String body = "{\"text\":\"" + jsonEsc(t) + "\",\"content\":\"" + jsonEsc(t) + "\",\"state\":\"" + (m.focus ? "focus" : "available") +
                    "\",\"minutes\":" + String(m.minutes) + ",\"task\":\"" + jsonEsc(task) + "\"}";
      rc = request(hookUrl, "POST", body);
    }
    if (slackToken.length()) {
      String auth = "Bearer " + slackToken;
      long exp = m.focus && m.minutes ? (long)time(nullptr) + m.minutes * 60 : 0;
      String status = m.focus ? (task.length() ? "Focus: " + task : String("Focus")) : String();
      rc = request("https://slack.com/api/users.profile.set", "POST",
                   "{\"profile\":{\"status_text\":\"" + jsonEsc(status.substring(0, 90)) + "\",\"status_emoji\":\"" + (m.focus ? ":tomato:" : "") +
                   "\",\"status_expiration\":" + String(exp) + "}}", auth.c_str());
      if (m.focus) request("https://slack.com/api/dnd.setSnooze?num_minutes=" + String(m.minutes ? m.minutes : 60), "POST", "{}", auth.c_str());
      else request("https://slack.com/api/dnd.endSnooze", "POST", "{}", auth.c_str());
    }
    if (tgToken.length() && tgChat.length())
      rc = request("https://api.telegram.org/bot" + tgToken + "/sendMessage?chat_id=" + urlEnc(tgChat) + "&text=" + urlEnc(t), "GET", "");
    snprintf(lastPost, sizeof lastPost, "%s, HTTP %d", m.focus ? "focus" : "available", rc);
  }
};
