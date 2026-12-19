// SPDX-License-Identifier: GPL-3.0-or-later
// Host-side conversion of Waifu2x pixels to RGB565 differences from the
// unlit sprite. Keep live lighting, remaps and blending in the engine.
#include <png.h>
#include <algorithm>
#include <vector>
#include <cstdint>

extern "C" int convert_frame(const unsigned char *png, unsigned size, const unsigned char *palette,
                             const unsigned char *source, int w, int h, int team, uint16_t *out)
{
    png_image im{};
    im.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&im, png, size)) return 0;
    im.format = PNG_FORMAT_RGBA;
    if (im.width != 2u*w || im.height != 2u*h) {
        png_image_free(&im);
        return 0;
    }
    std::vector<unsigned char> data(PNG_IMAGE_SIZE(im));
    if (!png_image_finish_read(&im, nullptr, data.data(), 0, nullptr)) return 0;
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
        int i = y*w+x, index = source[i];
        const auto *ref = palette + 3*index;
        for (int k=0; k<4; ++k) {
            const auto *c = &data[4*((2*y+k/2)*2*w+2*x+k%2)];
            int r = (c[0]>>3) - (ref[0]>>1);
            int g = (c[1]>>2) - ref[1];
            int b = (c[2]>>3) - (ref[2]>>1);
            // Do not bake the red reference team into other players' colors.
            if (team && index >= 16 && index < 32) {
                r = (2*r + g + 2*b)/6;
                g = 2*r;
                b = r;
            }
            out[4*i+k] = !c[3] ? 0 : ((std::clamp(r,-16,15)&31)<<11) |
                         ((std::clamp(g,-32,31)&63)<<5) | (std::clamp(b,-16,15)&31);
        }
    }
    return 1;
}

// VERA frame IDs use FNV-1a on two little-endian u16 dimensions followed
// by decoded sprite indices or the terrain's unlit RGBA bytes.
extern "C" uint64_t hd_frame_id(unsigned w, unsigned h, const unsigned char *data, unsigned size)
{
    uint64_t hash = 14695981039346656037ULL;
    auto add = [&](uint8_t b) { hash = (hash ^ b) * 1099511628211ULL; };
    add(w); add(w >> 8); add(h); add(h >> 8);
    for (unsigned i = 0; i < size; ++i) add(data[i]);
    return hash;
}
