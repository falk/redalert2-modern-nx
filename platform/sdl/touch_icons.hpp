// SPDX-License-Identifier: GPL-3.0-or-later
// The icons of the drawn touch controls (Android, issue 56): each one a few strokes on a 24x24 grid, drawn here at the
// button's own size in device pixels, white with a dark edge (it stays readable over any ground; the renderer tints it).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace touch_icons {
// The order of host.cpp's toggles[], then Hide and Show.
enum Icon { kFire, kMove, kAdd, kAttackMove, kGuard, kKeys, kMenu, kStop, kScatter, kBase, kHide, kShow, kIcons };

// The distance to an icon's strokes, made up of shapes (negative: inside).
struct Shape {
    double x, y, d = 1e9;
    static constexpr double kHalf = 1.0;     // half a stroke's width
    void line(double ax, double ay, double bx, double by, double half = kHalf)
    {
        double vx = bx - ax, vy = by - ay, l = vx * vx + vy * vy;
        double t = l > 0 ? std::clamp(((x - ax) * vx + (y - ay) * vy) / l, 0.0, 1.0) : 0;
        d = std::min(d, std::hypot(x - ax - t * vx, y - ay - t * vy) - half);
    }
    void path(std::initializer_list<double> p)
    {
        const double *v = p.begin();
        for (size_t i = 0; i + 3 < p.size(); i += 2) line(v[i], v[i + 1], v[i + 2], v[i + 3]);
    }
    void ring(double cx, double cy, double r) { d = std::min(d, std::fabs(std::hypot(x - cx, y - cy) - r) - kHalf); }
    void dot(double cx, double cy, double r) { d = std::min(d, std::hypot(x - cx, y - cy) - r); }
    // An arrow from a to b, its head's two strokes `head` long.
    void arrow(double ax, double ay, double bx, double by, double head)
    {
        line(ax, ay, bx, by);
        double l = std::hypot(bx - ax, by - ay), ux = (bx - ax) / l * head * 0.7071, uy = (by - ay) / l * head * 0.7071;
        line(bx, by, bx - ux - uy, by - uy + ux);
        line(bx, by, bx - ux + uy, by - uy - ux);
    }
};

inline double distance(int icon, double x, double y)
{
    Shape s{x, y};
    switch (icon) {
    case kFire:          // a sight
        s.ring(12, 12, 6.5);
        s.line(12, 2, 12, 8); s.line(12, 16, 12, 22); s.line(2, 12, 8, 12); s.line(16, 12, 22, 12);
        s.dot(12, 12, 1.4);
        break;
    case kMove:          // four ways
        s.arrow(12, 12, 12, 2.5, 4.5); s.arrow(12, 12, 12, 21.5, 4.5); s.arrow(12, 12, 2.5, 12, 4.5); s.arrow(12, 12, 21.5, 12, 4.5);
        break;
    case kAdd:           // a selection box and a plus
        s.path({3, 7, 3, 3, 7, 3}); s.path({17, 3, 21, 3, 21, 7}); s.path({21, 17, 21, 21, 17, 21}); s.path({7, 21, 3, 21, 3, 17});
        s.line(12, 7, 12, 17); s.line(7, 12, 17, 12);
        break;
    case kAttackMove:    // a sight and an arrow on from it
        s.ring(9, 9, 5); s.line(9, 1.5, 9, 6); s.line(1.5, 9, 6, 9); s.dot(9, 9, 1.2);
        s.arrow(14.5, 14.5, 21.5, 21.5, 6);
        break;
    case kGuard:         // a shield
        s.path({12, 2.5, 20, 5.5, 20, 11.5, 18, 16.5, 12, 21.5, 6, 16.5, 4, 11.5, 4, 5.5, 12, 2.5});
        break;
    case kKeys:          // a keyboard
        s.path({2, 5.5, 22, 5.5, 22, 18.5, 2, 18.5, 2, 5.5});
        for (int i = 0; i < 4; ++i) s.dot(6 + 4 * i, 9.7, 1.2);
        s.line(7.5, 14.6, 16.5, 14.6);
        break;
    case kMenu:          // Esc opens the game's menu
        s.line(4, 6, 20, 6, 1.3); s.line(4, 12, 20, 12, 1.3); s.line(4, 18, 20, 18, 1.3);
        break;
    case kStop:          // a stop sign
        s.path({8, 2.5, 16, 2.5, 21.5, 8, 21.5, 16, 16, 21.5, 8, 21.5, 2.5, 16, 2.5, 8, 8, 2.5});
        s.d = std::min(s.d, std::max(std::fabs(x - 12), std::fabs(y - 12)) - 3.8);
        break;
    case kScatter:       // apart, from a middle
        s.arrow(15, 9, 21, 3, 5.5); s.arrow(15, 15, 21, 21, 5.5); s.arrow(9, 9, 3, 3, 5.5); s.arrow(9, 15, 3, 21, 5.5);
        s.dot(12, 12, 1.6);
        break;
    case kBase:          // a house
        s.path({2.5, 12, 12, 3, 21.5, 12}); s.path({5.5, 10.5, 5.5, 21, 18.5, 21, 18.5, 10.5}); s.path({10, 20, 10, 14.5, 14, 14.5, 14, 20});
        break;
    case kHide: s.path({12, 5, 5, 12, 12, 19}); s.path({19, 5, 12, 12, 19, 19}); break;
    case kShow: s.path({12, 5, 19, 12, 12, 19}); s.path({5, 5, 12, 12, 5, 19}); break;
    }
    return s.d;
}

// size x size pixels, 0xAARRGGBB, not premultiplied.
inline std::vector<uint32_t> draw(int icon, int size)
{
    std::vector<uint32_t> out((size_t)size * size);
    const double px = size / 24.0, edge = 1.1;      // the dark edge, on the grid
    for (int j = 0; j < size; ++j)
        for (int i = 0; i < size; ++i) {
            double d = distance(icon, (i + 0.5) / px, (j + 0.5) / px);
            double in = std::clamp(0.5 - d * px, 0.0, 1.0), dark = 0.75 * std::clamp(0.5 - (d - edge) * px, 0.0, 1.0);
            double a = in + dark * (1 - in);
            uint32_t v = a > 0 ? (uint32_t)std::lround(255 * in / a) : 0;
            out[(size_t)j * size + i] = (uint32_t)std::lround(255 * a) << 24 | v << 16 | v << 8 | v;
        }
    return out;
}
}   // namespace touch_icons
