// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>

namespace ra2switch
{
// One transform for rendering and hit testing. The engine rounds its drawing
// surface up to whole cells, but reports a smaller, fractional visible crop.
struct MapView {
    struct Rect {
        float x, y, w, h;
        bool contains(float px, float py) const
        {
            return px >= x && py >= y && px < x + w && py < y + h;
        }
    };
    Rect full{}, shown{};
    void crop(double x, double y, double w, double h)
    {
        shown = {};
        if (w <= 0 || h <= 0 || full.w <= 0 || full.h <= 0 || w > full.w || h > full.h)
            return;
        // Align the crop to output pixels without rounding the zoom ratio.
        auto align = [](double value, double step) { return float(std::round(value / step) * step); };
        shown = {align(x, w / full.w), align(y, h / full.h), float(w), float(h)};
    }
    bool valid(int width, int height) const
    {
        return shown.w > 0 && shown.h > 0 && full.x >= 0 && full.y >= 0 &&
               full.x + full.w <= width && full.y + full.h <= height;
    }
    bool contains(int x, int y) const
    {
        return full.contains(x, y);
    }
    // The engine renders extra cells around the zoomed image. A unit in
    // this padding belongs to Army but must not be selected by Screen.
    bool shows_game_pixel(int x, int y) const
    {
        return !shown.w || shown.contains(x + .5f, y + .5f);
    }
    float scale() const { return shown.w > 0 ? shown.w / full.w : 1.f; }
    // Two game pixels fill exactly three on the screen.
    bool one_and_a_half() const { return std::abs(scale() - 2.f / 3.f) < 1e-4f; }
    // The 2x artwork fits the screen's pixels at 1.5x, and from 2x on.
    bool shows_artwork() const { return scale() <= .5f || one_and_a_half(); }
    void to_game(int &x, int &y) const
    {
        if (!contains(x, y) || !shown.w || !shown.h)
            return;
        x = int(shown.x + (x + .5f - full.x) * shown.w / full.w);
        y = int(shown.y + (y + .5f - full.y) * shown.h / full.h);
    }
    void to_screen(int &x, int &y) const
    {
        if (!shown.w || !shown.h)
            return;
        x = int(full.x + (x + .5f - shown.x) * full.w / shown.w);
        y = int(full.y + (y + .5f - shown.y) * full.h / shown.h);
    }
};

// Expanded full-radar overlay geometry: maps screen touches and cursor clicks
// directly onto the live sidebar radar rectangle.
struct RadarOverlay {
    bool open = false;
    int sx = 0, sy = 0, sw = 0, sh = 0;
    int dx = 0, dy = 0, dw = 0, dh = 0;

    bool active() const { return open && sw > 0 && sh > 0 && dw > 0 && dh > 0; }
    bool contains(int x, int y) const
    {
        return active() && x >= dx && y >= dy && x < dx + dw && y < dy + dh;
    }
    void fit(int rx, int ry, int rw, int rh, MapView::Rect area)
    {
        sx = rx;
        sy = ry;
        sw = rw;
        sh = rh;
        if (rw <= 0 || rh <= 0 || area.w < rw || area.h < rh) {
            dw = dh = 0;
            return;
        }
        int avail_w = std::max(rw, int(area.w) - 48);
        int avail_h = std::max(rh, int(area.h) - 110);
        int scale = std::clamp(std::min(avail_w / rw, avail_h / rh), 1, 6);
        dw = rw * scale;
        dh = rh * scale;
        dx = int(area.x) + (int(area.w) - dw) / 2;
        dy = int(area.y) + 56 + (int(area.h) - 56 - dh) / 2;
    }
    bool to_source(int x, int y, int &ox, int &oy) const
    {
        if (!contains(x, y))
            return false;
        ox = sx + std::clamp((x - dx) * sw / dw, 0, sw - 1);
        oy = sy + std::clamp((y - dy) * sh / dh, 0, sh - 1);
        return true;
    }
};
}
