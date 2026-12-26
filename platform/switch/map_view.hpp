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
}
