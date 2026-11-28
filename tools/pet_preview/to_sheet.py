"""Reads raw RGB565 240x240 frames from stdin and tiles them (7 per row) into one PNG, round-masked."""
import sys
from PIL import Image, ImageDraw

out, per = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 9
data = sys.stdin.buffer.read()
mask = Image.new("L", (240, 240), 0)
ImageDraw.Draw(mask).ellipse((0, 0, 239, 239), fill=255)
tiles = []
for off in range(0, len(data) - 240 * 240 * 2 + 1, 240 * 240 * 2):
    px = memoryview(data)[off:off + 240 * 240 * 2].cast("H")
    rgb = bytes(b for v in px for b in ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
    t = Image.new("RGB", (240, 240), (24, 24, 24))
    t.paste(Image.frombytes("RGB", (240, 240), rgb), (0, 0), mask)
    tiles.append(t)
rows = (len(tiles) + per - 1) // per
sheet = Image.new("RGB", (per * 250, rows * 250), (24, 24, 24))
for i, t in enumerate(tiles):
    sheet.paste(t, ((i % per) * 250 + 5, (i // per) * 250 + 5))
sheet.save(out)
print(f"{out}: {len(tiles)} tiles", file=sys.stderr)
