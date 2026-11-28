#!/usr/bin/env python3
"""Cubitch media tool: memes (video / GIF -> .cba) and voice phrases (any audio -> 16 kHz mono WAV), over Wi-Fi.

Memes:
  python tools/cubitch_tool.py add media_src/officer.mp4 --event timer_peek --start 12 --dur 4
  python tools/cubitch_tool.py convert media_src/monkey.gif -o out/monkey.cba --size 200
  python tools/cubitch_tool.py list | play timer_peek | delete timer_peek monkey.cba

Voice phrases (/emmc/sounds/<event>/*.wav; an event with phrases speaks instead of its melody):
  python tools/cubitch_tool.py split voice_src/long_recording.m4a          # cut at pauses -> out/phrases/*.wav
  python tools/cubitch_tool.py phrase voice_src/hello.mp3 --event boot     # one clip: convert and upload
  python tools/cubitch_tool.py phrase rec.m4a --event timer_done --start 1:12.5 --dur 2.3
  python tools/cubitch_tool.py phrases voice_src/phrases.csv               # many clips from a table, see --help
  python tools/cubitch_tool.py sounds | say timer_done | unsay timer_done hello.wav

Needs ffmpeg: either in PATH or `pip install imageio-ffmpeg` (bundles one).
.cba = 16-byte header ("CBA1", u16 width, u16 height, u16 frames, u16 ms per frame, u32 0) followed by
raw RGB565 big-endian frames. 240x240 is 115 KB per frame, so 4 s at 12 fps is about 5.5 MB.
"""
import argparse
import array
import csv
import http.client
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import urllib.parse
import urllib.request
import wave
import zlib

DEFAULT_BOARD = os.environ.get("CUBITCH_BOARD", "cubitch.local")


def ffmpeg_exe():
    exe = shutil.which("ffmpeg")
    if exe:
        return exe
    try:
        import imageio_ffmpeg
        return imageio_ffmpeg.get_ffmpeg_exe()
    except ImportError:
        sys.exit("ffmpeg not found: install it or run  pip install imageio-ffmpeg")


def convert(src, dst, size=240, fps=12.0, start=None, dur=None, crop=None, max_frames=600):
    """crop: None = centred square, or 'w:h:x:y' in source pixels (ffmpeg crop syntax)."""
    vf = [f"fps={fps}", f"crop={crop}" if crop else "crop='min(iw,ih)':'min(iw,ih)'", f"scale={size}:{size}:flags=lanczos"]
    cmd = [ffmpeg_exe(), "-v", "error"]
    if start is not None:
        cmd += ["-ss", str(start)]
    if dur is not None:
        cmd += ["-t", str(dur)]
    cmd += ["-i", src, "-an", "-vf", ",".join(vf), "-frames:v", str(max_frames), "-f", "rawvideo", "-pix_fmt", "rgb565be", "-"]
    raw = subprocess.run(cmd, stdout=subprocess.PIPE, check=True).stdout
    frame_bytes = size * size * 2
    frames = len(raw) // frame_bytes
    if frames == 0:
        sys.exit("no frames decoded: check --start / --dur")
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    with open(dst, "wb") as f:
        f.write(struct.pack("<4sHHHHI", b"CBA1", size, size, frames, round(1000 / fps), 0))
        f.write(raw[: frames * frame_bytes])
    print(f"{dst}: {size}x{size}, {frames} frames at {fps:g} fps ({frames / fps:.1f} s), {os.path.getsize(dst) / 1e6:.1f} MB")
    return dst


# ---------- voice phrases ----------
PHRASE_RATE = 16000  # the cube's I2S port runs at 16 kHz
PHRASE_EVENTS = ("boot wake sleep timer_start break_start timer_pause timer_resume timer_stop timer_peek timer_done timer_remind "
                 "8ball_yes 8ball_maybe 8ball_no dice dice_1 dice_2 dice_3 dice_4 dice_5 dice_6 claude_waiting claude_remind "
                 "claude_done claude_error voice_wake weather_clear weather_cloudy weather_fog weather_rain weather_snow weather_storm").split()


def seconds(t):
    """'12.5', '1:12.5' or '1:02:03' -> seconds (float), None stays None."""
    if t is None or t == "":
        return None
    v = 0.0
    for part in str(t).split(":"):
        v = v * 60 + float(part)
    return v


def decode_audio(src, start=None, dur=None):
    """Any audio / video file -> 16 kHz mono signed 16-bit samples (array 'h'), through ffmpeg."""
    cmd = [ffmpeg_exe(), "-v", "error"]
    if start is not None:
        cmd += ["-ss", str(start)]
    if dur is not None:
        cmd += ["-t", str(dur)]
    cmd += ["-i", src, "-vn", "-ac", "1", "-ar", str(PHRASE_RATE), "-af", "highpass=f=80", "-f", "s16le", "-"]
    raw = subprocess.run(cmd, stdout=subprocess.PIPE, check=True).stdout
    a = array.array("h")
    a.frombytes(raw[: len(raw) // 2 * 2])
    if sys.byteorder == "big":
        a.byteswap()
    return a


def frame_levels(a, frame):
    """Peak of each frame of `frame` samples."""
    return [max(map(abs, a[i:i + frame]), default=0) for i in range(0, len(a), frame)]


def trim_silence(a, rel=0.06, pad_before=0.10, pad_after=0.15):
    """Drops leading / trailing silence (below rel x peak), keeping a little air around the words."""
    peak = max(map(abs, a), default=0)
    if not peak:
        return a
    th = peak * rel
    s = next((i for i, v in enumerate(a) if abs(v) >= th), 0)
    e = len(a) - next((i for i, v in enumerate(reversed(a)) if abs(v) >= th), 0)
    s = max(0, s - int(pad_before * PHRASE_RATE))
    e = min(len(a), e + int(pad_after * PHRASE_RATE))
    return a[s:e]


def finish(a, level=0.89):
    """Peak-normalises to `level` of full scale and fades 10 ms in / out (no clicks)."""
    peak = max(map(abs, a), default=0)
    if not peak:
        sys.exit("the clip is silent")
    g = level * 32767 / peak
    n, f = len(a), min(len(a) // 2, PHRASE_RATE // 100)
    out = array.array("h", (max(-32767, min(32767, round(v * g))) for v in a))
    for i in range(f):
        out[i] = round(out[i] * i / f)
        out[n - 1 - i] = round(out[n - 1 - i] * i / f)
    return out


def write_wav(path, a):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    data = a
    if sys.byteorder == "big":
        data = array.array("h", a)
        data.byteswap()
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(PHRASE_RATE)
        w.writeframes(data.tobytes())
    print(f"{path}: {len(a) / PHRASE_RATE:.2f} s, {os.path.getsize(path) / 1024:.0f} KB")
    return path


def phrase_convert(src, dst, start=None, dur=None, trim=True):
    a = decode_audio(src, seconds(start), seconds(dur))
    if not a:
        sys.exit(f"{src}: no audio decoded (check --start / --dur)")
    if trim:
        a = trim_silence(a)
    return write_wav(dst, finish(a))


def split_phrases(a, min_pause=0.35, rel=0.06, min_len=0.25):
    """Cuts a long recording at pauses. Returns (start, end) sample ranges of the spoken parts."""
    frame = PHRASE_RATE // 50  # 20 ms
    lv = frame_levels(a, frame)
    if not lv or not max(lv):
        return []
    th = max(lv) * rel
    gap = round(min_pause * 50)
    parts, start, quiet = [], None, 0
    for i, v in enumerate(lv + [0] * (gap + 1)):
        if v >= th:
            if start is None:
                start = i
            quiet = 0
        elif start is not None:
            quiet += 1
            if quiet > gap:
                end = i - quiet + 1
                if (end - start) * frame >= min_len * PHRASE_RATE:
                    parts.append((start * frame, min(len(a), end * frame)))
                start, quiet = None, 0
    pad_b, pad_a = int(0.10 * PHRASE_RATE), int(0.15 * PHRASE_RATE)
    return [(max(0, s - pad_b), min(len(a), e + pad_a)) for s, e in parts]


def safe_name(s):
    """The cube keeps letters, digits, '_', '-' in file names; a name that loses most of itself (Cyrillic)
    becomes phrase_<hash>, so different sources stay different files."""
    t = re.sub(r"[^A-Za-z0-9_-]+", "_", s).strip("_")[:40]
    if len(t.replace("_", "")) < 3:
        t = (t + "_" if t else "phrase_") + format(zlib.crc32(s.encode()), "08x")
    return t


def upload(path, event, board, kind=None):
    name = os.path.basename(path)
    boundary = "----cubitch7d93b1"
    head = (f"--{boundary}\r\nContent-Disposition: form-data; name=\"f\"; filename=\"{name}\"\r\n"
            "Content-Type: application/octet-stream\r\n\r\n").encode()
    tail = f"\r\n--{boundary}--\r\n".encode()
    size = os.path.getsize(path)
    conn = http.client.HTTPConnection(board, 80, timeout=60)
    query = ("kind=" + kind + "&" if kind else "") + "event=" + urllib.parse.quote(event)
    conn.putrequest("POST", "/upload?" + query)
    conn.putheader("Content-Type", f"multipart/form-data; boundary={boundary}")
    conn.putheader("Content-Length", str(len(head) + size + len(tail)))
    conn.endheaders()
    conn.send(head)
    sent = 0
    with open(path, "rb") as f:
        while chunk := f.read(16384):
            conn.send(chunk)
            sent += len(chunk)
            print(f"\ruploading {name} -> {event}: {sent * 100 // size}%", end="", flush=True)
    conn.send(tail)
    resp = conn.getresponse()
    body = resp.read().decode(errors="replace").strip()
    print(f"\ruploading {name} -> {event}: {resp.status} {body}      ")
    if resp.status != 200:
        sys.exit(1)


def get(board, path):
    with urllib.request.urlopen(f"http://{board}{path}", timeout=15) as r:
        return r.read().decode(errors="replace")


def command(board, line):
    """Runs a console command on the cube (same commands as the serial console)."""
    data = urllib.parse.urlencode({"c": line}).encode()
    with urllib.request.urlopen(f"http://{board}/api/cmd", data=data, timeout=15) as r:
        return r.read().decode(errors="replace").strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--board", default=DEFAULT_BOARD, help="cube host name or IP (default %(default)s, env CUBITCH_BOARD)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    def conv_args(p):
        p.add_argument("input")
        p.add_argument("--size", type=int, default=240, help="square size in pixels, <= 240 (smaller = pops up from the bottom edge)")
        p.add_argument("--fps", type=float, default=12)
        p.add_argument("--start", help="start time in the source, seconds or mm:ss")
        p.add_argument("--dur", help="length to take, seconds")
        p.add_argument("--crop", help="ffmpeg crop 'w:h:x:y' in source pixels instead of the centred square")

    p = sub.add_parser("convert", help="video / GIF -> .cba")
    conv_args(p)
    p.add_argument("-o", "--output")
    p = sub.add_parser("add", help="convert and upload into an event folder")
    conv_args(p)
    p.add_argument("--event", required=True, help="event folder, e.g. timer_peek, timer_start, timer_done, boot, weather_rain")
    p.add_argument("--name", help="file name on the cube (default: input name)")
    p = sub.add_parser("upload", help="upload a ready .cba")
    p.add_argument("file")
    p.add_argument("--event", required=True)
    sub.add_parser("list", help="memes on the cube")
    p = sub.add_parser("play", help="play an event's meme now")
    p.add_argument("event")
    p = sub.add_parser("delete", help="delete a meme")
    p.add_argument("event")
    p.add_argument("file")

    p = sub.add_parser("split", help="cut a long recording at pauses into numbered phrase WAVs, to listen to and pick from")
    p.add_argument("input")
    p.add_argument("-o", "--outdir", help="default out/phrases/<input name>")
    p.add_argument("--pause", type=float, default=0.35, help="pause that separates phrases, seconds (default %(default)s)")
    p.add_argument("--threshold", type=float, default=0.06, help="silence level as a fraction of the loudest peak (default %(default)s)")
    p.add_argument("--start", help="only from this time, seconds or mm:ss")
    p.add_argument("--dur", help="only this long, seconds")
    p = sub.add_parser("phrase", help="convert one clip (any audio) to 16 kHz mono WAV and upload it to an event")
    p.add_argument("input")
    p.add_argument("--event", help="event folder; without it the WAV is only written to out/phrases/. Events: " + ", ".join(PHRASE_EVENTS))
    p.add_argument("--start", help="start in the source, seconds or mm:ss.s")
    p.add_argument("--dur", help="length to take, seconds")
    p.add_argument("--name", help="file name on the cube (default: input name)")
    p.add_argument("--no-trim", action="store_true", help="keep the leading / trailing silence")
    p = sub.add_parser("phrases", help="many clips from a CSV table: event,file,start,dur[,name] (start / dur may be empty)")
    p.add_argument("table")
    p.add_argument("--dry-run", action="store_true", help="convert only, do not upload")
    sub.add_parser("sounds", help="voice phrases on the cube")
    p = sub.add_parser("say", help="speak an event's phrase now (or a given file)")
    p.add_argument("event")
    p.add_argument("file", nargs="?")
    p = sub.add_parser("unsay", help="delete a voice phrase")
    p.add_argument("event")
    p.add_argument("file")
    a = ap.parse_args()

    if a.cmd in ("convert", "add"):
        if not 16 <= a.size <= 240:
            sys.exit("--size must be 16..240")
        stem = os.path.splitext(os.path.basename(a.input))[0]
        if a.cmd == "convert":
            out = a.output or os.path.join("out", stem + ".cba")
        else:
            out = os.path.join("out", (os.path.splitext(a.name)[0] if a.name else stem) + ".cba")
        convert(a.input, out, a.size, a.fps, a.start, a.dur, a.crop)
        if a.cmd == "add":
            upload(out, a.event, a.board)
    elif a.cmd == "upload":
        upload(a.file, a.event, a.board)
    elif a.cmd == "list":
        events = json.loads(get(a.board, "/api/memes"))
        for e in events:
            print(e["event"] + ":")
            for f in e["files"]:
                print(f"  {f['name']:<28} {f['kb']:>8} KB")
        if not events:
            print("no memes on the cube yet")
    elif a.cmd == "play":
        pop = " pop" if a.event in ("timer_peek", "timer_pause") else ""
        print(command(a.board, f"play {a.event}{pop}") or "playing")
    elif a.cmd == "delete":
        urllib.request.urlopen(f"http://{a.board}/delete?event={urllib.parse.quote(a.event)}&file={urllib.parse.quote(a.file)}", timeout=15)
        print("deleted")
    elif a.cmd == "split":
        start = seconds(a.start)
        audio = decode_audio(a.input, start, seconds(a.dur))
        stem = safe_name(os.path.splitext(os.path.basename(a.input))[0])
        outdir = a.outdir or os.path.join("out", "phrases", stem)
        parts = split_phrases(audio, a.pause, a.threshold)
        if not parts:
            sys.exit("no speech found: try a lower --threshold")
        rows = []
        for i, (s, e) in enumerate(parts, 1):
            t0 = (start or 0) + s / PHRASE_RATE
            path = write_wav(os.path.join(outdir, f"{stem}_{i:03d}.wav"), finish(audio[s:e]))
            rows.append(("", a.input, f"{t0:.2f}", f"{(e - s) / PHRASE_RATE:.2f}", os.path.basename(path)))
        table = os.path.join(outdir, "phrases.csv")
        with open(table, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(("event", "file", "start", "dur", "name"))
            w.writerows(rows)
        print(f"{len(parts)} phrases in {outdir}. Listen to them, fill in the event column of {table}\n"
              f"(delete the rows you do not want), then:  python tools/cubitch_tool.py phrases {table}")
    elif a.cmd == "phrase":
        stem = safe_name(os.path.splitext(a.name or os.path.basename(a.input))[0])
        out = phrase_convert(a.input, os.path.join("out", "phrases", stem + ".wav"), a.start, a.dur, not a.no_trim)
        if a.event:
            upload(out, a.event, a.board, "sound")
    elif a.cmd == "phrases":
        base = os.path.dirname(os.path.abspath(a.table))
        with open(a.table, newline="", encoding="utf-8-sig") as f:
            rows = [r for r in csv.DictReader(f) if (r.get("event") or "").strip() and not r["event"].lstrip().startswith("#")]
        if not rows:
            sys.exit("no rows with an event in " + a.table)
        for r in rows:
            ev = r["event"].strip()
            if ev not in PHRASE_EVENTS:
                print(f"note: '{ev}' is not one of the cube's events, it is uploaded anyway")
            src = r["file"].strip()
            if not os.path.isabs(src) and not os.path.exists(src):
                src = os.path.join(base, src)
            name = (r.get("name") or "").strip()
            if not name:  # source name, plus the start time when one file gives several phrases
                start = (r.get("start") or "").strip().replace(":", "m")
                name = os.path.splitext(os.path.basename(src))[0] + ("_" + start if start else "")
            name = safe_name(os.path.splitext(name)[0])
            out = phrase_convert(src, os.path.join("out", "phrases", ev, name + ".wav"), r.get("start"), r.get("dur"))
            if not a.dry_run:
                upload(out, ev, a.board, "sound")
    elif a.cmd == "sounds":
        events = json.loads(get(a.board, "/api/sounds"))
        for e in events:
            print(e["event"] + ":")
            for f in e["files"]:
                print(f"  {f['name']:<28} {f['kb']:>8} KB")
        if not events:
            print("no voice phrases on the cube yet")
    elif a.cmd == "say":
        print(command(a.board, f"say {a.event} {a.file or ''}".strip()))
    elif a.cmd == "unsay":
        urllib.request.urlopen(f"http://{a.board}/delete?kind=sound&event={urllib.parse.quote(a.event)}&file={urllib.parse.quote(a.file)}", timeout=15)
        print("deleted")


if __name__ == "__main__":
    main()
