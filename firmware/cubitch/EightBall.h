// Magic 8 Ball: shake the cube, get one of the answers.
//
// Answers are plain text, one per line, the first character is the kind:
//   +  yes      ?  maybe      -  no
// The list for each language lives on the eMMC (/emmc/8ball_ru.txt, /emmc/8ball_en.txt) and can be
// edited from the web page; without a file the classic 20 answers below are used.
#pragma once
#include <Arduino.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static const char EIGHTBALL_EN[] PROGMEM =
  "+It is certain\n+It is decidedly so\n+Without a doubt\n+Yes definitely\n+You may rely on it\n"
  "+As I see it, yes\n+Most likely\n+Outlook good\n+Yes\n+Signs point to yes\n"
  "?Reply hazy, try again\n?Ask again later\n?Better not tell you now\n?Cannot predict now\n?Concentrate and ask again\n"
  "-Don't count on it\n-My reply is no\n-My sources say no\n-Outlook not so good\n-Very doubtful\n";

static const char EIGHTBALL_RU[] PROGMEM =
  "+Бесспорно\n+Предрешено\n+Никаких сомнений\n+Определённо да\n+Можешь быть уверен в этом\n"
  "+Мне кажется — да\n+Вероятнее всего\n+Хорошие перспективы\n+Да\n+Знаки говорят — да\n"
  "?Пока не ясно, попробуй снова\n?Спроси позже\n?Лучше не рассказывать\n?Сейчас нельзя предсказать\n?Сконцентрируйся и спроси опять\n"
  "-Даже не думай\n-Мой ответ — нет\n-По моим данным — нет\n-Перспективы не очень хорошие\n-Весьма сомнительно\n";

class EightBall {
 public:
  enum Kind : uint8_t { YES, MAYBE, NO };

  static String path(bool russian) { return russian ? "/emmc/8ball_ru.txt" : "/emmc/8ball_en.txt"; }

  // The whole list of a language: the file from the eMMC when there is one, else the built-in answers.
  static String list(bool russian) {
    String out;
    int fd = ::open(path(russian).c_str(), O_RDONLY);
    if (fd >= 0) {
      char buf[256];
      int n;
      while ((n = read(fd, buf, sizeof buf)) > 0 && out.length() < 8000) out.concat(buf, n);
      close(fd);
    }
    out.trim();
    if (out.isEmpty()) out = FPSTR(russian ? EIGHTBALL_RU : EIGHTBALL_EN);
    return out;
  }
  // Stores an edited list; an empty text removes the file, which brings the built-in answers back.
  static bool save(bool russian, String text) {
    text.replace("\r", "");
    text.trim();
    if (text.isEmpty()) { unlink(path(russian).c_str()); return true; }
    int fd = ::open(path(russian).c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return false;
    bool ok = write(fd, text.c_str(), text.length()) == (int)text.length();
    close(fd);
    return ok;
  }

  // Picks a random answer. A line without a kind character counts as "maybe".
  static String pick(bool russian, Kind &kind) {
    String all = list(russian);
    int count = 0, from = 0;
    for (int i = 0; i <= (int)all.length(); i++)
      if (i == (int)all.length() || all[i] == '\n') { if (i - from > 1) count++; from = i + 1; }
    if (!count) { kind = MAYBE; return "?"; }
    int want = esp_random() % count;
    from = 0;
    for (int i = 0; i <= (int)all.length(); i++) {
      if (i != (int)all.length() && all[i] != '\n') continue;
      if (i - from > 1 && want-- == 0) {
        String line = all.substring(from, i);
        line.trim();
        char k = line[0];
        kind = k == '+' ? YES : k == '-' ? NO : MAYBE;
        if (k == '+' || k == '-' || k == '?') line.remove(0, 1);
        line.trim();
        return line;
      }
      from = i + 1;
    }
    kind = MAYBE;
    return "?";
  }
  // Upper case for ASCII and Russian letters in UTF-8 (the toy prints its answers in capitals).
  static String upper(const String &s) {
    String out;
    for (unsigned i = 0; i < s.length(); i++) {
      uint8_t c = s[i];
      if (c < 0x80) out += (char)toupper(c);
      else if ((c == 0xD0 || c == 0xD1) && i + 1 < s.length()) {
        uint16_t cp = (c & 0x1F) << 6 | ((uint8_t)s[++i] & 0x3F);
        if (cp >= 0x430 && cp <= 0x44F) cp -= 0x20;
        else if (cp == 0x451) cp = 0x401;
        out += (char)(0xC0 | cp >> 6);
        out += (char)(0x80 | (cp & 0x3F));
      } else out += (char)c;
    }
    return out;
  }
  static const char *memeEvent(Kind k) { return k == YES ? "8ball_yes" : k == NO ? "8ball_no" : "8ball_maybe"; }
};
