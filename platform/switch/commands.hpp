// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace ra2switch
{
enum class WheelFaction { Allied, Soviet, Yuri };

// Clockwise from twelve o'clock. Availability never changes the layout.
enum CommandSlot { Screen, Army, ForceFire, Repair, Sell, Guard, Scatter, Slow, CommandCount };
enum TargetMode { TargetNone, TargetPlacement, TargetRepair, TargetSell, TargetSuperweapon };
struct Commands {
    bool enabled[CommandCount]{};
};
}
extern "C" ra2switch::WheelFaction ra2_switch_wheel_faction();
extern "C" void ra2_switch_commands(ra2switch::Commands *out);
extern "C" bool ra2_switch_map_pixel_visible(int x, int y);
