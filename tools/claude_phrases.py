#!/usr/bin/env python3
"""Spoken phrases for the Claude Code events on the cube, made with a text-to-speech voice and uploaded.

  python tools/claude_phrases.py --board 192.168.1.21            # Russian (default)
  python tools/claude_phrases.py --board 192.168.1.21 --lang en
  python tools/claude_phrases.py --board 192.168.1.21 --replace  # delete the event's old phrases first

Each event gets a few variants (the cube picks one at random); edit PHRASES below to change the words.
Needs `pip install edge-tts` (Microsoft online voices, no key) and ffmpeg (or `pip install imageio-ffmpeg`).
The cube plays them instead of its melodies; `phrases off` on the console brings the melodies back.
"""
import argparse
import asyncio
import json
import os
import subprocess
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "cubitch_tool.py")

PHRASES = {
    "ru": {
        "claude_done": ["Готово!", "Готово, можно смотреть.", "Клод закончил."],
        "claude_waiting": ["Клод ждёт тебя.", "Нужно твоё решение.", "Эй! Клод спрашивает разрешения."],
        "claude_remind": ["Клод всё ещё ждёт.", "Напоминаю: Клод ждёт ответа."],
        "claude_error": ["Ой. У Клода ошибка.", "Что-то пошло не так."],
    },
    "en": {
        "claude_done": ["Done!", "All done, take a look.", "Claude has finished."],
        "claude_waiting": ["Claude needs you.", "Your decision, please.", "Hey! Claude is asking for permission."],
        "claude_remind": ["Claude is still waiting.", "Reminder: Claude is waiting for you."],
        "claude_error": ["Oops. Claude hit an error.", "Something went wrong."],
    },
}
VOICES = {"ru": "ru-RU-SvetlanaNeural", "en": "en-US-AriaNeural"}


def speak(text, voice, path):
    """The online voice service drops a request now and then: retry a few times with a pause."""
    import time
    import edge_tts
    for attempt in range(5):
        try:
            asyncio.run(edge_tts.Communicate(text, voice).save(path))
            if os.path.getsize(path) > 1000:
                return
        except Exception as e:
            print("  tts retry %d: %s" % (attempt + 1, str(e).splitlines()[0][:80]))
        time.sleep(2 + 2 * attempt)
    raise SystemExit("text-to-speech failed for: " + text)


def run_tool(board, *args):
    r = subprocess.run([sys.executable, TOOL, "--board", board, *args], capture_output=True, text=True, encoding="utf-8")
    return (r.stdout + r.stderr).strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--board", required=True, help="cube address, e.g. 192.168.1.21")
    ap.add_argument("--lang", default="ru", choices=sorted(PHRASES))
    ap.add_argument("--voice", help="edge-tts voice name (default: %s)" % ", ".join("%s for %s" % (v, k) for k, v in VOICES.items()))
    ap.add_argument("--replace", action="store_true", help="delete the existing phrases of these events first")
    a = ap.parse_args()
    voice = a.voice or VOICES[a.lang]
    out = os.path.join(HERE, "..", "out", "claude_phrases", a.lang)
    os.makedirs(out, exist_ok=True)
    if a.replace:
        try:
            with urllib.request.urlopen("http://%s/api/sounds" % a.board, timeout=15) as r:
                listing = json.loads(r.read().decode("utf-8"))
        except Exception:
            listing = []
        for e in listing:
            if e.get("event") in PHRASES[a.lang]:
                for f in e.get("files", []):
                    print(run_tool(a.board, "unsay", e["event"], f["name"]))
    for event, texts in PHRASES[a.lang].items():
        for i, text in enumerate(texts, 1):
            mp3 = os.path.join(out, "%s_%d.mp3" % (event, i))
            if not (os.path.exists(mp3) and os.path.getsize(mp3) > 1000):  # reuse what an earlier run already made
                speak(text, voice, mp3)
            print("%-15s %-40s %s" % (event, text, run_tool(a.board, "phrase", mp3, "--event", event, "--name", "%s_%s_%d.wav" % (a.lang, event, i)).splitlines()[-1]))


if __name__ == "__main__":
    main()
