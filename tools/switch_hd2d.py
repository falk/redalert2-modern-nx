# SPDX-License-Identifier: GPL-3.0-or-later
"""Read VERA HD-2D sprite and terrain art from a ZIP, without installing a mod."""
import ctypes
import io
import re
import struct
import zlib

from PIL import Image


def picture_index(archive):
    files = {}
    for entry in archive.infolist():
        name = entry.filename.replace('\\', '/').lower()
        if name in files:
            raise ValueError(f'Ambiguous ZIP member: {name}')
        files[name] = entry
    roots = [name[:-13] for name in files if name == 'reference.pal'
             or name.endswith('/hd_art/pack/reference.pal') or name == 'hd_art/pack/reference.pal']
    if len(roots) != 1:
        raise ValueError('Expected one hd_art/pack/reference.pal')
    root, = roots
    ref = files[root+'reference.pal']
    if ref.file_size != 768:
        raise ValueError('Expected an unencoded 768-byte reference.pal')
    palette = archive.read(ref)
    if max(palette) > 63:
        raise ValueError('Expected a 6-bit VGA reference palette')
    pictures = {}
    for name, entry in files.items():
        if not name.startswith(root):
            continue
        match = re.fullmatch(r'(terrain/)?([0-9a-f]{16})\.(png|webp)', name[len(root):])
        if match:
            key = bool(match[1]), int(match[2], 16)
            if key not in pictures or match[3] == 'png':
                pictures[key] = entry
    return palette, pictures


def read_art(archive, entry, w, h):
    if entry.file_size > 32 << 20:
        raise ValueError(f'Oversized artwork: {entry.filename}')
    with Image.open(io.BytesIO(archive.read(entry)), formats=('PNG', 'WEBP')) as image:
        if image.size != (2*w, 2*h):
            raise ValueError(f'Expected {2*w}x{2*h} artwork: {entry.filename}')
        rgba = image.convert('RGBA')
        rgba.putalpha(rgba.getchannel('A').point(lambda a: 255 if a >= 128 else 0))
        return rgba


def png(image):
    buf = io.BytesIO()
    image.save(buf, 'PNG', compress_level=0)
    return buf.getvalue()


def mix_id(name):
    data = name.upper().encode('ascii')
    n = len(data) % 4
    if n:
        data += bytes([n]) + bytes([data[-n]])*(3-n)
    return zlib.crc32(data)


def contents(game, reader):
    # Stock art is in the main game archives or one of their nested MIXes.
    def walk(mix, parent, depth):
        for ident, (offset, size) in mix.index.items():
            data = mix.data[offset:offset+size]
            if size < 8:
                continue
            flags, mode = struct.unpack_from('<HH', data)
            if depth < 3 and not flags and mode < 4 and size >= 10:
                if mode & 2:
                    nested = size >= 92
                else:
                    count, length = struct.unpack_from('<HI', data, 4)
                    nested = size == 10 + count*12 + length + mode*20
            else:
                nested = depth < 3 and flags and size == 6+12*flags+struct.unpack_from('<I', data, 2)[0]
            if nested:
                try:
                    child = reader(data=data, name=f'{ident:08x}')
                except (SystemExit, ValueError, IndexError, struct.error):
                    pass
                else:
                    yield from walk(child, ident, depth+1)
                    continue
            yield parent, ident, data

    files = {f.name.lower(): f for f in game.iterdir()}
    for name in ('expandmd01.mix', 'ra2md.mix', 'ra2.mix', 'langmd.mix', 'language.mix'):
        if name in files:
            yield from walk(reader(data=memoryview(files[name].read_bytes()), name=name), None, 0)


def sprite_frames(data, shape):
    flags, width, height, count = struct.unpack_from('<4H', data)
    end = 8+24*count
    if flags or not (0 < width < 4096 and 0 < height < 4096 and count and end <= len(data)):
        return
    frames = []
    for i in range(count):
        w, h, mode, start = struct.unpack_from('<HHH10xI', data, 12+24*i)
        if not start or not w or not h:
            continue
        if w > width or h > height or mode > 3 or not end <= start < len(data):
            return
        if w <= 1280 and h <= 720:
            frames.append((i, w, h))
    for i, w, h in frames:
        encoded, pixels, kind = shape(data, i)
        if len(pixels) == w*h:
            yield w, h, encoded, bytes(pixels), kind


def tiles(data):
    if len(data) < 16:
        return
    cols, rows, w, h = struct.unpack_from('<4I', data)
    if (w, h) != (60, 30) or 16+4*cols*rows > len(data):
        return
    for i in range(cols*rows):
        start, = struct.unpack_from('<I', data, 16+4*i)
        if not start or start+952 > len(data):
            continue
        x, y, off, ex, ey, ew, eh, flags = struct.unpack_from('<iiI8xiiIII', data, start)
        raw = data[start+52:start+952]
        indices = bytearray(1800)
        alpha = bytearray(1800)
        pos = 0
        for row in range(30):
            n = 4*min(row+1, 29-row)
            left = row*60+(60-n)//2
            indices[left:left+n] = raw[pos:pos+n]
            alpha[left:left+n] = b'\xff'*n
            pos += n
        parts = [(2, raw, bytes(indices), 0, 0, 60, 30)]
        if flags & 1 and ew and eh:
            extra = data[start+off:start+off+ew*eh]
            if len(extra) != ew*eh:
                continue
            parts.append((3, extra, bytes(extra), ex-x, ey-y, ew, eh))
        yield parts, bytes(alpha)


def tile_image(parts, alpha, palette):
    # VERA hashes a single combined rectangle. Switch blits the diamond
    # and any protruding cliff pixels separately, so retain both origins.
    left = min(p[3] for p in parts)
    top = min(p[4] for p in parts)
    w = max(p[3]+p[5] for p in parts)-left
    h = max(p[4]+p[6] for p in parts)-top
    if w > 1280 or h > 720:
        return None, []
    canvas = Image.new('P', (w, h))
    canvas.putpalette(bytes(c*4 for c in palette))
    coverage = Image.new('L', (w, h))
    boxes = []
    for kind, _, pixels, x, y, pw, ph in parts:
        pos = x-left, y-top
        plane = Image.frombytes('L', (pw, ph), pixels)
        mask = Image.frombytes('L', (pw, ph), alpha) if kind == 2 else plane.point(lambda v: 255 if v else 0)
        canvas.paste(plane, pos, mask)
        coverage.paste(255, (*pos, pos[0]+pw, pos[1]+ph), mask)
        boxes.append((2*pos[0], 2*pos[1], 2*(pos[0]+pw), 2*(pos[1]+ph)))
    image = canvas.convert('RGBA')
    image.putalpha(coverage)
    return image, boxes


def import_hd2d(args, archive, converter, write_pack, shape, RaMix):
    reference, pictures = picture_index(archive)
    hash_id = converter.hd_frame_id
    hash_id.restype = ctypes.c_uint64
    hash_id.argtypes = [ctypes.c_uint, ctypes.c_uint, ctypes.c_char_p, ctypes.c_uint]
    matched = set()
    def picture(terrain, w, h, source):
        key = terrain, hash_id(w, h, source, len(source))
        if key in pictures:
            matched.add(key)
            return read_art(archive, pictures[key], w, h)
        return None

    def frames():
        theaters = ('tem', 'sno', 'urb', 'ubn', 'des', 'lun')
        ids = {mix_id('iso'+t+'.pal'): t for t in theaters}
        names = {mix_id('iso'+t+suffix+'.mix'): t for t in theaters for suffix in ('', 'md')}
        names.update({0xBCCC4D97: 'tem', 0x0F5D1D99: 'sno'})
        palettes = {}
        terrain = []
        want_tiles = any(k[0] for k in pictures)
        want_sprites = any(not k[0] for k in pictures)
        for parent, ident, data in contents(args.game, RaMix):
            if want_tiles and ident in ids and len(data) == 768 and max(data) <= 63:
                palettes.setdefault(ids[ident], bytes(data))
            if want_tiles and data[8:16] == struct.pack('<II', 60, 30):
                terrain.append((parent, bytes(data)))
            if want_sprites:
                for w, h, encoded, pixels, kind in sprite_frames(data, shape):
                    image = picture(False, w, h, pixels)
                    if image is not None:
                        yield (zlib.crc32(encoded), w, h, kind), png(image), reference, pixels, True
        for parent, data in terrain:
            for parts, alpha in tiles(data):
                theater = names.get(parent)
                for name in ([theater] if theater else palettes):
                    pal = palettes.get(name)
                    if pal is None:
                        continue
                    native, boxes = tile_image(parts, alpha, pal)
                    if native is None:
                        continue
                    image = picture(True, *native.size, native.tobytes())
                    if image is not None:
                        for (kind, raw, pixels, _, _, w, h), box in zip(parts, boxes):
                            yield (zlib.crc32(raw), w, h, kind), png(image.crop(box)), pal, pixels, False
                        break
    write_pack(args.output, frames(), converter.convert_frame)
    for terrain, name in [(False, 'sprite'), (True, 'terrain')]:
        print(f'{sum(k[0] == terrain for k in matched)}/{sum(k[0] == terrain for k in pictures)} {name} pictures matched')
    print('Voxel vehicles, sidebar and unmatched frames keep native artwork.')
