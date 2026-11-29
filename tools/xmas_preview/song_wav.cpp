// Renders the intro tune to a WAV on the PC with the same synthesis as Sound.h (keep the two in step).
//   g++ -O2 -Imock -I../../firmware/cubitch song_wav.cpp -o song_wav && ./song_wav jingle.wav
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "Festive.h"

int main(int argc, char **argv) {
  const float RATE = 16000, PI_F = 3.14159265f;
  std::vector<int16_t> pcm(RATE * Xmas::MUSIC_AT / 1000, 0);
  Xmas::Song song;
  uint16_t hz, ms, hz2;
  uint8_t timbre;
  uint32_t rnd = 12345;
  while (song.next(hz, ms, hz2, timbre)) {
    uint32_t total = (uint32_t)ms * RATE / 1000;
    const uint32_t fade = RATE / 250;
    float amp = 0.5f * 0.8f * 32767;  // volume 80 %
    float w = 2 * PI_F * hz / RATE, w2 = 2 * PI_F * hz2 / RATE;
    const bool bell = timbre & 1, jingle = timbre & 2;
    const float decay = bell ? expf(-1.0f / (0.30f * RATE)) : 1.0f, decay2 = expf(-1.0f / (0.55f * RATE)), decayJ = expf(-1.0f / (0.035f * RATE));
    float e1 = 1, e2 = 1, eJ = 1, prevNoise = 0;
    for (uint32_t k = 0; k < total; k++) {
      float env = k < fade ? (float)k / fade : (total - k) < fade ? (float)(total - k) / fade : 1.0f;
      float a = w * k, b = w2 * k;
      float mel = hz ? (sinf(a) + 0.35f * sinf(2 * a) + 0.12f * sinf(3 * a)) * e1 : 0;
      float bass = hz2 ? (sinf(b) + 0.25f * sinf(2 * b)) * e2 : 0;
      float tick = 0;
      if (jingle && eJ > 0.01f) {
        rnd = rnd * 1664525u + 1013904223u;
        float x = (int32_t)rnd / 2147483648.0f;
        tick = (x - prevNoise) * eJ;
        prevNoise = x;
        eJ *= decayJ;
      }
      float v = 0.42f * mel + 0.30f * bass + 0.16f * tick;
      e1 *= decay;
      e2 *= decay2;
      pcm.push_back((int16_t)(amp * env * v));
    }
  }
  FILE *f = fopen(argc > 1 ? argv[1] : "jingle.wav", "wb");
  uint32_t n = pcm.size() * 2, r = RATE, br = RATE * 2, chunk = 36 + n;
  uint16_t one = 1, bits = 16, align = 2;
  fwrite("RIFF", 1, 4, f); fwrite(&chunk, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
  uint32_t fmtLen = 16; fwrite(&fmtLen, 4, 1, f); fwrite(&one, 2, 1, f); fwrite(&one, 2, 1, f);
  fwrite(&r, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
  fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f); fwrite(pcm.data(), 2, pcm.size(), f);
  fclose(f);
  printf("%.1f s\n", pcm.size() / RATE);
}
