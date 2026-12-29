// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Boundary between the legacy game dialect and the native Switch host.
// The original blitters retain all depth, fog, remap and lighting decisions.
extern "C" bool ra2_detail_begin(const void *source, int kind, int w, int h,
                                 int x, int y, int left, int top, int right, int bottom);
extern "C" void ra2_detail_before(const void *pixels, int pitch, int x, int y);
extern "C" void ra2_detail_after(const void *pixels, int pitch, int x, int y);

template<class S>
class SwitchShapeDetail {
    S &target;
    bool active;
    void sample(bool after)
    {
        const void *base = target.Lock();
        if (!base) {
            active = false;
            return;
        }
        (after ? ra2_detail_after : ra2_detail_before)(base, target.Stride(), 0, 0);
        target.Unlock();
    }
public:
    SwitchShapeDetail(S &surface, const void *data, bool compressed, int w, int h,
                      int x, int y, int flags)
        : target(surface), active(false)
    {
        // Skip shadows, translucency, alpha-only writes and narrow UI/sidebar surfaces.
        if ((flags & 0x814f) || surface.Get_Width() <= 168) return;
        active = ra2_detail_begin(data, compressed ? 1 : 0, w, h, x, y,
                                  0, 0, surface.Get_Width(), surface.Get_Height());
        if (active && surface.Bytes_Per_Pixel() != 2) active = false;
        if (active) sample(false);
    }
    ~SwitchShapeDetail() { if (active) sample(true); }
};

struct SwitchTileDetail {
    const void *base;
    int pitch, left, top;
    bool active;
    SwitchTileDetail(bool draw, const void *data, int kind, int w, int h, int x, int y,
                     const void *pixels, int stride, int l, int t, int width, int height)
        : base(pixels), pitch(stride), left(l), top(t),
          active(draw && ra2_detail_begin(data, kind, w, h, x, y, l, t, l+width, t+height))
    {
        if (active) ra2_detail_before(base, pitch, left, top);
    }
    void finish() { if (active) ra2_detail_after(base, pitch, left, top); }
};

extern "C" void ra2_detail_pan(int sx, int sy, int dx, int dy, int width, int height);
