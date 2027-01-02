#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The cars on the web page (site/): takes their pictures in the game and keeps their list.

  tools/site_cars.py DIR [--game DIR] [--again] [ID...]

DIR is the folder the browser's pack of cars is made from (tools/web_manifest.py --cars): the cars in
it are the players', those of a folder in it are this port's own. --game is an installed game, whose
cars are listed too (default: $GHG_DATA, else ./data).

For each car that has none yet, the game takes the camera's ray-traced photo into
site/assets/cars/ID.webp; this port's own get a turntable of 42 photos, ID-turn.webp, too. --again
takes them all anew, and car numbers (IDs) only those cars'. A new car gets a line in
site/assets/cars/cars.json, which the two pages read. Its number, name, origin and skill come from the
car; the rest is written by hand, and kept:

  kind     street, rod, race, truck, screen or odd: the catalogue's filter (street unless you change
           it); the home page shows its own of the kind screen apart, the others by their year
  pick     true: among the few players' cars that the home page shows
  colour, text
           what the home page says of a car of our own
  by       who made it, where known
  turn     how many 42nds of a turn to turn the car further for its photo (21: it drives backwards)
  seed     what to draw its state from instead of its number: a car can come without its hood

Needs Pillow and the game's files. Every random number comes from the car's own number (or its seed),
so that the same car always gets the same paint.
"""
import argparse
import concurrent.futures
import json
import os
import struct
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'site', 'assets', 'cars')
LIST = os.path.join(OUT, 'cars.json')
FIELDS = ('id', 'name', 'origin', 'kind', 'skill', 'colour', 'text', 'by', 'pick', 'turn', 'seed')
ORIGINS = ('ours', 'players', 'game')

TURNS = 42                         # presses of the right arrow in a full turn
BACKDROP = (74, 73, 74)            # what the game clears the view to; --viewport of the page
LOGO = (0, 0, 72, 114)             # the camera's logo in the corner
PHOTO_BOX, PHOTO_SIZE = (20, 42, 580, 462), (480, 360)
TURN_BOX = (20, 68, 620, 428)      # 600 x 360: 42 of them are as high as a WebP may be

# The camera tool, and the view a little from above
START = ['wait 4000', 'click 445 197', 'wait 800', 'keydown up', 'wait 70', 'keyup up', 'wait 1200',
         'move 200 220', 'frames 3']


def script(shots, first, step):
    """Photos p00.png, p01.png...: the first after that many presses of the right arrow"""
    lines = START + ['key right'] * first + ['wait 1500']
    for i in range(shots):
        lines += ['down', 'wait 1500', 'shot @RUN@/p%02d.png' % i, 'up', 'wait 800']
        lines += ['key right'] * step + ['wait 1200']
    return '\n'.join(lines + ['quit']) + '\n'


def read_car(path):
    """The number, the name and the least skill of a car file (CD_ID, CD_NAME and CD_MINSKILL)"""
    with open(path, 'rb') as f:
        buf = f.read()

    def chunks(pos, end):
        while pos + 8 <= end:
            tag, size = struct.unpack_from('<II', buf, pos)
            yield tag & 0xFFFFFFF, pos + 8, size
            pos += 8 + size

    car = dict(skill=0)
    for tag, pos, size in chunks(0, len(buf)):
        for tag2, pos2, size2 in chunks(pos, pos + size) if tag == 1 else ():
            for tag3, pos3, size3 in chunks(pos2, pos2 + size2) if tag2 == 100 else ():
                if tag3 == 200:
                    car['id'] = struct.unpack_from('<i', buf, pos3)[0]
                elif tag3 == 201:
                    car['name'] = ' '.join(buf[pos3:pos3 + size3].split(b'\0')[0].decode('latin-1').split())
                elif tag3 == 210:
                    car['skill'] = struct.unpack_from('<i', buf, pos3)[0]
    return car if 'id' in car and 'name' in car else None


def find_cars(folder, game):
    """{number: car} with the path and the origin of each; the game's own number wins, as in the game"""
    places = [(os.path.join(game, 'Data', 'Cars'), 'game')]
    places += [(e.path, 'ours') for e in sorted(os.scandir(folder), key=lambda e: e.name) if e.is_dir()]
    places += [(folder, 'players')]
    cars = {}
    for place, origin in places:
        for name in sorted(os.listdir(place), key=str.lower):
            path = os.path.join(place, name)
            if name.startswith('.') or not os.path.isfile(path):
                continue
            try:
                car = read_car(path)
            except struct.error:
                car = None
            if car and car['id'] not in cars:
                cars[car['id']] = dict(car, path=path, origin=origin)
    return cars


def photos(binary, game, car, shots, first, samples):
    """The camera's photos of a car, its logo painted over"""
    with tempfile.TemporaryDirectory() as run:
        with open(os.path.join(run, 'script.txt'), 'w') as f:
            f.write(script(shots, first, 1).replace('@RUN@', run))
        options = ['--data', game, '--saves', os.path.join(run, 'saves'), '--config', os.path.join(run, 'g.cfg'),
                   '--script', os.path.join(run, 'script.txt'), '--novsync', '--mute', '--virtual-time']
        os.mkdir(os.path.join(run, 'saves'))
        if car['origin'] != 'game':
            # (alone in a folder, and with the extension that some of the players' files lack)
            os.mkdir(os.path.join(run, 'cars'))
            os.symlink(os.path.realpath(car['path']), os.path.join(run, 'cars', 'car.car'))
            options += ['--cars', os.path.join(run, 'cars')]
        for setting in ('gearhead_carid=%d' % car['id'], 'gearhead_seed=%d' % car.get('seed', car['id']), 'renderer=software',
                        'antialiasing=ssaa', 'texture_filter=trilinear', 'photo=raytraced', 'photo_samples=%d' % samples,
                        'render_threads=2'):
            options += ['--set', setting]
        subprocess.run([binary] + options, check=True, timeout=1800, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, env=dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy'))
        out = []
        for i in range(shots):
            picture = Image.open(os.path.join(run, 'p%02d.png' % i)).convert('RGB')
            # The backdrop alone is in every photo's corners: without it this is no photo (no such car)
            if picture.getpixel((600, 20)) != BACKDROP:
                raise RuntimeError('no photo of car %d, %s' % (car['id'], car['name']))
            picture.paste(BACKDROP, LOGO)
            out.append(picture)
        return out


def take(binary, game, car, turn, again):
    still, sprite = (os.path.join(OUT, '%d%s.webp' % (car['id'], end)) for end in ('', '-turn'))
    done = []
    if again or not os.path.exists(still):
        picture = photos(binary, game, car, 1, (5 + turn) % TURNS, 32)[0]
        picture.crop(PHOTO_BOX).resize(PHOTO_SIZE, Image.LANCZOS).save(still, quality=84, method=6)
        done.append(still)
    if car['origin'] == 'ours' and (again or not os.path.exists(sprite)):
        width, height = TURN_BOX[2] - TURN_BOX[0], TURN_BOX[3] - TURN_BOX[1]
        strip = Image.new('RGB', (width, height * TURNS))
        for i, picture in enumerate(photos(binary, game, car, TURNS, 0, 48)):
            strip.paste(picture.crop(TURN_BOX), (0, i * height))
        strip.save(sprite, quality=72, method=6)
        done.append(sprite)
    return done


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder')
    parser.add_argument('ids', nargs='*', type=int)
    parser.add_argument('--game', default=os.environ.get('GHG_DATA', os.path.join(ROOT, 'data')))
    parser.add_argument('--again', action='store_true')
    args = parser.parse_args()
    binary = os.environ.get('GHG_BIN') or next((b for b in (os.path.join(ROOT, 'build', p, 'gearhead-garage')
                                                             for p in ('macos', 'linux')) if os.path.exists(b)), None)
    if not binary:
        sys.exit('no gearhead-garage executable (set GHG_BIN)')

    os.makedirs(OUT, exist_ok=True)
    listed = {}
    if os.path.exists(LIST):
        with open(LIST, encoding='utf-8') as f:
            listed = {car['id']: car for car in json.load(f)}
    found = find_cars(args.folder, args.game)
    for number, car in found.items():
        car['seed'] = listed.get(number, {}).get('seed', number)
    for number in sorted(set(listed) - set(found)):
        print('listed, but not in the folders: %d, %s' % (number, listed[number]['name']))

    wanted = [car for car in found.values() if not args.ids or car['id'] in args.ids]
    failed = set()
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        jobs = {pool.submit(take, binary, os.path.realpath(args.game), car,
                            listed.get(car['id'], {}).get('turn', 0), args.again): car for car in wanted}
        for job in concurrent.futures.as_completed(jobs):
            car = jobs[job]
            try:
                for path in job.result():
                    print('%s  %s, %d KB' % (car['name'], os.path.basename(path), os.path.getsize(path) // 1024), flush=True)
            except (RuntimeError, OSError, subprocess.SubprocessError) as e:
                failed.add(car['id'])
                print('%s: %s' % (car['name'], e), flush=True)

    for car in found.values():
        if car['id'] not in listed and car['id'] not in failed and os.path.exists(os.path.join(OUT, '%d.webp' % car['id'])):
            listed[car['id']] = dict({k: car[k] for k in ('id', 'name', 'origin', 'skill')}, kind='street')
            print('new in the list: %d, %s' % (car['id'], car['name']))
    # A car a line: easy to edit, and to read in a diff. Ours stay in the order they were put in, as the
    # home page starts with the first; the others go by name
    cars = sorted(listed.values(), key=lambda c: (ORIGINS.index(c['origin']),
                                                  '' if c['origin'] == 'ours' else c['name'].lstrip("'#").lower()))
    with open(LIST, 'w', encoding='utf-8') as f:
        f.write('[\n' + ',\n'.join(json.dumps({k: c[k] for k in FIELDS if k in c}, ensure_ascii=False) for c in cars) + '\n]\n')
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
