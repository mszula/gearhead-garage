#!/usr/bin/env python3
"""The manifest of the browser version's data (docs/WEB.md): how to find the game's files in the
CD's data1.cab, which the server keeps unchanged, and in which order to fetch its 16 KB blocks.

  tools/web_manifest.py data1.cab OUT.manifest [--game DIR] LOG [LOG...]

Each LOG is the log of a run with --read-log on an installed game (log.txt or log.txt.gz of
tools/run_script.sh): the first one should be a normal start that signs in (the campaign's run),
as its reads up to the first screen make the start; the rest of it and of the other logs give the
order of first use. Every block of the needed files comes after them, so the background fetches
all of them in the end; the 8-bit data, the help and the setup programs are never fetched.

With --game, an installed game (tools/latest_game.sh: the CD with every official update): its
needed files that the CD has not, or not alike, go into updates.cab next to OUT, in the cabinet's
own form (10240-byte chunks, each [u16 size][raw DEFLATE]), and the manifest describes the two
files one after the other as one whole (format 2); the runs of the logs are then that game's.

  tools/web_manifest.py --cars DIR OUT.manifest [--game DIR]

makes the optional pack of more cars (docs/WEB.md, "Fan-made cars") from the car files in DIR, those
without the extension .car too: OUT.cab next to the manifest, in the same form. The game's own cars
(--game: whose number it has already) are left out. The two lists at the manifest's end are empty: a
car is fetched when the game reads it. Its header, which the game reads of every car at its start, is
an overlay. The cars of a folder in DIR go into a cabinet of their own, FOLDER.cab, and the manifest
describes them all as one whole (format 2): the game gives them a share of their own among the random
cars, and one cabinet can change (under a new name, as the .cab files are kept for good) without the other.

The format, little-endian, read by src/platform/web_data.cpp and web/data.js:
  "GHGWEB1\\0" (one cabinet) or "GHGWEB2\\0" (parts)
  u32 the whole's size, 32 bytes its SHA-256, u32 block size, u32 block count, 32 bytes per block
  (SHA-256; a part's last block is short)
  1: u16 + bytes: the cabinet's file name
  2: u32 part count, per part: u16 + bytes its file name, u32 size, u32 first block (the parts one
     after the other, each from a block; the offsets below are in the whole)
  u32 file count, per file:
    u16 + bytes: its path in an installed game ('/' separated), u32 size,
    u32 cabinet offset of its first chunk, u32 bytes per chunk unpacked (the last one: the rest),
    u32 chunk count, u16 per chunk: its DEFLATE size (each chunk is [u16 size][raw DEFLATE]),
    u32 overlay count, per overlay: u32 offset, u32 length, the bytes (the cLib archives'
    banner and directory entries, so that opening an archive fetches nothing; a pack's car headers)
  u32 count + u32 block indices: the start, in reading order
  u32 count + u32 block indices: every other block of the needed files, in order of first use
"""
import gzip
import hashlib
import os
import re
import struct
import sys
import zlib

BLOCK = 16384
CARS_BLOCK = 65536  # of a pack of cars, which are read whole
# What the 16-bit game reads: no 8-bit data or drivers, no help, no setup programs
NEEDED_DIRS = ('data\\cars', 'data\\jobs', 'data\\decals')
NEEDED_FILES = (('', 'ghg.exe'), ('data', 'gfx24.dat'), ('data', 'sound16.dat'), ('data', 'scenes.dat'))
FIRST_SCREEN = re.compile(r'\.\.(SignIn|WorkShop) Set Active')


def u32(buf, o):
    return struct.unpack_from('<I', buf, o)[0]


def u16(buf, o):
    return struct.unpack_from('<H', buf, o)[0]


def cstr(buf, o):
    return buf[o:buf.index(b'\0', o)].decode('latin-1')


def cabinet_files(cab):
    """The InstallShield 5 file table (src/formats/installshield.cpp)"""
    if u32(cab, 0) != 0x28635349:
        sys.exit('not an InstallShield cabinet')
    desc = u32(cab, 12)
    table = desc + u32(cab, desc + 12)
    dirs, files = u32(cab, desc + 28), u32(cab, desc + 40)
    offs = [u32(cab, table + 4 * i) for i in range(dirs + files)]
    names = [cstr(cab, table + offs[i]) for i in range(dirs)]
    out = []
    for j in range(dirs, dirs + files):
        p = table + offs[j]
        name_off, dir_idx, flags = u32(cab, p), u32(cab, p + 4), u16(cab, p + 8)
        size, stored, offset = u32(cab, p + 10), u32(cab, p + 14), u32(cab, p + 38)
        if name_off and offset and not flags & 8:
            out.append(dict(name=cstr(cab, table + name_off), dir=names[dir_idx] if dir_idx < dirs else '',
                            flags=flags, size=size, stored=stored, offset=offset))
    return out


def chunks_of(cab, f):
    """[(cabinet offset, DEFLATE size, unpacked bytes)] of a file stored as chunks"""
    out, pos, end = [], f['offset'], f['offset'] + f['stored']
    while pos + 2 <= end:
        n = u16(cab, pos)
        d = zlib.decompressobj(-15)
        data = d.decompress(cab[pos + 2:pos + 2 + n]) + d.flush(zlib.Z_SYNC_FLUSH)
        out.append((pos, n, data))
        pos += 2 + n
    return out


# A car file's chunks (src/game/tags.h): CD_ID, CD_NAME and CD_MINSKILL are its header
TAG_CARFILE, TAG_CARDATA, TAGS_HEADER = 1, 100, (200, 201, 210)

# The cLib archives' key stream (src/game/archive.cpp)
KEY = (b"98ru91nb98fH98ufkfQkRAnf09i09kmvVnSjzAc9iu28rir09akdnBCn289ua9f09aRFnf029ur09akQRtan"
       b"mzlkAvjb983ur9jaopVAkfmlzrWknlRzxc90i3r09uqtARankfnQdf")


def keystream():
    ks, n, k = bytearray(i & 0xFF for i in range(0x400)), len(KEY), 0
    for rnd in range(7):
        for i in range(0x400):
            ks[i] = (ks[i] + rnd + 0x11) & 0xFF
            ks[i] = (KEY[k] * ks[i]) & 0xFF
            j = (i + 0x13D) & 0x3FF
            back = KEY[n - 1 - k]
            k += 1
            ks[j] = (ks[j] + back + ks[i]) & 0xFF
            if k >= n:
                k = 0
    return bytes(ks)


def clib_overlay(data):
    """[(offset, bytes)] of a cLib archive: the banner with the magic, and each directory entry"""
    nul = data.index(b'\0')
    a, b = data[nul + 1:nul + 9], data[nul + 9:nul + 17]
    if bytes(x ^ y for x, y in zip(a, b)) != b'cLib!317':
        return []
    ks = keystream()
    out = [(0, data[:nul + 17])]
    pos = nul + 17
    while pos + 0x13C <= len(data):
        raw = data[pos:pos + 0x13C]
        out.append((pos, raw))
        plain = bytes(raw[i] ^ ks[i] for i in range(0x13C))
        nxt = u32(plain, 0x10) ^ u32(plain, 0x120 + 0x10)
        if nxt <= pos:
            break
        pos = nxt
    return out


def pack(data):
    """[(DEFLATE size, unpacked bytes)] and the bytes of @p data in the cabinet's form"""
    chunks, out = [], bytearray()
    for i in range(0, max(len(data), 1), 10240):
        piece = data[i:i + 10240]
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        z = c.compress(piece) + c.flush()
        chunks.append((len(z), piece))
        out += struct.pack('<H', len(z)) + z
    return chunks, bytes(out)


def game_files(game):
    """{lower-case path: (path, its bytes)} of the needed files of an installed game"""
    out = {}
    for d, _, names in os.walk(game):
        rel = os.path.relpath(d, game).replace(os.sep, '\\')
        rel = '' if rel == '.' else rel
        for n in names:
            if rel.lower() not in NEEDED_DIRS and (rel.lower(), n.lower()) not in NEEDED_FILES:
                continue
            path = (rel.replace('\\', '/') + '/' + n).lstrip('/')
            out[path.lower()] = (path, open(os.path.join(d, n), 'rb').read())
    return out


def read_log(path):
    f = gzip.open(path, 'rt', errors='replace') if path.endswith('.gz') else open(path, errors='replace')
    with f:
        for line in f:
            if line.startswith('READ\t'):
                _, name, off, n = line.rstrip('\n').split('\t')
                yield 'read', (name.replace('\\', '/').lower(), int(off), int(n))
            elif FIRST_SCREEN.search(line):
                yield 'screen', None


def manifest(parts, firsts, whole, files, start, later, block=BLOCK):
    """The manifest of @p files in @p whole, which is @p parts [(name, bytes)] from the blocks @p firsts"""
    ends = [f * block + len(d) for f, (_, d) in zip(firsts, parts)]
    nblocks = (len(whole) + block - 1) // block
    out = bytearray(b'GHGWEB2\0' if len(parts) > 1 else b'GHGWEB1\0')
    out += struct.pack('<I', len(whole)) + hashlib.sha256(b''.join(d for _, d in parts)).digest()
    out += struct.pack('<II', block, nblocks)
    for b in range(nblocks):
        end = next(e for e in ends if b * block < e)
        out += hashlib.sha256(whole[b * block:min((b + 1) * block, end)]).digest()
    if len(parts) > 1:
        out += struct.pack('<I', len(parts))
        for (name, data), first in zip(parts, firsts):
            out += struct.pack('<H', len(name.encode())) + name.encode() + struct.pack('<II', len(data), first)
    else:
        name = parts[0][0].encode()
        out += struct.pack('<H', len(name)) + name
    out += struct.pack('<I', len(files))
    for f in files:
        p = f['path'].encode()
        out += struct.pack('<H', len(p)) + p
        out += struct.pack('<IIII', f['size'], f['offset'], 10240, len(f['chunks']))
        out += b''.join(struct.pack('<H', c[1]) for c in f['chunks'])
        out += struct.pack('<I', len(f['overlay']))
        for o, b in f['overlay']:
            out += struct.pack('<II', o, len(b)) + b
    out += struct.pack('<I', len(start)) + b''.join(struct.pack('<I', b) for b in start)
    out += struct.pack('<I', len(later)) + b''.join(struct.pack('<I', b) for b in later)
    return bytes(out)


def car_header(data):
    """(id, name, the bytes to read up to the last of them) of a car file, or None when it is not one"""
    def children(pos, end):
        while end - pos >= 8:
            tag, size = struct.unpack_from('<II', data, pos)
            if size > end - pos - 8:
                return
            yield tag & 0x0FFFFFFF, pos + 8, size
            pos += 8 + size

    root = next(children(0, len(data)), None)
    if root is None or root[0] != TAG_CARFILE:
        return None
    for tag, pos, size in children(root[1], root[1] + root[2]):
        if tag != TAG_CARDATA:
            continue
        found, end = {}, 0
        for t, p, n in children(pos, pos + size):
            if t in TAGS_HEADER and t not in found:
                found[t], end = data[p:p + n], p + n
            if len(found) == len(TAGS_HEADER):
                car_id, name, _ = (found[t] for t in TAGS_HEADER)
                return struct.unpack('<i', car_id[:4])[0], cstr(name + b'\0', 0), end
    return None


def cars_pack(cars_dir, out_path, game):
    """The pack of the car files in @p cars_dir that @p game (an installed game, or None) has not"""
    known = {}
    if game:
        for path, data in game_files(game).values():
            header = car_header(data) if path.lower().endswith('.car') else None
            if header:
                known[header[0]] = path
    visible = [n for n in sorted(os.listdir(cars_dir), key=str.lower) if not n.startswith('.')]
    folders = [n for n in visible if os.path.isdir(os.path.join(cars_dir, n))]
    files, parts, firsts, whole, own, others = [], [], [], bytearray(), 0, []
    for folder in [''] + folders:
        where = os.path.join(cars_dir, folder)
        cab, start = bytearray(), (len(whole) + CARS_BLOCK - 1) // CARS_BLOCK * CARS_BLOCK
        for n in sorted(os.listdir(where), key=str.lower):
            path = os.path.join(where, n)
            if n.startswith('.') or not os.path.isfile(path):
                continue
            n = folder + '/' + n if folder else n
            data = open(path, 'rb').read()
            header = car_header(data)
            if header is None:
                others.append(n)
                continue
            car_id, name, end = header
            if car_id in known:
                own += 1
                if known[car_id].lower() != 'data/cars/' + n.lower():
                    print('%s (car %d, %s) is left out: %s has that number' % (n, car_id, name, known[car_id]))
                continue
            n = n if n.lower().endswith('.car') else n + '.car'
            known[car_id] = n
            chunks, raw = pack(data)
            pos = start + len(cab)
            f = dict(path=n, size=len(data), offset=pos, stored=len(raw), chunks=[], overlay=[(0, data[:end])])
            for size, piece in chunks:
                f['chunks'].append((pos, size, piece))
                pos += 2 + size
            cab += raw
            files.append(f)
        if cab:
            # (the cabinets one after the other, each from a block)
            whole += bytes(start - len(whole)) + cab
            parts.append(((folder or os.path.splitext(os.path.basename(out_path))[0]) + '.cab', bytes(cab)))
            firsts.append(start // CARS_BLOCK)
    if not files:
        sys.exit('%s has no car file that the game has not' % cars_dir)
    out = manifest(parts, firsts, bytes(whole), files, [], [], CARS_BLOCK)
    for cab_name, cab in parts:
        open(os.path.join(os.path.dirname(os.path.abspath(out_path)), cab_name), 'wb').write(cab)
    open(out_path, 'wb').write(out)
    print('%s: %d cars, %d bytes (%d gzipped); %s of %d MB of car files' % (
        out_path, len(files), len(out), len(zlib.compress(out, 9)),
        ', '.join('%s: %.1f MB' % (cab_name, len(cab) / 1048576) for cab_name, cab in parts),
        sum(f['size'] for f in files) >> 20))
    print('left out: %d cars of the game, %d files that are not cars%s' % (
        own, len(others), ' (%s)' % ', '.join(others) if others else ''))


def main():
    args = sys.argv[1:]
    game = None
    if '--game' in args:
        i = args.index('--game')
        game = args[i + 1]
        del args[i:i + 2]
    if len(args) == 3 and args[0] == '--cars':
        cars_pack(args[1], args[2], game)
        return
    if len(args) < 3 or args[0].startswith('--'):
        sys.exit(__doc__)
    cab_path, out_path, logs = args[0], args[1], args[2:]
    cab = open(cab_path, 'rb').read()
    files = []
    for f in cabinet_files(cab):
        d, n = f['dir'].lower(), f['name'].lower()
        if d not in NEEDED_DIRS and (d, n) not in NEEDED_FILES:
            continue
        if f['flags'] != 4:
            sys.exit('%s: flags %d (only compressed, unsplit files are expected)' % (f['name'], f['flags']))
        f['path'] = (f['dir'].replace('\\', '/') + '/' + f['name']).lstrip('/')
        f['chunks'] = chunks_of(cab, f)
        data = b''.join(c[2] for c in f['chunks'])
        if len(data) != f['size'] or any(len(c[2]) != 10240 for c in f['chunks'][:-1]):
            sys.exit('%s: the chunks are not 10240 bytes each' % f['path'])
        f['overlay'] = clib_overlay(data) if n.endswith('.dat') else []
        f['data'] = data
        files.append(f)

    # The parts: the cabinet from block 0, then what the installed game has that it has not
    parts = [(os.path.basename(cab_path), cab)]
    if game:
        mine = {f['path'].lower(): f for f in files}
        updates = bytearray()
        start = (len(cab) + BLOCK - 1) // BLOCK * BLOCK
        for key, (path, data) in sorted(game_files(game).items()):
            old = mine.get(key)
            if old is not None and old['data'] == data:
                continue
            chunks, raw = pack(data)
            offset, pos = start + len(updates), start + len(updates)
            f = dict(path=old['path'] if old else path, size=len(data), offset=offset, stored=len(raw), chunks=[],
                     overlay=clib_overlay(data) if key.endswith('.dat') else [], data=data)
            for n, piece in chunks:
                f['chunks'].append((pos, n, piece))
                pos += 2 + n
            updates += raw
            if old:
                files[files.index(old)] = f
            else:
                files.append(f)
            print('updates.cab: %s (%s)' % (f['path'], 'changed' if old else 'new'))
        parts.append(('updates.cab', bytes(updates)))
        open(os.path.join(os.path.dirname(os.path.abspath(out_path)), 'updates.cab'), 'wb').write(updates)
    firsts, whole = [], bytearray()
    for _, data in parts:
        whole += b'\0' * ((len(whole) + BLOCK - 1) // BLOCK * BLOCK - len(whole))
        firsts.append(len(whole) // BLOCK)
        whole += data
    whole = bytes(whole)
    ends = [f * BLOCK + len(d) for f, (_, d) in zip(firsts, parts)]

    def block_length(b):
        end = next(e for e in ends if b * BLOCK < e)
        return min(BLOCK, end - b * BLOCK)

    by_path = {f['path'].lower(): f for f in files}

    def blocks_of_read(name, off, n):
        f = by_path.get(name)
        if f is None:
            print('warning: %s is read but not in the manifest' % name, file=sys.stderr)
            return []
        if any(o <= off and off + n <= o + len(b) for o, b in f['overlay']):
            return []
        out = []
        for i in range(off // 10240, min((off + n - 1) // 10240, len(f['chunks']) - 1) + 1):
            pos, size, _ = f['chunks'][i]
            out.extend(range(pos // BLOCK, (pos + size + 1) // BLOCK + 1))
        return out

    start, later, seen = [], [], set()
    for k, log in enumerate(logs):
        in_start = k == 0
        for kind, value in read_log(log):
            if kind == 'screen':
                in_start = False
                continue
            if value[2] <= 0:
                continue
            for b in blocks_of_read(*value):
                if b not in seen:
                    seen.add(b)
                    (start if in_start else later).append(b)
    for f in files:
        first, last = f['offset'] // BLOCK, (f['offset'] + f['stored'] - 1) // BLOCK
        for b in range(first, last + 1):
            if b not in seen:
                seen.add(b)
                later.append(b)

    out = manifest(parts, firsts, whole, files, start, later)
    open(out_path, 'wb').write(out)

    def kb(blocks):
        return sum(block_length(b) for b in blocks) // 1024
    print('%s: %d files, %d bytes (%d gzipped); start %d blocks (%d KB), then %d blocks (%d KB)' % (
        out_path, len(files), len(out), len(zlib.compress(bytes(out), 9)), len(start), kb(start), len(later), kb(later)))


if __name__ == '__main__':
    main()
