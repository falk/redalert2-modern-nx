// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace ra2switch
{
enum class WheelFaction { Allied, Soviet, Yuri };

// Clockwise from twelve o'clock. Availability never changes the layout.
enum CommandSlot { Screen, Army, ForceFire, Repair, Sell, Guard, Scatter, Slow, CommandCount };
enum TargetMode {
    TargetNone,
    TargetPlacement,
    TargetRepair,
    TargetSell,
    TargetSuperweapon,
    TargetPower,
    TargetWaypoint
};
struct Commands {
    bool enabled[CommandCount]{};
};
// What a tap on the battlefield would do for the current selection.
struct TapAction {
    bool object = false; // something is under the finger
    bool order = false;  // the selection has an order to carry out there
    bool member = false; // it is one of several selected units
};
}
extern "C" ra2switch::WheelFaction ra2_switch_wheel_faction();
extern "C" void ra2_switch_commands(ra2switch::Commands *out);
extern "C" bool ra2_switch_map_pixel_visible(int x, int y);
extern "C" void ra2_switch_redraw_map();
extern "C" int ra2_switch_radar_rect(int *x, int *y, int *w, int *h);
extern "C" int ra2_switch_radar_jump(int screen_x, int screen_y);
// Takes game pixels. Returns false outside the map and while a mission locks input.
extern "C" bool ra2_switch_tap_action(int x, int y, ra2switch::TapAction *out);
// Camera position in game pixels. Returns 0 while a mission locks input.
extern "C" int ra2_switch_view(int *x, int *y);
// All of these take and give game pixels. See sidebar_native.inc.
extern "C" const void *ra2_switch_snap(int cx, int cy, int own_radius, int enemy_radius, bool members,
                                       const void *keep, const void *skip, int *x, int *y);
extern "C" bool ra2_switch_follow(const void *target, int *x, int *y);
extern "C" void ra2_switch_box_corner(int x, int y);
extern "C" int ra2_switch_select_box(int x0, int y0, int x1, int y1, bool add);
// Moves and attacks become attack-moves until the next click or until it is off.
extern "C" void ra2_switch_attack_mode(bool on);
extern "C" void ra2_switch_leave_workers();
extern "C" bool ra2_switch_center_selection();
extern "C" bool ra2_switch_alert();
// Whether the selection can move, whether X would deploy any of it, and whether
// it includes a factory, which takes a rally point.
extern "C" void ra2_switch_selection(bool *mobile, bool *deploys, bool *rally);
extern "C" int ra2_switch_select_type();
// The trip home to place a building, and back.
extern "C" int ra2_switch_cycle_base();
extern "C" bool ra2_switch_site(int *x, int *y);
extern "C" bool ra2_switch_next_cell(int direction, int *x, int *y);
extern "C" bool ra2_switch_base_shown();
extern "C" void ra2_switch_keep_view();
extern "C" void ra2_switch_return_view();
extern "C" void ra2_switch_keep_selection();
extern "C" int ra2_switch_return_selection();
extern "C" bool ra2_switch_item(int tab, int index, char *name, int size, int *cost);
