# Cubitch firmware architecture

Desk cube on the Kvadrat 2.0 board (pin map and hardware notes: [README.md](README.md)).
Weather station + Pomodoro timer started by flipping the cube, meme animations from the eMMC,
I2S sound, voice commands later. Firmware: `firmware/cubitch/` (Arduino core esp32 3.3.x).

## What the cube does

| Display points | Meaning |
|---|---|
| up | weather station and clock (idle) |
| down | sleep: backlight off, timer cancelled |
| each of the 4 sides | starts that side's timer: 25 / 5 / 15 / 45 min by default, text rotated upright |

- Timer runs → progress ring + mm:ss; the button (IO38) pauses / resumes.
- Timer ends → melody (repeats every 10 s for a minute), DONE screen, lifetime counter in NVS. Any flip clears it.
- While a timer runs the "watcher" meme (`timer_peek`) slides up from the bottom edge: first after
  20–40 s, then every 2–6 min.
- Weather: Open-Meteo (no key), every 15 min; time from NTP with the time zone Open-Meteo reports.

## Modules

All modules are header-only classes next to `cubitch.ino`; only the sketch knows about all of them.

| File | Role | Depends on |
|---|---|---|
| `Config.h` | pins, timing constants, `Face` enum | – |
| `Settings.h` | NVS: Wi-Fi, location, volume, brightness, minutes and rotation per face, axis map, counter | Preferences |
| `Imu.h` | `Imu`: probes I2C and drives LIS3DH / MPU6050 / QMI8658 / LSM6DS3 / ADXL345. `Orientation`: g-vector → debounced face | Wire |
| `Pomodoro.h` | pure state machine IDLE / RUNNING / PAUSED / DONE, no I/O | – |
| `Sound.h` | I2S full duplex (MAX98357A + INMP441), note queue played by a task, mic level meter | ESP_I2S |
| `Weather.h` | Wi-Fi + Open-Meteo + NTP in a task; the UI takes a mutex-protected snapshot | WiFi, HTTPClient |
| `Ui.h` | screens (weather, timer, done, sleep, message), direct drawing with small caches | Adafruit_GC9A01A |
| `Memes.h` | eMMC FAT mount (8-bit, ESP-IDF) and the `.cba` animation player | esp_vfs_fat, sdmmc |
| `Web.h` | HTTP: page, status JSON, console commands, memes, screen mirror, OTA, mDNS `cubitch.local` | WebServer |
| `Claude.h` | Claude Code sessions from hook events: states, priorities, reminders (no I/O) | – |
| `EightBall.h` | Magic 8 Ball answers: built-in lists, files on the eMMC, random pick | – |
| `Festive.h` | New Year intro: Christmas tree scene (any `Adafruit_GFX`) and Jingle Bells as a note list | Adafruit_GFX, FontU |
| `Demo.h` | demo mode: scene order, durations, captions (no I/O) | – |
| `FontU.h` | generated Latin + Cyrillic bitmap fonts (two sizes) for UTF-8 text | – |
| `Voice.h` | offline voice: wake word "Hi ESP" + English commands, events polled by the app | ESP_SR |
| `Stats.h` | pomodoros per local day and the per-timer task log on the eMMC; streaks, week, JSON | – |
| `Focus.h` | timer kinds (focus / break / long break after N), task, break reminders, screen-down DND, Slack / Telegram / webhook posts from a task (NVS "focus") | HTTPClient |
| `Pet.h` | tamagotchi: state in NVS "pet", hunger / joy / experience, moods, hats; `PetArt::draw` uses plain GFX primitives | – |
| `FocusPage.h` | `/focus` page and `/api/focus` JSON, hooked into `Web` through `web.extra` | WebServer |
| `Talk.h` | talking to Claude: push-to-talk recording into PSRAM, upload to the PC voice bridge, reply download and playback, in a task of its own | HTTPClient, Sound |
| `cubitch.ino` | the app: wiring events to modules, serial console | all |

```
 IMU ──► Orientation ──► onFace() ──► Pomodoro ──► Ui (timer / done)
 button ─────────────────────┘           │
 console ("face N" simulates a flip)     ├──► Sound (notes)
 Weather task ──► snapshot ──► Ui        └──► Memes (event → animation) ──► display
 Web ──► files on eMMC ──► Memes
```

### Tasks

| Task | Core | Does |
|---|---|---|
| Arduino `loop` | 1 | console, IMU poll (20 Hz), button, timer, meme frames, rendering (10 Hz), HTTP server |
| `sound` | 1 | synthesises queued notes, writes I2S |
| `weather` | 0 | Wi-Fi connection, HTTP fetch, NTP |
| `talk` | 0 | recording, upload to the voice bridge, reply download (`Talk.h`) |

The loop never blocks longer than one meme frame (~30 ms) or one HTTP request.

### Faces and mounting

The accelerometer is a GY-521 (MPU6050). `Imu::begin()` finds the chip by its ID register; with none
found the cube runs simulated (`face 0..5` on the console). Readings are low-passed twice (the chip's 20 Hz
filter and a software average), then `Orientation` needs one axis above 0.75 g for 0.7 s.

Mounting is learned by the `calibrate` wizard (two poses: screen up, then an on-screen arrow up). The first pose
gives the chip axis that is the display normal (Z), the second the axis that is "up" at rotation 0 (X); Y = Z × X.
That fills `axisMap` and the per-face rotation table. `rotswap` swaps the two sideways rotations if the panel's
rotation direction is the other way round. Manual: `imu`, `axis a b c`, `rot <face> <0..3>`, `min <face> <minutes>`.
Everything is stored in NVS.

## Memes

The eMMC is one FAT volume at `/emmc` (formatted automatically when blank). Animations:

```
/emmc/memes/<event>/<any name>.cba
```

One file of the event's folder is picked at random, so adding a meme is dropping a file.

| Event | When | Style |
|---|---|---|
| `boot` | power on | full screen |
| `timer_start` | a timer longer than 10 min starts | full screen |
| `break_start` | a timer of 10 min or less starts | full screen |
| `timer_peek` | periodically while a timer runs | **pop-up** from the bottom edge |
| `timer_pause` | paused with the button | pop-up |
| `timer_done` | timer finished | full screen |
| `wake` | flipped up from "display down" | full screen |
| `weather_clear` / `_cloudy` / `_fog` / `_rain` / `_snow` / `_storm` | the kind of weather changed | full screen |

`.cba` format: 16-byte header (`"CBA1"`, u16 width, u16 height, u16 frames, u16 ms per frame, u32 0, little-endian)
then raw RGB565 big-endian frames. Frames are streamed from the file to the display in 32-row strips,
so no frame buffer is needed. A frame smaller than 240×240 is centred (pop-ups sit on the bottom edge).
240×240 = 115 KB per frame; 4 s at 12 fps ≈ 5.5 MB, the 7.8 GB eMMC holds over a thousand of those.

### Getting media onto the cube

Put source files (mp4, gif, webm…) into `media_src/` (gitignored), then:

```bash
python tools/cubitch_tool.py add media_src/officer.mp4 --event timer_peek --start 12 --dur 4
```

The tool cuts, crops to a square, scales, converts with ffmpeg (`pip install imageio-ffmpeg` if ffmpeg is
not installed) and uploads over Wi-Fi. `--size 180` makes a smaller pop-up, `--crop w:h:x:y` picks the area,
`list` / `play <event>` / `delete <event> <file>` manage what is on the cube. The same is available in a
browser at `http://cubitch.local/`.

Ideas per event: `timer_peek` – Monkey Puppet side-eye, the stern officer from "4 Hours of German WW2 Officer
to help you Focus"; `timer_start` – Shia LaBeouf "Just do it"; `timer_done` – Success Kid, DiCaprio toast;
`timer_pause` – Confused Travolta; `break_start` – "This is fine"; `weather_rain` – Sad Pablo Escobar;
`weather_snow` – "Winter is coming"; `boot` – "Hello there".

## Voice phrases

Recorded clips, same idea as the memes: `/emmc/sounds/<event>/<any name>.wav`, a random file per event.
`Sound::phrase(event)` picks a file and queues its path in the same queue as the melody notes, so phrases and
notes play in order from the sound task; it returns false when the folder is empty, and every call site is
`if (!say("event")) sound.melody();`, so an event without phrases keeps its melody. `Sound::stop()` drops the
queue and cancels the clip that is playing.

Format: RIFF WAV, PCM 16-bit, mono or stereo (mixed down), 8–48 kHz, linearly resampled to the 16 kHz the I2S
port runs at (it is shared with the microphone, so the rate is fixed). Volume scales the clip as recorded;
the converters peak-normalise to −1 dBFS. The web page converts in the browser (Web Audio: decode, cut,
resample to 16 kHz mono, trim silence, normalise, 10 ms fades); `tools/cubitch_tool.py split|phrase|phrases`
does the same with ffmpeg and can cut a long recording at pauses. Upload: `POST /upload?kind=sound&event=…`,
list `GET /api/sounds`, delete `/delete?kind=sound&…`; console `say <event> [file]`, `phrases on|off` (NVS).

## Build

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=8M,PartitionScheme=default_8MB,PSRAM=opi,FlashMode=qio firmware/cubitch
```

Libraries: Adafruit GC9A01A, Adafruit GFX, Adafruit BusIO. Optional `firmware/cubitch/Secrets.h` (gitignored)
with `#define WIFI_SSID` / `WIFI_PASSWORD`; otherwise use the `wifi` console command.

**PSRAM is enabled** (`PSRAM=opi`, 8 MB): the display is wired to IO0 / IO1 / IO2 (see README, "Display wiring"),
so IO35–37 are left to the PSRAM. A build with `PSRAM=disabled` still works and then also drives the old
backlight pin IO35. Nothing uses the PSRAM yet; it is there for a frame buffer and for ESP-SR.
On a Moldtelecom line `cubitch.local` does not resolve from Windows; use the cube's IP.

## Claude Code link

`POST /api/claude` takes a Claude Code hook event as its body (the hook's own JSON) and the token in
`X-Cubitch-Token`. `ClaudeLink` keeps up to 6 sessions keyed by `session_id`:

| Event | Session state |
|---|---|
| SessionStart | idle |
| UserPromptSubmit, PreToolUse, PostToolUse, PostToolUseFailure, SubagentStop | working (tool name from `tool_name`) |
| PermissionRequest; Notification `permission_prompt`, `elicitation_dialog`, `agent_needs_input` | waiting |
| Notification `idle_prompt` | reminder |
| Stop / StopFailure | done (with `last_assistant_message`) / error |
| SessionEnd | removed |

`handle()` and `tick()` return a signal (waiting, done, error, remind); the app turns it into sound and an optional
meme. Reminders repeat every 30 s for 10 min while a session waits. Silence is handled by ageing, because
a session can end without its Stop / SessionEnd reaching the cube (a killed terminal, a `claude -p` run cut off at
exit): "thinking" between tools goes idle after 4 min without events, a running tool after 20 min, waiting after
2 h, done and error after 5 min; idle sessions are forgotten after 30 min and come back with their next event.
The installer registers SessionEnd as a blocking hook (the others are async) so that it is delivered before
Claude Code exits. The voice bridge's own `claude -p` runs (`CUBITCH_TALK`) and anything with `CUBITCH_SKIP` set
are not reported by the hook scripts.
Screen priority: waiting > error > just finished (15 s) > working > finished. Waiting, error and a fresh done
override the timer screen; working only replaces the idle weather screen. The Pomodoro state machine is never touched.

The hook scripts (`tools/claude-hooks/`) forward stdin unchanged, run as async hooks, time out after 2 s and
always exit 0. They add the project name (`?project=` or the `X-Cubitch-Project` header), taken from the git remote
`origin` so that worktrees show their repository; without it the cube falls back to the folder name in `cwd`.

**Several devices.** The same events can go to more than one device at once, for example the cube and the Koteach
cat (`firmware/koteach`; its firmware takes the same `POST /api/claude` with the same token header). In `tools/claude-hooks/cubitch-hook.conf`
repeat `url=`, each followed by that device's `token=` (a `url=` without one uses the first token):

```
url=http://192.168.1.21
token=<cube token>
url=http://192.168.1.40
token=<koteach token>
```

`CUBITCH_URL` may hold several addresses separated by spaces or commas (all with `CUBITCH_TOKEN`). The hook scripts
and the cloud relay post to all devices in parallel, so a device that is switched off does not delay the others and a
hook still ends within about 2 s. The voice bridge keeps talking to the first device only, the cube.

## Gestures

`gestureDetect()` in the sketch works on the chip's own axes at 40 Hz, so it needs no calibration:

- **shake** (Magic 8 Ball): `shake_hits` jolts of more than `shake_g` off 1 g within 1.2 s while the upper face stays;
- **roll** (dice): `roll_faces` changes of the upper face within `roll_window` ms, then rest;
- **toss** (dice): free fall (under 0.3 g) for `toss_ms`, then rest.

While any of these is going on, `Orientation` is frozen, so timers neither start nor reset; after a roll the landing
face is adopted silently. One change of face followed by rest is an ordinary flip. Thresholds are settings (`tune`).

## Voice

`Voice.h` wraps the Arduino `ESP_SR` library: WakeNet 9 ("Hi ESP"), then MultiNet 7 English for one command, then
back to the wake word (a timeout does the same). The models (`srmodels.bin`, 3.34 MB) sit in the `model` flash
partition and run from PSRAM (about 3.9 MB of it). The recogniser has three tasks of its own; its callback only
stores an event, `pollVoice()` in the main loop turns it into the same actions the console has.

Audio path: one I2S port in full duplex. TX stays 32-bit stereo for the amplifier; RX is switched to the library's
32-to-16-bit transform, so ESP-SR gets 16-bit stereo frames with the INMP441 in the left slot (`"MN"`). The `mic`
level test pauses recognition while it reads. There is no echo reference channel: the cube's own beeps are not
cancelled out of the microphone signal.

Commands (`VoiceCmd`): start 25 / 5 / 15 / 45 min, stop, pause, resume, weather, louder, quieter, brighter, darker,
meme. Meme events: `voice_wake` (pop-up instead of the YES? screen) and `voice_meme`.

Memory: ESP-SR takes about 120 KB of internal RAM. To leave room for Wi-Fi the sketch sends every allocation above
256 bytes to PSRAM (`heap_caps_malloc_extmem_enable`), keeps the meme strip buffer at 8 rows and allocates the web
buffers on demand; about 75 KB of internal RAM stays free. Flash: see the partition table next to the sketch.

Limits: English commands and a fixed wake phrase only; changing either means building models with ESP-IDF.
Recognition quality with the real microphone is not measured yet. Next: a cloud assistant as a separate module.

## Talking to Claude

The cube is a voice front end for Claude; everything heavy runs on the PC in `tools/voice-bridge/cubitch_voice.py`
(Whisper for speech, Claude Code `claude -p` or the Claude API, edge / SAPI / Piper for the voice).

```
 button held / "Hi ESP" + "ask Claude" / console "talk"
   └► Talk task: voice.pause(), read the I2S RX (left slot = INMP441) into PSRAM, 16 kHz 16-bit mono, max 15 s
        └► POST <bridge>/talk[?ask=<id>]  (WAV, X-Cubitch-Token)  ──►  {heard, reply, audio, decision}
             └► GET <bridge><audio> ──► /emmc/sounds/_talk/reply.wav ──► Sound::phrase()  (same queue as the melodies)
```

The bridge announces itself every 20 s (the cube keeps the last address in flash, so it works right after a reboot) with `{"hook_event_name":"CubitchHello","port":"8765"}` on `POST /api/claude`
(same token); the cube takes the sender's address, so there is nothing to configure on the cube.
Without the bridge seen in the last 3 minutes nothing changes: the long press opens the device screen as before.

**Button.** Short press and long press keep their meaning, with two exceptions where the long press (0.7 s) becomes
push-to-talk (beep, speak, release): a NEEDS YOU prompt that the bridge offered for a voice answer is on the screen,
or Claude has just answered aloud (25 s). While a talk is going on a short press stops it, after it a short press
closes the conversation. The wake word path stops recording by itself after ~1.2 s of quiet.

**Permission prompts.** `cubitch_permission.py` is a synchronous PermissionRequest hook. It hands the request to the
bridge on 127.0.0.1, which checks it (tool in `voice_tools`, no risky command or file, nobody at the keyboard),
speaks the question to a WAV and sends `CubitchAsk {session_id, ask_id, summary, audio}` to the cube. `ClaudeLink`
keeps `ask_id` with the session (shown as NEEDS YOU with the summary), the app plays the question after the NEEDS YOU
sound. A push-to-talk recording on that screen goes up with `ask=<id>`; the bridge transcribes it, `parse_answer()`
decides (any "no" wins, "yes" only in a short plain answer, otherwise ask again), the hook prints
`{"hookSpecificOutput":{"hookEventName":"PermissionRequest","decision":{"behavior":"allow"}}}` (or deny), and
`CubitchAskDone` clears the prompt on the cube. No decision within `ask_wait` = the hook prints nothing and Claude
Code shows its usual dialog. Only push-to-talk answers prompts, never the wake word: the person answering is at the
cube. The rules and their reasons: `tools/voice-bridge/README.md`.

Screen (`Ui::showTalk`): status word on top (Слушаю / Думаю / Claude / Разрешено / Отклонено), up to six wrapped
lines (the question being answered, what was heard, the reply), a hint at the bottom; the ring shows the mic level
while listening, a running arc while waiting for Claude, a slow pulse while speaking. Memes and phrases are held back
during a talk, and the Claude reminders do not beep into the microphone.

## New Year intro and demo mode

The cube is a present. On the first power-ons (`settings.xmasLeft`, 3 by default) it skips the boot meme and plays
the intro instead: a night sky with snow, a Christmas tree that grows up, a star, blinking garland lights on the beat,
presents, the greeting ("С Новым годом!" / "2027", or `xmas text <line1>|<line2>`) and fireworks over the last chorus,
to Jingle Bells (public domain) synthesised in `Sound`: a music-box timbre (overtones, decaying), an oom-pah bass as the
note's second voice and a sleigh-bell noise tick on beats 2 and 4 (`Sound::Note::hz2`, `timbre`). The song (about
63 s) is fed into the sound queue a few notes at a time by `pollIntro()`. After the song a recorded greeting plays if
`/emmc/sounds/new_year/` has one. One power-on is used up once the intro has run 10 s or was skipped with the button.
While it plays, flips only turn the picture (people turn a present in their hands), shakes are ignored, voice
recognition is paused and nothing else talks; the button skips to the demo.

The demo is an attract loop: weather (a sample winter day without Wi-Fi), the timer (a pretend 25 min one at 40x),
the tamagotchi in a Santa hat, Magic 8 Ball, dice, a pretend Claude Code session, voice commands, a meme from the eMMC (left out when there is none)
and the New Year scene. Each scene has a caption (title + hint, Russian or English with `lang`) composed in a strip of
its own over the bottom of the frame, so the screens and their caches are untouched. It starts after the intro
(`demo intro on|off`), from the console / web page (`demo`), or by itself after `demo idle <min>` minutes of nobody
touching the cube on the weather screen (0 = never, the default). It ends on the button, any flip (which then does
what a flip does), a shake or a roll, a voice command, a console command, or a Claude Code session that needs you.

Before giving the cube away: `xmas left 3` (the counter is used up by testing), set the greeting, and optionally
record a phrase into `new_year`. Previews on the PC without the board: `tools/xmas_preview` (GIF of the scene, WAV of
the tune, same code / same formula).

## Web interface

`Web.h` serves one embedded page (no files needed on the eMMC) at `http://cubitch.local/` or the cube's IP:
timer control, weather and location, minutes and rotation per face, volume / brightness, memes
(list, play, delete, upload), Wi-Fi, firmware update from a `.bin`, and a console box. The page polls
`/api/status` (JSON) every 2 s; every button sends a console command through `POST /api/cmd`, so the web UI
and the serial console can never drift apart.

The UI is drawn into a 240×240 RGB565 frame buffer in PSRAM (`GFXcanvas16`) and pushed to the panel as whole
frames, so nothing flickers; `/screen.bmp` serves that buffer and the page shows it as a live mirror (memes are
streamed straight to the panel and are not in it). Meme conversion also runs in the browser (`toCba()` in the
page: canvas for pictures and video frames, `ImageDecoder` for animated GIFs), producing the same `.cba` as
`tools/cubitch_tool.py`.

**Auto-rotation.** The picture follows the accelerometer: every stable face applies its screen rotation
(`faceRotation`, defaults 0° / 180° / 90° / 270° for the four sides), so text is upright whichever side is down.
The table is calibrated once after the module is mounted (`rot <face> <0..3>` or the Faces block of the page).

With no Wi-Fi configured, or when the network cannot be joined for 20 s, the cube opens the open access point
**Cubitch-Setup**; it answers every DNS name, so a phone shows the page as a captive portal (`http://192.168.4.1/`).
The access point closes once the cube is on the home network. There is no authentication: LAN use only.

## Console

`help` lists everything: `status`, `wifi`, `loc`, `weather`, `face`, `min`, `rot`, `axis`, `imu`, `pause`,
`stop`, `vol`, `bl`, `beep`, `alarm`, `mic`, `memes`, `play`, `say`, `phrases`.

## Roadmap

1. **Hardware bring-up of the new parts**: display on board 2, MAX98357A + INMP441 on J4, accelerometer on J2;
   calibrate `axis` / `rot`.
2. **PSRAM back on** (backlight to IO2): full-frame buffer, smoother UI, room for voice.
3. **Voice commands, offline (ESP-SR)**. The Arduino core ships `ESP_SR` (WakeNet wake word + MultiNet command
   list) for the ESP32-S3; it needs PSRAM, an `srmodels` partition (a custom partition table) and the INMP441.
   New module `Voice.h` feeding the same events as the console: "start timer", "stop", "pause", "weather",
   "twenty five minutes". Limits: English commands only, stock wake words ("Hi ESP", "Alexa", "Jarvis"…).
   `Sound` gives up the I2S RX channel to ESP_SR.
4. ~~Cloud assistant~~ (prototype: `Talk.h` + `tools/voice-bridge`, see "Talking to Claude"). Next: streaming the
   reply as it is spoken, a Russian wake word.
5. ~~Sound clips~~ (done: voice phrases per event, see above), OTA updates. (Statistics of finished timers: done, `Stats.h`.)

## Not verified yet

Written and compiled, checked on board 2 only through the serial console (timer logic, eMMC mount / format,
I2S start-up, I2C probe). Not yet seen working: anything on the display, sound output, microphone,
accelerometer drivers, Wi-Fi weather fetch, meme upload and playback.
