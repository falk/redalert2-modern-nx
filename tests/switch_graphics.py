# SPDX-License-Identifier: GPL-3.0-or-later
"""Offscreen Switch presentation checks. Requires ModernGL and an EGL context."""
from pathlib import Path
import struct
import moderngl as gl

root = Path(__file__).resolve().parents[1] / "platform/switch/shaders"
ctx = gl.create_standalone_context(require=450, backend="egl")


def shader(stage):
    return (root / f"present_{stage}.glsl").read_text().replace("#version 460", "#version 450")


program = ctx.program(vertex_shader=shader("vsh"), fragment_shader=shader("fsh"))
quad = ctx.vertex_array(program, [])
w, h = 1280, 720
source = bytes(range(256)) * (w * h * 3 // 256)
tex = ctx.texture((w, h), 3, source)
tex.repeat_x = tex.repeat_y = False
tex.use(0)
HUD = b"\x51\x66\x77"
hud = ctx.texture((512, 448), 3, HUD * (512 * 448))
hud.filter = (gl.LINEAR, gl.LINEAR)
hud.repeat_x = hud.repeat_y = False
hud.use(1)
# A cursor of 10 x 8 texels from its hot spot, which has a color of its own,
# a half transparent column beside it and nothing around them.
HOT = 20, 12
INK, SPOT = (40, 250, 90), (250, 30, 200)
texels = bytearray(64 * 64 * 4)
for ty in range(8):
    for tx in range(11):
        i = 4 * ((HOT[1] + ty) * 64 + HOT[0] + tx)
        texels[i:i+4] = bytes((0, 0, 0, 128)) if tx == 10 else bytes((*(INK if tx or ty else SPOT), 255))
arrow = ctx.texture((64, 64), 4, bytes(texels))
arrow.filter = (gl.LINEAR, gl.LINEAR)
arrow.repeat_x = arrow.repeat_y = False
arrow.use(2)
target = ctx.simple_framebuffer((w, h), components=3)
target.use()
params = ctx.buffer(reserve=160)
params.bind_to_uniform_block(0)


def render(zoom=1, enhanced=True, menu=False, layer=0, crt=0, cursor=None, center=(500, 300),
           radar_src=(0, 0, 0, 0), radar_dst=(0, 0, 0, 0), detail=1, progress=(-1, -1)):
    mode = gl.LINEAR if enhanced else gl.NEAREST
    tex.filter = (mode, mode)
    pointer = (0, 0, 0, detail)
    if cursor: # As DekoRenderer::present places it
        x, y, size = cursor
        pointer = (x + .5 - (HOT[0] + .5) * size, y + .5 - (HOT[1] + .5) * size, size, detail)
    params.write(struct.pack("40f", 0, 0, 1, 1, -1, -1, 1, 1, *pointer,
                             .35 if enhanced else 0, 1/w, 1/h, (13 if enhanced else 0) + 16 * crt,
                             *progress, 0, 0, menu, *center, layer,
                             0, 0, 1112, 688, 0, 0, 1112/zoom, 688/zoom,
                             *radar_src, *radar_dst))
    quad.render(gl.TRIANGLE_STRIP, vertices=4)
    return target.read(components=3, alignment=1)


def pixel(data, x, y):
    i = 3 * (y*w + x)
    return data[i:i+3]


assert render(enhanced=False) == source
assert render(menu=True, crt=2) == source
for zoom in (1, 1.15, 1.5, 2, 3):
    frame = render(zoom)
    for y in range(h):
        start = 3 * (y*w + (1112 if y < 688 else 0))
        end = 3 * (y+1)*w
        assert frame[start:end] == source[start:end], (zoom, y)
    for strength in (1, 2):
        filtered = render(zoom, crt=strength)
        assert filtered != frame
        assert filtered[-32*w*3:] == frame[-32*w*3:]
        assert all(filtered[3*(y*w+1112):3*(y+1)*w] == frame[3*(y*w+1112):3*(y+1)*w] for y in range(h))
    wheel = render(zoom, layer=246, crt=2)
    assert pixel(wheel, 500, 300) == b"\x51\x66\x77"
    assert pixel(wheel, 747, 300) == pixel(filtered, 747, 300)
    assert pixel(wheel, 500, 514) == pixel(filtered, 500, 514)
    status = render(zoom, layer=-68, center=(0, 620))
    # The bottom 68 rows of the map. The game's messages at the top and the command bar stay clear.
    assert pixel(status, 20, 620) == pixel(status, 20, 687) == HUD
    for y in (5, 40, 619, 688):
        assert pixel(status, 20, y) == pixel(frame, 20, y)
    bars = render(zoom, progress=(.5, .5))
    changed = {i // 3 // w for i in range(0, len(bars), 3) if bars[i:i+3] != frame[i:i+3]}
    assert min(changed) > 666 and max(changed) < 688, (min(changed), max(changed))
    # The larger wheel: same picture, wider rim, only inside its own shape.
    large = render(zoom, layer=328, crt=2)
    for x, y in ((500, 300), (825, 300), (174, 300), (500, 582)):
        assert pixel(large, x, y) == HUD
    for x, y in ((829, 300), (170, 300), (500, 586), (760, 540)):
        assert pixel(large, x, y) == pixel(filtered, x, y)
    # The game's cursor is as large at any map zoom, exact on its hot spot,
    # and over everything: the map, the sidebar, prompts, the wheel, the radar.
    scenes = {}, {"layer": -68, "center": (0, 620)}, {"layer": 328}, {"radar_src": (1126, 49, 140, 108), "radar_dst": (206, 102, 700, 540)}
    for scene in scenes:
        below = render(zoom, **scene)
        assert render(zoom, cursor=(500, 300, 0), **scene) == below
        for size in (1, 1.5, 2):
            for x, y in ((500, 300), (1200, 240), (3, 40), (1279, 719), (0, 0)):
                shown = render(zoom, cursor=(x, y, size), **scene)
                assert pixel(shown, x, y) == bytes(SPOT), (zoom, size, x, y)
                changed = [i // 3 for i in range(0, len(shown), 3) if shown[i:i+3] != below[i:i+3]]
                # The colored pixels plus the see-through column, clipped at the display.
                assert min(changed) // w >= y - 1 and max(changed) // w <= y + 8 * size
                assert min(i % w for i in changed) >= x - 1 and max(i % w for i in changed) <= x + 11 * size
                if x + 9 * size < w and y + 7 * size < h:
                    assert pixel(shown, int(x + 8 * size), int(y + 5 * size)) == bytes(INK)
            if scene == {} and size == 1:
                shadow = pixel(render(zoom, cursor=(500, 300, 1)), 510, 303)
                assert all(abs(a - b * 127 / 255) <= 1 for a, b in zip(shadow, pixel(below, 510, 303)))
    if zoom in (2, 3):
        for y in range(0, 680, zoom * 13):
            for x in range(0, 1100, zoom * 17):
                for i in range(zoom):
                    assert pixel(frame, x+i, y+i) == pixel(frame, x, y)
# HD artwork arrives enlarged. The CRT still draws one scanline per game row.
even, flat, crt = render(detail=2), render(crt=2), render(crt=2, detail=2)
assert render() == even
rows = [sum(crt[3*y*w:3*y*w + 3*1112]) - sum(flat[3*y*w:3*y*w + 3*1112]) for y in range(8, 680)]
assert all((a > 0) != (b > 0) for a, b in zip(rows, rows[1:]))
radar = render(zoom=2, radar_src=(1126, 49, 140, 108), radar_dst=(206, 102, 700, 540))
for sy in (0, 17, 107):
    for sx in (0, 29, 139):
        expected = pixel(source, 1126 + sx, 49 + sy)
        assert pixel(radar, 206 + sx * 5 + 2, 102 + sy * 5 + 2) == expected
assert pixel(radar, 203, 102) == bytes((255, 194, 61))  # amber bezel
assert pixel(radar, 1150, 100) == pixel(source, 1150, 100)  # sidebar un-dimmed
print("PASS Original, Enhanced, Desktop CRT, native UI, both wheel sizes, cursor, radar, prompts and zoom")
