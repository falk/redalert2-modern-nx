// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>

namespace ra2switch
{
// The game's own cursor picture. The Switch draws it over the finished frame,
// larger than the original and at one size whatever the map zoom.
struct NativeCursor {
    static constexpr int size = 64; // The largest frame is 54x40, plus the outline
    int hot_x = 0, hot_y = 0;       // the texel that points
    uint32_t serial = 0;            // changes with the picture, 0 before the first
    uint32_t pixels[size * size]{}; // premultiplied RGBA
};
} // namespace ra2switch

// Refreshes the picture if the game changed it. False while the game hides its
// cursor. `arrow` asks for the plain pointer instead of the current shape.
// In menus the game leaves the pointer to Windows: `system_shown` says whether
// Windows would show it, and it is the arrow too.
extern "C" bool ra2_switch_cursor(ra2switch::NativeCursor *out, bool arrow, bool system_shown);
