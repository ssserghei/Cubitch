# Koteach: Claude Code companion firmware

A small firmware for the Koteach cat (Cat Body v2.1 + Cat Head v2.0, KiCad projects in `D:\SSSWork\Koteach\koteach-pcb`) that shows what Claude
Code is doing, the same way the Cubitch cube does. Nothing else from Cubitch is ported (no timer, weather, memes,
voice).

- **Screen:** the cube's Claude screen: project, NEEDS YOU / WORKING / DONE / ERROR, current tool or message, time,
  other sessions, the little creature, a spinning or blinking ring. When nothing happens the creature dozes and the
  cat's address is shown. Battery in % at the top edge.
- **Sound:** the cube's melodies for "needs you", reminder, done, error.
- **Buttons:** VOL+ / VOL- volume; any button stops the reminders of a waiting session; **hold ON for 2 s = off**
  (charger ship mode, the battery is cut off). A press on ON switches it on again. With USB plugged in the cat cannot
  switch off (the charger keeps it powered); the screen says so.
- **Web page** at `http://<address>/`: brightness and volume sliders, battery and charging, sessions, test buttons,
  switch off, the lines for `cubitch-hook.conf`.
- **LED:** blinks while a session waits for you, on after an error.

## Which chip does what (from the schematics)

| | MAIN, U5 | DOP, U6 |
|---|---|---|
| Firmware | `koteach_main` | `koteach_dop` |
| Programming header | **X7** (2×3 UART) | **X11** (2×3 UART) |
| Job | Wi-Fi + antenna (DOP's RF input is not connected), `POST /api/claude`, sessions, sound (ES8311 + NS4150 on the head), buttons, LED, battery (BQ28Z610 0x55, BQ24296M 0x6B) | GC9A01 round display on the head |

Header pinout (X7 and X11 alike): 1 EN, 2 +3V3, 3 TX, 4 GND, 5 RX, 6 GPIO0. USB-C on the body is power only.

MAIN ↔ DOP: UART, MAIN GPIO11 → DOP GPIO11, DOP GPIO10 → MAIN GPIO12 (100 Ω in series), 460800 baud, text lines
(`libraries/KoteachShared/src/KoteachLink.h`). MAIN holds the sessions and sends a snapshot on every
change and every 2 s. MAIN also drives DOP's EN (GPIO14, also the DOP-flash mux select) and GPIO0 (GPIO15):
`dop reset` / `dop boot` on MAIN's console.

Pins: `koteach_main/Config.h`, `koteach_dop/Screen.h`. Display, codec and charger handling follow
the bench sketches in `D:\SSSWork\Koteach\ESP32-S3R8` (11 ship mode, 17 gauge, 25 ES8311, 26 display) that were tested on this board.

## Build and flash

Arduino CLI with esp32 core 3.3.x, libraries Adafruit GC9A01A, Adafruit GFX, Adafruit BusIO.

From this folder (`firmware/koteach`):

```powershell
.\flash.ps1 main COM3
.\flash.ps1 dop COM4
```

Board settings: ESP32S3 Dev Module, 16 MB flash, OPI PSRAM, partition `app3M_fat9M_16MB`, UART0 console.

## First start

1. MAIN's console (115200 on X7): `wifi <ssid> <password>`. `status` shows the address and the token.
   Optional: `koteach_main/Secrets.h` with `#define WIFI_SSID` / `WIFI_PASSWORD`.
2. Give the cat the cube's token, so one token works for both: `claude token <the cube's token>`.
   Or keep the cat's own token and put it on its own `token=` line (step 3).
3. In `tools/claude-hooks/cubitch-hook.conf` of this repository, add the cat after the cube:

   ```
   url=http://192.168.1.21
   token=<cube token>
   url=http://<koteach address>
   token=<koteach token, or leave the line out when it is the cube's>
   ```

   The hook scripts send each event to every device at the same time. Cloud sessions come through the same
   file via the relay.
4. `test waiting` / `test done` on MAIN's console plays an event without Claude Code.

Console commands: `help`.

## Shared code

`libraries/KoteachShared` holds the link protocol and two one-line headers that include the cube's own
`../cubitch/Claude.h` and `../cubitch/FontU.h`, so the cat and the cube always read hook events the same way.

## Not done yet

- Approving or denying a permission prompt with the cat's buttons. The voice bridge talks only to the cube; it would
  need the cat's address and an answer endpoint for buttons.
- Voice through the ES7210 microphones.
- Flashing DOP through MAIN (MAIN can own DOP's flash through the TMUX1574 while DOP is held in reset).
