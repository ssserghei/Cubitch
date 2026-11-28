# New Year intro preview

Renders the intro of `firmware/cubitch/Festive.h` on a PC, no board needed (g++ and Python with Pillow).

```bash
cd tools/xmas_preview
g++ -O2 -Imock -I../../firmware/cubitch preview.cpp -o preview && ./preview | python3 to_gif.py xmas.gif
./preview 40000 48000 | python3 to_gif.py fireworks.gif      # a time range in ms
g++ -O2 -Imock -I../../firmware/cubitch song_wav.cpp -o song_wav && ./song_wav jingle.wav
```

`mock/` holds tiny stand-ins for `Arduino.h` and `Adafruit_GFX.h`. `song_wav.cpp` copies the synthesis of
`Sound.h` (bell timbre, bass, sleigh-bell tick); keep the two in step when changing either.
