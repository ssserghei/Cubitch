# Voice bridge: talk to Claude through the cube

The cube has a microphone and a speaker but cannot run Claude, Whisper or a speech synthesiser. This small program
runs on your PC and does that part:

```
cube: hold the button, speak ──WAV──► bridge: Whisper (local) ──text──► Claude ──reply──► TTS ──WAV──► cube speaks
```

Two things it is for:

1. **Asking Claude something** without touching the PC. Say "Hi ESP", then "ask Claude", then the question
   (or *Talk to Claude* on the web page, or `talk` on the console). The cube records until you pause. After the
   reply, **hold the button** to answer back; a short press closes the conversation.
2. **Answering Claude Code's NEEDS YOU by voice.** When a session asks for permission, the cube reads the request
   out ("Claude, project Cubitch, wants to run: npm test. Allow it?"). **Hold the button**, wait for the beep, say
   **"да"** or **"нет"**, release. Claude Code goes on (or not) at once.

## Set up (Windows)

```powershell
pip install -r tools/voice-bridge/requirements.txt
python tools/voice-bridge/cubitch_voice.py --check     # cube, speech, Claude: each says ok or why not
python tools/voice-bridge/cubitch_voice.py             # leave it running
python tools/claude-hooks/install.py --voice           # only for answering permission prompts by voice
python tools/voice-bridge/autostart.py --install       # start the bridge at every logon, hidden (instead of leaving it running)
```

* **Autostart:** `autostart.py --install` puts *Cubitch voice bridge.vbs* in your Startup folder (no admin rights) and
  starts the bridge now, without a window. If the bridge stops it is started again after 10 s. `--status` shows
  whether it runs and the last lines of `bridge-console.log`; `--restart` after a `git pull` or a change in
  `voice-bridge.conf`; `--stop`, `--start`; `--remove` undoes it. Stop it before running the bridge by hand
  (only one can use port 8765).

* No microphone yet? `--say "Привет"` makes the running bridge speak on the cube, `--ask "Как дела?"` asks Claude
  first and speaks the reply: the whole output path (Claude, TTS, download, playback, screen) without recording.
* The cube's address and token come from `tools/claude-hooks/cubitch-hook.conf` (the one the status hooks use).
  Other settings: copy `voice-bridge.conf.example` to `voice-bridge.conf`.
* Windows asks whether Python may accept connections on private networks: allow it (the cube connects to port 8765).
* The cube finds the bridge by itself: the bridge says hello every 20 s, and the cube remembers its address across reboots. `claude` on the cube's console shows
  `voice bridge: http://<pc>:8765`.
* Claude: by default your Claude Code login (`claude -p`, no API key), working in `workdir` with the default
  permission mode, so in a voice question Claude can read but anything that needs approval is refused.
  `backend=api` uses the Claude API with `ANTHROPIC_API_KEY` instead.
* Whisper: `faster-whisper` downloads the model on the first question (`small` is about 500 MB, `medium` hears
  Russian better). Speech: `edge` needs internet (Microsoft's neural voices, free), `sapi` uses the voices installed in
  Windows, `piper` is offline with a downloaded voice.

## Answering permission prompts safely

A spoken "да" from the wrong person, the TV or a misheard word must not run something. So:

| Rule | How |
|---|---|
| Only someone at the cube can answer | an answer is taken only from **push-to-talk** (the button held); the wake word and the web page can ask questions but never answer a prompt |
| Only the prompt on the screen | every prompt gets a random id; an answer carries it, a stale or unknown id is refused |
| No guessing | any "нет / не / стоп / no" means **deny**; "да / разрешаю / ok / yes" means **allow** only in a short, plain answer; anything unclear ("да, но сначала…") is asked again |
| Once, never "always" | the hook answers this one call; it never adds a permission rule and never changes the command |
| Risky things stay at the PC | `rm -r`, `sudo`, force push, `git reset --hard`, `curl … \| sh`, recursive deletes, publishing, registry, shutdown, `.env`, `.ssh`, `.claude/settings*`, `.git/` and the like are never offered to the cube; nor is any tool outside `voice_tools` (MCP tools, subagents) |
| You are at the keyboard | with `only_when_away=on` (default) the cube is asked only when the PC had no keyboard / mouse input for `away_after` s |
| Falls back to the normal dialog | bridge not running, cube off, nothing said within `ask_wait` s: the hook prints nothing and Claude Code shows its usual dialog |
| A record | every voice decision (what was heard, the tool, the decision) goes to `voice-bridge.log` |
| LAN only | `/talk` and `/audio` need the cube's token; `/permission` answers only 127.0.0.1 |

**Check on the first try:** the hooks documentation does not say whether Claude Code shows its own dialog while a
PermissionRequest hook is still running. If it waits, the terminal shows nothing while the cube waits for you (up to
`ask_wait`, 45 s). That is why `only_when_away` is
on by default; lower `ask_wait` if the wait gets in the way.

## Files

| File | What |
|---|---|
| `cubitch_voice.py` | the bridge (HTTP server, Whisper, Claude, TTS, the rules above) |
| `autostart.py` | starts the bridge at Windows logon, hidden, and again when it stops |
| `cubitch_permission.py` | the PermissionRequest hook Claude Code runs; hands the prompt to the bridge |
| `voice-bridge.conf.example` | all settings with their defaults |
| `test_bridge.py` | tests without microphone, Whisper or Claude: `python tools/voice-bridge/test_bridge.py` |

Firmware side: `firmware/cubitch/Talk.h` (recording, upload, playback) and the "Talking to Claude" section of
`ARCHITECTURE.md`.
