// SPDX-License-Identifier: GPL-3.0-or-later
// Which control a D-pad press jumps to in the games' dialogs. Rectangles only, so tests/switch_controls.cpp can check
// it without a window; user32.cpp (ra2port_menu_jump) finds the controls.
#pragma once
#include <algorithm>
#include <utility>
#include <vector>

namespace ra2port::menu_nav {

enum Direction { Left, Up, Right, Down };   // the order of VK_LEFT..VK_DOWN

struct Box {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool contains(int x, int y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

// The box turned so that the direction is "down": `start` and `end` along it, `lo` and `hi` across it.
struct Turned {
    int start, end, lo, hi;
    Turned(Box b, Direction d)
    {
        const bool vertical = d == Up || d == Down;
        start = vertical ? b.y0 : b.x0;
        end = vertical ? b.y1 : b.x1;
        lo = vertical ? b.x0 : b.y0;
        hi = vertical ? b.x1 : b.y1;
        if (d == Up || d == Left) {
            std::swap(start, end);
            start = -start;
            end = -end;
        }
    }
};

// Whether two boxes share a row (or a column) well enough to be next to each other in it.
inline bool in_line(const Turned &a, const Turned &b)
{
    const int shared = std::min(a.hi, b.hi) - std::max(a.lo, b.lo);
    return shared > 0 && shared * 4 >= std::min(a.hi - a.lo, b.hi - b.lo);
}

// The next box from `from` in a direction, or -1. Boxes in line with it come first, nearest first, then the nearest of
// the others, unless `in_line_only`. `anchor` is the pointer's place across the direction: it chooses between
// neighbours in one row.
inline int next(const std::vector<Box> &boxes, Box from, int anchor, Direction direction, int skip = -1,
                bool in_line_only = false)
{
    const Turned f(from, direction);
    int best = -1;
    bool best_in_line = false;
    long best_score = 0;
    for (int i = 0; i < int(boxes.size()); ++i) {
        if (i == skip)
            continue;
        const Turned b(boxes[i], direction);
        const int overlap = std::min(f.end - f.start, b.end - b.start) / 2;
        if (b.start + b.end <= f.start + f.end || b.start < f.end - overlap)
            continue;   // beside or behind
        const bool line = in_line(f, b);
        if (in_line_only && !line)
            continue;
        const long ahead = std::max(0, b.start - f.end);
        const long aside = anchor < b.lo ? b.lo - anchor : anchor >= b.hi ? anchor - b.hi + 1 : 0;
        const long gap = std::max({0, b.lo - f.hi, f.lo - b.hi});
        const long score = line ? ahead * 4 + std::min(aside, 64L) : ahead + gap * 3;
        if (best < 0 || (line && !best_in_line) || (line == best_in_line && score < best_score)) {
            best = i;
            best_in_line = line;
            best_score = score;
        }
    }
    return best;
}

// Past the last box of a column: its first one, or -1. Up and Down only.
inline int wrap(const std::vector<Box> &boxes, Box from, Direction direction, int skip = -1)
{
    if (direction == Left || direction == Right)
        return -1;
    const Turned f(from, direction);
    int best = -1;
    for (int i = 0; i < int(boxes.size()); ++i) {
        const Turned b(boxes[i], direction);
        if (i != skip && in_line(f, b) && (best < 0 || b.start < Turned(boxes[best], direction).start))
            best = i;
    }
    return best;
}

// The box nearest to a point, or -1.
inline int nearest(const std::vector<Box> &boxes, int x, int y)
{
    int best = -1;
    long best_score = 0;
    for (int i = 0; i < int(boxes.size()); ++i) {
        const Box &b = boxes[i];
        const long dx = x < b.x0 ? b.x0 - x : x >= b.x1 ? x - b.x1 + 1 : 0;
        const long dy = y < b.y0 ? b.y0 - y : y >= b.y1 ? y - b.y1 + 1 : 0;
        const long score = dx * dx + dy * dy;
        if (best < 0 || score < best_score) {
            best = i;
            best_score = score;
        }
    }
    return best;
}

}  // namespace ra2port::menu_nav
