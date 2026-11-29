// Renders the tamagotchi (firmware/cubitch/Pet.h, PetArt) on the PC.
//   g++ -O2 -Imock -I../../firmware/cubitch preview.cpp -o preview
//   ./preview sheet | python3 to_sheet.py pets.png       every stage, mood and hat as one picture
//   ./preview anim  | python3 to_gif.py pet.gif 10       a few seconds of each mood
#include <cstdio>
#include <cstdlib>
#define PET_ART_ONLY
#include "Pet.h"
using namespace PetArt;

static void frame(const View &v, uint32_t t) {
  static Adafruit_GFX g;
  g.fillScreen(0);
  draw(g, v, t);
  fwrite(g.buf, 2, 240 * 240, stdout);
}

int main(int argc, char **argv) {
  bool anim = argc > 1 && !strcmp(argv[1], "anim");
  View v;
  if (!anim) {
    // row 1: stages; row 2: moods; row 3: hats
    for (int s = EGG; s <= SAGE; s++) { v = View(); v.stage = (Stage)s; v.mood = HAPPY; v.snacks = 2; frame(v, 1000); }
    for (int m = HAPPY; m <= STARVING; m++) { v = View(); v.stage = KID; v.mood = (Mood)m; v.food = m == HUNGRY ? 15 : m == STARVING ? 0 : 70; v.joy = m == SAD ? 12 : 80; frame(v, 1100 + 250 * m); }
    for (int h = HAT_NONE; h < HAT_COUNT; h++) { v = View(); v.stage = ADULT; v.mood = OK; v.hat = (Hat)h; frame(v, 400); }
    return 0;
  }
  const Mood show[] = {OK, HAPPY, EATING, LOVED, HUNGRY, TIRED, SAD, SLEEPING};
  const Hat hats[] = {HAT_NONE, HAT_CROWN, HAT_PARTY, HAT_SANTA, HAT_NONE, HAT_CAP, HAT_BOW, HAT_TOP};
  uint32_t t = 0;
  for (int i = 0; i < 8; i++)
    for (int k = 0; k < 25; k++, t += 100) { v = View(); v.stage = ADULT; v.mood = show[i]; v.hat = hats[i]; v.snacks = i % 4; v.food = show[i] == HUNGRY ? 18 : 75; v.joy = show[i] == SAD ? 15 : 82; frame(v, t); }
}
