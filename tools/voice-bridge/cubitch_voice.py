#!/usr/bin/env python3
"""Cubitch voice bridge: talk to Claude through the cube, and answer Claude Code permission prompts by voice.

The cube records while its button is held and posts the WAV here. This program turns speech into text (Whisper,
locally), asks Claude, turns the reply into speech and hands the cube a WAV to play.

    python tools/voice-bridge/cubitch_voice.py            # run the bridge (leave it running)
    python tools/voice-bridge/cubitch_voice.py --check    # test the microphone-free parts: TTS, Claude, the cube
    python tools/voice-bridge/cubitch_voice.py --say "Привет"           # the running bridge speaks on the cube
    python tools/voice-bridge/cubitch_voice.py --ask "Как дела?"        # ... asks Claude first, speaks the reply

Settings: voice-bridge.conf next to this file (see voice-bridge.conf.example). The cube's address and token are taken
from tools/claude-hooks/cubitch-hook.conf when they are not set here.

Endpoints (port 8765 by default):
  POST /talk?ask=<id>&lang=ru   WAV from the cube (X-Cubitch-Token). Without ask: a question to Claude.
                                With ask: the spoken answer to a permission prompt ("да" / "нет").
  GET  /audio/<name>.wav        the reply as 16 kHz mono WAV (X-Cubitch-Token)
  POST /permission              from cubitch_permission.py on this PC only (127.0.0.1): waits for the voice answer
  POST /say                     from this PC only: {"text": ...} speaks it on the cube, {"ask": ...} asks Claude and speaks
                                the reply (tests the sound path without a microphone; see --say / --ask)
  GET  /health                  "ok"

Permission prompts by voice: see README.md next to this file for the safety rules.
"""
import argparse
import ctypes
import datetime
import json
import os
import re
import secrets
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import urllib.request
import wave
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

VERSION = "0.1"
HERE = os.path.dirname(os.path.abspath(__file__))
# Started hidden (autostart.py), no console window may flash up for claude, ffmpeg or piper.
NO_WINDOW = {"creationflags": 0x08000000} if os.name == "nt" else {}

DEFAULTS = {
    "cube_url": "",            # http://192.168.1.21
    "token": "",               # the cube's Claude Code token
    "port": "8765",
    "language": "ru",          # what you speak: ru, en, ... ("auto" lets Whisper guess)
    # Claude
    "backend": "code",         # code = Claude Code (`claude -p`, your login, no API key); api = Claude API (ANTHROPIC_API_KEY)
    "workdir": "",             # folder the voice Claude Code session works in (default: your home folder)
    "claude": "claude",        # the Claude Code command
    "claude_tools": "WebSearch,WebFetch",  # tools the voice session may use without asking (weather, news); "" = none
    "location": "",           # where you are, e.g. "Кишинёв, Молдова" (empty: the cube's weather coordinates)
    "think_limit": "45",       # seconds Claude may take for a spoken answer (the cube waits 65 s for the whole reply)
    "model": "claude-opus-5-5",  # api backend only
    "forget_after": "600",     # seconds of silence after which a new conversation starts
    # speech recognition (faster-whisper)
    "stt_model": "small",      # tiny, base, small, medium, large-v3 (bigger = better Russian, slower)
    "stt_device": "cpu",       # cpu or cuda
    # speech synthesis
    "tts": "edge",             # edge (online, natural voices), sapi (Windows voices, offline), piper (offline)
    "tts_voice": "",           # edge: ru-RU-SvetlanaNeural / ru-RU-DmitryNeural / en-US-AriaNeural; sapi: part of a voice name
    "piper_model": "",         # piper: path to the .onnx voice
    # permission prompts
    "voice_answers": "on",     # off = never offer a prompt to the cube
    "only_when_away": "on",    # on = only when nobody touched this PC's keyboard / mouse for away_after seconds (Windows)
    "away_after": "60",
    "ask_wait": "45",          # seconds the prompt waits for a voice answer before the terminal dialog takes over
    "voice_tools": "Bash,Edit,Write,MultiEdit,NotebookEdit,Read,Glob,Grep,WebFetch,WebSearch,TodoWrite",
}

# Never answered by voice, whatever the tool: these fall through to the normal dialog on the PC.
DANGEROUS = [
    (r"\brm\s+(-[a-zA-Z]*[rRf]|--recursive|--force)", "rm -r / -f"),
    (r"\bsudo\b|\bdoas\b|\brunas\b", "runs as administrator"),
    (r"\bgit\s+push\b[^\n]*(\s-f\b|--force|--mirror|--delete|\s:\S)", "force push / delete on the remote"),
    (r"\bgit\s+(reset\s+--hard|clean\s+-[a-zA-Z]*f|checkout\s+--\s|branch\s+-D|stash\s+(drop|clear)|filter-branch|reflog\s+expire)", "throws away git work"),
    (r"\b(curl|wget|iwr|Invoke-WebRequest|irm|Invoke-RestMethod)\b[^\n]*\|\s*(sh|bash|zsh|iex|Invoke-Expression|python|powershell|pwsh)\b", "runs a downloaded script"),
    (r"\b(mkfs|diskpart|format(\.com)?\s+[a-zA-Z]:|dd\s+if=)", "disk tools"),
    (r"\bRemove-Item\b[^\n]*-Recurse|\b(del|erase)\s+[^\n]*/[sSqQ]\b|\brmdir\s+[^\n]*/[sS]\b|\brd\s+/[sS]\b", "recursive delete"),
    (r"\b(drop\s+(table|database|schema)|truncate\s+table)\b", "drops data"),
    (r"\bchmod\s+(-R\s+)?[0-7]*777\b|\bchown\s+-R\b|\bicacls\b|\btakeown\b", "changes permissions"),
    (r"\b(shutdown|reboot|halt|poweroff|Stop-Computer|Restart-Computer)\b", "turns the PC off"),
    (r"\b(npm|pnpm|yarn)\s+publish\b|\btwine\s+upload\b|\bcargo\s+publish\b|\bgh\s+release\s+create\b", "publishes"),
    (r"\b(reg\s+(add|delete)|Set-ItemProperty\s+[^\n]*HK(LM|CU)|setx\b)", "changes the registry / environment"),
    (r"\bkill(all)?\s+-9\b|\bStop-Process\b|\btaskkill\b", "kills processes"),
]
# Files whose change could hand out more rights or leak secrets: never by voice.
SENSITIVE_PATHS = [r"[\\/]\.claude[\\/]", r"settings(\.local)?\.json$", r"\.env(\.|$)", r"[\\/]\.ssh[\\/]", r"id_(rsa|ed25519)",
                   r"[\\/]\.git[\\/]", r"\.(pem|key|pfx|p12)$", r"secrets?\.", r"credentials", r"cubitch-hook\.conf$", r"voice-bridge\.conf$"]

YES = {"да", "давай", "разрешаю", "разреши", "разрешить", "разрешено", "можно", "ок", "окей", "хорошо", "конечно", "ага", "угу",
       "подтверждаю", "согласен", "согласна", "валяй", "действуй", "делай", "yes", "yeah", "yep", "yup", "allow", "approve",
       "approved", "ok", "okay", "sure", "go", "confirm"}
NO = {"нет", "не", "неа", "нельзя", "запрещаю", "запрети", "запретить", "отклони", "отклоняю", "отклонить", "отмена", "отмени",
      "отменить", "стоп", "стой", "no", "nope", "nah", "deny", "denied", "dont", "don't", "stop", "cancel", "reject", "not", "never"}
UNSURE = {"но", "подожди", "погоди", "сначала", "потом", "а", "если", "или", "but", "wait", "first", "if", "or", "later", "maybe",
          "может", "наверное", "хз"}

VOICE_PROMPT = {
    "ru": "Ты отвечаешь голосом через маленький кубик на столе: ответ будет озвучен синтезом речи. Отвечай по-русски, коротко "
          "(одно-три предложения), простыми словами, без markdown, списков, кода, ссылок и эмодзи. Числа и сокращения пиши так, "
          "как их произносят. Если вопрос требует длинного ответа, дай суть и предложи продолжить на компьютере. "
          "Для погоды, новостей и свежих фактов ищи в интернете инструментами WebSearch и WebFetch. Никогда не меняй настройки и разрешения Claude Code и "
          "не предлагай это сделать.",
    "en": "You are answering by voice through a small cube on a desk; your reply is read out by speech synthesis. Answer briefly "
          "(one to three sentences) in plain words, with no markdown, lists, code, links or emoji. If the question needs a long "
          "answer, give the gist and offer to continue at the computer. For weather, news and current facts, search the web with WebSearch and WebFetch. "
          "Never change Claude Code's settings or permissions, and never offer to.",
}

SAY = {
    "ru": {"allowed": "Разрешил.", "denied": "Отклонил.", "unclear": "Не понял. Скажи просто «да» или «нет».",
           "closed": "Этот запрос уже закрыт.", "nothing": "Ничего не расслышал.", "error": "Claude не ответил: {}",
           "ask": "Claude, проект {project}, хочет {what}. Разрешить?"},
    "en": {"allowed": "Allowed.", "denied": "Denied.", "unclear": "Sorry, just say yes or no.",
           "closed": "That request is already closed.", "nothing": "I heard nothing.", "error": "Claude did not answer: {}",
           "ask": "Claude, project {project}, wants to {what}. Allow it?"},
}


# ---------------------------------------------------------------------------------------------------- settings

def load_conf(path=None):
    conf = dict(DEFAULTS)
    files = [os.path.join(HERE, "..", "claude-hooks", "cubitch-hook.conf"), path or os.path.join(HERE, "voice-bridge.conf")]
    for f in files:
        if not os.path.exists(f):
            continue
        seen = set()
        with open(f, encoding="utf-8-sig") as fh:
            for line in fh:
                line = line.strip()
                if not line or line.startswith("#") or "=" not in line:
                    continue
                k, v = line.split("=", 1)
                k = k.strip().lower()
                k = {"url": "cube_url"}.get(k, k)
                # cubitch-hook.conf may list several devices (url= / token= pairs, see the hook scripts): the
                # bridge talks to the first one, the cube; the others only get the hook events.
                if f == files[0] and k in seen:
                    continue
                seen.add(k)
                conf[k] = v.strip()
    for k in ("cube_url", "token"):
        env = os.environ.get("CUBITCH_" + ("URL" if k == "cube_url" else "TOKEN"))
        if env:
            conf[k] = env.replace(",", " ").replace(";", " ").split()[0] if k == "cube_url" else env
    return conf


def on(v):
    return str(v).strip().lower() in ("1", "on", "yes", "true")


# ---------------------------------------------------------------------------------------------------- permission rules

def parse_answer(text):
    """'allow', 'deny' or None (not clear enough). Any "no" wins; "yes" only in a short, plain answer."""
    words = re.findall(r"[a-zа-яё']+", (text or "").lower().replace("ё", "е"))
    if not words:
        return None
    if any(w in NO for w in words):
        return "deny"
    if any(w in UNSURE for w in words) or len(words) > 6:
        return None
    if any(w in YES for w in words):
        return "allow"
    return None


def describe(tool, inp, lang="ru"):
    """(short text for the screen, spoken phrase) for a tool call."""
    inp = inp or {}
    ru = lang == "ru"
    path = inp.get("file_path") or inp.get("notebook_path") or inp.get("path") or ""
    name = os.path.basename(path) if path else ""
    if tool == "Bash":
        cmd = " ".join(str(inp.get("command", "")).split())
        desc = str(inp.get("description", "")).strip()
        spoken_cmd = cmd if len(cmd) <= 70 else cmd[:70] + "..."
        what = (f"выполнить команду: {spoken_cmd}" if ru else f"run: {spoken_cmd}")
        if desc:
            what += (f". Это: {desc}" if ru else f". That is: {desc}")
        return f"$ {cmd}"[:90], what
    if tool in ("Edit", "MultiEdit", "NotebookEdit"):
        return f"{tool}: {name}"[:90], (f"изменить файл {name}" if ru else f"edit {name}")
    if tool == "Write":
        return f"Write: {name}"[:90], (f"записать файл {name}" if ru else f"write {name}")
    if tool in ("Read", "Glob", "Grep"):
        target = name or inp.get("pattern", "")
        return f"{tool}: {target}"[:90], (f"прочитать {target}" if ru else f"read {target}")
    if tool in ("WebFetch", "WebSearch"):
        target = urllib.parse.urlparse(inp.get("url", "")).netloc or inp.get("query", "")
        return f"{tool}: {target}"[:90], (f"открыть в интернете {target}" if ru else f"look up {target} on the web")
    return f"{tool}"[:90], (f"использовать {tool}" if ru else f"use {tool}")


def voice_blocker(tool, inp, conf):
    """Why this call may not be answered by voice (None = it may)."""
    allowed = {t.strip() for t in conf["voice_tools"].split(",") if t.strip()}
    if tool not in allowed:
        return f"{tool} is not in voice_tools"
    inp = inp or {}
    text = " ".join(str(inp.get(k, "")) for k in ("command", "file_path", "notebook_path", "path", "url"))
    for pattern, why in DANGEROUS:
        if re.search(pattern, text, re.IGNORECASE):
            return why
    for p in (inp.get("file_path"), inp.get("notebook_path"), inp.get("path")):
        if p and any(re.search(s, str(p), re.IGNORECASE) for s in SENSITIVE_PATHS):
            return "sensitive file"
    return None


def seconds_since_input():
    """Seconds since the last keyboard / mouse input on this PC (Windows), or None when unknown."""
    if os.name != "nt":
        return None
    class LASTINPUTINFO(ctypes.Structure):
        _fields_ = [("cbSize", ctypes.c_uint), ("dwTime", ctypes.c_uint)]
    info = LASTINPUTINFO()
    info.cbSize = ctypes.sizeof(info)
    if not ctypes.windll.user32.GetLastInputInfo(ctypes.byref(info)):
        return None
    return ((ctypes.windll.kernel32.GetTickCount() - info.dwTime) & 0xFFFFFFFF) / 1000.0


# ---------------------------------------------------------------------------------------------------- speech

def wav_stats(path):
    """Length, levels and DC offset of a 16-bit WAV (without numpy)."""
    import array
    import math
    with wave.open(path, "rb") as w:
        rate, n = w.getframerate(), w.getnframes()
        a = array.array("h", w.readframes(n))
    if not a:
        return {"seconds": 0.0, "rate": rate}
    mean = sum(a) / len(a)
    rms = math.sqrt(sum((x - mean) ** 2 for x in a) / len(a))
    peak = max(abs(x - mean) for x in a)
    db = lambda v: round(20 * math.log10(v / 32768.0), 1) if v > 0 else -120.0
    return {"seconds": round(len(a) / rate, 2), "rate": rate, "peak_db": db(peak), "rms_db": db(rms), "dc": round(mean, 1)}


class Speech:
    def __init__(self, conf, outdir):
        self.conf = conf
        self.outdir = outdir
        self._whisper = None
        self._lock = threading.Lock()

    def ffmpeg(self):
        exe = shutil.which("ffmpeg")
        if exe:
            return exe
        try:
            import imageio_ffmpeg
            return imageio_ffmpeg.get_ffmpeg_exe()
        except Exception:
            return None

    def preload(self):
        """Loads Whisper in the background at start, so the first question does not wait for it (or time out)."""
        def go():
            try:
                with self._lock:
                    if self._whisper is None:
                        from faster_whisper import WhisperModel
                        dev = self.conf["stt_device"]
                        print(f"loading Whisper '{self.conf['stt_model']}' on {dev}...", flush=True)
                        self._whisper = WhisperModel(self.conf["stt_model"], device=dev, compute_type="int8" if dev == "cpu" else "float16")
                        print("Whisper ready", flush=True)
            except ImportError:
                print("Whisper not installed (pip install faster-whisper): speaking works, listening does not", flush=True)
            except Exception as e:
                print(f"Whisper: {e}", flush=True)
        threading.Thread(target=go, daemon=True).start()

    def transcribe(self, wav_path, hint=""):
        import numpy as np
        with wave.open(wav_path, "rb") as w:
            rate, n, ch = w.getframerate(), w.getnframes(), w.getnchannels()
            pcm = np.frombuffer(w.readframes(n), dtype=np.int16).astype(np.float32) / 32768.0
        if ch > 1:
            pcm = pcm.reshape(-1, ch).mean(axis=1)
        if rate != 16000:
            pcm = np.interp(np.arange(0, len(pcm), rate / 16000.0), np.arange(len(pcm)), pcm).astype(np.float32)
        pcm = pcm - float(pcm.mean()) if len(pcm) else pcm  # the INMP441 has a DC offset
        peak = float(np.abs(pcm).max()) if len(pcm) else 0.0
        if peak < 1e-4:
            return ""
        pcm = pcm * (0.9 / peak)  # the microphone is quiet: level it before Whisper
        with self._lock:
            if self._whisper is None:
                from faster_whisper import WhisperModel
                dev = self.conf["stt_device"]
                print(f"loading Whisper '{self.conf['stt_model']}' on {dev} (first time downloads it)...", flush=True)
                self._whisper = WhisperModel(self.conf["stt_model"], device=dev, compute_type="int8" if dev == "cpu" else "float16")
            lang = None if self.conf["language"] == "auto" else self.conf["language"]
            segs, _ = self._whisper.transcribe(pcm, language=lang, beam_size=5, initial_prompt=hint or None, condition_on_previous_text=False)
            return " ".join(s.text.strip() for s in segs).strip()

    def say(self, text, lang="ru"):
        """Writes a 16 kHz mono WAV of the text; returns its file name in outdir, or None."""
        if not text:
            return None
        name = secrets.token_hex(6) + ".wav"
        out = os.path.join(self.outdir, name)
        order = [self.conf["tts"]] + [t for t in ("edge", "sapi", "piper") if t != self.conf["tts"]]
        for engine in order:
            try:
                raw = getattr(self, "_tts_" + engine)(text, lang, out + ".src")
                if raw and self._to_cube_wav(raw, out):
                    self._tidy()
                    return name
            except Exception as e:  # try the next engine
                print(f"tts {engine}: {e}", flush=True)
            finally:
                for f in (out + ".src", out + ".src.mp3"):
                    if os.path.exists(f):
                        os.remove(f)
        return None

    def _tts_edge(self, text, lang, base):
        import asyncio
        import edge_tts
        voice = self.conf["tts_voice"] or ("ru-RU-SvetlanaNeural" if lang == "ru" else "en-US-AriaNeural")
        other = {"ru-RU-SvetlanaNeural": "ru-RU-DmitryNeural", "ru-RU-DmitryNeural": "ru-RU-SvetlanaNeural",
                 "en-US-AriaNeural": "en-US-GuyNeural", "en-US-GuyNeural": "en-US-AriaNeural"}.get(voice, voice)
        path = base + ".mp3"
        # The service often closes the connection before any audio ("No audio was received", close 1006): on some
        # networks every second request. Each try is short, so try up to 6 times, every other one with the second
        # voice (a failure on one voice is often a success on the other), backing off a little.
        last = None
        for attempt in range(6):
            v = voice if attempt % 2 == 0 else other
            try:
                asyncio.run(edge_tts.Communicate(text, v).save(path))
                if os.path.exists(path) and os.path.getsize(path) > 0:
                    if attempt:
                        print(f"tts edge: ok on try {attempt + 1} ({v})", flush=True)
                    return path
            except Exception as e:
                last = e
            time.sleep(min(0.3 * (attempt + 1), 1.5))
        if last:
            raise last
        return None

    def _tts_sapi(self, text, lang, base):
        import pyttsx3
        eng = pyttsx3.init()
        want = (self.conf["tts_voice"] or ("russian" if lang == "ru" else "english")).lower()
        for v in eng.getProperty("voices"):
            if want in (v.name or "").lower() or want in str(getattr(v, "languages", "")).lower() or want in (v.id or "").lower():
                eng.setProperty("voice", v.id)
                break
        path = base + ".wav"
        eng.save_to_file(text, path)
        eng.runAndWait()
        return path if os.path.exists(path) else None

    def _tts_piper(self, text, lang, base):
        model = self.conf["piper_model"]
        exe = shutil.which("piper")
        if not model or not exe:
            return None
        path = base + ".wav"
        subprocess.run([exe, "--model", model, "--output_file", path], input=text.encode("utf-8"), check=True, timeout=60,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, **NO_WINDOW)
        return path

    def _to_cube_wav(self, src, out):
        """16-bit PCM mono 16 kHz, levelled: what the cube plays best (it accepts 8..48 kHz 16-bit too)."""
        ff = self.ffmpeg()
        if ff:
            subprocess.run([ff, "-y", "-loglevel", "error", "-i", src, "-ac", "1", "-ar", "16000", "-sample_fmt", "s16",
                            "-af", "dynaudnorm=f=200,volume=0.95", out], check=True, timeout=60, **NO_WINDOW)
            return os.path.exists(out)
        if src.endswith(".wav"):  # no ffmpeg: a 16-bit WAV goes as it is
            with wave.open(src, "rb") as w:
                if w.getsampwidth() != 2:
                    return False
            shutil.copyfile(src, out)
            return True
        return False

    def _tidy(self, keep=30):
        files = sorted((os.path.join(self.outdir, f) for f in os.listdir(self.outdir) if f.endswith(".wav")), key=os.path.getmtime)
        for f in files[:-keep]:
            try:
                os.remove(f)
            except OSError:
                pass


# ---------------------------------------------------------------------------------------------------- Claude

class Claude:
    def __init__(self, conf):
        self.conf = conf
        self.session = None   # Claude Code session id (code backend)
        self.history = []     # messages (api backend)
        self.last = 0
        self.lock = threading.Lock()
        self._where = (0, "")

    def where(self):
        """Where the user is, for weather and local questions: the location setting, else the cube's coordinates."""
        if self.conf.get("location"):
            return self.conf["location"]
        t, w = self._where
        if time.time() - t < 600:
            return w
        w = ""
        url = (self.conf.get("cube_url") or "").rstrip("/")
        if url:
            try:
                req = urllib.request.Request(url + "/api/status", headers={"X-Cubitch-Token": self.conf.get("token", "")})
                with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(req, timeout=3) as r:
                    st = json.loads(r.read().decode("utf-8", "replace"))
                w = f"{float(st['lat']):.2f}, {float(st['lon']):.2f}"
            except Exception:
                pass
        self._where = (time.time(), w)
        return w

    def prompt(self, lang):
        p = VOICE_PROMPT.get(lang, VOICE_PROMPT["en"])
        w = self.where()
        if w:
            p += (f" Пользователь находится здесь: {w}; если город не назван, речь об этом месте." if lang == "ru" else
                  f" The user is here: {w}; when no place is named, it is this one.")
        m = re.fullmatch(r"(-?[\d.]+), (-?[\d.]+)", w or "")
        if m:  # one quick fetch instead of a web search
            p += (" Погоду бери одним WebFetch: " if lang == "ru" else " For the weather, one WebFetch of: ") + (
                  "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s"
                  "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,precipitation"
                  "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max&timezone=auto"
                  % (m.group(1), m.group(2)))
        return p

    def ask(self, text, lang):
        with self.lock:
            if time.time() - self.last > float(self.conf["forget_after"]):
                self.session, self.history = None, []
            self.last = time.time()
            if self.conf["backend"] == "api":
                return self._api(text, lang)
            return self._code(text, lang)

    def _code(self, text, lang):
        exe = shutil.which(self.conf["claude"]) or self.conf["claude"]
        cmd = [exe, "-p", "--output-format", "json", "--append-system-prompt", self.prompt(lang),
               "--disallowedTools", "Bash"]  # it would try curl for the weather, be denied, and give up
        tools = ",".join(t.strip() for t in self.conf["claude_tools"].split(",") if t.strip())
        if tools:  # read-only web tools; anything else that needs approval stays denied in -p
            cmd += ["--allowedTools", tools]
        if self.session:
            cmd += ["--resume", self.session]
        env = dict(os.environ, CUBITCH_TALK="1", CUBITCH_PROJECT="voice")  # the permission hook stays out of it
        workdir = os.path.expanduser(self.conf["workdir"] or "~")
        # The question goes in on stdin, never on the command line (no shell quoting of spoken text).
        # Default permission mode: in -p a tool that would need approval is simply denied.
        try:
            r = subprocess.run(cmd, input=text, capture_output=True, text=True, encoding="utf-8", cwd=workdir, env=env,
                               timeout=float(self.conf["think_limit"]), **NO_WINDOW)
        except subprocess.TimeoutExpired:
            raise RuntimeError("слишком долго думал" if lang == "ru" else "took too long")
        try:
            data = json.loads(r.stdout)
        except ValueError:
            raise RuntimeError((r.stderr or r.stdout or "no output").strip()[:200])
        self.session = data.get("session_id") or self.session
        if data.get("is_error"):
            raise RuntimeError(str(data.get("result", "error"))[:200])
        return str(data.get("result", "")).strip()

    def _api(self, text, lang):
        import anthropic
        client = anthropic.Anthropic()
        self.history.append({"role": "user", "content": text})
        self.history = self.history[-20:]
        while self.history and self.history[0]["role"] != "user":
            self.history.pop(0)
        resp = client.beta.messages.create(
            model=self.conf["model"],
            max_tokens=2048,
            system=self.prompt(lang),
            messages=self.history,
            output_config={"effort": "low"},  # spoken small talk: quick answers
            betas=["server-side-fallback-2026-07-01"],
            fallbacks="default",
        )
        if resp.stop_reason == "refusal":
            self.history.pop()
            return "Не могу на это ответить." if lang == "ru" else "I can't answer that."
        reply = " ".join(b.text for b in resp.content if b.type == "text").strip()
        self.history.append({"role": "assistant", "content": reply})
        return reply


# ---------------------------------------------------------------------------------------------------- the bridge

class Ask:
    def __init__(self, hook, summary, spoken):
        self.id = secrets.token_hex(6)
        self.hook = hook
        self.summary = summary
        self.spoken = spoken
        self.decision = None
        self.heard = ""
        self.done = threading.Event()


class Bridge:
    def __init__(self, conf, speech=None, claude=None):
        self.conf = conf
        self.outdir = tempfile.mkdtemp(prefix="cubitch-voice-")
        self.speech = speech or Speech(conf, self.outdir)
        self.speech.outdir = self.outdir
        self.claude = claude or Claude(conf)
        self.asks = {}
        self.lock = threading.Lock()
        self.log_path = os.path.join(HERE, "voice-bridge.log")

    # --- cube
    def post_cube(self, event, timeout=3):
        url = self.conf["cube_url"].rstrip("/")
        if not url:
            return False
        req = urllib.request.Request(url + "/api/claude", data=json.dumps(event).encode("utf-8"), method="POST",
                                     headers={"Content-Type": "application/json", "X-Cubitch-Token": self.conf["token"]})
        try:
            opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
            with opener.open(req, timeout=timeout) as r:
                return r.status == 200
        except Exception:
            return False

    def hello(self):
        return self.post_cube({"hook_event_name": "CubitchHello", "port": self.conf["port"], "version": VERSION})

    def log(self, **kv):
        kv = {"time": datetime.datetime.now().isoformat(timespec="seconds"), **kv}
        with open(self.log_path, "a", encoding="utf-8") as f:
            f.write(json.dumps(kv, ensure_ascii=False) + "\n")

    # --- a permission prompt from cubitch_permission.py
    def permission(self, hook):
        """Blocks until the prompt is answered by voice or ask_wait passes. Returns {'decision': ...}."""
        conf = self.conf
        tool, inp = hook.get("tool_name", ""), hook.get("tool_input") or {}
        lang = "en" if conf["language"] == "en" else "ru"
        if not on(conf["voice_answers"]):
            return {"decision": None, "why": "voice_answers off"}
        why = voice_blocker(tool, inp, conf)
        if why:
            self.log(event="skip", tool=tool, why=why)
            return {"decision": None, "why": why}
        if on(conf["only_when_away"]):
            idle = seconds_since_input()
            if idle is not None and idle < float(conf["away_after"]):
                return {"decision": None, "why": f"someone is at the PC (input {idle:.0f} s ago)"}
        summary, what = describe(tool, inp, lang)
        project = os.path.basename(str(hook.get("cwd", "")).rstrip("/\\")) or "?"
        spoken = SAY[lang]["ask"].format(project=project, what=what)
        ask = Ask(hook, summary, spoken)
        audio = self.speech.say(spoken, lang)
        event = {"hook_event_name": "CubitchAsk", "session_id": hook.get("session_id", "?"), "cwd": hook.get("cwd", ""),
                 "ask_id": ask.id, "summary": summary, "audio": f"/audio/{audio}" if audio else ""}
        with self.lock:
            self.asks[ask.id] = ask
        try:
            if not self.post_cube(event):
                return {"decision": None, "why": "cube not reachable"}
            print(f"waiting for a voice answer: {summary}", flush=True)
            ask.done.wait(float(conf["ask_wait"]))
            self.log(event="ask", tool=tool, summary=summary, heard=ask.heard, decision=ask.decision or "timeout",
                     session=hook.get("session_id", ""))
            return {"decision": ask.decision, "heard": ask.heard}
        finally:
            with self.lock:
                self.asks.pop(ask.id, None)
            self.post_cube({"hook_event_name": "CubitchAskDone", "session_id": hook.get("session_id", "?"), "ask_id": ask.id})

    # --- speak on the cube without a recording (the sound path without a microphone)
    def say_on_cube(self, text="", question="", lang=None, play=""):
        if play:  # a WAV from this PC as it is, e.g. last_input.wav: what the microphone recorded
            name = secrets.token_hex(6) + ".wav"
            out = os.path.join(self.outdir, name)
            if not self.speech._to_cube_wav(play, out):
                shutil.copyfile(play, out)
            ok = self.post_cube({"hook_event_name": "CubitchSay", "audio": f"/audio/{name}", "text": os.path.basename(play)})
            return {"ok": ok, "text": play, "error": "" if ok else "cube refused or not reachable"}
        lang = lang or ("en" if self.conf["language"] == "en" else "ru")
        if question:
            try:
                text = self.claude.ask(question, lang) or "..."
            except Exception as e:
                text = SAY[lang]["error"].format(str(e)[:120])
            self.log(event="say-ask", heard=question, reply=text)
        audio = self.speech.say(text, lang)
        if not audio:
            return {"ok": False, "error": "speech synthesis failed", "text": text}
        ok = self.post_cube({"hook_event_name": "CubitchSay", "audio": f"/audio/{audio}", "text": text})
        return {"ok": ok, "text": text, "audio": f"/audio/{audio}", "error": "" if ok else "cube refused or not reachable (busy, face down, or no hello yet)"}

    # --- a recording from the cube
    def recording(self, wav_bytes, ms=0):
        """rec on the cube: keep the raw recording as recordings/rec-<time>.wav and play it back (levelled) on the cube."""
        folder = os.path.join(os.path.dirname(self.log_path), "recordings")
        os.makedirs(folder, exist_ok=True)
        path = os.path.join(folder, datetime.datetime.now().strftime("rec-%Y%m%d-%H%M%S.wav"))
        with open(path, "wb") as f:
            f.write(wav_bytes)
        info = wav_stats(path)
        if ms:
            info["cube_ms"] = int(ms)
        print(f"recording saved: {path}  {json.dumps(info)}", flush=True)
        self.log(event="rec", path=path, **info)
        name = secrets.token_hex(6) + ".wav"
        convert = getattr(self.speech, "_to_cube_wav", None)
        try:
            done = convert and convert(path, os.path.join(self.outdir, name))
        except Exception:
            done = False
        if not done:
            shutil.copyfile(path, os.path.join(self.outdir, name))
        text = f"{info.get('seconds', 0):.1f} s, peak {info.get('peak_db', -120):.0f} dBFS: {path}"
        return {"heard": "", "reply": text, "decision": "", "audio": f"/audio/{name}", "file": path, **info}

    def talk(self, wav_bytes, ask_id="", lang="ru"):
        lang = lang if lang in SAY else "ru"
        say = SAY[lang]
        path = os.path.join(self.outdir, "in-" + secrets.token_hex(4) + ".wav")
        with open(path, "wb") as f:
            f.write(wav_bytes)
        try:  # the last recording stays next to the log, for listening to what the cube really heard
            shutil.copyfile(path, os.path.join(os.path.dirname(self.log_path), "last_input.wav"))
        except OSError:
            pass
        try:
            if ask_id:
                hint = "Да. Нет. Разрешаю. Отклони." if lang == "ru" else "Yes. No. Allow. Deny."
                heard = self.speech.transcribe(path, hint)
            else:
                heard = self.speech.transcribe(path)
        finally:
            os.remove(path)
        print(f"heard: {heard!r}" + (f" (answer to {ask_id})" if ask_id else ""), flush=True)
        decision = ""
        if ask_id:
            with self.lock:
                ask = self.asks.get(ask_id)
            if not ask or ask.done.is_set():
                reply = say["closed"]
            else:
                d = parse_answer(heard)
                if d:
                    ask.decision, ask.heard, decision = d, heard, d
                    ask.done.set()
                    reply = say["allowed"] if d == "allow" else say["denied"]
                else:
                    reply = say["unclear"]
        elif not heard:
            reply = say["nothing"]
        else:
            try:
                reply = self.claude.ask(heard, lang) or "..."
            except Exception as e:
                reply = say["error"].format(str(e)[:120])
            self.log(event="talk", heard=heard, reply=reply)
        audio = self.speech.say(reply, lang)
        return {"heard": heard, "reply": reply, "decision": decision, "audio": f"/audio/{audio}" if audio else ""}


def make_handler(bridge):
    class Handler(BaseHTTPRequestHandler):
        server_version = "cubitch-voice/" + VERSION

        def log_message(self, fmt, *args):
            pass

        def reply(self, code, body, ctype="application/json; charset=utf-8"):
            data = body if isinstance(body, bytes) else (json.dumps(body, ensure_ascii=False) if not isinstance(body, str) else body).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def authorised(self):
            ok = secrets.compare_digest(self.headers.get("X-Cubitch-Token", ""), bridge.conf["token"]) and bridge.conf["token"]
            if not ok:
                self.reply(401, {"error": "wrong token"})
            return ok

        def body(self):
            n = int(self.headers.get("Content-Length") or 0)
            if n > 4 * 1024 * 1024:
                raise ValueError("too big")
            return self.rfile.read(n)

        def do_GET(self):
            url = urllib.parse.urlparse(self.path)
            if url.path == "/health":
                return self.reply(200, "ok\n", "text/plain")
            m = re.fullmatch(r"/audio/([0-9a-f]{12}\.wav)", url.path)
            if m:
                if not self.authorised():
                    return
                f = os.path.join(bridge.outdir, m.group(1))
                if not os.path.exists(f):
                    return self.reply(404, {"error": "gone"})
                with open(f, "rb") as fh:
                    return self.reply(200, fh.read(), "audio/wav")
            self.reply(404, {"error": "not found"})

        def do_POST(self):
            url = urllib.parse.urlparse(self.path)
            q = urllib.parse.parse_qs(url.query)
            try:
                if url.path == "/talk":
                    if not self.authorised():
                        return
                    if q.get("raw", [""])[0] == "1":
                        return self.reply(200, bridge.recording(self.body(), q.get("ms", ["0"])[0]))
                    return self.reply(200, bridge.talk(self.body(), q.get("ask", [""])[0], q.get("lang", ["ru"])[0]))
                if url.path == "/say":
                    if self.client_address[0] not in ("127.0.0.1", "::1"):
                        return self.reply(403, {"error": "local only"})
                    d = json.loads(self.body() or b"{}")
                    return self.reply(200, bridge.say_on_cube(d.get("text", ""), d.get("ask", ""), play=d.get("play", "")))
                if url.path == "/permission":
                    if self.client_address[0] not in ("127.0.0.1", "::1"):
                        return self.reply(403, {"error": "local only"})
                    return self.reply(200, bridge.permission(json.loads(self.body() or b"{}")))
            except Exception as e:
                print(f"{url.path}: {e}", flush=True)
                return self.reply(500, {"error": str(e)[:200], "reply": str(e)[:200]})
            self.reply(404, {"error": "not found"})

    return Handler


def heartbeat(bridge, stop):
    seen = None
    while not stop.is_set():
        ok = bridge.hello()
        if ok != seen:
            print(("cube " + bridge.conf["cube_url"] + " knows the bridge") if ok else ("cube " + (bridge.conf["cube_url"] or "(no cube_url)") +
                  " not reachable, retrying"), flush=True)
            seen = ok
        stop.wait(20 if ok else 5)  # a rebooted cube knows the bridge again within seconds


def check(conf):
    b = Bridge(conf)
    print("cube:", conf["cube_url"] or "(cube_url not set)", "->", "ok" if b.hello() else "NOT reachable / wrong token")
    lang = "en" if conf["language"] == "en" else "ru"
    a = b.speech.say("Проверка связи." if lang == "ru" else "Testing, one two three.", lang)
    print("tts:", os.path.join(b.outdir, a) if a else "FAILED (pip install edge-tts, or tts=sapi with pyttsx3)")
    try:
        print("claude:", b.claude.ask("Скажи одно слово: привет." if lang == "ru" else "Say one word: hello.", lang))
    except Exception as e:
        print("claude: FAILED", e)
    try:
        import faster_whisper  # noqa: F401
        print("whisper: installed (model", conf["stt_model"] + ")")
    except ImportError:
        print("whisper: NOT installed (pip install faster-whisper)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--conf", help="settings file (default: voice-bridge.conf next to this script)")
    ap.add_argument("--check", action="store_true", help="check the cube, speech synthesis and Claude, then exit")
    ap.add_argument("--say", metavar="TEXT", help="the running bridge speaks TEXT on the cube")
    ap.add_argument("--ask", metavar="QUESTION", help="the running bridge asks Claude and speaks the reply on the cube")
    ap.add_argument("--play", metavar="WAV", help="the running bridge plays a WAV file on the cube (e.g. last_input.wav)")
    a = ap.parse_args()
    conf = load_conf(a.conf)
    if a.say or a.ask or a.play:
        req = urllib.request.Request(f"http://127.0.0.1:{conf['port']}/say", method="POST", headers={"Content-Type": "application/json"},
                                     data=json.dumps({"text": a.say or "", "ask": a.ask or "", "play": os.path.abspath(a.play) if a.play else ""}).encode("utf-8"))
        try:
            with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(req, timeout=240) as r:
                res = json.loads(r.read().decode("utf-8"))
        except Exception as e:
            sys.exit(f"bridge not running on port {conf['port']}? ({e})")
        print(("ok: " if res.get("ok") else "FAILED: " + res.get("error", "") + "\n  text: ") + res.get("text", ""))
        return
    if a.check:
        return check(conf)
    if not conf["token"]:
        sys.exit("no token: set token= in voice-bridge.conf or tools/claude-hooks/cubitch-hook.conf (the cube's Claude Code token)")
    bridge = Bridge(conf)
    srv = ThreadingHTTPServer(("0.0.0.0", int(conf["port"])), make_handler(bridge))
    stop = threading.Event()
    threading.Thread(target=heartbeat, args=(bridge, stop), daemon=True).start()
    try:  # Claude Code cloud sessions -> the cube (tools/claude-hooks/cubitch_cloud_relay.py), when a channel is set
        sys.path.insert(0, os.path.join(HERE, "..", "claude-hooks"))
        import cubitch_cloud_relay
        cubitch_cloud_relay.start_background(log=lambda s: print(s, flush=True))
    except Exception as e:
        print(f"cloud relay not started: {e}", flush=True)
    bridge.speech.preload()
    print(f"Cubitch voice bridge {VERSION} on port {conf['port']}, Claude via {conf['backend']}, speech {conf['tts']}, "
          f"Whisper {conf['stt_model']}. Ctrl+C stops.", flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    stop.set()


if __name__ == "__main__":
    main()
