#!/usr/bin/env python3
"""Runs an automation script once per graphics configuration and puts the same part of one of its
screenshots side by side, labelled (docs/GRAPHICS.md). Needs Pillow.

usage: tools/graphics_compare.py [--crop X0,Y0,X1,Y1] [--scale N] [--args "key=value ..."]
           OUT.png SCRIPT.txt SHOT.png "LABEL: key=value ..." ...

Each configuration is a label and the settings of its run, e.g.
    tools/graphics_compare.py --args "gearhead_carid=4 gearhead_seed=5" --crop 5,85,385,342 --scale 2 \\
        runs/graphics/aa.png tests/scripts/graphics.txt g1_side.png "original:" "ssaa: antialiasing=ssaa"
GHG_BIN picks the executable (default: build/macos-gles2/gearhead-garage, which has both renderers);
GHG_DATA the game data. The runs stay in runs/ like any other; their directories are printed."""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    args = sys.argv[1:]
    crop, scale, extra = None, 1, []
    while args and args[0].startswith('--'):
        opt = args.pop(0)
        if opt == '--crop':
            crop = tuple(int(v) for v in args.pop(0).split(','))
        elif opt == '--scale':
            scale = int(args.pop(0))
        elif opt == '--args':
            extra = args.pop(0).split()
        else:
            sys.exit(__doc__)
    if len(args) < 4:
        sys.exit(__doc__)
    out, script, shot, configs = args[0], args[1], args[2], args[3:]
    env = dict(os.environ)
    env.setdefault('GHG_BIN', os.path.join(ROOT, 'build/macos-gles2/gearhead-garage'))
    tiles = []
    for config in configs:
        label, _, settings = config.partition(':')
        res = subprocess.run([os.path.join(ROOT, 'tools/run_script.sh'), script] + extra + settings.split(),
                             env=env, capture_output=True, text=True)
        run = res.stdout.split('\n')[0].split('-> ')[-1]
        print('%-40s %s' % (label, run))
        img = Image.open(os.path.join(run, shot)).convert('RGB')
        if crop:
            img = img.crop(crop)
        tiles.append((label.strip(), img.resize((img.width * scale, img.height * scale), Image.NEAREST)))
    w, h = tiles[0][1].size
    cols = 1 if w > 700 else 2
    rows = (len(tiles) + cols - 1) // cols
    pad = 18
    sheet = Image.new('RGB', (cols * w + (cols - 1) * 4, rows * (h + pad)), (40, 40, 40))
    draw = ImageDraw.Draw(sheet)
    for i, (label, img) in enumerate(tiles):
        x, y = (i % cols) * (w + 4), (i // cols) * (h + pad)
        draw.text((x + 4, y + 3), label, fill=(255, 255, 0))
        sheet.paste(img, (x, y + pad))
    sheet.save(out)
    print('->', out)


if __name__ == '__main__':
    main()
