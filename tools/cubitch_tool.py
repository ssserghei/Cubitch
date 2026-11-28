#!/usr/bin/env python3
"""Cubitch meme tool: convert a video / GIF into the cube's .cba format and manage memes over Wi-Fi.

  python tools/cubitch_tool.py add media_src/officer.mp4 --event timer_peek --start 12 --dur 4
  python tools/cubitch_tool.py convert media_src/monkey.gif -o out/monkey.cba --size 200
  python tools/cubitch_tool.py list | play timer_peek | delete timer_peek monkey.cba

Needs ffmpeg: either in PATH or `pip install imageio-ffmpeg` (bundles one).
.cba = 16-byte header ("CBA1", u16 width, u16 height, u16 frames, u16 ms per frame, u32 0) followed by
raw RGB565 big-endian frames. 240x240 is 115 KB per frame, so 4 s at 12 fps is about 5.5 MB.
"""
import argparse
import http.client
import json
import os
import shutil
import struct
import subprocess
import sys
import urllib.parse
import urllib.request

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


def upload(path, event, board):
    name = os.path.basename(path)
    boundary = "----cubitch7d93b1"
    head = (f"--{boundary}\r\nContent-Disposition: form-data; name=\"f\"; filename=\"{name}\"\r\n"
            "Content-Type: application/octet-stream\r\n\r\n").encode()
    tail = f"\r\n--{boundary}--\r\n".encode()
    size = os.path.getsize(path)
    conn = http.client.HTTPConnection(board, 80, timeout=60)
    conn.putrequest("POST", "/upload?event=" + urllib.parse.quote(event))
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


if __name__ == "__main__":
    main()
