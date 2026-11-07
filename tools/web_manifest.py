#!/usr/bin/env python3
"""The manifest of the browser version's data (docs/WEB.md): how to find the game's files in the
CD's data1.cab, which the server keeps unchanged, and in which order to fetch its 16 KB blocks.

  tools/web_manifest.py data1.cab OUT.manifest LOG [LOG...]

Each LOG is the log of a run with --read-log on an installed game (log.txt or log.txt.gz of
tools/run_script.sh): the first one should be a normal start that signs in (the campaign's run),
as its reads up to the first screen make the start; the rest of it and of the other logs give the
order of first use. Every block of the needed files comes after them, so the background fetches
all of them in the end; the 8-bit data, the help and the setup programs are never fetched.

The format, little-endian, read by src/platform/web_data.cpp and web/data.js:
  "GHGWEB1\\0"
  u32 cabinet size, 32 bytes its SHA-256, u32 block size, u32 block count, 32 bytes per block (SHA-256)
  u16 + bytes: the cabinet's file name
  u32 file count, per file:
    u16 + bytes: its path in an installed game ('/' separated), u32 size,
    u32 cabinet offset of its first chunk, u32 bytes per chunk unpacked (the last one: the rest),
    u32 chunk count, u16 per chunk: its DEFLATE size (each chunk is [u16 size][raw DEFLATE]),
    u32 overlay count, per overlay: u32 offset, u32 length, the bytes (the cLib archives'
    banner and directory entries, so that opening an archive fetches nothing)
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


# The cLib archives' key stream (src/game/archive.cpp, re/tools/ghg/cdat.py)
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


def read_log(path):
    f = gzip.open(path, 'rt', errors='replace') if path.endswith('.gz') else open(path, errors='replace')
    with f:
        for line in f:
            if line.startswith('READ\t'):
                _, name, off, n = line.rstrip('\n').split('\t')
                yield 'read', (name.replace('\\', '/').lower(), int(off), int(n))
            elif FIRST_SCREEN.search(line):
                yield 'screen', None


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    cab_path, out_path, logs = sys.argv[1], sys.argv[2], sys.argv[3:]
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
        files.append(f)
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

    nblocks = (len(cab) + BLOCK - 1) // BLOCK
    out = bytearray(b'GHGWEB1\0')
    out += struct.pack('<I', len(cab)) + hashlib.sha256(cab).digest()
    out += struct.pack('<II', BLOCK, nblocks)
    for b in range(nblocks):
        out += hashlib.sha256(cab[b * BLOCK:(b + 1) * BLOCK]).digest()
    name = os.path.basename(cab_path).encode()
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
    open(out_path, 'wb').write(out)

    def kb(blocks):
        return sum(min(BLOCK, len(cab) - b * BLOCK) for b in blocks) // 1024
    print('%s: %d files, %d bytes (%d gzipped); start %d blocks (%d KB), then %d blocks (%d KB)' % (
        out_path, len(files), len(out), len(zlib.compress(bytes(out), 9)), len(start), kb(start), len(later), kb(later)))


if __name__ == '__main__':
    main()
