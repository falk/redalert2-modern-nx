#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile a v1 or VERA HD-2D art ZIP against local MIX files for Switch."""
import argparse
import ctypes
import functools
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

ENTRY = struct.Struct('<IHHIIII')  # CRC, dimensions, type, offset, packed length, packed CRC
HEADER = struct.Struct('<8sIII')


def shape(data, i):
    w, h, flags = struct.unpack_from('<HHH', data, 12 + i*24)
    start, = struct.unpack_from('<I', data, 28 + i*24)
    if flags < 2:
        pixels = data[start:start+w*h]
        return pixels, pixels, 0
    pos = start
    pixels = bytearray()
    for _ in range(h):
        length, = struct.unpack_from('<H', data, pos)
        row = data[pos+2:pos+length]
        pos += length
        if flags == 3:
            decoded = bytearray()
            stream = iter(row)
            for value in stream:
                if value:
                    decoded.append(value)
                else:
                    decoded.extend(bytes(next(stream)))
            row = decoded
        pixels.extend(row[:w])
        pixels.extend(bytes(max(0, w-len(row))))
    return data[start:pos], pixels, 1


def sources(assets, lookup):
    for path, (kind, _, _, records) in assets.items():
        data = lookup(path)
        for i, record in enumerate(records):
            if not record:
                continue
            if kind == 'shp':
                if record[2] is not None:
                    yield record[2], lambda: shape(data, i)
            else:
                start, = struct.unpack_from('<I', data, 16+4*i)
                diamond = data[start+52:start+952]
                def tile():
                    pixels = bytearray(1800)
                    offset = 0
                    for y in range(30):
                        n = 4*min(y+1, 29-y)
                        x = y*60+(60-n)//2
                        pixels[x:x+n] = diamond[offset:offset+n]
                        offset += n
                    return diamond, pixels, 2
                yield record[2], tile
                if record[5] is not None:
                    off, = struct.unpack_from('<I', data, start+8)
                    w, h = struct.unpack_from('<II', data, start+28)
                    extra = data[start+off:start+off+w*h]
                    yield record[5], lambda: (extra, extra, 3)


def compile_pack(args, archive, convert, RaMix):
    info = json.loads(archive.read('manifest.json'))
    if (info['version'], info['scale']) != (1, 2):
        raise ValueError('Expected v1 2x pack')
    files = {f.name.lower(): f for f in args.game.iterdir()}
    for name, digest in info['inputs_sha256'].items():
        with files[name].open('rb') as src:
            if hashlib.file_digest(src, 'sha256').hexdigest() != digest:
                raise ValueError('Source mismatch: '+name)

    @functools.cache
    def directory(name):
        return RaMix(data=lookup(name), name=name)

    def lookup(name):
        if '/' not in name:
            return memoryview(files[name].read_bytes())
        parent, ident = name.rsplit('/', 1)
        mix = directory(parent)
        start, length = mix.index[int(ident, 16)]
        return mix.data[start:start+length]

    @functools.cache
    def palette(name):
        return archive.read('palettes/'+name+'.pal')

    def frames():
        seen = set()
        for i, decode in sources(info['assets'], lookup):
            if i is None or i in seen:
                continue
            seen.add(i)
            width, height, pal, _, rgba = info['frames'][i]
            if not rgba or pal == 'cameo':
                continue
            w, h = width//2, height//2
            encoded, pixels, kind = decode()
            key = (zlib.crc32(encoded), w, h, kind)
            png = archive.read(f'rgba/{i:05d}.png')
            yield key, png, palette(pal), bytes(pixels), pal.startswith('unit')

    write_pack(args.output, frames(), convert)


def write_pack(output, frames, convert):
    output.parent.mkdir(parents=True, exist_ok=True)
    entries = {}
    tmp = output.with_suffix('.partial')
    with tempfile.TemporaryFile(dir=output.parent) as body:
        for key, png, pal, pixels, team in frames:
            if key in entries:
                continue
            _, w, h, kind = key
            if len(pixels) != w*h or len(pal) != 768 or not (0 < w <= 1280 and 0 < h <= 720):
                raise ValueError(f'Bad source dimensions or palette for {key}')
            block = ctypes.create_string_buffer(w*h*8)
            if not convert(png, len(png), pal, pixels, w, h, int(team), block):
                raise ValueError(f'Bad 2x artwork for {key}')
            packed = zlib.compress(block, 2)
            entries[key] = (body.tell(), len(packed), zlib.crc32(packed))
            body.write(packed)
        if not entries:
            raise ValueError('No matching frames. Output left unchanged.')
        if len(entries) > 120000 or body.tell() > 1500000000:
            raise ValueError('Pack exceeds Switch reader limits')
        table = b''.join(ENTRY.pack(*k, *entries[k]) for k in sorted(entries))
        print(len(entries), 'frames,', body.tell(), 'compressed bytes')
        with tmp.open('wb') as out:
            out.write(HEADER.pack(b'RA2HD2X\0', len(entries), body.tell(), zlib.crc32(table)))
            out.write(table)
            body.seek(0)
            while chunk := body.read(1 << 20):
                out.write(chunk)
    tmp.replace(output)


def load_mix_reader(parser, directory):
    # Also support a sibling OpenCNC3D checkout and readers installed on PYTHONPATH.
    reader = directory or Path(__file__).resolve().parents[2] / 'OpenCNC3D/tools/ra3d'
    if (reader / 'ramix.py').is_file():
        sys.path.insert(0, str(reader))
    elif directory:
        parser.error(f'No ramix.py in {reader}')
    try:
        from ramix import RaMix
    except ModuleNotFoundError as e:
        if e.name != 'ramix':
            raise
        parser.error("Pass --ramix with the directory containing OpenCNC3D's ramix.py")
    return RaMix


def build_converter(work):
    lib = Path(work)/'convert.so'
    subprocess.run(['c++', '-O3', '-std=c++17', '-fPIC', '-shared',
                    Path(__file__).with_name('switch_asset_pixels.cpp'), '-lpng', '-o', lib], check=True)
    return ctypes.CDLL(str(lib))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path, help='folder containing ra2.mix and optionally ra2md.mix')
    parser.add_argument('archive', type=Path)
    parser.add_argument('output', type=Path, help='destination .r2hd file (replaced on success)')
    parser.add_argument('--ramix', type=Path, help="directory containing OpenCNC3D's ramix.py")
    parser.add_argument('--hd2d', action='store_true', help='Import a VERA HD-2D art ZIP instead of a v1 ZIP')
    args = parser.parse_args()
    if args.archive.resolve() == args.output.resolve():
        parser.error('Choose an output path separate from the source ZIP')
    RaMix = load_mix_reader(parser, args.ramix)
    with tempfile.TemporaryDirectory() as work, zipfile.ZipFile(args.archive) as archive:
        converter = build_converter(work)
        if args.hd2d:
            from switch_hd2d import import_hd2d
            import_hd2d(args, archive, converter, write_pack, shape, RaMix)
        else:
            compile_pack(args, archive, converter.convert_frame, RaMix)
    print('Wrote', args.output)
