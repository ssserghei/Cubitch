"""Reads raw RGB565 240x240 frames from stdin, writes an animated GIF masked to the round panel."""
import sys
from PIL import Image, ImageDraw

out, fps = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 12
data = sys.stdin.buffer.read()
mask = Image.new("L", (240, 240), 0)
ImageDraw.Draw(mask).ellipse((0, 0, 239, 239), fill=255)
frames = []
for off in range(0, len(data) - 240 * 240 * 2 + 1, 240 * 240 * 2):
    px = memoryview(data)[off:off + 240 * 240 * 2].cast("H")
    rgb = bytearray()
    for v in px:
        rgb += bytes(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
    img = Image.frombytes("RGB", (240, 240), bytes(rgb))
    bg = Image.new("RGB", (240, 240), (24, 24, 24))
    bg.paste(img, (0, 0), mask)
    frames.append(bg)
frames[0].save(out, save_all=True, append_images=frames[1:], duration=1000 // fps, loop=0, optimize=True)
print(f"{out}: {len(frames)} frames", file=sys.stderr)
