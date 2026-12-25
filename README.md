# Cubitch

<img src="docs/images/cube.png" align="right" width="230" alt="Cubitch: a rounded cube, orange top half with the round display, blue bottom half">

A desk cube with a round 240×240 screen, built on the **Kvadrat 2.0** board (ESP32-S3, 8 GB eMMC). The face that
looks up decides what it does:

- **Claude Code status**: is the session working, waiting for you, done or broken
- **Weather and clock**, from Open-Meteo, no API key
- **Pomodoro**: lay the cube on a side and that side's timer starts
- **Focus routine**: long breaks, a task line, statistics and streaks, do-not-disturb when the screen is down
- **Tamagotchi**: the pixel creature grows with your focus timers
- **Magic 8 Ball** when you shake it, **dice** when you roll it
- **Memes** from the eMMC on events, **offline voice commands**, a web page for everything else

| Do this | The cube |
|---|---|
| Display up | weather and clock; stops the timer |
| Lay it on a side | starts that side's timer (25 / 5 / 15 / 45 min by default) |
| Display down | sleeps; 8–20 h it means "in focus" (do not disturb) |
| Shake | Magic 8 Ball |
| Roll over 3+ faces or toss | dice, 1–6 (never starts a timer) |
| Short press of the button | whichever applies first: close the device screen, silence Claude reminders, pause / resume the timer, stop the alarm, give the pet a cookie, open the pet |
| Hold the button 0.7 s | device status screen |
| Paperclip into the small hole | reset (settings stay) |

<br clear="right">

## Claude Code on the cube

![Claude screen: WORKING, NEEDS YOU, DONE, ERROR, each with the pixel creature](docs/images/claude_states.png)

| Screen | When | Signal |
|---|---|---|
| **WORKING**, cyan arc running round the ring, tool name | a prompt was sent, tools are running | – |
| **NEEDS YOU**, orange ring blinking | Claude asks for permission or input | sound at once and every 30 s for 10 min, blue LED blinks |
| **DONE**, green ring, the last line of the answer | the turn is finished | sound |
| **ERROR**, red ring | the turn ended with an API error | sound |

![Several sessions: dots on top, two more sessions listed under the main one](docs/images/claude_multi.png)

**Several sessions.** One dot per session on top, coloured by state; the session that needs you most fills the
screen, up to two more are listed under it with their state and time. NEEDS YOU, ERROR and a fresh DONE take the
screen even from a running timer (it keeps counting); WORKING only replaces the idle weather screen. A short press
of the button silences the reminders.

**Project names** are found by the hook script: the repository name of the git remote `origin` (so every worktree
shows the real project), else the folder of the main worktree, else the session's folder. `CUBITCH_PROJECT`
overrides it. *Hide projects* and *Rename* in the Claude Code block of the web page (or `claude ignore a,b` and
`claude alias a=Name`) hide a project or show it under another name.

### Connect Claude Code

<img src="docs/images/web_claude.png" align="right" width="380" alt="Claude Code block of the web page: sessions, Hide projects, Rename, ready hook block">

1. Take the token from the Claude Code block of the cube's web page (or `claude` on the console).
2. Create `tools/claude-hooks/cubitch-hook.conf` (gitignored):
   ```
   url=http://192.168.1.21
   token=<the token>
   ```
3. Install the hooks:
   `python tools/claude-hooks/install.py` for every project on this PC, or `--project DIR` for one.
   It backs up `settings.json`, keeps other hooks and settings, and `--remove` takes ours out again.
4. Start a **new** Claude Code session; `/hooks` lists what is active.

No checkout at hand? *Select for copying* on the web page gives a ready `"hooks"` block that calls `curl` with
this cube's address and token; an unreachable cube then shows up as hook errors in the session.

The hooks run in the background, wait at most 2 s and always exit 0, so a cube that is off never slows Claude
Code down. The token only keeps other devices on the LAN from faking events; the connection is plain HTTP.
The cube keeps only the event name, session id, project, tool name and the notification / last message text.
New owner: set a new token with `claude token <t>`, then `claude clear` to forget old sessions.

<br clear="right">

### Cloud sessions (claude.ai/code, other computers)

A cloud session cannot reach the cube on the home network, so its events go through a secret
[ntfy.sh](https://ntfy.sh) channel: the hook in the repository's `.claude/settings.json` posts each event there
(`tools/claude-hooks/cubitch_cloud_hook.py`), and the voice bridge on the home PC reads the channel and passes the
events on to the cube (`cubitch_cloud_relay.py`). They show up as *<project> (cloud)*.

1. The channel address is the `ntfy=` line in `tools/claude-hooks/cubitch-hook.conf` (gitignored); make one up with a
   long random name if there is none: `ntfy=https://ntfy.sh/cubitch-<32 random hex characters>`. Restart the voice
   bridge (`python tools/voice-bridge/autostart.py --restart`, or log off and on).
2. In the cloud environment's settings on claude.ai/code, add the environment variable
   `CUBITCH_NTFY=<the same address>`, and allow the domain `ntfy.sh` in its network access.
3. The repository needs the hook: Cubitch has it. For another repository copy `.claude/settings.json` and
   `tools/claude-hooks/cubitch_cloud_hook.py` into it (the script path in the settings is relative to the repo).

Sent per event, nothing else: event name, a short session id, project, tool name, notification type and up to 90
characters of the notification or of the last answer. No code, commands or file contents. Anyone who knows the
channel address can read these, so keep it as secret as the cube's token. Locally the hook does nothing
(`CUBITCH_NTFY` is not set there); local sessions keep reporting directly. Events sent while the PC is off are
lost, and a cloud session's permission prompts cannot be answered from the cube.

## Setup

<img src="docs/images/web_wifi.png" align="right" width="260" alt="Wi-Fi block of the web page in setup mode">

**Wi-Fi.** With no network stored, or when the stored one cannot be joined for 20 s, the cube opens the open
access point **Cubitch-Setup**. Join it from a phone: the page opens as a captive portal (or go to
`http://192.168.4.1/`). Enter the home network in the Wi-Fi block; the access point closes once the cube is
online. On the USB console: `wifi <ssid> <password>`.

**Web page.** `http://<cube IP>/`. Hold the button for 0.7 s to see the IP on the screen; `status` on the console
prints it too. `http://cubitch.local/` works where `.local` names resolve (not through Moldtelecom's DNS on
Windows). Timer, weather location, minutes and screen rotation per face, volume and brightness, memes, Magic 8
Ball answers, Wi-Fi and a console box; the corner mirrors the cube's screen. No password: home LAN only.

<br clear="right">

![Device status screen: IP, network, uptime and reset reason, memory, eMMC, chip temperature; gauges for Wi-Fi, RAM, eMMC](docs/images/device.png)

**Device status** (long press, or `device`): address, network and signal, uptime and the reason of the last reset,
free memory, eMMC, chip temperature, IMU and voice. The ring gauges: left Wi-Fi signal, right free RAM, bottom free
eMMC. `bootlog` prints the last starts from `/emmc/boot.log` with a crash backtrace if there was one.

**Accelerometer mounting** is learned, not configured: *Calibrate* in the Faces block (or `calibrate`), lay the
cube display up, then on a side with the arrow pointing up. *Swap upside-down sides* (`rotswap`) fixes two
opposite sides shown upside down.

## Timer and weather

![Weather and clock, timer running (FOCUS), timer paused](docs/images/timer_weather.png)

Each side has its own minutes (Faces block on the page, `min <face> <minutes>`, 0 = no timer). A short press pauses
and resumes; at the end an alarm plays until the button is pressed. The Timer block starts any length without
flipping.

**Focus routine.** Up to 10 minutes is a break, longer is focus. After every 4 focus timers the next break is the
long one (15 min, 30 with `preset 50`); dots under the clock count the cycle. Breaks remind you to drink water and
stretch. `task <text>` shows what you work on under the clock and logs it with each finished focus timer.

**Do not disturb.** Between 8 and 20 h (`focus hours 8 20`) screen-down means "in focus": Claude sounds and memes
are muted, and with `focus dnd timer` a silent focus timer runs. The cube can post the status to Slack, Telegram
or any webhook (`focus notify all|dnd|off`, `focus test`).

**Statistics.** The **Focus & pet** page (`http://<cube IP>/focus`) shows today, the week, the day streak, a 14-day
chart, a 12-week calendar and the week's tasks; `stats` on the console prints the same. Weather comes from Open-Meteo every 15 min, the clock from NTP in the time zone of the location
(default Chisinau 47.01, 28.86; change it on the page or with `loc <lat> <lon>`).

## Tamagotchi

![The pet: egg and growth stages, moods (hungry, tired, sad, asleep, eating, happy) and hats](docs/images/pet.png)

The pixel creature from the Claude screen lives on the cube. It hatches with the first focus timer and grows
(baby, kid, adult, sage). A focus timer feeds it, a break cheers it up, a finished Claude Code task brings a cookie.
Days in a row unlock hats (bow, cap, party hat, top hat, crown). A short press on the idle screen opens it; there,
**shake** = pat, **button** = cookie. A hungry, sad or tired pet peeks out by itself. Console: `pet`, `pet name <name>`.
Previews: `tools/pet_preview`.

## Magic 8 Ball, dice, memes, voice

![Magic 8 Ball triangle floating up](docs/images/ball_anim.png)
![Magic 8 Ball answers in Russian and two dice faces](docs/images/ball_dice.png)

**Magic 8 Ball.** Shake: a triangle floats up with one of the 20 classic answers, Russian or English. Edit the
language and the list in the Magic 8 Ball block (one per line; `+` yes, `?` maybe, `-` no).
**Dice.** Roll the cube across the table (three or more faces within 2.5 s, then rest) or toss it.
`tune` shows and changes the gesture thresholds (`tune shake_g 0.9`, `tune roll_faces 4`).

**Memes.** Animations on the eMMC, one folder per event (`/emmc/memes/<event>/*.cba`); a random file of the folder
plays. In the Memes block pick a GIF, picture or video from the phone: the browser crops, converts and uploads
it. Or from a PC (ffmpeg needed):

```bash
python tools/cubitch_tool.py --board 192.168.1.21 add media_src/officer.mp4 --event timer_peek --start 12 --dur 4
```

Events: `boot`, `wake`, `timer_start`, `break_start`, `timer_pause`, `timer_peek`, `timer_done`, `claude_waiting`,
`claude_done`, `claude_error`, `voice_wake`, `voice_meme`, `8ball_yes` / `_maybe` / `_no`, `dice_1` … `dice_6`. Details: [ARCHITECTURE.md](ARCHITECTURE.md).

**Voice** (offline, ESP-SR, needs the INMP441 mic): say **"Hi ESP"**, wait for the beep and YES?, then one command:
*start timer*, *five / fifteen / forty five minutes*, *stop / pause / resume timer*, *show weather*,
*volume up / down*, *brighter*, *darker*, *show me a meme*, *roll the dice*, *magic ball*. `voice off` / `voice on`.

**Console.** Native USB serial at 115200, or the console box on the page; `help` lists the commands.

## Voice phrases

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

### Talk to Claude, answer NEEDS YOU by voice

Run the voice bridge on the PC (`tools/voice-bridge`, [setup](tools/voice-bridge/README.md)). Then "Hi ESP",
"ask Claude" and a question, and the cube answers aloud; hold the button after the reply to go on. On a NEEDS YOU
screen the cube reads the request out: hold the button, say "да" or "нет", release. Risky commands are never offered
for a voice answer, and without an answer the usual dialog appears on the PC.

## New Year intro and demo mode

`xmas` plays the New Year intro (a tree with a greeting); `xmas left <n>` plays it on the next n power-ons,
`xmas text <line1>|<line2>` sets the greeting. `demo` walks through the cube's screens by itself until the button,
a flip or a shake stops it; `demo idle <min>` starts it after that many idle minutes, `demo intro on|off` after the
intro. Previews: `tools/xmas_preview`.

## Repository

| Path | What |
|---|---|
| `firmware/cubitch/` | **The main firmware** |
| `tools/claude-hooks/` | Claude Code hook scripts (PowerShell, sh), `install.py`, example settings |
| `tools/voice-bridge/` | Voice bridge on the PC: Whisper, Claude, speech; permission prompts answered by voice |
| `tools/cubitch_tool.py` | Converts video / GIF to `.cba` and audio to phrase WAVs, uploads them over Wi-Fi |
| `tools/gen_font.py` | Generates the Latin + Cyrillic screen fonts (`firmware/cubitch/FontU.h`) |
| `enclosure/` | Rounded-cube case: FreeCAD model, STL, renders |
| `ARCHITECTURE.md` | Firmware design: modules, tasks, meme engine and file format, roadmap |
| `docs/HARDWARE.md` | Board, pin map, connectors, module and display wiring, known problems, bring-up results |
| `docs/UI_MAP.md` | What each action (button, flips, shake, Claude hooks, timers) shows on the screen and where to change it (in Russian) |
| [`firmware/display_test/`](firmware/display_test/README.md) | Display test for the square ST7789 and the round GC9A01A panel, with youtone and holiday scenes |
| `firmware/hello_s3/`, `flashtest/`, `emmc_test/`, `emmc_stress/`, `kvadrat_display/` | Bring-up and test sketches |
| `media_src/` | Source videos and GIFs for memes (gitignored) |
| `voice_src/` | Source recordings for voice phrases (gitignored) |

The KiCad 10 project of the board lives outside this repository, in
`D:\GitHub\SSSoft_Projects\Kvadrat\Kvadrat 2.0\`.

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
