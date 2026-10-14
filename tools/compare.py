#!/usr/bin/env python3
"""Side-by-side of an engine screenshot and an original-game screenshot taken under Wine.
usage: compare.py <ours.png> <original.png> <out.png>
Wine captures are shifted 44 px down (docs/WINE.md); this is undone before comparing."""
import sys
from PIL import Image, ImageChops, ImageDraw, ImageStat
ours = Image.open(sys.argv[1]).convert("RGB")
orig_raw = Image.open(sys.argv[2]).convert("RGB")
orig = Image.new("RGB", (640, 480)); orig.paste(orig_raw.crop((0, 44, 640, 480)), (0, 0))
diff = ImageChops.difference(ours.crop((0, 0, 640, 436)), orig.crop((0, 0, 640, 436)))
print("mean abs difference (rows 0..435):", [round(v, 2) for v in ImageStat.Stat(diff).mean])
sheet = Image.new("RGB", (640 * 3 + 20, 500), (30, 30, 30)); d = ImageDraw.Draw(sheet)
for i, (img, label) in enumerate(((ours, "ours"), (orig, "original (Wine)"), (diff.point(lambda v: min(255, v * 4)), "difference x4"))):
    sheet.paste(img, (i * 650, 20)); d.text((i * 650 + 4, 4), label, fill=(255, 255, 0))
sheet.save(sys.argv[3])
