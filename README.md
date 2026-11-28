# Cubitch

A desk cube built on the **Kvadrat 2.0** board: a weather station and a Pomodoro timer
(flipping the cube sets a new timer value), with meme animations from 8 GB of eMMC, I2S sound
(MAX98357A amplifier + INMP441 microphone), an accelerometer for orientation, a round 240x240
display and a web interface.

## Claude Code on the cube

The cube shows what Claude Code is doing, so you can look away from the terminal:

| Screen | When | Signal |
|---|---|---|
| **WORKING** + tool name, a spinning ring | a prompt was sent, tools are running | – |
| **NEEDS YOU**, blinking orange ring | Claude asks for permission or for input | sound at once and every 30 s for 10 min |
| **DONE**, green ring, the last line of the answer | the turn is finished | sound |
| **ERROR**, red ring | the turn ended with an API error | sound |

The project name (folder of the session) is on top, the time in the current state below. Several sessions at once
are counted ("2 working 1 waiting"); the screen shows the one that needs attention most. NEEDS YOU, ERROR and a
fresh DONE take the screen even from a running Pomodoro timer (the timer keeps counting); WORKING only replaces the
idle weather screen. The button on the cube silences the reminders.

The project name is found by the hook script: the repository name of the git remote `origin` (so every worktree of
a repository, whatever its folder is called, shows the real project), else the folder of the main worktree, else the
last folder of the session's working directory. `CUBITCH_PROJECT` in the environment overrides it. A project can be hidden or shown under
another name: the *Hide projects* and *Rename* fields in the Claude Code block of the web page, or
`claude ignore name,other` and `claude alias name=Label` on the console (an empty list clears it). Optional memes: events `claude_waiting`,
`claude_done`, `claude_error`.

**How it works.** Claude Code [hooks](https://code.claude.com/docs/en/hooks) run a tiny script on every event; the
script posts the event's JSON to `http://<cube>/api/claude` with the cube's token in the `X-Cubitch-Token` header.
The script runs in the background (`"async": true`), waits at most 2 seconds and always exits 0, so a cube that is
off cannot slow Claude Code down.

**Setup.**

1. Get the token: the Claude Code block of the cube's web page, or `claude` on the console.
2. Create `tools/claude-hooks/cubitch-hook.conf` (gitignored) with two lines:
   ```
   url=http://192.168.1.21
   token=<the token>
   ```
   (or set the environment variables `CUBITCH_URL` and `CUBITCH_TOKEN`).
3. Add the hooks to Claude Code settings: copy the `"hooks"` block from
   `tools/claude-hooks/settings.windows.example.json` (PowerShell script) or `settings.unix.example.json`
   (`cubitch-hook.sh`, needs curl; `chmod +x` it) and fix the script path in it.
   - every project on this PC: `~/.claude/settings.json`
   - one project only: `<project>/.claude/settings.local.json`
4. Start a new Claude Code session (hooks are read at start). `/hooks` in Claude Code lists what is active.

The web page also shows a ready block that calls `curl` directly, with this cube's address and token filled in;
it needs no script, but an unreachable cube then shows up as a hook error in the session.

Events used: SessionStart, UserPromptSubmit, PreToolUse, PostToolUse, PostToolUseFailure, PermissionRequest,
Notification, Stop, StopFailure, SessionEnd. The token only keeps other devices on the LAN from faking events;
the connection is plain HTTP. The whole event is sent to the cube, including tool inputs; the cube keeps only the
event name, session id, folder name, tool name and the notification / last message text.

## Using the cube

**First start (Wi-Fi).** With no Wi-Fi stored, or when the stored network cannot be joined for 20 s, the cube
opens the open access point **Cubitch-Setup**. Join it and open `http://192.168.4.1/` (phones show it as a
captive portal), enter the home network in the Wi-Fi block. The access point closes once the cube is online.
The same can be done on the serial console: `wifi <ssid> <password>`.

**Web interface.** `http://<cube IP>/` - the IP is printed by the `status` console command and shown on the
page (board 2 got `192.168.1.21` on the home network). The name `http://cubitch.local/` is announced over mDNS,
but on a Moldtelecom line a Windows PC resolves `.local` through the provider's DNS and lands on the provider's
page, so use the IP there. The page has: timer (start 5 / 15 / 25 / 45 or any minutes, pause, stop), weather and
location, minutes and screen rotation per face, volume and brightness, memes (list, play, delete, upload),
Wi-Fi, firmware update from a `.bin`, and a console box. No authentication: home LAN only.
The corner of the page mirrors the cube's screen (`/screen.bmp`, the UI without memes). In the Memes block a GIF,
picture or video can be picked straight from the phone or PC: the browser crops it to a square, converts it and
uploads it (size, fps, start and length are set next to the button), so the Python tool is optional.

**Timer.** Display up = weather and clock. Each of the four sides starts its own timer (25 / 5 / 15 / 45 min by
default). Display down = sleep (or do-not-disturb, see below). The button (IO38) pauses and resumes; on the idle
screen it opens the tamagotchi. Until the accelerometer is mounted, flips
are simulated: `face 0..5` on the console or "Flip here" on the page.

**Focus routine.** A timer of up to 10 minutes is a break, a longer one is focus. After every 4 focus timers the next
break becomes the long one (15 min; 30 with the 50/10 preset); dots under the clock count the cycle. `preset 25` /
`preset 50` puts 25/5 or 50/10 on sides A/B. During a break the timer shows *Drink some water*, then *Stretch a bit*
(*Take a walk* at the end of a long break) with a soft chime. `task <text>` (or the field on the Focus page) shows
what you work on under the clock and logs it with every finished focus timer.

**Do not disturb.** Between 8 and 20 h (`focus hours 8 20`), screen-down means "in focus": the cube mutes the
Claude Code sounds and memes, and with `focus dnd timer` also runs a silent focus timer (`focus dndmin 25`) that
counts in the statistics. Outside those hours screen-down is plain sleep, as before. The cube can post the status
to Slack (user token `xoxp-…` with `users.profile:write` and `dnd:write`: status *🍅 Focus: task* and paused
notifications), to Telegram (`focus telegram <bot token> <chat id>`) or to any webhook (`focus hook <url>`, JSON
with `text`, `content`, `state`, `minutes`, `task`; Slack incoming webhooks and Discord read it as is).
`focus notify all|dnd|off` picks when: every focus timer, only screen-down, never. `focus test` sends one.

**Statistics.** Finished focus timers per day are kept on the eMMC (`/emmc/stats/days.csv`, the per-timer log with
the task in `log.csv`). The **Focus & pet** page (`http://<cube IP>/focus`, linked from the main page) shows
today, this week, the day streak and the best one, a 14-day chart, a 12-week calendar and this week's tasks.
`stats` on the console prints the same; `stats add 2026-11-20 6 150` books a past day.

**Tamagotchi.** The pixel creature from the Claude screen lives on the cube. It hatches from an egg with the first
focus timer and grows (baby, kid, adult, sage) with experience. A finished focus timer feeds it (it eats the tomato
on the DONE screen), a break cheers it up, a finished Claude Code task brings a cookie for later. Hunger and joy
fade with the hours; a weekday without a single focus timer makes it sad, three focus timers in a row without a
break make it tired. Days in a row unlock hats: bow 2, cap 3, party hat 5, top hat 7, crown 14 (Santa hat in the
holidays). **Button on the idle screen** opens its screen; there, **shake** = pat, **button** = give a cookie
(no cookies = close). A hungry, sad or tired pet peeks out of the idle screen by itself every 20 minutes.
Console: `pet`, `pet name <name>`, `pet hat auto|bow|…`, `pet feed`, `pet pat`. Previews: `tools/pet_preview`.

**Weather.** Open-Meteo, no API key, refreshed every 15 min; the clock comes from NTP with the time zone
Open-Meteo reports. Default location is Chisinau (47.01, 28.86); change it on the page or with `loc <lat> <lon>`.

**Memes.** Animations live on the eMMC in one folder per event (`/emmc/memes/<event>/*.cba`); a random file of
the folder plays when the event happens. `timer_peek` slides up from the bottom edge while a timer runs.
Put source videos or GIFs into `media_src/` and convert + upload in one step:

```bash
python tools/cubitch_tool.py --board 192.168.1.21 add media_src/officer.mp4 --event timer_peek --start 12 --dur 4
```

`--size 180` makes a smaller pop-up, `--crop w:h:x:y` picks the area, `list` / `play <event>` /
`delete <event> <file>` manage what is on the cube. ffmpeg is needed: in PATH or `pip install imageio-ffmpeg`.
Events, file format and the rest of the design: [ARCHITECTURE.md](ARCHITECTURE.md).

**Voice phrases.** The cube can speak recorded phrases instead of its beeps: one folder per event on the eMMC
(`/emmc/sounds/<event>/*.wav`), a random file of the folder plays; an event without phrases keeps its melody.
Record only voices whose owner agreed to it. Put the recordings into `voice_src/` (gitignored), then either
upload single clips in the **Voice phrases** block of the web page (any mp3 / m4a / ogg / wav; the browser cuts,
trims the silence, levels and converts to 16 kHz mono WAV) or use the tool:

```bash
python tools/cubitch_tool.py split voice_src/recording.m4a     # cut at pauses -> out/phrases/recording/*.wav + phrases.csv
# listen, write the event into the first column of phrases.csv, delete the rows you do not need, then:
python tools/cubitch_tool.py --board 192.168.1.21 phrases out/phrases/recording/phrases.csv
python tools/cubitch_tool.py --board 192.168.1.21 phrase voice_src/hi.mp3 --event boot --start 0:03.2 --dur 1.8
```

Events: `boot`, `wake` (flipped up from display-down), `sleep` (put display-down), `timer_start`, `break_start`
(timer of 10 min or less), `timer_pause`, `timer_resume`, `timer_stop` (voice command), `timer_peek` (with the
watcher meme), `timer_done`, `timer_remind` (the repeats every 10 s for a minute after `timer_done`),
`8ball_yes` / `8ball_maybe` / `8ball_no` (after the chime), `dice_1` … `dice_6` or `dice` for any number,
`claude_waiting`, `claude_remind`, `claude_done`, `claude_error`, `voice_wake`, `weather_clear` … `weather_storm`.
`sounds` / `say <event> [file]` / `unsay <event> <file>` manage them; `phrases off` on the console brings the
melodies back. Clips are 32 KB per second, so length is not a concern.

**Magic 8 Ball.** Shake the cube: a triangle floats up with one of the 20 classic answers, in Russian or
English. Language and the list itself are edited in the Magic 8 Ball block of the web page (one answer per line,
first character `+` yes, `?` maybe, `-` no; stored on the eMMC). Memes per kind: `8ball_yes`, `8ball_maybe`, `8ball_no`.

**Dice.** Roll the cube across the table (three or more faces within 2.5 s, then rest) or toss it: a die rolls and
stops on 1–6. A single flip still starts a timer; a roll never does. Memes per number: `dice_1` … `dice_6`.
`tune` on the console shows and changes the gesture thresholds (`tune shake_g 0.9`, `tune roll_faces 4`, …).

**Voice.** Offline, on the cube itself (ESP-SR): say **"Hi ESP"**, wait for the beep and the YES? screen, then one
command in English: *start timer* (25 min), *five minutes*, *fifteen minutes*, *forty five minutes*, *stop timer*,
*pause timer*, *resume timer*, *show weather*, *volume up*, *volume down*, *brighter*, *darker*, *show me a meme*,
*roll the dice*, *magic ball*.
`voice` on the console prints the state and the phrase list, `voice off` / `voice on` switches it. It needs the
INMP441 microphone; without one the recogniser runs but hears silence. English only, the wake phrase is fixed.

**Console.** Native USB serial, 115200, newline-terminated; `help` lists the commands. The web console box runs
the same commands.

## Repository layout

The hardware lives outside this repository: KiCad 10 project of the main board in
`D:\GitHub\SSSoft_Projects\Kvadrat\Kvadrat 2.0\` (`Kvadrat_2.0.kicad_sch`, `Kvadrat_2.0.kicad_pcb`).

| Path | What |
|---|---|
| `ARCHITECTURE.md` | Firmware design: modules, tasks, meme engine and file format, roadmap |
| `firmware/cubitch/` | **The main firmware**: Pomodoro by flipping, weather, sound, memes from eMMC, web upload |
| `tools/claude-hooks/` | Claude Code hook scripts (PowerShell, sh) and example settings: session status on the cube |
| `tools/gen_font.py` | Generates the Latin + Cyrillic screen fonts (`firmware/cubitch/FontU.h`) |
| `tools/cubitch_tool.py` | Converts video / GIF to `.cba` and audio to phrase WAVs, uploads them to the cube over Wi-Fi |
| `media_src/` | Source videos and GIFs for memes (gitignored) |
| `voice_src/` | Source recordings for voice phrases (gitignored) |
| `firmware/hello_s3/` | Minimal sanity check: prints chip, flash and PSRAM size every second |
| `firmware/flashtest/` | SPI flash erase/write/verify/speed (upper 4 MB) + non-destructive eMMC test with backup/restore |
| `firmware/emmc_test/` | eMMC bring-up: init + R/W check + speed in every bus width / clock (non-destructive) |
| `firmware/emmc_stress/` | eMMC stress menu: speed table, 256 MB verify, random R/W, bus matrix, surface scan, soak |
| `firmware/kvadrat_display/` | GC9A01 display + read-only FAT32 animation player from eMMC (board 1 wiring, see below) |

Display datasheet of the panel actually used (bare 12-pin GC9A01): `Datasheets/Display/`. The ER-TFT1.28-3
(15-pin, with touch) datasheet in `D:\SSSWork\Koteach\koteach-pcb\Cat body v2.1\Datasheets\ER-TFT1.28-3\` is a different module.

## Board

| Ref | Part | Function |
|---|---|---|
| U1 | ESP32-S3-WROOM-1-N8R8 | MCU: 8 MB quad SPI flash (GigaDevice), 8 MB **octal** PSRAM |
| U2 | KLM8G1GETF-B041 | eMMC 8 GB (7.82 GB user area), 8-bit bus, VCCQ = 3.3 V |
| U3 | USBLC6-2SC6 | ESD protection on USB D+/D− |
| U4 | AMS1117CD-3.3 | 5 V → 3.3 V LDO |
| Q1 | AO3401A | P-MOSFET high-side switch for the display 3.3 V (gate = IO12) |
| P1 | TYPE-C-31-M-12 | USB-C: power + native USB-Serial/JTAG |
| D1/D2/D3 | LEDs | red / green / blue on IO1 / IO2 / IO3 (IO1 and IO2 are taken by the display, only blue is left) |
| SW1 / SW2 | push buttons | Reset (EN) / user button (IO38) |
| J1 | FFC 20 pin 0.5 mm | to the head board (display, audio, I2C) |
| J2 | 4 pin | UART2 |
| J4 | IDC 2x5 1.27 mm SMD | external JTAG (spare GPIO header) |
| J11 | IDC 2x3 1.27 mm SMD | programming: EN / IO0 / UART0 |

Not on the main board: accelerometer, microphone, amplifier. They are wired as modules (below).

## ESP32-S3 pin map

From the netlist of `Kvadrat\Kvadrat 2.0\Kvadrat_2.0.kicad_sch` (checked against the `.kicad_pcb` pad nets, 2026-11-28).

| GPIO | Module pin | Net | Used for | Notes |
|---|---|---|---|---|
| IO0 | 27 | Boot | BOOT strap, J11.6; **display D/C** | hand-wired; fine as an output after boot |
| IO1 | 39 | – | **display CLK** (LED D1 red) | hand-wired |
| IO2 | 38 | – | **display backlight** (LED D2 green) | gate of the backlight MOSFET, PWM |
| IO3 | 15 | – | LED D3 blue | strap (JTAG source), harmless |
| IO4 | 4 | Display_RES | display reset | J1.8 |
| IO5 | 5 | EMMC_D6 | eMMC | |
| IO6 | 6 | EMMC_CLK | eMMC | |
| IO7 | 7 | EMMC_D0 | eMMC | |
| IO8 | 12 | EMMC_D1 | eMMC | |
| IO9 | 17 | EMMC_D2 | eMMC | |
| IO10 | 18 | EMMC_D3 | eMMC | |
| IO11 | 19 | EMMC_CMD | eMMC | |
| IO12 | 20 | 3v3_disp_MC | display power (Q1 gate) | LOW = display on |
| IO13 | 21 | Display_SPI2_CS | display CS | J1.11 |
| IO14 | 22 | TX_2 | UART2 TX, J2.2 | **free**: accelerometer SDA |
| IO15 | 8 | RX_2 | UART2 RX, J2.3 | **free**: accelerometer SCL |
| IO16 | 9 | EMMC_D4 | eMMC | |
| IO17 | 10 | EMMC_D5 | eMMC | |
| IO18 | 11 | EMMC_D7 | eMMC | |
| IO19 | 13 | (unconnected in files) | USB D− | see "File mismatches" |
| IO20 | 14 | (unconnected in files) | USB D+ | see "File mismatches" |
| IO21 | 23 | Display_SPI2_MOSI | display MOSI | J1.9 |
| IO35 | 28 | Display_BLK_OUT | not used | **octal PSRAM pin**, leave unconnected |
| IO36 | 29 | Display_SPI2_DS | not used | **octal PSRAM pin**, leave unconnected |
| IO37 | 30 | Display_SPI2_CLK | not used | **octal PSRAM pin**, leave unconnected |
| IO38 | 31 | btn | user button SW2 | |
| IO39 | 32 | SLAVE_MTCK | J4.4 | **free**: I2S BCLK |
| IO40 | 33 | SLAVE_MTDO | J4.6 | **free**: I2S WS |
| IO41 | 34 | SLAVE_MTDI | J4.8 | **free**: I2S DOUT → amp |
| IO42 | 35 | SLAVE_MTMS | J4.2 | **free**: I2S DIN ← mic |
| IO43 | 37 | ESP_TX | UART0 TX, J11.3 | spare; toggles with the ROM log at boot |
| IO44 | 36 | ESP_RX | UART0 RX, J11.5 | **free**: accelerometer INT |
| IO45 | 26 | – | test point only | strap (VDD_SPI), avoid |
| IO46 | 16 | – | R12 | strap, avoid |
| IO47 | 24 | EMMC_DS | eMMC data strobe | R13 |
| IO48 | 25 | EMMC_RST | eMMC reset | R6 pull-up |

The console runs over the native USB (`CDCOnBoot=cdc`), so UART0 (IO43/IO44) and UART2 (IO14/IO15)
are free. External JTAG is not needed (USB-JTAG is built in), so IO39–IO42 are free too.

eMMC: CMD and DAT lines have no external pull-ups; firmware enables the internal ones
(`SDMMC_SLOT_FLAG_INTERNAL_PULLUP`).

## Connectors

**J1 — FFC 20 pin to the head board**

| Pin | Net | Pin | Net |
|---|---|---|---|
| 1, 2, 3 | GND | 11 | Display_SPI2_CS (IO13) |
| 4, 5 | +5V | 12 | Display_SPI2_DS (IO36) |
| 6 | 3v3_display (switched by Q1) | 13 | AUDIO_I2S_DSDIN (TP 3V9) |
| 7 | AUDIO_CE_AMPL (TP 3V15) | 14 | AUDIO_I2S_MCLK (TP 3V8) |
| 8 | Display_RES (IO4) | 15 | I2C_SDA (TP 3V7) |
| 9 | Display_SPI2_MOSI (IO21) | 16 | I2C_SCL (TP 3V6) |
| 10 | Display_SPI2_CLK (IO37) | 17 | AUDIO_I2S_SCLK (TP 3V5) |
| | | 18 | AUDIO_I2S_LRCK (TP 3V4) |
| | | 19 | AUDIO_I2S_SDOUT (TP 3V3) |
| | | 20 | Display_BLK_OUT (IO35) |

The audio and I2C nets on J1 reach **only test points**, not the ESP32 (see "File mismatches").

**J2 — UART2, 4 pin:** 1 = +3V3, 2 = IO14 (TX_2), 3 = IO15 (RX_2), 4 = GND.

**J4 — JTAG 2x5 1.27 mm:** 1 = +3V3, 2 = IO42 (MTMS), 3 = GND, 4 = IO39 (MTCK), 5 = GND,
6 = IO40 (MTDO), 7 = GND, 8 = IO41 (MTDI), 9 = GND, 10 = n.c.

**J11 — programming 2x3 1.27 mm:** 1 = EN (Reset), 2 = +3V3, 3 = TXD0 (IO43), 4 = GND,
5 = RXD0 (IO44), 6 = IO0 (Boot).

## Proposed wiring of the modules

Amplifier and microphone are the same MAX98357A and INMP441 modules as in
`D:\GitHub\SSSoft_Projects\Home_alarm_ESP32-S3\` (proven there: `AudioI2S.h/.cpp`, `AudioTest`,
`WifiSpeaker`). One I2S port in full duplex, shared BCLK / WS, 32-bit stereo slots.

| Signal | ESP32 | Connector | MAX98357A | INMP441 |
|---|---|---|---|---|
| BCLK | IO39 | J4.4 | BCLK | SCK |
| WS / LRCLK | IO40 | J4.6 | LRC | WS |
| DOUT | IO41 | J4.8 | DIN | – |
| DIN | IO42 | J4.2 | – | SD |
| 3.3 V | – | J4.1 | – | VDD |
| 5 V | – | J1.4/5 or USB VBUS | VIN | – |
| GND | – | J4.3/5/7/9 | GND | GND, L/R (left slot) |
| SD_MODE | – | – | leave open (module pull-up = on) | – |

Accelerometer: **GY-521 module (MPU6050)**, I2C address 0x68:

| GY-521 pin | Goes to | Notes |
|---|---|---|
| VCC | +3V3, J2.1 | the module has its own 3.3 V regulator and I2C pull-ups |
| GND | GND, J2.4 | |
| SCL | IO15, J2.3 | |
| SDA | IO14, J2.2 | |
| AD0 | GND | selects address 0x68 (the module pulls it low already; tie it for certainty) |
| INT | IO44, J11.5 | optional: the firmware polls at 20 Hz today; the wire is for wake-on-motion later |
| XDA, XCL | not connected | auxiliary I2C master, unused |

Mount the module flat against one face of the cube, edges parallel to the cube's edges, so each chip axis points
straight through a face. Which face and which way round does not matter, the mounting is learned by a two-step
wizard that can be repeated any time (after the module moves, or once the cube is in its case):

1. Press **Calibrate** in the Faces block of the web page (or type `calibrate` on the console).
2. The screen says SCREEN UP: lay the cube flat with the display facing the ceiling and hold it still.
3. An arrow appears: stand the cube on a side so that the arrow points at the ceiling, hold still.

The cube beeps and shows CALIBRATED; the axis map and the rotation of every side are stored. If the picture is
upside down on two opposite sides afterwards, press **Swap upside-down sides** (`rotswap`). For manual tuning:
`imu` shows the raw vector, `axis a b c` maps chip axes to cube axes (+Z = out of the display), `rot <face> <0..3>`
sets one side's rotation.

The firmware probes the bus and also recognises LIS3DH / LIS2DH12, QMI8658, LSM6DS3 and ADXL345. Spare pins after
that: IO43 (J11.3) and IO3 (blue LED).

## Display wiring (bare 12-pin panel)

The panel is a bare 1.28" IPS GC9A01, 240x240, 3.3 V, 4-wire SPI, with a 12-pin 0.7 mm solder FPC
(`Datasheets/Display/`). FPC pinout from the datasheet: 1 GND, 2 LEDK, 3 LEDA, 4 VDD, 5 GND, 6 GND, 7 D/C,
8 CS, 9 SCL, 10 SDA, 11 RESET, 12 GND.

It is wired by hand straight to the main board, and **not** to the native display nets for CLK, D/C and
backlight, because those sit on PSRAM pins:

| FPC pin | Signal | Solder to |
|---|---|---|
| 1, 5, 6, 12 | GND | GND (TP 3V42) |
| 2 | LEDK | drain of a low-side N-MOSFET (source to GND); gate ← IO2 (TP 3V43) through 100 Ω, 100 kΩ from gate to GND |
| 3 | LEDA | +5 V through 100 Ω (preferred), or 3.3 V through 10–15 Ω |
| 4 | VDD | 3v3_display (TP3), switched by IO12 (LOW = on) |
| 7 | D/C | IO0 (TP 3V36 / J11.6) |
| 8 | CS | IO13 (TP 3V11) |
| 9 | SCL | IO1 (TP 3V45) |
| 10 | SDA | IO21 (TP 3V13) |
| 11 | RESET | IO4 (TP 3V14) |

Backlight resistor: the datasheet gives 20 mA for the two-chip white LED and no forward voltage; the values
assume about 3 V. From 5 V the current barely depends on that (100 Ω → about 20 mA); from 3.3 V only 0.2–0.3 V
is left across the resistor, so the current varies a lot from panel to panel.

IO35–IO37 stay unconnected, so PSRAM can be enabled. Backlight polarity is a firmware setting (`blpol 0` = HIGH is on,
for the MOSFET; `blpol 1` = LOW is on, for LEDK straight on the pin). Without PSRAM the firmware also drives IO35,
so a backlight left on Display_BLK_OUT still works.

## Known problems

### Display on octal-PSRAM pins (IO35–IO37)

On the N8R8 module GPIO35/36/37 belong to the in-package octal PSRAM, but the PCB routes the display
BL / D/C / CLK there. With PSRAM enabled the display cannot work, and even with PSRAM disabled CLK and
D/C did not work on board 1.

- **Board 1** (26.11.2026) is reworked: CLK cut from IO37 and wired to IO1, D/C cut from IO36 and wired to IO0.
  BL stays on IO35 (active high through the head board). `firmware/kvadrat_display` is written for this wiring
  and is built with `PSRAM=disabled`.
- **Board 2** (28.11.2026): the bare panel is hand-wired as in "Display wiring" above: D/C on IO0, CLK on IO1,
  backlight MOSFET on IO2. Nothing is connected to IO35–IO37.

**For the next board revision:**

- Never route anything to IO33–IO37 on an R8 (octal PSRAM) module; mark them no-connect in the schematic.
- Give the display its own free pins instead of IO0 / IO1 / IO2 (IO0 is a boot strap, IO1 / IO2 cost two LEDs).
  With audio moved to the J1 nets, IO39–IO42 are a good home for CLK / D/C / backlight.
- Put the backlight driver on the board: low-side N-MOSFET with a gate pull-down, LED anode from 5 V through a
  resistor sized for the panel, and match the FPC connector to the 12-pin 0.7 mm panel.
- Connect the J1 audio and I2C nets to real GPIOs, and USB D+/D− to IO20/IO19 in the files (see below).
- Add 10 kΩ pull-ups on eMMC CMD and DAT0–DAT7; today only the weak internal ones are used.

### File mismatches

- **USB:** in both the schematic and the PCB, USB D+/D− stop at U3 (USBLC6) and IO19/IO20 are marked
  unconnected, yet board 2 enumerates as USB-Serial/JTAG (303A:1001). Either the files are older than
  the manufactured board or the board has a rework. Check and update the files.
- **Audio / I2C on J1:** AUDIO_I2S_*, AUDIO_CE_AMPL and I2C_SDA/SCL go only to J1 and test points,
  not to the ESP32. To use audio or I2C on the head board, wire the test points to the free GPIOs above.

### eMMC 4-bit mode

1-bit and 8-bit work; 4-bit fails with CRC errors on data reads, while 8-bit (which uses the same
DAT0–DAT3 plus four more lines) is clean, so the wiring is fine and the cause is most likely the
driver. Use 8-bit.

## Bring-up results (board 2, 2026-11-28)

- Boot loop `invalid header: 0xffffffff` + `TG0WDT_SYS_RST` was a blank SPI flash, not a fault.
- Chip: ESP32-S3 (QFN56) rev v0.2, 8 MB PSRAM, 40 MHz crystal.
- SPI flash (GD, 8 MB): erase / write / verify of 4 MB passed; read 12.1 MB/s, write 0.43 MB/s.
- eMMC (8GTF4R, 7.82 GB, blank): 8-bit 40 MHz, 256 MB sequential verify + 800 random ops, no errors.
  64 KB blocks: write 22.4 MB/s, read 32.8 MB/s; 512 B blocks: write 0.9 MB/s.
- `firmware/cubitch` 0.1.0: eMMC formatted as FAT (7.82 GB free) and mounted in 8-bit mode; joined the home
  Wi-Fi; weather and NTP time received; web page, status API, timer control and a meme upload / list / play
  checked over the LAN with HTTP requests.
- Not yet seen working: the picture on the display, sound output, microphone, accelerometer.

## Build and flash

Arduino core esp32 3.3.8 (arduino-cli is bundled with Arduino IDE 2). The board shows up as a USB
serial port (native USB-Serial/JTAG); no BOOT button is needed for flashing.

Main firmware (libraries: Adafruit GC9A01A, Adafruit GFX, Adafruit BusIO):

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB,PSRAM=opi,FlashMode=qio firmware/cubitch
```

```bash
arduino-cli upload --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB,PSRAM=opi,FlashMode=qio -p COM21 firmware/cubitch
```

PSRAM is enabled (8 MB, checked on board 2 on 2026-11-28).

The sketch has its own partition table (`firmware/cubitch/partitions.csv`): one 4.6 MB application slot and a
3.25 MB `model` partition for the ESP-SR voice models. The firmware is about 2.4 MB. There is no second slot, so
**the firmware is updated over USB only**.

Flashing a board for the first time, or after the partition table changed (`srmodels.bin` is copied into the
build folder by the build itself):

```bash
esptool --chip esp32s3 -p COM21 write-flash 0x8000 cubitch.ino.partitions.bin 0x10000 cubitch.ino.bin 0x4B0000 srmodels.bin
```

A blank module also needs `0x0 cubitch.ino.bootloader.bin`. After that, updates need only the application:
`write-flash 0x10000 cubitch.ino.bin`. Do not flash `*.merged.bin` on a configured cube: it covers the whole
flash and wipes the stored settings (Wi-Fi, faces, counters).

Test sketches build the same way without `PartitionScheme`, with `PSRAM=opi`
(`kvadrat_display` needs `PSRAM=disabled`), for example:

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PSRAM=opi,FlashMode=qio firmware/emmc_stress
```

`flashtest` and `hello_s3` print with `\n` only; the other sketches use `\r\n`.
