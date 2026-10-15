#!/usr/bin/env python3
"""Side-by-side of an engine screenshot and an original-game screenshot taken under Wine.
usage: compare.py <ours.png> <original.png> <out.png> [yoff]
yoff: rows dropped from the top of the original. 0 (the default) for re/tools/wine/ghg.sh shot, which
moves the picture back into game coordinates; 44 for a raw capture of the Wine window and the shots
taken before 2026-10-12, where the picture sits 44 px low (docs/re/WINE.md). The bottom 44 rows are
missing from a capture either way, so rows 0..435 are compared."""
import sys
from PIL import Image, ImageChops, ImageDraw, ImageStat
ours = Image.open(sys.argv[1]).convert("RGB")
orig_raw = Image.open(sys.argv[2]).convert("RGB")
yoff = int(sys.argv[4]) if len(sys.argv) > 4 else 0
orig = Image.new("RGB", (640, 480)); orig.paste(orig_raw.crop((0, yoff, 640, 480)), (0, 0))
diff = ImageChops.difference(ours.crop((0, 0, 640, 436)), orig.crop((0, 0, 640, 436)))
print("mean abs difference (rows 0..435):", [round(v, 2) for v in ImageStat.Stat(diff).mean])
sheet = Image.new("RGB", (640 * 3 + 20, 500), (30, 30, 30)); d = ImageDraw.Draw(sheet)
for i, (img, label) in enumerate(((ours, "ours"), (orig, "original (Wine)"), (diff.point(lambda v: min(255, v * 4)), "difference x4"))):
    sheet.paste(img, (i * 650, 20)); d.text((i * 650 + 4, 4), label, fill=(255, 255, 0))
sheet.save(sys.argv[3])
