// Demo mode: an attract loop that shows what the cube can do, one feature per scene, each with a caption.
// No I/O here: the app asks which scene is on and for how long, and draws it with the real screens.
//
// Starts after the New Year intro (Festive.h), with the "demo" console command / web button, or by itself
// after settings.demoIdleMin minutes of nobody touching the cube. Ends on the button, any flip, a shake,
// a Claude Code event that needs the user, or "demo off".
#pragma once
#include <Arduino.h>

class Demo {
 public:
  enum Scene : uint8_t { WEATHER, TIMER, PET, BALL, DICE, CLAUDE, VOICE, MEME, XMAS, COUNT };

  void start(uint32_t now) { on = true; cur = WEATHER; since = now; rounds = 0; }
  void stop() { on = false; }
  bool active() const { return on; }
  Scene scene() const { return cur; }
  uint32_t elapsed(uint32_t now) const { return now - since; }
  uint32_t loops() const { return rounds; }
  // Moves on when the scene's time is up (or right away with force); true when the scene changed.
  bool update(uint32_t now, bool force = false) {
    if (!on || (!force && now - since < duration(cur))) return false;
    cur = (Scene)((cur + 1) % COUNT);
    if (cur == WEATHER) rounds++;
    since = now;
    return true;
  }

  static uint32_t duration(Scene s) {
    static const uint16_t sec[COUNT] = {9, 9, 9, 11, 8, 10, 6, 9, 12};
    return sec[s] * 1000UL;
  }
  static const char *name(Scene s) {
    static const char *n[COUNT] = {"weather", "timer", "pet", "8ball", "dice", "claude", "voice", "meme", "xmas"};
    return s < COUNT ? n[s] : "?";
  }
  // Caption: a title and a hint, Russian or English. The New Year scene carries its own greeting instead.
  static void caption(Scene s, bool ru, const char *&title, const char *&hint) {
    static const char *const RU[COUNT][2] = {
      {"Погода и часы", "экраном вверх"},     {"Таймер-помидор", "переверни на бок"},
      {"Тамагочи", "нажми кнопку"},
      {"Шар судьбы", "встряхни меня"},        {"Игральная кость", "покатай кубик"},
      {"Claude Code", "статус твоих сессий"}, {"Голосовые команды", "скажи «Hi ESP»"},
      {"Мемы", "на любые события"},           {"", ""}};
    static const char *const EN[COUNT][2] = {
      {"Weather & clock", "screen up"},       {"Pomodoro timer", "flip me on a side"},
      {"Tamagotchi", "press the button"},
      {"Magic 8 Ball", "shake me"},           {"Dice", "roll me over"},
      {"Claude Code", "your sessions, live"}, {"Voice commands", "say \"Hi ESP\""},
      {"Memes", "for every event"},           {"", ""}};
    const char *const *c = ru ? RU[s < COUNT ? s : 0] : EN[s < COUNT ? s : 0];
    title = c[0];
    hint = c[1];
  }

 private:
  bool on = false;
  Scene cur = WEATHER;
  uint32_t since = 0, rounds = 0;
};
