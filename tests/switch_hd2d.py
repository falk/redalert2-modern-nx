# SPDX-License-Identifier: GPL-3.0-or-later
"""Run with python3 tests/switch_hd2d.py. Uses synthetic art and a tiny stock-format MIX."""
import io
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

from PIL import Image

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/'tools'))
from switch_assets import HEADER, ENTRY
from switch_hd2d import mix_id, picture_index, read_art, tiles, tile_image


def art(size, color, fmt='PNG'):
    buf = io.BytesIO()
    Image.new('RGBA', size, color).save(buf, fmt, lossless=True)
    return buf.getvalue()


def test():
    # A two-cell-wide sprite with VERA's published frame_hash test vector.
    shp = struct.pack('<4H5H10xI', 0, 2, 1, 1, 0, 0, 2, 1, 3, 32) + bytes([4, 0, 5, 6])
    ref = bytes(768)
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        source = work/'ra2.mix'
        source.write_bytes(struct.pack('<HI3I', 1, len(shp), 42, 0, len(shp)) + shp)
        archive = work/'example.zip'
        output = work/'build/yuri-hd2d.r2hd'
        prefix = 'Mod/hd_art/pack/'
        name = prefix+'f10ced57af42a1d5'
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr(prefix+'reference.pal', ref)
            z.writestr(name+'.webp', art((4, 2), 'red', 'WEBP'))
            z.writestr(name+'.png', art((4, 2), (0, 0, 8, 255)))
            z.writestr(prefix+'voxels/1111222233334444.png', b'ignored')
        with zipfile.ZipFile(archive) as z:
            pal, pictures = picture_index(z)
            assert pal == ref and len(pictures) == 1
            assert read_art(z, z.getinfo(name+'.webp'), 2, 1).getpixel((0, 0))[0] == 255
        command = [sys.executable, '-B', root/'tools/switch_assets.py', work, archive, output, '--hd2d']
        subprocess.run(command, check=True)
        data = output.read_bytes()
        magic, count, size, crc = HEADER.unpack_from(data)
        assert magic == b'RA2HD2X\0' and count == 1
        table = data[HEADER.size:HEADER.size+ENTRY.size]
        assert zlib.crc32(table) == crc
        assert ENTRY.unpack(table)[:4] == (zlib.crc32(shp[-4:]), 2, 1, 1)
        assert zlib.decompress(data[-size:]) == struct.pack('<8H', *([1]*8))
        with zipfile.ZipFile(archive, 'w') as z:
            z.writestr(prefix+'reference.pal', ref)
            z.writestr(prefix+'0000000000000000.png', b'unmatched')
        result = subprocess.run(command, capture_output=True)
        assert result.returncode and b'No matching frames' in result.stderr
        assert output.read_bytes() == data

    # An overhang one pixel above the diamond, with one transparent pixel.
    assert mix_id('isourb.mix') == 0x80e03363
    tmp = struct.pack('<5I', 1, 1, 60, 30, 20)
    tmp += struct.pack('<iiI8xiiIII12x', 4, 3, 952, 4, 2, 2, 1, 1)
    tmp += bytes(900) + bytes([1, 0])
    parts, alpha = next(tiles(tmp))
    pal = bytes([0, 0, 63, 1, 2, 3]) + bytes(762)
    im, boxes = tile_image(parts, alpha, pal)
    assert im.size == (60, 31) and boxes == [(0, 2, 120, 62), (0, 0, 4, 2)]
    assert im.getpixel((0, 0)) == (4, 8, 12, 255)
    assert im.getpixel((1, 0)) == (0, 0, 252, 0)
    assert im.getpixel((30, 1)) == (0, 0, 252, 255)


if __name__ == '__main__':
    test()
