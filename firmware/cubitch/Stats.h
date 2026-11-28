// Pomodoro statistics: finished focus timers and breaks per day, streaks, per-task totals.
// Kept on the eMMC so they survive a reflash:
//   /emmc/stats/days.csv   one line per day:  2026-11-28,focus,focusMinutes,breaks
//   /emmc/stats/log.csv    one line per finished focus timer:  epoch,minutes,task
// Days are local calendar days (time zone from the weather reply). Without a clock yet, results wait in
// RAM and are booked on the first day the clock is known.
#pragma once
#include <Arduino.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

#ifndef EMMC_MOUNT
#define EMMC_MOUNT "/emmc"
#endif
#define STATS_DIR EMMC_MOUNT "/stats"
#define STATS_DAYS STATS_DIR "/days.csv"
#define STATS_LOG STATS_DIR "/log.csv"

class Stats {
 public:
  struct Day { int32_t day; uint16_t focus, minutes, breaks; };  // day = days since 1970-01-01, local
  static constexpr int MAX_DAYS = 400;

  static bool clockOk() { return time(nullptr) > 1700000000; }
  // Local calendar day number of an epoch time (or -1 without a clock).
  static int32_t dayOf(time_t t) {
    if (t < 1700000000) return -1;
    struct tm v;
    localtime_r(&t, &v);
    return civil(v.tm_year + 1900, v.tm_mon + 1, v.tm_mday);
  }
  static int32_t today() { return dayOf(time(nullptr)); }
  static int32_t civil(int y, unsigned m, unsigned d) {  // days from 1970-01-01 (H. Hinnant)
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int)doe - 719468;
  }
  static void ymd(int32_t z, int &y, int &m, int &d) {
    z += 719468;
    const int era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = (int)yoe + era * 400 + (m <= 2);
  }
  static int weekday(int32_t day) { return (int)((day % 7 + 11) % 7); }  // 0 = Monday (1970-01-01 was a Thursday)

  void begin() {
    n = 0;
    loaded = true;
    mkdir(STATS_DIR, 0777);
    FILE *f = fopen(STATS_DAYS, "r");
    if (!f) return;
    char line[64];
    while (fgets(line, sizeof line, f)) {
      int y, m, d, a, b, c;
      if (sscanf(line, "%d-%d-%d,%d,%d,%d", &y, &m, &d, &a, &b, &c) != 6) continue;
      Day *e = slot(civil(y, m, d));
      if (e) { e->focus = a; e->minutes = b; e->breaks = c; }
    }
    fclose(f);
  }

  // A focus timer of 'minutes' finished, working on 'task' (may be empty).
  void addFocus(uint16_t minutes, const String &task) {
    pendFocus++;
    pendMinutes += minutes;
    if (clockOk()) {
      FILE *f = fopen(STATS_LOG, "a");
      if (f) {
        String t = task;
        t.replace("\n", " ");
        t.replace("\r", " ");
        fprintf(f, "%ld,%u,%s\n", (long)time(nullptr), minutes, t.c_str());
        fclose(f);
      }
    }
    flush();
  }
  void addBreak() { pendBreaks++; flush(); }
  // Books what waited for the clock. Called often; cheap when there is nothing to do.
  void flush() {
    if (!(pendFocus || pendBreaks) || !clockOk() || !loaded) return;
    Day *e = slot(today());
    if (!e) return;
    e->focus += pendFocus;
    e->minutes += pendMinutes;
    e->breaks += pendBreaks;
    pendFocus = pendMinutes = pendBreaks = 0;
    save();
  }

  const Day *find(int32_t day) const {
    for (int i = n - 1; i >= 0; i--) if (days[i].day == day) return &days[i];
    return nullptr;
  }
  uint16_t focusOn(int32_t day) const { const Day *d = find(day); return (d ? d->focus : 0) + (day == today() ? pendFocus : 0); }
  uint16_t minutesOn(int32_t day) const { const Day *d = find(day); return (d ? d->minutes : 0) + (day == today() ? pendMinutes : 0); }
  uint16_t breaksOn(int32_t day) const { const Day *d = find(day); return (d ? d->breaks : 0) + (day == today() ? pendBreaks : 0); }
  uint16_t todayFocus() const { return clockOk() ? focusOn(today()) : pendFocus; }
  // Focus timers this calendar week (Monday on) and over the last 7 days.
  uint32_t weekFocus() const {
    int32_t t = today();
    if (t < 0) return pendFocus;
    uint32_t s = 0;
    for (int32_t d = t - weekday(t); d <= t; d++) s += focusOn(d);
    return s;
  }
  uint32_t last7() const { int32_t t = today(); uint32_t s = 0; for (int i = 0; i < 7 && t >= 0; i++) s += focusOn(t - i); return s; }
  // Days in a row with at least one focus timer, up to today. Today without one yet does not break it.
  int streak() const {
    int32_t t = today();
    if (t < 0) return 0;
    int s = 0;
    int32_t d = focusOn(t) ? t : t - 1;
    while (focusOn(d)) { s++; d--; }
    return s;
  }
  int best() const {
    int b = 0, run = 0;
    int32_t prev = INT32_MIN;
    for (int i = 0; i < n; i++) {
      if (!days[i].focus) { run = 0; continue; }
      run = days[i].day == prev + 1 ? run + 1 : 1;
      prev = days[i].day;
      if (run > b) b = run;
    }
    int s = streak();
    return s > b ? s : b;
  }
  uint32_t total() const {
    uint32_t s = pendFocus;
    for (int i = 0; i < n; i++) s += days[i].focus;
    return s;
  }
  uint32_t activeDays() const { uint32_t s = 0; for (int i = 0; i < n; i++) if (days[i].focus) s++; return s; }

  // JSON for the web page: totals, the last 'span' days and the top tasks of the last 7 days.
  String json(int span = 84) const {
    String o = "{\"today\":" + String(todayFocus()) + ",\"week\":" + String(weekFocus()) + ",\"last7\":" + String(last7()) +
               ",\"streak\":" + String(streak()) + ",\"best\":" + String(best()) + ",\"total\":" + String(total()) +
               ",\"activeDays\":" + String(activeDays()) + ",\"clock\":" + (clockOk() ? "true" : "false") + ",\"days\":[";
    int32_t t = today();
    for (int i = span - 1; t >= 0 && i >= 0; i--) {
      int32_t d = t - i;
      int y, m, dd;
      ymd(d, y, m, dd);
      char b[64];
      snprintf(b, sizeof b, "%s[\"%04d-%02d-%02d\",%u,%u,%u]", i == span - 1 ? "" : ",", y, m, dd, focusOn(d), minutesOn(d), breaksOn(d));
      o += b;
    }
    o += "],\"tasks\":" + topTasks(7) + "}";
    return o;
  }
  // Minutes per task over the last 'daysBack' days, biggest first: [["task",minutes,count],...]
  String topTasks(int daysBack) const {
    struct T { String name; uint32_t min, cnt; };
    T top[12];
    int k = 0;
    FILE *f = fopen(STATS_LOG, "r");
    if (f) {
      long from = (long)time(nullptr) - daysBack * 86400L;
      char line[160];
      while (fgets(line, sizeof line, f)) {
        long ts;
        unsigned mins;
        int off = 0;
        if (sscanf(line, "%ld,%u,%n", &ts, &mins, &off) < 2 || ts < from) continue;
        String name = String(line + off);
        name.trim();
        if (name.isEmpty()) name = "-";
        int i = 0;
        while (i < k && top[i].name != name) i++;
        if (i == k) { if (k == 12) continue; top[k++] = {name, 0, 0}; }
        top[i].min += mins;
        top[i].cnt++;
      }
      fclose(f);
    }
    for (int i = 1; i < k; i++)
      for (int j = i; j > 0 && top[j].min > top[j - 1].min; j--) { T x = top[j]; top[j] = top[j - 1]; top[j - 1] = x; }
    String o = "[";
    for (int i = 0; i < k; i++) {
      String nm = top[i].name;
      nm.replace("\\", "\\\\");
      nm.replace("\"", "\\\"");
      o += (i ? ",[\"" : "[\"") + nm + "\"," + String(top[i].min) + "," + String(top[i].cnt) + "]";
    }
    return o + "]";
  }
  void print(Print &out) const {
    out.printf("Stats: today %u, this week %lu, last 7 days %lu, streak %d (best %d), total %lu on %lu days%s\r\n", todayFocus(),
               (unsigned long)weekFocus(), (unsigned long)last7(), streak(), best(), (unsigned long)total(), (unsigned long)activeDays(),
               clockOk() ? "" : " (no clock yet: today's results wait in RAM)");
    int32_t t = today();
    if (t < 0) return;
    out.print("  last 14 days:");
    for (int i = 13; i >= 0; i--) out.printf(" %u", focusOn(t - i));
    out.print("\r\n");
  }
  // Wipes everything (console "stats reset").
  void reset() {
    n = 0;
    pendFocus = pendMinutes = pendBreaks = 0;
    unlink(STATS_DAYS);
    unlink(STATS_LOG);
  }
  // Adds focus timers to a past day (console "stats add", for moving over a paper tally).
  void addDay(int32_t day, uint16_t focus, uint16_t minutes) {
    Day *e = slot(day);
    if (!e) return;
    e->focus += focus;
    e->minutes += minutes;
    save();
  }

 private:
  Day days[MAX_DAYS];  // sorted by day
  int n = 0;
  bool loaded = false;
  uint16_t pendFocus = 0, pendMinutes = 0, pendBreaks = 0;

  Day *slot(int32_t day) {
    if (day < 0) return nullptr;
    int i = n;
    while (i > 0 && days[i - 1].day > day) i--;
    if (i > 0 && days[i - 1].day == day) return &days[i - 1];
    if (n == MAX_DAYS) {  // drop the oldest day
      if (i == 0) return nullptr;
      memmove(days, days + 1, (n - 1) * sizeof(Day));
      n--;
      i--;
    }
    memmove(days + i + 1, days + i, (n - i) * sizeof(Day));
    days[i] = {day, 0, 0, 0};
    n++;
    return &days[i];
  }
  void save() {
    FILE *f = fopen(STATS_DAYS ".tmp", "w");
    if (!f) return;
    for (int i = 0; i < n; i++) {
      if (!days[i].focus && !days[i].breaks) continue;
      int y, m, d;
      ymd(days[i].day, y, m, d);
      fprintf(f, "%04d-%02d-%02d,%u,%u,%u\n", y, m, d, days[i].focus, days[i].minutes, days[i].breaks);
    }
    fclose(f);
    unlink(STATS_DAYS);
    rename(STATS_DAYS ".tmp", STATS_DAYS);
  }
};
