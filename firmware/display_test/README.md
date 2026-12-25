# Display test

A separate sketch for checking a new panel. It works with the square **ER-TFT1.54-1** (ST7789) and the round
**ER-TFT1.28-3** (GC9A01A), both 240×240, on the same GPIOs. The controller is recognised by its ID; if that fails
the sketch assumes the square one, and `panel st7789` / `panel gc9a01` sets it by hand (remembered).

## Wiring

The FPC pinouts differ. **Do not plug the square panel into the round panel's socket**: D/C and CS would land on GND.
The sketch checks these two lines first and does not drive the display while one of them is held low (the blue LED
blinks fast, the console says which). With D/C on GND the board may not start at all, because IO0 is the BOOT strap.

| Signal | GPIO | Round, pin | Square, pin |
|---|---|---|---|
| GND | – | 1, 11 | 1, 5, 6, 12 |
| LEDK (through the MOSFET on IO2) | IO2 | 2 | 2 |
| LEDA (through the resistor) | – | 3 | 3 |
| VDD 3.3 V (switched by IO12) | – | 4 | 4 |
| D/C | IO0 | 5 | 7 |
| CS | IO13 | 6 | 8 |
| CLK / SCL | IO1 | 7 | 9 |
| MOSI / SDA | IO21 | 8 | 10 |
| RESET | IO4 | 9 | 11 |

## Pictures

By default a loop of about 10 seconds: youtone (0), the greeting (9), the backlight sweep (8). `full 1` on the
console runs all of them, `show N` opens one. Button (IO38): short press = next, long press = straight to the holidays.

| # | Picture | What to look at |
|---|---|---|
| 0 | youtone, "play with music" | a tune, each note presses its key |
| 1 | recorder | the screen of the youtone device, live: running time, notes leaving the playhead |
| 2 | photo | the youtone device |
| 3 | geometry | the 1-pixel frame is visible on all four sides, the arrow points up (`rot 0..3`) |
| 4 | colours | red, green, blue, white, black match their names (`inv 0` when they look like a negative); dead pixels |
| 5 | bars and gradients | smooth ramps |
| 6 | fine lines | no shimmer or noise; if there is, lower the clock (`freq 20`) |
| 7 | motion | frame rate |
| 8 | backlight | smooth 100 → 0 → 100 % (`blpol 1` when it runs the wrong way round) |
| 9 | holidays | Christmas tree, garland, snow, greetings, fireworks, "Jingle Bells" |

Console: 115200 over USB, `help` lists the commands. Sound needs the MAX98357A; without it the test is silent.

## Build and flash

Libraries: Adafruit GC9A01A, Adafruit ST7735 and ST7789, Adafruit GFX, Adafruit BusIO.

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PSRAM=opi,FlashMode=qio firmware/display_test
```

A ready build is in `prebuilt/display_test.bin`.

On a cube that already runs Cubitch flash only the application. The partition table is the same, so settings, voice
models and the eMMC stay as they are:

```bash
esptool --chip esp32s3 -p COM21 write-flash 0x10000 display_test.ino.bin
```

To go back, flash the main firmware the same way: `write-flash 0x10000 cubitch.ino.bin`.

`Festive.h`, `FontU.h` and `partitions.csv` are copies from `firmware/cubitch`. `tools/display_test_preview` renders the
pictures on a PC.
