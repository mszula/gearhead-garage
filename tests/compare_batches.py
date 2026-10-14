#!/usr/bin/env python3
"""Compares two runs of tests/run_all.sh: the screenshots pixel by pixel and the logs line by line.
usage: tests/compare_batches.py runs/batch-A.txt runs/batch-B.txt
Runs use virtual time, so the same build gives the same pictures; a difference is a change in
behaviour (or in the rendering). Needs Pillow."""
import os
import re
import sys

from PIL import Image, ImageChops


def runs(listing):
    d = {}
    for line in open(listing):
        p = line.split()
        if len(p) >= 6 and p[1] == 'exit':
            d[p[0]] = p[-1]
    return d


# Lines that name the run directory or carry timings differ between runs
NOISE = re.compile(r'runs/\d{8}-\d{6}|perf [a-z_]*:')


def main():
    a, b = runs(sys.argv[1]), runs(sys.argv[2])
    changed = 0
    for name in sorted(a):
        if name not in b:
            continue
        ra, rb = a[name], b[name]
        diffs = []
        for f in sorted(x for x in os.listdir(ra) if x.endswith('.png')):
            pb = os.path.join(rb, f)
            if not os.path.exists(pb):
                diffs.append(f + ' missing')
                continue
            d = ImageChops.difference(Image.open(os.path.join(ra, f)).convert('RGB'), Image.open(pb).convert('RGB'))
            box = d.getbbox()
            if box:
                diffs.append('%s differs in %s' % (f, box))
        la = [l for l in open(os.path.join(ra, 'log.txt')) if not NOISE.search(l)]
        lb = [l for l in open(os.path.join(rb, 'log.txt')) if not NOISE.search(l)]
        if la != lb:
            diffs.append('log differs')
        if diffs:
            changed += 1
        print('%-16s %s' % (name, '; '.join(diffs) if diffs else 'same'))
    print('%d of %d scripts changed' % (changed, len([n for n in a if n in b])))
    return 1 if changed else 0


sys.exit(main())
