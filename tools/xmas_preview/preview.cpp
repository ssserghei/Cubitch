// Renders the New Year scene (firmware/cubitch/Festive.h) on the PC: frames as raw RGB565 to stdout.
//   g++ -O2 -Imock -I../../firmware/cubitch preview.cpp -o preview && ./preview | python3 to_gif.py xmas.gif
#include <cstdio>
#include "Festive.h"

int main(int argc, char **argv) {
  int fps = 12;
  uint32_t from = argc > 1 ? atoi(argv[1]) : 0, to = argc > 2 ? atoi(argv[2]) : Xmas::TOTAL_MS;
  for (uint32_t t = from; t < to; t += 1000 / fps) {
    static Adafruit_GFX g;
    Xmas::draw(g, t, "С Новым годом!", "2027", t >= Xmas::FINALE_AT);
    fwrite(g.buf, 2, 240 * 240, stdout);
  }
}
