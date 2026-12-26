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
hud = ctx.texture((512, 448), 3, b"\x51\x66\x77" * (512 * 448))
hud.use(1)
target = ctx.simple_framebuffer((w, h), components=3)
target.use()
params = ctx.buffer(reserve=128)
params.bind_to_uniform_block(0)


def render(zoom=1, enhanced=True, menu=False, layer=0, crt=0, cursor=False, center=(500, 300)):
    mode = gl.LINEAR if enhanced else gl.NEAREST
    tex.filter = (mode, mode)
    pointer = (.2, .4, 10/w, 10/h) if cursor else (0, 0, 0, 0)
    params.write(struct.pack("32f", 0, 0, 1, 1, -1, -1, 1, 1, *pointer,
                             .35 if enhanced else 0, 1/w, 1/h, (13 if enhanced else 0) + 16 * crt,
                             -1, -1, 0, 0, menu, *center, layer,
                             0, 0, 1112, 688, 0, 0, 1112/zoom, 688/zoom))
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
    status = render(zoom, layer=-68)
    assert pixel(status, 20, 40) == b"\x51\x66\x77"
    assert pixel(status, 20, 68) == pixel(frame, 20, 68)
    # Assisted targeting uses screen pixels, independent of the map crop.
    for layer in (0, -68):
        marked = render(zoom, cursor=True, layer=layer)
        assert pixel(marked, 513, 309) == bytes((255, 97, 56))
        assert pixel(marked, 515, 309) == bytes((33, 10, 5))
        assert pixel(marked, 500, 300) == pixel(frame, 500, 300)
    assert pixel(render(zoom, cursor=True, layer=246), 513, 309) == pixel(wheel, 513, 309)
    edge = render(zoom, cursor=True, center=(1111, 687))
    for x, y in ((1124, 678), (1098, 696)):
        assert pixel(edge, x, y) == pixel(frame, x, y)
    prompt = render(zoom, cursor=True, layer=-68, center=(100, 70))
    assert pixel(prompt, 113, 61) == pixel(status, 113, 61)
    if zoom in (2, 3):
        for y in range(0, 680, zoom * 13):
            for x in range(0, 1100, zoom * 17):
                for i in range(zoom):
                    assert pixel(frame, x+i, y+i) == pixel(frame, x, y)
print("PASS Original, Enhanced, Desktop CRT, native UI, wheel, targeting, prompts and zoom")
