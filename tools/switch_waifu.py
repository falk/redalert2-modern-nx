#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a local Waifu2x 2x Switch pack directly from an installed RA2 game.

Requires Python 3.11+, Pillow, a C++17 compiler, libpng headers, OpenCNC3D's
ramix.py in its original checkout, and waifu2x-ncnn-vulkan with models-cunet.
No art, executable or model is downloaded. Keep the output for personal use.
"""
import argparse
from dataclasses import dataclass
from itertools import islice
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

from PIL import Image
from switch_assets import build_converter, load_mix_reader, shape, write_pack
from switch_hd2d import contents, mix_id, png, tiles

THEATERS = dict(temperat='tem', snow='sno', urban='urb', urbann='ubn', desert='des', lunar='lun')
ISO = {mix_id(f'iso{suffix}{md}.mix'): suffix for suffix in THEATERS.values() for md in ('', 'md')}
ISO.update({mix_id('isotemp.mix'): 'tem', mix_id('isosnow.mix'): 'sno'})
UNIT = {**ISO, **{mix_id(name+'.mix'): suffix for name, suffix in THEATERS.items()},
        mix_id('snowmd.mix'): 'sno'}
SIZE = 1024
PAD = 10
BACKGROUND = (52, 60, 64)


def ini(data):
    sections = {}
    section = {}
    for line in data.decode('latin1').upper().splitlines():
        line = line.partition(';')[0].strip()
        if line.startswith('['):
            section = sections.setdefault(line[1:].partition(']')[0], {})
        elif '=' in line:
            key, value = line.split('=', 1)
            section[key.strip()] = value.strip()
    return sections


def sprite_ids(config):
    """Match the original pack's infantry, structures and building animations."""
    ids = set()

    def add(name):
        if not name:
            return
        ids.add(mix_id(name+'.shp'))
        if len(name) > 2 and name[0] in 'NGYCAT' and name[1] in 'AG':
            ids.update(mix_id(name[0]+letter+name[2:]+'.shp') for letter in 'AGTSUDLN')

    for suffix in ('', 'md'):
        if 'rules'+suffix+'.ini' not in config:
            continue
        rules = ini(config['rules'+suffix+'.ini'])
        art = ini(config['art'+suffix+'.ini'])
        for group in ('INFANTRYTYPES', 'BUILDINGTYPES'):
            for unit in rules.get(group, {}).values():
                name = rules.get(unit, {}).get('IMAGE', unit)
                name = art.get(name, {}).get('IMAGE', name)
                add(name)
                if group == 'BUILDINGTYPES':
                    for key, value in art.get(name, {}).items():
                        if key in ('BUILDUP', 'IDLE', 'BIBSHAPE') or (
                            'ANIM' in key and key.endswith(('ANIM', 'ONE', 'TWO', 'THREE', 'FOUR', 'DAMAGED'))
                        ):
                            add(value)
                    add(name+'MK')
                    for letter in 'ABCDEF':
                        add(name+'_'+letter)
                        add(name+'_'+letter+'D')
    return ids


@dataclass
class Frame:
    key: tuple
    pixels: bytes
    palette: bytes
    team: bool
    transparent: bool


def collect(game, reader):
    # The existing MIX walker visits the expansion patch first. Keep its INI overrides.
    configs = {mix_id(n): n for n in ('rules.ini', 'rulesmd.ini', 'art.ini', 'artmd.ini')}
    colors = {mix_id(p+t+'.pal'): p+t for p in ('unit', 'iso') for t in THEATERS.values()}
    palettes, config = {}, {}
    # Keep a reference to each archive slice until we know the INI and palette choices.
    archives = {name: [] for name in ('expandmd01.mix', 'ra2.mix', 'ra2md.mix')}
    archive = None

    def open_mix(data, name):
        nonlocal archive
        if name.endswith('.mix'):
            archive = archives.get(name)
        return reader(data=data, name=name)

    for parent, ident, data in contents(game, open_mix):
        if archive is None:
            continue
        archive.append((parent, ident, data))
        if ident in configs:
            config.setdefault(configs[ident], bytes(data))
        if ident in colors and len(data) == 768 and max(data) <= 63:
            palettes.setdefault(colors[ident], bytes(data))
    if not {'rules.ini', 'art.ini'} <= config.keys():
        raise ValueError('Missing game configuration. Point the command at your original RA2 installation.')
    wanted = sprite_ids(config)
    frames = {}
    seen = set()

    def add(raw, pixels, w, h, kind, palette, transparent):
        if not (0 < w <= SIZE-2*PAD and 0 < h <= 720 and len(pixels) == w*h):
            raise ValueError(f'Unsupported frame size {w}x{h}')
        # Multiple encodings of the same pixels share one image in the original v1 pack.
        pixels = bytes(pixels)
        image = (palette, transparent, w, h, pixels)
        if image in seen or (transparent and not any(pixels)):
            return
        seen.add(image)
        key = (zlib.crc32(raw), w, h, kind)
        if key in frames:
            return
        if palette not in palettes:
            raise ValueError(f'Missing {palette}.pal in installed game')
        frames[key] = Frame(key, pixels, palettes[palette], palette.startswith('unit'), transparent)

    # Match the order of the v1 pack, including the original palette on shared frames.
    cameos = {mix_id('cameo.mix'), mix_id('cameomd.mix')}
    for entries in archives.values():
        for parent, ident, data in entries:
            if ident not in wanted or parent in cameos:
                continue
            flags, width, height, count = struct.unpack_from('<4H', data)
            if flags or not (width and height and count and 8+24*count <= len(data)):
                continue
            palette = 'unit'+UNIT.get(parent, 'tem')
            for i in range(count):
                w, h, mode, start = struct.unpack_from('<HHH10xI', data, 12+i*24)
                if not start or not w or not h:
                    continue
                if mode > 3 or w > width or h > height or not 8+24*count <= start < len(data):
                    raise ValueError(f'Invalid SHP entry {ident:08X}, frame {i}')
                raw, pixels, kind = shape(data, i)
                add(raw, pixels, w, h, kind, palette, bool(mode & 1))
    for name in ('ra2.mix', 'ra2md.mix', 'expandmd01.mix'):
        for parent, ident, data in archives[name]:
            if data[8:16] == struct.pack('<II', 60, 30):
                palette = 'iso'+ISO.get(parent, 'tem')
                for parts, _ in tiles(data):
                    for kind, raw, pixels, _, _, w, h in parts:
                        add(raw, pixels, w, h, kind, palette, True)
    return list(frames.values())


def sheets(frames):
    # Sort tall frames first. A neutral gutter isolates adjacent sprites during inference.
    page = []
    x = y = PAD
    row = 0
    for frame in sorted(frames, key=lambda f: -f.key[2]):
        _, w, h, _ = frame.key
        if x+w+PAD > SIZE:
            x, y, row = PAD, y+row+2*PAD, 0
        if y+h+PAD > SIZE:
            yield page
            page, x, y, row = [], PAD, PAD, 0
        page.append((frame, x, y))
        x += w+2*PAD
        row = max(row, h)
    if page:
        yield page


def mask(frame):
    if frame.transparent:
        return Image.frombytes('L', frame.key[1:3], frame.pixels).point([0]+[255]*255)
    return None


def render(page):
    image = Image.new('RGB', (SIZE, SIZE), BACKGROUND)
    for frame, x, y in page:
        pixels = Image.frombytes('P', frame.key[1:3], frame.pixels)
        pixels.putpalette(bytes((v*255+31)//63 for v in frame.palette))
        image.paste(pixels.convert('RGB'), (x, y), mask(frame))
    return image


def upscale(frames, executable, models, gpu, tile):
    pages = list(sheets(frames))
    batches = iter(enumerate(pages))
    while batch := list(islice(batches, 24)):
        with tempfile.TemporaryDirectory(prefix='ra2-waifu-') as tmp:
            src, dst = Path(tmp)/'input', Path(tmp)/'output'
            src.mkdir()
            dst.mkdir()
            print(f'Processing sheets {batch[0][0]+1}–{batch[-1][0]+1} of {len(pages)}', flush=True)
            for i, page in batch:
                render(page).save(src/f'{i:05}.png', compress_level=1)
            command = [executable, '-i', src, '-o', dst, '-m', models, '-s', '2', '-n', '-1',
                       '-t', str(tile), '-j', '2:1:3', '-f', 'png']
            if gpu is not None:
                command.extend(['-g', str(gpu)])
            subprocess.run(command, check=True)
            for i, page in batch:
                with Image.open(dst/f'{i:05}.png') as result:
                    if result.size != (SIZE*2, SIZE*2):
                        raise ValueError(f'Wrong output size on sheet {i}')
                    image = result.convert('RGB')
                for frame, x, y in page:
                    _, w, h, _ = frame.key
                    crop = image.crop((2*x, 2*y, 2*(x+w), 2*(y+h)))
                    alpha = mask(frame)
                    if alpha is not None:
                        crop.putalpha(alpha.resize(crop.size, Image.Resampling.NEAREST))
                    yield frame.key, png(crop), frame.palette, frame.pixels, frame.team


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path, help='folder containing ra2.mix and optionally ra2md.mix')
    parser.add_argument('--ramix', type=Path, help="directory containing OpenCNC3D's ramix.py")
    parser.add_argument('--waifu', type=Path, help='path to waifu2x-ncnn-vulkan (defaults to PATH)')
    parser.add_argument('--output', type=Path, default=Path('build/enhanced.r2hd'),
                        help='new pack path (default: %(default)s)')
    parser.add_argument('--gpu', type=int, help='Vulkan GPU index, e.g. 0')
    parser.add_argument('--tile', type=int, choices=(64, 128, 256, 512), default=256)
    parser.add_argument('--scan', action='store_true', help='count matching frames without running the GPU')
    args = parser.parse_args()
    if not args.game.is_dir() or not any(p.name.lower() == 'ra2.mix' for p in args.game.iterdir()):
        parser.error('Choose your game directory containing ra2.mix')
    RaMix = load_mix_reader(parser, args.ramix)
    if not args.scan:
        if args.output.suffix.lower() != '.r2hd' or args.output.exists():
            parser.error('Choose an unused .r2hd output path')
        binary = args.waifu or shutil.which('waifu2x-ncnn-vulkan')
        if not binary or not Path(binary).is_file():
            parser.error('Pass --waifu with the path to waifu2x-ncnn-vulkan')
        executable = Path(binary).resolve()
        models = executable.parent/'models-cunet'
        if not models.is_dir():
            parser.error(f'Missing {models}. Keep the Waifu2x release folder together.')
    frames = collect(args.game, RaMix)
    print(f'{len(frames):,} unique frames, {len(list(sheets(frames))):,} sheets', flush=True)
    if not frames:
        parser.error('No matching frames')
    if args.scan:
        return
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        converter = build_converter(tmp)
        source = upscale(frames, executable, models, args.gpu, args.tile)
        pack = Path(tmp)/'enhanced.r2hd'
        write_pack(pack, source, converter.convert_frame)
        args.output.hardlink_to(pack)
    print('Wrote', args.output)


if __name__ == '__main__':
    main()
