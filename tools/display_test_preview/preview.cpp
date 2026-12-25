// Renders the pictures of firmware/display_test on the PC: raw RGB565 240x240 frames to stdout.
//   g++ -O2 -I../xmas_preview/mock -I../../firmware/display_test preview.cpp -o preview
//   ./preview <screen> <from ms> <to ms> [fps]     screens: youtone recorder photo geometry solid bars fine motion light xmas
#include <cstdio>
#include <cstdlib>
#include <string>
using std::max;
using std::min;
#include "Screens.h"

int main(int argc, char **argv) {
  if (argc < 4) return 1;
  std::string s = argv[1];
  int fps = argc > 4 ? atoi(argv[4]) : 12;
  static Adafruit_GFX g;
  for (uint32_t t = atoi(argv[2]), to = atoi(argv[3]); t < to; t += 1000 / fps) {
    if (s == "youtone") Screens::youtone(g, t);
    else if (s == "recorder") Screens::recorder(g, t);
    else if (s == "photo") Screens::photo(g);
    else if (s == "geometry") Screens::geometry(g, "ST7789", 0);
    else if (s == "solid") Screens::solid(g, t);
    else if (s == "bars") Screens::bars(g);
    else if (s == "fine") Screens::fine(g);
    else if (s == "motion") Screens::motion(g, t, 38);
    else if (s == "light") Screens::brightness(g, 60);
    else Screens::holiday(g, t, true, true);
    fwrite(g.buf, 2, 240 * 240, stdout);
  }
}
