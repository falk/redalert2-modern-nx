// SPDX-License-Identifier: GPL-3.0-or-later
// Deterministic Switch input simulator. No game assets, console or SDK needed.
// c++ -std=c++17 tests/switch_controls.cpp -o /tmp/controls && /tmp/controls --trace
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <random>
#include <string>
#include <utility>
#include <unistd.h>
#include "../platform/switch/production_wheel.hpp"
#include "../platform/switch/graphics.hpp"
#include "../platform/switch/map_view.hpp"
#include "../port/src/menu_nav.hpp"

#include "../platform/switch/construction.hpp"
#include "../platform/sdl/touch.cpp"

ra2switch::Commands available_commands{{true, true, true, true, true, true, true, true}};
extern "C" void ra2_switch_commands(ra2switch::Commands *out)
{
    *out = available_commands;
}

ra2switch::Factory factories[2];
int requested_site = -1, assigned = 0, recalled = 0, empty_group = 0;
int unavailable = -1;
bool queue_blocked = false;
bool placement_blocked = false;
std::vector<std::pair<int, int>> starts;
extern "C" int ra2_switch_build_id(int tab, int index)
{
    return tab < 2 ? tab * 100 + index : -1;
}
extern "C" void ra2_switch_factory(int tab, ra2switch::Factory *status)
{
    *status = factories[tab];
}
extern "C" ra2switch::StartResult ra2_switch_start_build(int tab, int id)
{
    if (queue_blocked)
        return ra2switch::StartResult::Retry;
    if (id == unavailable)
        return ra2switch::StartResult::Unavailable;
    starts.emplace_back(tab, id);
    factories[tab] = {ra2switch::Phase::Pending, id};
    return ra2switch::StartResult::Started;
}
extern "C" bool ra2_switch_place_ready(int tab)
{
    if (placement_blocked || factories[tab].phase != ra2switch::Phase::Ready)
        return false;
    requested_site = tab;
    return true;
}
extern "C" bool ra2_switch_group(int group, bool assign)
{
    if (!assign && group == empty_group)
        return false;
    (assign ? assigned : recalled) = group;
    return true;
}

int active_tab = -1;
extern "C" int ra2_switch_build_at(int x, int y, int *tab)
{
    *tab = active_tab;
    if (*tab < 0 || *tab > 1 || x != 1225 || y != 249)
        return -1;
    return ra2_switch_build_id(*tab, 1);
}

namespace
{
using u64 = uint64_t;
using LPARAM = uint32_t;
using WPARAM = uint32_t;
using HWND = int;
struct HidAnalogStickState {
    int x = 0, y = 0;
};
enum : u64 {
    HidNpadButton_A = 1,
    HidNpadButton_B = 2,
    HidNpadButton_X = 4,
    HidNpadButton_Y = 8,
    HidNpadButton_L = 16,
    HidNpadButton_R = 32,
    HidNpadButton_ZL = 64,
    HidNpadButton_ZR = 128,
    HidNpadButton_Plus = 256,
    HidNpadButton_Minus = 512,
    HidNpadButton_StickL = 1024,
    HidNpadButton_StickR = 2048,
    HidNpadButton_Up = 4096,
    HidNpadButton_Down = 8192,
    HidNpadButton_Left = 16384,
    HidNpadButton_Right = 32768
};
u64 clock_ns = 1000000000, held = 0;
u64 armGetSystemTick()
{
    return clock_ns;
}
u64 armTicksToNs(u64 t)
{
    return t;
}
int step_ms = 16;
u64 frame_ns = 16666666; // a game step: twice as long in a mission
bool trace = false, dialog = false, movie = false;
struct Event {
    unsigned msg, key;
    int x, y;
    bool shift, ctrl, alt;
    int recalled_group;
};
std::vector<Event> logbook;
bool undispatched = false;
// The engine's attack-move mode. It counts when a click is handled, and ends with it.
bool attack_mode = false;
bool dispatched_attack = false; // the mode when the last clicks were handled
extern "C" void ra2_switch_attack_mode(bool on) { attack_mode = on; }
void dispatch_clicks()
{
    if (undispatched)
        dispatched_attack = std::exchange(attack_mode, false);
    undispatched = false;
}
int workers_left = 0;
extern "C" void ra2_switch_leave_workers() { ++workers_left; }
bool keys[256]{};
int scrolls = 0, pans = 0, army = 0, clear_selection = 0;
int menu_pumps = 0;
namespace ra2port
{
bool movie_playing()
{
    return movie;
}
int main_window()
{
    return 1;
}
void set_key_state(int key, bool down)
{
    keys[key] = down;
}
void post_message(HWND, unsigned msg, WPARAM key, LPARAM pos)
{
    logbook.push_back({msg, key, int(pos & 65535), int(pos >> 16), keys[16], keys[17], keys[18], recalled});
    if (msg == 0x201 || msg == 0x202 || msg == 0x204 || msg == 0x205)
        undispatched = true;
    if (trace && msg != 0x200)
        printf("  %6llu ms  %03x key/flags=%u  (%d,%d)%s%s%s\n", (unsigned long long)(clock_ns / 1000000), msg,
               key, logbook.back().x, logbook.back().y, keys[16] ? " shift" : "", keys[17] ? " ctrl" : "",
               keys[18] ? " alt" : "");
}
} // namespace ra2port
int ra2port_menu_shown()
{
    return dialog;
}
void pump_menu_frame()
{
    ++menu_pumps;
}
int totals[4] = {5, 3, 6, 19};
int top[4]{};
int ra2_switch_tab_count(int tab)
{
    return totals[tab];
}
int ra2_switch_open_tab(int tab)
{
    if (!totals[tab])
        return 0;
    active_tab = tab;
    return 1;
}
int ra2_switch_sidebar(int tab, int index, int reveal, int *x, int *y)
{
    if (tab != active_tab || index < 0 || index >= totals[tab])
        return 0;
    int slot = index - top[tab];
    if (slot < 0 || slot >= 16) {
        if (reveal) {
            top[tab] = index / 8 * 8;
            ++scrolls;
        }
        return 0;
    }
    *x = 1161 + 64 * (slot % 2);
    *y = 249 + 50 * (slot / 2);
    return 1;
}
// The engine clamps the camera to the map on each axis separately.
int test_view_x = 0, test_view_y = 0, test_view_limit = 1 << 30;
bool test_view_locked = false;
void ra2_native_scroll_map(int, int, int dx, int dy)
{
    pans += abs(dx) + abs(dy);
    if (test_view_locked)
        return;
    test_view_x = std::clamp(test_view_x + dx, -test_view_limit, test_view_limit);
    test_view_y = std::clamp(test_view_y + dy, -test_view_limit, test_view_limit);
}
extern "C" int ra2_switch_view(int *x, int *y)
{
    if (test_view_locked)
        return 0;
    *x = test_view_x;
    *y = test_view_y;
    return 1;
}
double test_zoom = 1.0;
double ra2_native_zoom() { return test_zoom; }
void ra2_native_zoom_by(double factor, double, double) { test_zoom *= factor; }
int last_army_scope = -1;
int ra2_switch_select_army(int all_map)
{
    ++army;
    last_army_scope = all_map;
    return available_commands.enabled[all_map ? ra2switch::Army : ra2switch::Screen] ? 6 : 0;
}
void ra2_switch_deselect_all()
{
    ++clear_selection;
}
// Two structures of a base far from the starting view, and the building in hand
// on a free site beside the first of them.
int test_bases = 0, base_jumps = 0, test_site_x = -1, test_site_y = -1;
bool test_base_shown = true;
extern "C" int ra2_switch_cycle_base()
{
    if (!test_bases)
        return 0;
    test_view_x = 5000 + 900 * (base_jumps++ % test_bases);
    test_view_y = 5000;
    return test_site_x >= 0 ? 2 : 1;
}
extern "C" bool ra2_switch_site(int *x, int *y)
{
    *x = test_site_x;
    *y = test_site_y;
    return test_site_x >= 0;
}
extern "C" bool ra2_switch_base_shown() { return test_base_shown; }
extern "C" bool ra2_switch_next_cell(int direction, int *x, int *y)
{
    *x += direction == 0 ? -30 : direction == 2 ? 30 : 0;
    *y += direction == 1 ? -15 : direction == 3 ? 15 : 0;
    return true;
}
int kept_view_x = 0, kept_view_y = 0, views_returned = 0;
extern "C" void ra2_switch_keep_view()
{
    kept_view_x = test_view_x;
    kept_view_y = test_view_y;
}
extern "C" void ra2_switch_return_view()
{
    ++views_returned;
    test_view_x = kept_view_x;
    test_view_y = kept_view_y;
}
int types_selected = 0;
extern "C" int ra2_switch_select_type()
{
    ++types_selected;
    return 14;
}
int test_enemy_x = -1, test_enemy_y = -1;
bool test_radar_online = true;
int test_radar_x = 1126, test_radar_y = 49, test_radar_w = 140, test_radar_h = 108;
int radar_jumps = 0, last_radar_x = -1, last_radar_y = -1;
extern "C" int ra2_switch_radar_rect(int *x, int *y, int *w, int *h)
{
    if (!test_radar_online)
        return 0;
    if (x) *x = test_radar_x;
    if (y) *y = test_radar_y;
    if (w) *w = test_radar_w;
    if (h) *h = test_radar_h;
    return 1;
}
extern "C" int ra2_switch_radar_jump(int sx, int sy)
{
    if (!test_radar_online)
        return 0;
    ++radar_jumps;
    last_radar_x = sx;
    last_radar_y = sy;
    return 1;
}
// Two of the player's units and an enemy, in game pixels: fixed on the screen,
// or on the ground with test_units_on_map. Orders onto an own unit are off
// unless it is a transport.
int test_own_x = -1, test_own_y = -1, test_friend_x = -1, test_friend_y = -1;
int g_test_selected = 0;
bool test_own_transport = false, test_units_on_map = false, test_enemy_hidden = false;
struct TestUnit {
    const int &x, &y;
    bool own;
} test_units[] = {{test_own_x, test_own_y, true}, {test_friend_x, test_friend_y, true}, {test_enemy_x, test_enemy_y, false}};
bool test_unit_at(const TestUnit &unit, int *x, int *y)
{
    if (unit.x < 0 || (!unit.own && test_enemy_hidden))
        return false;
    *x = unit.x - (test_units_on_map ? test_view_x : 0);
    *y = unit.y - (test_units_on_map ? test_view_y : 0);
    return true;
}
bool test_group_member = false; // the first unit is one of the selected ones
extern "C" const void *ra2_switch_snap(int cx, int cy, int own_radius, int enemy_radius, bool members,
                                       const void *keep, const void *skip, int *x, int *y)
{
    const void *best = nullptr;
    double best_score = 1;
    for (const TestUnit &unit : test_units) {
        int ux, uy;
        const int radius = unit.own ? own_radius : enemy_radius;
        if (test_group_member && !members && &unit == test_units && &unit != keep)
            continue;
        if (test_view_locked || &unit == skip || radius <= 0 || !test_unit_at(unit, &ux, &uy))
            continue;
        double score = std::hypot(ux - cx, uy - cy) / radius;
        score *= score * (&unit == keep ? .5 : 1);
        if (score >= best_score || std::hypot(ux - cx, uy - cy) >= radius)
            continue;
        best = &unit;
        best_score = score;
        *x = ux;
        *y = uy;
    }
    return best;
}
extern "C" bool ra2_switch_follow(const void *target, int *x, int *y)
{
    for (const TestUnit &unit : test_units)
        if (&unit == target)
            return !test_view_locked && test_unit_at(unit, x, y);
    return false;
}
// The engine's own box corner, and the box asked for after one that scrolled.
int test_corner_x = 0, test_corner_y = 0, boxes_added = 0, test_box[4]{};
bool test_box_add = false;
extern "C" void ra2_switch_box_corner(int x, int y)
{
    test_corner_x = x;
    test_corner_y = y;
}
extern "C" int ra2_switch_select_box(int x0, int y0, int x1, int y1, bool add)
{
    ++boxes_added;
    int box[] = {x0, y0, x1, y1};
    std::copy(box, box + 4, test_box);
    test_box_add = add;
    return 1;
}
int centered = 0;
extern "C" bool ra2_switch_center_selection()
{
    centered += g_test_selected > 0;
    return g_test_selected > 0;
}
bool test_alert = false;
extern "C" bool ra2_switch_alert() { return test_alert; }
extern "C" bool ra2_switch_item(int tab, int index, char *name, int size, int *cost)
{
    snprintf(name, size, "%s %d", tab < 2 ? "POWER PLANT" : "GRIZZLY TANK", index);
    *cost = 100 * (index + 1);
    return true;
}

extern "C" bool ra2_switch_tap_action(int x, int y, ra2switch::TapAction *out)
{
    *out = {};
    if (test_view_locked)
        return false;
    auto hits = [&](const TestUnit &unit) {
        int ux, uy;
        return test_unit_at(unit, &ux, &uy) && std::hypot(ux - x, uy - y) < 8;
    };
    const bool own = hits(test_units[0]) || hits(test_units[1]);
    out->object = own || hits(test_units[2]);
    out->member = test_group_member && g_test_selected > 1 && hits(test_units[0]);
    out->order = g_test_selected > 0 && (!own || test_own_transport || out->member);
    return true;
}

// The dialog's controls, for the D-pad. The games' own lists and sliders are checked by tests/menu_dpad.py.
std::vector<::ra2port::menu_nav::Box> test_controls;
int menu_jumps = 0, menu_repeats = 0, last_jump = -1;
extern "C" int ra2port_menu_jump(int direction, int repeat, int *x, int *y)
{
    using namespace ::ra2port::menu_nav;
    if (test_controls.empty())
        return 0;
    ++menu_jumps;
    menu_repeats += repeat;
    last_jump = direction;
    int current = -1;
    for (int i = 0; i < int(test_controls.size()); ++i)
        if (test_controls[i].contains(*x, *y))
            current = i;
    const Box from = current < 0 ? Box{*x, *y, *x + 1, *y + 1} : test_controls[current];
    const bool vertical = direction & 1;
    int to = next(test_controls, from, vertical ? *x : *y, Direction(direction), current);
    if (to < 0 && !repeat)
        to = wrap(test_controls, from, Direction(direction), current);
    if (to < 0 && current < 0)
        to = nearest(test_controls, *x, *y);
    if (to >= 0) {
        *x = (test_controls[to].x0 + test_controls[to].x1) / 2;
        *y = (test_controls[to].y0 + test_controls[to].y1) / 2;
    }
    return 1;
}

// The dialog's Back or Cancel, for Plus.
int test_back = 0, menu_backs = 0;
::ra2port::menu_nav::Box test_back_box{600, 500, 700, 520};
extern "C" int ra2port_menu_back(int *x, int *y)
{
    ++menu_backs;
    if (test_back > 0) {
        *x = (test_back_box.x0 + test_back_box.x1) / 2;
        *y = (test_back_box.y0 + test_back_box.y1) / 2;
    }
    return test_back;
}

#include "../platform/switch/controls.inc"

int kept_units = 0;
extern "C" void ra2_switch_keep_selection() { kept_units = g_hud_sel_count; }
extern "C" int ra2_switch_return_selection()
{
    if (g_hud_sel_count)
        return 0;
    g_test_selected = g_hud_sel_count = kept_units;
    return std::exchange(kept_units, 0);
}

bool test_text_focused = false;
int test_focus_x = -1, test_focus_y = -1;
int keyboard_opens = 0;
bool switch_text_input_active() { return test_text_focused; }
bool switch_focus_at(int x, int y)
{
    return test_text_focused && abs(x - test_focus_x) <= 40 && abs(y - test_focus_y) <= 15;
}
void switch_open_keyboard() { ++keyboard_opens; }

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) {                                                                                       \
            fprintf(stderr, "FAIL line %d: %s  t=%llu ms mode=%d held=%llx cursor=(%.1f,%.1f)\n", __LINE__,  \
                    #expr, (unsigned long long)(clock_ns / 1000000), int(control_mode),                      \
                    (unsigned long long)held, g_cursor_x, g_cursor_y);                                       \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

// The game handles the queued clicks, then draws the frame.
void run_frame()
{
    dispatch_clicks();
    finish_control_frame();
}
// Whether the last click was, or is about to be, handled as an attack-move.
bool attacks() { return undispatched ? attack_mode : dispatched_attack; }

TouchPoint test_second_touch{};
void tick(u64 buttons = 0, int rx = 0, int ry = 0, int lx = 0, int ly = 0, TouchPoint touch = {})
{
    static u64 frame_deadline = clock_ns + frame_ns;
    clock_ns += step_ms * 1000000ull;
    if (clock_ns >= frame_deadline && battlefield_active()) {
        run_frame();
        update_construction();
        frame_deadline = clock_ns + frame_ns;
    }
    u64 change = held ^ buttons;
    held = buttons;
    poll_controls(change & held, change & ~held, held, {lx, -ly}, {rx, -ry}, touch, test_second_touch);
    CHECK(g_cursor_x >= 0 && g_cursor_y >= 0 && g_cursor_x < g_game_w && g_cursor_y < g_game_h);
    CHECK(keys[1] == g_lbutton_down && keys[2] == g_rbutton_down);
}

// The command wheel: L held, then R. Afterwards R alone keeps it open.
void open_commands()
{
    tick(HidNpadButton_L);
    tick(HidNpadButton_L | HidNpadButton_R);
    tick(HidNpadButton_R);
}
void touch_tick(TouchPoint first, TouchPoint second, u64 buttons)
{
    test_second_touch = second;
    tick(buttons, 0, 0, 0, 0, first);
    test_second_touch = {};
}
void wait_ms(int ms, u64 buttons = 0)
{
    for (int i = 0; i < ms; i += step_ms)
        tick(buttons);
}
// Give the simulator the full physical button mask on both sides of a tap.
void tap(u64 key, u64 keep_held = 0)
{
    tick(key | keep_held);
    tick(keep_held);
}
int count(unsigned msg)
{
    return std::count_if(logbook.begin(), logbook.end(), [&](Event e) { return e.msg == msg; });
}
Event last(unsigned msg)
{
    for (auto it = logbook.rbegin(); it != logbook.rend(); ++it)
        if (it->msg == msg)
            return *it;
    CHECK(false);
    return {};
}
void stage(const char *name)
{
    if (trace)
        printf("%s\n", name);
    logbook.clear();
}
void clean()
{
    wait_ms(80);
    CHECK(!g_lbutton_down && !g_rbutton_down && !selecting && !sidebar_pressed);
    for (bool key : keys)
        CHECK(!key);
}
constexpr auto A = HidNpadButton_A, B = HidNpadButton_B, X = HidNpadButton_X, Y = HidNpadButton_Y,
               L = HidNpadButton_L, R = HidNpadButton_R, Plus = HidNpadButton_Plus, Down = HidNpadButton_Down,
               Right = HidNpadButton_Right, ZL = HidNpadButton_ZL, ZR = HidNpadButton_ZR,
               Minus = HidNpadButton_Minus;

void aim(int x, int y)
{
    for (int i = 0; i < 2000; ++i) {
        auto axis = [](float d) {
            return std::abs(d) < 1.9f ? 0 : int(std::copysign(std::abs(d) > 24 ? 32767 : std::abs(d) > 8 ? 12000 : 9000, d));
        };
        int dx = axis(x - g_cursor_x), dy = axis(y - g_cursor_y);
        if (!dx && !dy)
            return;
        tick(0, dx, dy);
    }
    CHECK(false);
}
void play()
{
    stage("Main menu: move, click Single Player, Skirmish, Start");
    for (auto p : {std::pair{718, 182}, std::pair{720, 260}, std::pair{694, 533}}) {
        aim(p.first, p.second);
        tap(A);
        clean();
        CHECK(abs(last(kWM_LBUTTONUP).x - p.first) <= 2);
    }
    CHECK(count(kWM_LBUTTONDOWN) == 3 && count(kWM_LBUTTONUP) == 3);
    g_game_w = 1280;
    g_game_h = 720;
    g_in_play = true;
    tick();
    stage("Select construction vehicle, deploy");
    aim(565, 364);
    tap(ZR);
    tap(X);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_KEYDOWN).key == 'D');
    stage("Open 4-tab Production wheel on R, order power plant, release to close");
    tick(R);
    CHECK(wheel.layer == Wheel::Items && active_tab == 0 && count(kWM_LBUTTONDOWN) == 0);
    wait_ms(40, R);
    tap(A, R);
    CHECK(last(kWM_LBUTTONDOWN).y == 249);
    // Wheel stays open while R is held for multi-queue; releasing R closes it.
    CHECK(wheel.layer == Wheel::Items && std::abs(g_cursor_x - 565) < 3);
    tick();
    CHECK(!wheel.layer);
    // Let game dispatch release the production click before resetting the event log.
    clean();
    stage("Deploy selected units, then place the newest ready building with another tab open");
    active_tab = 2;
    g_hud_sel_count = 4;
    factories[0] = {Phase::Ready, 3};
    tap(X);
    CHECK(count(kWM_KEYDOWN) == 1 && last(kWM_KEYDOWN).key == 'D');
    CHECK(!g_hud_placing && requested_site == -1 && !count(kWM_RBUTTONDOWN));
    tap(Y);
    CHECK(active_tab == 2 && requested_site == 0 && !count(kWM_LBUTTONDOWN) && count(kWM_KEYDOWN) == 1);
    requested_site = -1;
    tick();
    CHECK(!wheel.layer && control_mode == ControlMode::Placement);
    stage("Try blocked site, reposition, place power plant");
    aim(628, 350);
    tap(A);
    tick();
    CHECK(control_mode == ControlMode::Placement);
    aim(663, 415);
    tap(A);
    CHECK(count(kWM_LBUTTONUP) == 2);
    factories[0] = {};
    g_hud_placing = 0;
    tick();
    stage("Queue barracks and navigate last odd slot");
    tick(R);
    wait_ms(40, R);
    tap(Right, R);
    CHECK(wheel.slot == 1 && wheel.icons[1].x == 1225);
    tap(HidNpadButton_Left, R);
    tap(HidNpadButton_Left, R);
    CHECK(wheel.slot == 4 && wheel.icons[4].y == 349);
    tap(A, R);
    CHECK(wheel.layer == Wheel::Items);
    tick();
    CHECK(!wheel.layer);
    stage("Place barracks, then train infantry and queue five in one hold");
    g_hud_placing = 1;
    tick();
    aim(520, 312);
    tap(A);
    g_hud_placing = 0;
    tick();
    totals[0] = totals[1] = totals[2] = totals[3] = 0;
    last_tab = 2;
    tick(R);
    tap(A, R);
    wait_ms(240, R);
    CHECK(wheel.layer == Wheel::Categories);
    totals[2] = 6;
    wait_ms(80, R);
    CHECK(wheel.layer == Wheel::Items && active_tab == 2);
    tap(A, R);
    wait_ms(50, R);
    CHECK(wheel.layer == Wheel::Items);
    tick(R | X);
    CHECK(last(kWM_LBUTTONDOWN).shift && keys[kVK_SHIFT]);
    wait_ms(40, R);
    CHECK(!keys[kVK_SHIFT] && wheel.layer == Wheel::Items);
    tap(ZL, R);
    CHECK(count(kWM_RBUTTONDOWN) == 1);
    tap(B, R);
    CHECK(wheel.layer == Wheel::Categories);
    tap(B, R);
    CHECK(!wheel.layer);
    clean();
    totals[0] = 5;
    totals[1] = 3;
    totals[3] = 19;
    stage("Box select, pan camera, issue instant attack and L+ZL attack-move");
    aim(471, 295);
    tick(ZR);
    for (int i = 0; i < 250; i += step_ms)
        tick(ZR, 32767, 24576);
    tick();
    CHECK(last(kWM_LBUTTONUP).x - last(kWM_LBUTTONDOWN).x > 120);
    CHECK(last(kWM_MOUSEMOVE).key & kMK_LBUTTON);
    for (int i = 0; i < 40; i += step_ms)
        tick(0, 0, 0, 32767);
    CHECK(pans > 0);
    aim(885, 412);
    tap(ZL);
    CHECK(count(kWM_RBUTTONUP) == 1 && !attacks());
    tick(L);
    tap(ZL, L);
    tick();
    CHECK(count(kWM_RBUTTONUP) == 2 && attacks());
    stage("Pause during drag, navigate dialog and resume with buttons held");
    tick(ZR);
    tick(ZR | Plus);
    CHECK(last(kWM_KEYDOWN).key == kVK_ESCAPE && !g_lbutton_down);
    float oldx = g_cursor_x;
    set_dialog_box(800, 600);
    dialog = true;
    tick(ZR);
    tick();
    CHECK(control_mode == ControlMode::Pause && g_game_w == 800 && g_cursor_x == 400);
    // Plus clicks the dialog's Back once, also when it is held, and is Escape
    // on a screen without one. It does nothing while a slider is dragged.
    logbook.clear();
    test_back = 1;
    wait_ms(400, Plus);
    tick();
    wait_ms(60);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1 && !g_lbutton_down && menu_backs == 1);
    CHECK(last(kWM_LBUTTONDOWN).x == 650 && last(kWM_LBUTTONUP).y == 510 && g_cursor_x == 650);
    CHECK(!count(kWM_KEYDOWN) && !count(kWM_KEYUP));
    test_back = -1;
    tap(Plus);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && !count(kWM_KEYDOWN));
    test_back = 0;
    tap(Plus);
    tick();
    CHECK(last(kWM_KEYDOWN).key == kVK_ESCAPE && count(kWM_KEYDOWN) == 1 && count(kWM_KEYUP) == 1);
    CHECK(count(kWM_LBUTTONDOWN) == 1);
    const float menu_x = g_cursor_x;
    int before = pans;
    tick(0, 0, 0, 32767);
    CHECK(pans == before && g_cursor_x > menu_x);
    tick(A | Down);
    int release_x = g_cursor_x;
    set_dialog_box(0, 0);
    CHECK(last(kWM_LBUTTONUP).x == release_x);
    dialog = false;
    tick(A | Down);
    tick();
    CHECK(std::abs(g_cursor_x - oldx) < 1 && g_game_w == 1280);
    clean();
    stage("Cancel placement without issuing an order, Y with no ready building goes to the base");
    g_hud_placing = 1;
    wait_ms(350, B);
    tick();
    CHECK(count(kWM_RBUTTONDOWN) == 1 && !last(kWM_RBUTTONDOWN).ctrl && !count(kWM_KEYDOWN));
    g_hud_placing = 0;
    tap(Y);
    CHECK(!wheel.layer && !g_hud_placing && !count(kWM_LBUTTONDOWN) && !count(kWM_KEYDOWN));
    CHECK(notice && !strcmp(notice, "NO BASE"));
    stage("Group buttons and hold-to-open command wheel");
    tap(L | Right);
    CHECK(assigned == 2 && recalled == 0);
    tick(Right);
    CHECK(recalled == 2);
    wait_ms(400, Right);
    CHECK(assigned == 2 && recalled == 2);
    tick();
    open_commands();
    CHECK(wheel.layer == Wheel::Commands);
    tap(ZR, R);
    CHECK(!wheel.layer && army == 1 && last_army_scope == 0);
    CHECK(notice && !strcmp(notice, "SCREEN  6 SELECTED"));
    tap(B);
    CHECK(clear_selection == 1);
    clean();
} // Script a second match with a tiny rules model. Only emitted input can
// change this fixture's selection, building queue, orders or build sites.
struct Match {
    size_t read = logbook.size();
    int tab = -1, building = -1, placed = 0, infantry = 0, selected = 0, orders = 0;
    int start_x = 0, start_y = 0;
    u64 ready_time = 0;
    bool yard = false, mcv_selected = false, placing = false;
    void consume()
    {
        if (requested_site == 0) {
            placing = true;
            requested_site = -1;
        }
        if (building < 0 && factories[0].phase == Phase::Pending) {
            building = factories[0].id;
            ready_time = clock_ns + 300000000;
        }
        for (; read < logbook.size(); read++) {
            auto e = logbook[read];
            if (e.msg == kWM_KEYDOWN && e.key == 'D' && mcv_selected)
                yard = true;
            if (e.msg == kWM_LBUTTONDOWN) {
                start_x = e.x;
                start_y = e.y;
            }
            if (e.msg == kWM_LBUTTONUP) {
                if (e.x >= 1112) {
                    tab = active_tab;
                    if (!yard)
                        continue;
                    if (abs(e.y - 207) < 10) {
                        tab = active_tab = (e.x - 1128) / 32;
                        continue;
                    }
                    int slot = ((e.y - 224) / 50) * 2 + (e.x - 1129) / 64;
                    if (tab == 0 && slot == placed && placed < 2) {
                        if (building < 0) {
                            building = slot;
                            ready_time = clock_ns + 300000000;
                        } else if (clock_ns >= ready_time)
                            placing = true;
                    } else if (tab == 2 && slot == 0 && placed == 2)
                        infantry += e.shift ? 5 : 1;
                } else if (placing) {
                    // The initial site is occupied. Remain in placement after a failed click.
                    if (e.x > 610 && e.y > 400) {
                        ++placed;
                        placing = false;
                        building = -1;
                    }
                } else if (!yard && abs(e.x - 560) < 10 && abs(e.y - 360) < 10) {
                    mcv_selected = true;
                } else if (infantry > 0) {
                    selected = 0;
                    for (int i = 0; i < infantry; i++) {
                        int x = 480 + i * 12, y = 340;
                        if (x >= std::min(start_x, e.x) - 4 && x <= std::max(start_x, e.x) + 4 &&
                            y >= std::min(start_y, e.y) - 4 && y <= std::max(start_y, e.y) + 4)
                            ++selected;
                    }
                }
            }
            if (e.msg == kWM_RBUTTONUP) {
                if (placing)
                    placing = false;
                else if (selected > 0 && abs(e.x - 902) < 10 && abs(e.y - 315) < 10)
                    orders += selected;
            }
        }
        bool ready = building >= 0 && clock_ns >= ready_time;
        factories[0] = {building < 0       ? Phase::Idle
                        : ready ? Phase::Ready
                                           : Phase::Building,
                        building};
        g_hud_placing = placing;
        g_hud_sel_count = selected;
    }
    void input(u64 buttons = 0, int rx = 0, int ry = 0)
    {
        tick(buttons, rx, ry);
        consume();
    }
    void rest(int ms, u64 keep_held = 0)
    {
        for (int i = 0; i < ms; i += step_ms)
            input(keep_held);
    }
    void click(u64 b, u64 keep_held = 0)
    {
        input(b | keep_held);
        rest(75, keep_held);
    }
    void run()
    {
        active_tab = -1;
        last_tab = 0;
        aim(560, 360);
        click(ZR);
        click(X);
        CHECK(yard);
        input(R);
        rest(40, R);
        click(ZR, R);
        CHECK(building == 0 && wheel.layer == Wheel::Items);
        // Stay in the same hold to queue the barracks immediately!
        click(Right, R);
        click(ZR, R);
        CHECK(wheel.layer == Wheel::Items && construction.lines[0].size == 1);
        input();
        CHECK(!wheel.layer);
        for (int i = 0; i < 2; ++i) {
            rest(420);
            CHECK(building == i && factories[0].phase==Phase::Ready);
            click(Y);
            CHECK(placing);
            aim(530, 380);
            click(ZR);
            CHECK(placing && placed == i);
            aim(635 + i * 85, 438);
            click(ZR);
            CHECK(!placing && placed == i + 1);
        }
        // Hold R and cycle L twice (Base -> Defense -> Infantry) to train infantry.
        input(R);
        click(L, R);
        click(L, R);
        CHECK(wheel.layer == Wheel::Items && wheel.tab == 2);
        rest(40, R);
        click(ZR, R);
        click(X, R);
        input();
        CHECK(infantry == 6 && !wheel.layer);
        aim(480, 340);
        click(ZR);
        CHECK(selected == 1);
        aim(455, 300);
        input(ZR);
        for (int ms = 0; ms < 220; ms += step_ms)
            input(ZR, 32767, 24576);
        input();
        CHECK(selected == 6);
        aim(902, 315);
        click(ZL);
        CHECK(orders == 6);
        printf("Simulated match: yard, power, barracks, %d infantry, %d attack orders\n", infantry, orders);
    }
};

void ergonomics()
{
    stage("Thumb reach, diagonal aiming and trigger handoff");
    move_pointer(420, 310);
    // Deliberately disallow face buttons while aiming and D-pad while
    // panning. This path must be playable with a normal two-thumb grip.
    auto grip = [](u64 buttons, int rx = 0, int ry = 0, int lx = 0, int ly = 0) {
        CHECK(!(rx || ry) || !(buttons & (A | B | X | Y)));
        CHECK(!(lx || ly) || !(buttons & (Right | Down | HidNpadButton_Left | HidNpadButton_Up)));
        tick(buttons, rx, ry, lx, ly);
    };
    grip(ZR);
    int prior = pans;
    for (int ms = 0; ms < 220; ms += step_ms)
        grip(ZR, 32767, 24576, -24000, 0);
    grip(0);
    // A 4:3 deflection beyond the circular rim keeps its angle. It starts at
    // 900 px/s and speeds up while the stick stays at full tilt.
    float travel = std::hypot(g_cursor_x - 420, g_cursor_y - 310), ms_held = (220 + step_ms - 1) / step_ms * step_ms;
    CHECK(pans > prior && travel > .9f * ms_held && travel < 1.05f * ms_held);
    CHECK(std::abs((g_cursor_x - 420) - travel * .8f) < 1.1f && std::abs((g_cursor_y - 310) - travel * .6f) < 1.1f);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1);
    // L + ZL issues instant attack-move with zero hold delay; L + ZR adds to selection.
    grip(L);
    CHECK(l_modifier_held && !count(kWM_RBUTTONDOWN));
    for (int ms = 0; ms < 120; ms += step_ms)
        grip(L, 14000, 0, 0, 20000);
    int destination = int(g_cursor_x);
    grip(L | ZL);
    grip(0);
    CHECK(last(kWM_RBUTTONUP).x == destination && attacks());
    clean();
    // L + ZR additive drag holds Shift until ZR is released, even if L is released early.
    grip(L | ZR);
    CHECK(!selecting && !g_lbutton_down);
    for (int ms = 0; ms < 220; ms += step_ms)
        grip(ZR, 16000, 0);
    CHECK(keys[kVK_SHIFT] && selecting);
    grip(0);
    CHECK(keys[kVK_SHIFT] && !selecting && last(kWM_LBUTTONUP).shift);
    run_frame();
    CHECK(!keys[kVK_SHIFT]);
    clean();
    // X deploys, L + X issues attack-move, L + B stops and L + Y jumps to base.
    logbook.clear();
    grip(X);
    CHECK(!count(kWM_RBUTTONDOWN) && last(kWM_KEYDOWN).key == 'D');
    grip(L);
    grip(L | X);
    CHECK(count(kWM_RBUTTONDOWN) == 1 && attacks());
    grip(L | B);
    CHECK(last(kWM_KEYDOWN).key == 'S');
    test_bases = 1;
    base_jumps = 0;
    grip(L | Y);
    CHECK(base_jumps == 1 && last(kWM_KEYDOWN).key == 'S');
    test_bases = test_view_x = test_view_y = 0;
    grip(0);
    clean();
    // Confirm with ZR while still deflecting the right stick, then release R.
    // Releasing R cannot drag-select, pan, or press another button on returning to the map.
    int px = int(g_cursor_x), py = int(g_cursor_y);
    last_tab = 2;
    grip(R);
    CHECK(wheel.layer == Wheel::Items && wheel.tab == 2);
    // Switch to Vehicles via B -> Categories -> right stick -> ZR.
    grip(R | B);
    grip(R, -32000, 0);
    grip(R | ZR, -32000, 0);
    CHECK(wheel.layer == Wheel::Items && wheel.tab == 3);
    grip(R, -32000, 0);
    grip(R, 22800, -22800);
    CHECK(wheel.slot == 1);
    wait_ms(40, R);
    logbook.clear();
    grip(R | ZR, 22800, -22800);
    CHECK(wheel.layer == Wheel::Items);
    grip(ZR, 22800, -22800);
    CHECK(!wheel.layer);
    prior = pans;
    for (int ms = 0; ms < 80; ms += step_ms)
        grip(ZR, 22800, -22800, -32767, 0);
    CHECK(!wheel.layer && pans > prior && int(g_cursor_x) == px && int(g_cursor_y) == py);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONDOWN).x == 1225);
    grip(0);
    grip(0, 32767, 0);
    CHECK(g_cursor_x > px);
    // Edge-scroll when dragging a selection box into the screen border.
    move_pointer(4, 300);
    prior = pans;
    logbook.clear();
    grip(ZR);
    for (int ms = 0; ms < 300; ms += step_ms)
        grip(ZR, -32767, 0);
    CHECK(selecting);
    grip(0);
    CHECK(pans > prior && count(kWM_LBUTTONUP) == 1);
    // Raw polar directions must select every tile, even on an asymmetric page.
    for (int n = 1; n <= 8; ++n) {
        totals[3] = n;
        grip(R);
        CHECK(wheel.layer == Wheel::Items && wheel.tab == 3);
        for (int i = 0; i < n; ++i) {
            auto c = wheel.center(i);
            grip(R, (c.x - wheel.x) * 210, (c.y - wheel.y) * 210);
            CHECK(wheel.slot == i);
            grip(R);
        }
        grip(0);
        CHECK(!wheel.layer);
    }
    totals[3] = 19;
    clean();
    puts("PASS two-thumb combat, additive drag, stick handoff and all wheel angles");
}

void army_shortcut()
{
    stage("A selects/drags like ZR, L+A selects visible units and double-tap selects the army");
    int before = army;
    last_army_tap_ns = 0;
    move_pointer(516, 310);

    // Plain A clicks and drags a selection box, matching ZR.
    tick(A);
    CHECK(press.button == A && !g_lbutton_down && army == before);
    for (int ms = 0; ms < 220; ms += step_ms)
        tick(A, 20000, 0);
    CHECK(selecting && g_lbutton_down && g_cursor_x > 516 && last(kWM_LBUTTONDOWN).x == 516);
    tick();
    CHECK(!selecting && !g_lbutton_down && count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1);

    // L + A selects combat units on screen; double-tap L + A selects whole map army.
    move_pointer(516, 310);
    logbook.clear();
    tick(L | A);
    CHECK(army == before + 1 && last_army_scope == 0 && !wheel.layer && !selecting);
    CHECK(notice && !strcmp(notice, "SCREEN  6 SELECTED"));
    tick(L);
    tick(L | A);
    CHECK(army == before + 2 && last_army_scope == 1 && !wheel.layer && !selecting);
    CHECK(notice && !strcmp(notice, "ARMY  6 SELECTED"));
    wait_ms(480, L | A);
    tick();
    CHECK(army == before + 2 && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    tap(ZL);
    CHECK(count(kWM_RBUTTONDOWN) == 1 && last(kWM_RBUTTONUP).x == 516);

    // Two unrelated shortcuts must not accidentally redirect the whole army.
    for (u64 interrupt : {B, X, Y, ZL, ZR, A, Right, R, Minus}) {
        tap(L | A);
        CHECK(last_army_scope == 0);
        tap(interrupt);
        tap(L | A);
        CHECK(last_army_scope == 0);
        wait_ms(360);
    }
    tick(L);
    tap(A, L);
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "SCREEN  6 SELECTED"));
    tap(A, L);
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "ARMY  6 SELECTED"));
    wait_ms(1300, L);
    CHECK(strstr(battlefield_prompt(clock_ns, -1), "A SCREEN"));
    tick();

    // A held during another pointer gesture cannot change its selection.
    before = army;
    tick(ZR);
    tick(ZR | A);
    tick(A);
    CHECK(!selecting && !g_lbutton_down && army == before);
    tick();

    available_commands.enabled[ra2switch::Screen] = false;
    tick(L | A);
    tick();
    CHECK(notice && !strcmp(notice, "NO UNITS IN VIEW") && !wheel.layer);
    available_commands.enabled[ra2switch::Screen] = true;
    before = army;
    open_commands();
    tick(R | A);
    wait_ms(90, A);
    tick();
    CHECK(!wheel.layer && army == before + 1 && last_army_scope == 0);
    g_hud_placing = 1;
    tick(A);
    g_hud_placing = 0;
    tick(A);
    tick();
    CHECK(army == before + 1 && !g_lbutton_down);
    clean();
    puts("PASS A select/drag, L+A Screen/Army, empty army and gesture isolation");
}

void analog_controls()
{
    stage("Circular travel, precision and wheel handoff");
    // At every angle keep the same response as a horizontal tilt (20% deadzone, 92% saturation).
    constexpr float rad = 3.14159265f / 180.f;
    for (float radius : {0.19f, 0.25f, 0.50f, 0.92f, 1.f}) {
        int raw = int(std::lround(32767 * radius));
        for (bool cursor : {true, false}) {
        float speed = stick_motion({raw, 0}, cursor).x;
        CHECK(radius <= .20f ? speed == 0 : speed > 0);
        if (radius >= .92f)
            CHECK(std::abs(speed - 1.f) < .001f);
        for (int i = 0; i < 360; ++i) {
            float x = std::cos(i * rad), y = std::sin(i * rad);
            auto v = stick_motion({int(std::lround(raw * x)), int(std::lround(-raw * y))}, cursor);
            CHECK(std::abs(v.x - speed * x) < .0001f && std::abs(v.y - speed * y) < .0001f);
        }
        }
    }

    // Fine adjustments: a steady 290 px/s with the stick clicked.
    constexpr u64 R3 = HidNpadButton_StickR;
    move_pointer(420, 310);
    for (int i = 0; i < 2; ++i) {
        tick(R3);
        tick(R3, 23170, 23170);
        tick();
    }
    CHECK(std::abs(std::hypot(g_cursor_x - 420, g_cursor_y - 310) - .58f * step_ms) < .001f);

    int before = pans;
    for (int i = 0; i < 5; ++i)
        tick(0, 0, 0, 23170, 23170);
    CHECK(std::abs(pans - before - 5 * .9f * step_ms * std::sqrt(2.f)) < 3);
    before = pans;
    tick();
    CHECK(pans == before);

    set_dialog_box(800, 600);
    tick(0, 32767, 0, 0, 30000);
    CHECK(g_cursor_x > 400 && g_cursor_y == 300);
    float x = g_cursor_x;
    tick(0, 18000, 0, 0, 30000);
    CHECK(g_cursor_x == x && g_cursor_y > 300);
    set_dialog_box(0, 0);
    tick();

    // Carry a pan into the wheel. The right thumb takes over. Releasing
    // it must not select the old pan direction, even on a confirm frame.
    tick(L, 0, 0, -32767);
    tick(L | R, 0, 0, -32767);
    tick(R, 0, 0, -32767);
    tick(R, 32767, 0, -32767);
    CHECK(wheel.slot == 2);
    tick(R, 0, 0, -32767);
    CHECK(wheel.slot == 2);
    tick(R, 0, 0, 0, 32767);
    CHECK(wheel.slot == 4);
    tick(R);

    auto steer = [&](int angle, int radius = 30000, u64 buttons = 0) {
        tick(R | buttons, int(radius * std::sin(angle * rad)), int(-radius * std::cos(angle * rad)));
    };
    for (int angle : {21, 23, 22, 24, 21, -24}) {
        steer(angle);
        CHECK(wheel.slot == 0);
    }
    steer(26);
    CHECK(wheel.slot == 1);
    steer(21, 8100, Right);
    CHECK(wheel.slot == 2);
    steer(23);
    CHECK(wheel.slot == 2);
    steer(23, 6000);
    steer(23, 8100);
    CHECK(wheel.slot == 2);
    steer(23);
    CHECK(wheel.slot == 1);
    tick(R, 0, 32767, -32767);
    tick(R | ZR, 0, 0, -32767);
    CHECK(!wheel.layer && last(kWM_KEYDOWN).key == 'L');
    clean();
    puts("PASS circular stick response, precision clicks, menu priority and stable wheel directions");
}


void push(int ms, int rx, int ry, u64 buttons = 0)
{
    for (int t = 0; t < ms; t += step_ms)
        tick(buttons, rx, ry);
}
bool cursor_at(int x, int y) { return int(g_cursor_x) == x && int(g_cursor_y) == y; }
void no_units()
{
    test_own_x = test_own_y = test_friend_x = test_friend_y = test_enemy_x = test_enemy_y = -1;
    g_test_selected = g_hud_sel_count = 0;
    test_own_transport = test_units_on_map = test_enemy_hidden = test_group_member = false;
}

// There is one cursor, the game's. It jumps onto a unit close by where the
// player can see it, and a click lands exactly where it is drawn.
void native_cursor()
{
    stage("The cursor jumps onto units in sight and acts where it is drawn");
    no_units();
    test_own_x = 500;
    test_own_y = 300;
    // Moving gently past a soldier: 30 px is close enough.
    move_pointer(420, 285);
    for (int ms = 0; ms < 1500 && !cursor_lock.target; ms += step_ms)
        tick(0, 14000);
    CHECK(cursor_lock.target == &test_units[0] && cursor_at(500, 300));
    CHECK(last(kWM_MOUSEMOVE).x == 500 && last(kWM_MOUSEMOVE).y == 300);
    tick();
    wait_ms(300);
    CHECK(cursor_at(500, 300));
    logbook.clear();
    tap(A);
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONDOWN).x == 500 && last(kWM_LBUTTONUP).y == 300);
    clean();
    // It stays on the unit as the unit walks and the map scrolls.
    test_own_x = 520;
    wait_ms(40);
    CHECK(cursor_at(520, 300));
    // Leaving takes no extra push: the cursor goes with the stick at once,
    // and does not jump back.
    float before = g_cursor_x;
    tick(0, 14000);
    CHECK(!cursor_lock.target && g_cursor_x > before && g_cursor_x < before + 12);
    tick();
    wait_ms(300);
    CHECK(!cursor_lock.target && g_cursor_x < before + 12);
    // From there a click is on the ground, not on the soldier left behind.
    logbook.clear();
    push(60, 14000, 0);
    tick();
    before = g_cursor_x;
    tap(A);
    CHECK(last(kWM_LBUTTONDOWN).x == int(before));
    clean();

    // At full tilt it flies over units. Letting go near one lands on it.
    move_pointer(300, 300);
    test_own_x = 600;
    while (g_cursor_x < 570) {
        tick(0, 32767);
        CHECK(!cursor_lock.target);
    }
    tick();
    wait_ms(40);
    CHECK(cursor_at(600, 300));
    // A press on the way past means the unit it is passing.
    move_pointer(300, 300);
    while (g_cursor_x < 575)
        tick(0, 32767);
    logbook.clear();
    tick(A, 32767);
    push(60, 32767, 0, A);
    tick(0, 32767);
    tick();
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONDOWN).x == 600 && last(kWM_LBUTTONUP).x == 600);
    clean();
    // Too far away it means the ground, and it never snaps later on its own.
    move_pointer(550, 300);
    wait_ms(500);
    CHECK(cursor_at(550, 300));
    tap(A);
    CHECK(last(kWM_LBUTTONDOWN).x == 550);
    clean();

    // Two soldiers side by side: a small push hops to the next one.
    test_own_x = 500;
    test_friend_x = 524;
    test_friend_y = 300;
    move_pointer(480, 300);
    push(60, 9000, 0);
    tick();
    wait_ms(60);
    CHECK(cursor_lock.target == &test_units[0]);
    for (int ms = 0; ms < 1000 && cursor_lock.target != &test_units[1]; ms += step_ms)
        tick(0, 14000);
    CHECK(cursor_lock.target == &test_units[1] && cursor_at(524, 300));
    tick();
    wait_ms(200);
    CHECK(cursor_at(524, 300));
    // The unit dies: the cursor stays where it was.
    test_friend_x = test_friend_y = -1;
    wait_ms(60);
    CHECK(!cursor_lock.target && cursor_at(524, 300));

    stage("Orders: enemies attract the cursor, own units leave room for a move");
    no_units();
    g_hud_sel_count = g_test_selected = 3;
    test_enemy_x = 520;
    test_enemy_y = 310;
    auto approach = [](int x, int y, u64 buttons = 0) {
        move_pointer(x - 20, y);
        while (g_cursor_x < x - 6)
            tick(buttons, 14000);
        tick(buttons);
        wait_ms(200, buttons);
    };
    approach(500, 300);
    CHECK(cursor_lock.target == &test_units[2] && cursor_at(520, 310));
    for (u64 order : {u64(ZL), u64(A)}) {
        logbook.clear();
        tap(order);
        CHECK(count(kWM_RBUTTONUP) == 1 && !count(kWM_LBUTTONDOWN));
        CHECK(last(kWM_RBUTTONUP).x == 520 && last(kWM_RBUTTONUP).y == 310 && !last(kWM_RBUTTONUP).ctrl);
        clean();
    }
    // ZR selects whatever is there and never orders.
    logbook.clear();
    tap(ZR);
    CHECK(count(kWM_LBUTTONUP) == 1 && !count(kWM_RBUTTONDOWN));
    clean();
    // An enemy that hides lets go of the cursor.
    test_enemy_hidden = true;
    wait_ms(60);
    CHECK(!cursor_lock.target);
    test_enemy_hidden = false;
    // The precise cursor, an attack-move and Force Move take the exact spot.
    move_pointer(480, 300);
    push(200, 14000, 0, HidNpadButton_StickR);
    tick();
    CHECK(!cursor_lock.target || std::abs(g_cursor_x - 520) < 1);
    move_pointer(480, 300);
    push(60, 14000, 0, HidNpadButton_StickR);
    int x = int(g_cursor_x);
    tap(HidNpadButton_StickR | ZL, HidNpadButton_StickR);
    CHECK(last(kWM_RBUTTONUP).x == x && last(kWM_RBUTTONUP).y == 300);
    clean();
    approach(500, 300, L);
    CHECK(!cursor_lock.target);
    x = int(g_cursor_x);
    tap(L | ZL);
    CHECK(last(kWM_RBUTTONUP).x == x && attacks());
    clean();
    // While placing something, or drawing a box, it follows the stick alone.
    g_hud_placing = 1;
    approach(500, 300);
    CHECK(!cursor_lock.target && g_cursor_y == 300);
    g_hud_placing = 0;
    tick();
    // With units selected there is room to move close to a friend: 20 px.
    test_enemy_x = test_enemy_y = -1;
    test_own_x = 500;
    test_own_y = 300;
    approach(475, 300);
    CHECK(!cursor_lock.target);
    logbook.clear();
    tap(A);
    CHECK(count(kWM_RBUTTONUP) == 1 && last(kWM_RBUTTONUP).x == int(g_cursor_x));
    clean();
    // A on a soldier selects him, and enters a transport.
    approach(495, 300);
    CHECK(cursor_at(500, 300));
    logbook.clear();
    tap(A);
    CHECK(count(kWM_LBUTTONUP) == 1 && !count(kWM_RBUTTONDOWN));
    clean();
    test_own_transport = true;
    tap(A);
    CHECK(count(kWM_RBUTTONUP) == 1 && last(kWM_RBUTTONUP).x == 500);
    clean();
    tap(ZR);
    CHECK(count(kWM_LBUTTONUP) == 2 && count(kWM_RBUTTONUP) == 1);
    clean();

    stage("Panning carries the cursor's unit away; letting go finds the next");
    no_units();
    test_units_on_map = true;
    test_own_x = test_view_x + 700;
    test_own_y = test_view_y + 300;
    move_pointer(600, 300);
    for (int ms = 0; ms < 2000 && test_own_x - test_view_x > 620; ms += step_ms) {
        tick(0, 0, 0, 14000);
        CHECK(!cursor_lock.target);
    }
    tick();
    wait_ms(60);
    CHECK(cursor_lock.target == &test_units[0] && cursor_at(test_own_x - test_view_x, 300));
    // The camera follows something else: the cursor stays on its unit.
    test_view_x -= 40;
    wait_ms(40);
    CHECK(cursor_at(test_own_x - test_view_x, 300));
    // Out of sight it lets go.
    test_view_x -= 2000;
    wait_ms(40);
    CHECK(!cursor_lock.target && tactical_rect().contains(int(g_cursor_x), int(g_cursor_y)));
    test_view_x = test_view_y = 0;
    no_units();
    clean();
    puts("PASS one native cursor: jumps, hops, follows, lets go and clicks where it is");
}

void boxes()
{
    stage("Taps stay taps, boxes are drawn from where they started");
    no_units();
    // A quick press while the cursor races along is a tap where it began.
    move_pointer(300, 300);
    push(200, 32767, 0);
    int x = int(g_cursor_x);
    logbook.clear();
    tick(ZR, 32767);
    const int first = int(g_cursor_x);
    push(90, 32767, 0, ZR);
    tick(0, 32767);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_LBUTTONDOWN).x == last(kWM_LBUTTONUP).x);
    CHECK(last(kWM_LBUTTONDOWN).x >= x && last(kWM_LBUTTONDOWN).x <= first);
    tick();
    clean();
    // A long press with a shaking thumb too.
    move_pointer(500, 300);
    logbook.clear();
    tick(ZR);
    push(24, 9000, 0, ZR);
    wait_ms(600, ZR);
    CHECK(!count(kWM_LBUTTONDOWN) && !selecting);
    tick();
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_LBUTTONUP).x == 500);
    clean();
    // The game draws no box within 4 of its own pixels. At 3x zoom that is 12
    // on the screen, so the box waits for enough travel.
    map_view.full = {0, 0, 1112, 688};
    map_view.crop(0, 0, 1112 / 3., 688 / 3.);
    move_pointer(500, 300);
    logbook.clear();
    tick(ZR);
    push(600, 9000, 0, ZR);
    CHECK(selecting && last(kWM_MOUSEMOVE).x - last(kWM_LBUTTONDOWN).x > 4);
    tick();
    clean();
    map_view = {};

    // The map scrolls under the box. Its first corner stays on the ground,
    // and the units scrolled out of sight are added when it ends.
    test_view_x = test_view_y = 0;
    boxes_added = 0;
    move_pointer(1000, 300);
    logbook.clear();
    tick(ZR);
    push(500, 32767, 9000, ZR);
    CHECK(selecting && test_view_x > 100);
    wait_ms(40, ZR);
    CHECK(std::abs(test_corner_x - (1000 - test_view_x)) <= 1 && std::abs(test_corner_y - (300 - test_view_y)) <= 1);
    CHECK(!boxes_added);
    const int end_x = int(g_cursor_x), end_y = int(g_cursor_y);
    tick();
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).x == end_x);
    wait_ms(40);
    CHECK(boxes_added == 1 && !test_box_add);
    CHECK(std::abs(test_box[0] - (1000 - test_view_x)) <= 1 && std::abs(test_box[1] - (300 - test_view_y)) <= 1);
    CHECK(std::abs(test_box[2] - end_x) <= 1 && std::abs(test_box[3] - end_y) <= 1);
    clean();
    // The map stick works during a box, and L adds to the selection.
    move_pointer(600, 300);
    tick(L | ZR);
    for (int ms = 0; ms < 400; ms += step_ms)
        tick(ZR, 9000, 0, 0, 32767);
    CHECK(selecting && keys[kVK_SHIFT]);
    tick();
    wait_ms(40);
    CHECK(boxes_added == 2 && test_box_add);
    clean();
    // Without scrolling the game's own box is enough.
    move_pointer(600, 300);
    tick(ZR);
    push(250, 20000, 9000, ZR);
    tick();
    clean();
    CHECK(boxes_added == 2);
    // A box starts beside the unit the cursor sat on, and never leaves the map.
    test_own_x = 800;
    test_own_y = 300;
    move_pointer(790, 300);
    push(40, 9000, 0);
    tick();
    wait_ms(60);
    CHECK(cursor_at(800, 300));
    logbook.clear();
    tick(A);
    push(700, 32767, 0, A);
    CHECK(selecting && int(g_cursor_x) == 1111 && last(kWM_LBUTTONDOWN).y == 300);
    // Another button during a box waits for it.
    push(40, 0, 0, A | ZL);
    CHECK(selecting && !count(kWM_RBUTTONDOWN));
    tick();
    CHECK(!selecting && last(kWM_LBUTTONUP).x == 1111);
    clean();
    // The press is dropped by a menu, and finished by a wheel.
    no_units();
    move_pointer(500, 300);
    logbook.clear();
    tick(ZR);
    tick(ZR | Plus);
    dialog = true;
    tick();
    dialog = false;
    tick();
    CHECK(!count(kWM_LBUTTONDOWN));
    tick(ZR);
    tick(ZR | R);
    CHECK(wheel.layer && count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).x == 500);
    tick();
    clean();
    test_view_x = test_view_y = 0;
    puts("PASS taps on the move, box corners pinned to the map and scrolled boxes");
}

void stick_layout()
{
    stage("Default layout: the left stick moves the cursor, the right one the map");
    no_units();
    graphics.controls[0] = 0;
    move_pointer(500, 300);
    int before = pans;
    for (int ms = 0; ms < 100; ms += step_ms)
        tick(0, 0, 0, 32767);
    CHECK(g_cursor_x > 550 && pans == before);
    float x = g_cursor_x;
    for (int ms = 0; ms < 100; ms += step_ms)
        tick(0, 32767, 0);
    CHECK(g_cursor_x == x && pans > before);
    tick();
    // The clicks go with their stick: precise cursor left, faster map right.
    tick(HidNpadButton_StickL);
    CHECK(precision_held);
    x = g_cursor_x;
    tick(HidNpadButton_StickL, 0, 0, 32767);
    CHECK(std::abs(g_cursor_x - x - .29f * step_ms) < .01f);
    tick();
    before = pans;
    for (int i = 0; i < 5; ++i)
        tick(HidNpadButton_StickR, 32767);
    CHECK(std::abs(pans - before - 5 * 1.8f * step_ms) < 3);
    tick();
    // A short click on the map stick jumps to the last alert. Scrolling with
    // it, holding it or clicking the other stick does not.
    logbook.clear();
    tick(HidNpadButton_StickR);
    wait_ms(400, HidNpadButton_StickR);
    tick();
    tap(HidNpadButton_StickL);
    CHECK(!count(kWM_KEYDOWN));
    tap(HidNpadButton_StickR);
    CHECK(count(kWM_KEYDOWN) == 1 && last(kWM_KEYDOWN).key == kVK_SPACE);
    // Force Move on the map stick's click.
    g_hud_sel_count = g_test_selected = 2;
    tick(HidNpadButton_StickR);
    tap(HidNpadButton_StickR | ZL, HidNpadButton_StickR);
    tick();
    CHECK(last(kWM_RBUTTONUP).alt && count(kWM_KEYDOWN) == 2 && last(kWM_KEYDOWN).key == kVK_MENU);
    clean();
    // Not while it speeds up the map, where a plain order is meant.
    logbook.clear();
    tick(HidNpadButton_StickR, 32767);
    tick(HidNpadButton_StickR | ZL, 32767);
    CHECK(count(kWM_RBUTTONUP) == 1 && !last(kWM_RBUTTONUP).alt);
    tick();
    clean();
    // Both clicks, in either order, change the graphics.
    for (auto first : {HidNpadButton_StickL, HidNpadButton_StickR}) {
        const auto current = graphics.current;
        tick(first);
        tick(HidNpadButton_StickL | HidNpadButton_StickR);
        CHECK(graphics.current != current);
        tick();
    }
    CHECK(!count(kWM_KEYDOWN) || last(kWM_KEYDOWN).key != kVK_SPACE);
    // Menus and the wheel take either stick, whatever the setting.
    open_commands();
    tick(R, 0, 0, 32767);
    CHECK(wheel.slot == 2);
    tick(R, 0, 32767);
    CHECK(wheel.slot == 4);
    tick(R);
    tick();
    CHECK(!wheel.layer);

    // Y: to the building that is ready, or else to the selected units.
    logbook.clear();
    centered = 0;
    construction = {};
    factories[0] = {Phase::Ready, 1};
    requested_site = -1;
    tap(Y);
    CHECK(requested_site == 0 && !centered && g_hud_placing);
    g_hud_placing = 0;
    factories[0] = {};
    wait_ms(60);
    tap(Y);
    CHECK(centered == 1 && !g_hud_placing && !count(kWM_KEYDOWN));
    no_units();
    tap(Y);
    CHECK(centered == 1 && !strcmp(notice, "NO BASE"));
    requested_site = -1;
    // The sidebar: L takes the cursor over the border, a click works with it.
    active_tab = 0;
    factories[0] = {Phase::Building, 1};
    move_pointer(1000, 249);
    for (int ms = 0; ms < 1000 && g_cursor_x < 1215; ms += step_ms)
        tick(L, 0, 0, 32767);
    tick(L);
    CHECK(g_cursor_x >= 1215 && g_cursor_x < 1270);
    move_pointer(1225, 249);
    tap(L | A, L);
    CHECK(construction.lines[0].size == 1);
    tick();
    construction = {};
    factories[0] = {};
    move_pointer(640, 360);
    clean();
    graphics.controls[0] = 1;
    puts("PASS default sticks, their clicks, Y and the way into the sidebar");
}

void help_line()
{
    stage("The help line names what the buttons do now");
    no_units();
    wait_ms(1400);
    auto line = [](int ready = -1) {
        const char *text = battlefield_prompt(clock_ns, ready);
        return std::string(text ? text : "");
    };
    CHECK(line() == "A SELECT  R BUILD  MINUS RADAR  L MORE");
    test_alert = true;
    CHECK(line() == "A SELECT  R BUILD  MINUS RADAR  L MORE  L3 ALERT");
    graphics.controls[0] = 0;
    CHECK(line() == "A SELECT  R BUILD  MINUS RADAR  L MORE  R3 ALERT");
    graphics.controls[0] = 1;
    test_alert = false;
    g_hud_sel_count = 12;
    g_hud_mobile = g_hud_deploys = true;
    CHECK(line() == "12 SELECTED  A ORDER  X DEPLOY  B CLEAR");
    g_hud_mobile = g_hud_deploys = false;
    CHECK(line() == "12 SELECTED  B CLEAR");
    g_hud_rally = true;
    CHECK(line() == "12 SELECTED  ZL RALLY POINT  B CLEAR");
    g_hud_rally = false;
    CHECK(line(0) == "Y PLACE STRUCTURE" && line(1) == "Y PLACE DEFENSE");
    tick(L);
    CHECK(line() == "ZR ADD  X ATTACK  A SCREEN  Y BASE  R COMMANDS");
    g_hud_sel_count = 0;
    CHECK(line() == "A SCREEN  Y BASE  R COMMANDS");
    tick();
    move_pointer(400, 300);
    tick(ZR);
    push(250, 20000, 0, ZR);
    CHECK(line() == "RELEASE TO SELECT");
    tick();
    // Off in the settings, or while a mission has the controls. The prompts
    // that need an answer stay.
    for (bool locked : {false, true}) {
        test_view_locked = locked;
        graphics.controls[2] = locked;
        CHECK(line().empty() && line(0) == "Y PLACE STRUCTURE");
        g_hud_placing = ra2switch::TargetSell;
        CHECK(line() == "A/ZR SELL  Y BASE  B/ZL CANCEL");
        g_hud_placing = 0;
    }
    test_view_locked = false;
    graphics.controls[2] = 1;
    // Every line fits the display, with the largest numbers in it.
    g_hud_sel_count = 9999;
    g_hud_mobile = g_hud_deploys = test_alert = true;
    CHECK(line().size() < 64);
    test_alert = g_hud_mobile = g_hud_deploys = false;
    no_units();
    clean();
    puts("PASS help line for every state");
}

// First Allied mission: the units wait near the bottom right corner of the
// map, where the camera cannot bring them to the middle of the screen.
void map_edges()
{
    stage("Reach every part of the view at the edges of the map");
    constexpr u64 R3 = HidNpadButton_StickR;
    const auto rect = tactical_rect();
    test_view_x = test_view_y = 0;
    test_view_limit = 200;
    // Never rest on the outermost pixel: the engine would keep scrolling.
    auto inside = [] {
        auto move = last(kWM_MOUSEMOVE);
        return move.x >= 1 && move.y >= 1 && move.x <= g_game_w - 2 && move.y <= g_game_h - 2;
    };
    for (auto way : {std::pair{-32767, -32767}, std::pair{32767, 32767}}) {
        for (int ms = 0; ms < 3000; ms += step_ms)
            tick(0, way.first, way.second);
        CHECK(inside());
        tick();
    }
    test_view_x = test_view_y = 0;
    // Push past the edge of the map to scroll. Precision and the map stick keep
    // their own meaning.
    move_pointer(1102, 360);
    int before = pans;
    tick(0, 32767, 0);
    CHECK(g_cursor_x < 1110 ? pans == before : pans > before);
    for (int ms = 0; ms < 100; ms += step_ms)
        tick(0, 32767, 0);
    CHECK(test_view_x > 0 && test_view_y == 0);
    before = pans;
    tick(R3, 32767, 0);
    tick(0, 0, 32767);
    CHECK(pans == before);
    tick();
    move_pointer(640, 360);
    before = pans;
    tick(0, 32767, 32767);
    CHECK(pans == before);
    tick();

    // The border of the map view scrolls too. The cursor stays on the map: the
    // sidebar is only a target with L held, or once the cursor is there.
    test_view_x = test_view_y = 0;
    move_pointer(1090, 360);
    for (int ms = 0; ms < 300; ms += step_ms)
        tick(0, 32767, 0);
    CHECK(int(g_cursor_x) == 1111 && test_view_x > 0);
    for (int ms = 0; ms < 100; ms += step_ms)
        tick(L, 32767, 0);
    CHECK(g_cursor_x > 1150);
    for (int ms = 0; ms < 60; ms += step_ms)
        tick(0, 14000, 0);
    CHECK(g_cursor_x > 1150);
    tick();
    // At the rim of the screen the arrow stays in sight and the map stands still.
    before = pans;
    for (int ms = 0; ms < 1200; ms += step_ms)
        tick(L, 32767, 32767);
    CHECK(pans == before && int(g_cursor_x) == 1280 - 27 && int(g_cursor_y) == 720 - 17);
    tick();
    move_pointer(1160, 360);
    // The last corner of the map, where the camera cannot follow.
    for (int side : {1, -1}) {
        for (int ms = 0; ms < 2500; ms += step_ms)
            tick(0, 0, 0, side * 32767, side * 32767);
        CHECK(test_view_x == side * 200 && test_view_y == side * 200);
        move_pointer(640, 360);
        for (int ms = 0; ms < 1200; ms += step_ms)
            tick(0, side * 32767, side * 32767);
        const float corner_x = side > 0 ? rect.x + rect.w - 1 : 1, corner_y = side > 0 ? rect.y + rect.h - 1 : 1;
        CHECK(std::abs(g_cursor_x - corner_x) < 2 && std::abs(g_cursor_y - corner_y) < 2 && inside());
        tick();
        logbook.clear();
        tap(ZR);
        CHECK(std::abs(last(kWM_LBUTTONDOWN).x - corner_x) < 2 && std::abs(last(kWM_LBUTTONUP).y - corner_y) < 2);
        clean();
    }
    // A locked mission intro neither moves the camera nor takes a click.
    test_view_x = test_view_y = 0;
    test_view_locked = true;
    move_pointer(640, 360);
    logbook.clear();
    tap(ZR);
    for (int ms = 0; ms < 300; ms += step_ms)
        tick(0, 0, 0, 32767, 32767);
    CHECK(test_view_x == 0 && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    test_view_locked = false;
    test_view_limit = 1 << 30;
    clean();
    puts("PASS edge scrolling, map corners and the way to the sidebar");
}

void placement_safety()
{
    stage("Placement cancellation, pause and off-map clicks");
    g_hud_placing = ra2switch::TargetSell;
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR SELL  Y BASE  B/ZL CANCEL"));
    g_hud_placing = ra2switch::TargetRepair;
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR REPAIR  Y BASE  B/ZL CANCEL"));
    g_hud_placing = ra2switch::TargetSuperweapon;
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR TARGET  MINUS RADAR  B/ZL CANCEL"));
    g_hud_placing = ra2switch::TargetPower;
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR POWER  B/ZL CANCEL"));
    g_hud_placing = ra2switch::TargetWaypoint;
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR WAYPOINT  B/ZL CANCEL"));
    g_hud_placing = 0;
    // Wheel-initiated targeting modes recenter an off-map free cursor onto the map.
    for (int slot : {int(ra2switch::Repair), int(ra2switch::Sell)}) {
        move_pointer(1225, 249);
        open_commands();
        for (int j = 0; j < slot; ++j)
            tap(Right, R);
        tap(ZR, R);
        tick();
        CHECK(tactical_rect().contains(g_cursor_x, g_cursor_y));
        clean();
    }
    move_pointer(1225, 249);
    last_tab = 0;
    factories[0] = {Phase::Ready, 1};
    tick(R);
    wait_ms(40, R);
    tap(Right, R);
    CHECK(wheel.tab == 0 && wheel.slot == 1 && wheel.ready);
    tap(ZR, R);
    tick();
    run_frame();
    CHECK(!wheel.layer && tactical_rect().contains(g_cursor_x, g_cursor_y));
    CHECK(tactical_rect().contains(last(kWM_MOUSEMOVE).x, last(kWM_MOUSEMOVE).y));
    factories[0] = {};
    clean();
    // Long status prompts must stay clipped within hud_width.
    {
        std::vector<uint16_t> src(1280 * 720, 0x1234);
        std::vector<uint16_t> hud_buf(ra2switch::hud_width * 68 + 64, 0xbeef);
        Wheel banner;
        banner.prompt = "A VERY LONG STATUS BANNER THAT WOULD OTHERWISE EXCEED THE 512 PIXEL HUD ROW WIDTH";
        CHECK(ra2switch::draw_hud(banner, hud_buf.data(), 1280, 720, src.data(), 1280) == 68);
        for (int i = 0; i < 64; ++i)
            CHECK(hud_buf[ra2switch::hud_width * 68 + i] == 0xbeef);
    }
    logbook.clear();
    move_pointer(420, 300);
    factories[0] = {Phase::Ready, 1};
    placement_blocked = true;
    tap(Y);
    CHECK(!g_hud_placing && !count(kWM_KEYDOWN) && !strcmp(notice, "CANNOT PLACE NOW"));
    placement_blocked = false;
    factories[0] = {};
    for (u64 cancel : {B, ZL, Plus}) {
        logbook.clear();
        g_hud_placing = 1;
        tick(A);
        tick(A | cancel);
        tick();
        CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_LBUTTONUP));
        CHECK(count(kWM_RBUTTONUP) == (cancel != Plus) && !placement_pressed);
        g_hud_placing = 0;
        clean();
    }
    logbook.clear();
    g_hud_placing = 1;
    move_pointer(1225, 249);
    tap(ZR);
    tap(B);
    CHECK(!count(kWM_LBUTTONDOWN) && count(kWM_RBUTTONUP) == 1);
    CHECK(tactical_rect().contains(last(kWM_RBUTTONUP).x, last(kWM_RBUTTONUP).y));
    CHECK(last(kWM_MOUSEMOVE).x == 1225 && last(kWM_MOUSEMOVE).y == 249);
    move_pointer(410, 255);
    tick(ZR);
    tick(A | ZR);
    tick(A);
    CHECK(!count(kWM_LBUTTONDOWN));
    tick();
    CHECK(count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1);
    g_hud_placing = 0;
    clean();
    puts("PASS failed placement, cancel during confirm and off-map placement safety");
}

// Production goes on while the player fights elsewhere. Placing must not cost
// the view or the units, and never needs a hunt for the base.
void base_trips()
{
    stage("Y takes a building home onto a free site, and leads back");
    no_units();
    construction = {};
    wait_ms(1400);
    test_bases = 2;
    auto front = [] {
        test_view_x = 300;
        test_view_y = 200;
        test_base_shown = false;
        base_jumps = views_returned = 0;
        g_test_selected = g_hud_sel_count = 7;
        factories[0] = {Phase::Ready, 1};
        wait_ms(60);
        logbook.clear();
    };
    // The game clears the selection when it takes the building in hand.
    auto pick_up = [] {
        tick(Y);
        CHECK(g_hud_placing && requested_site == 0);
        requested_site = -1;
        g_test_selected = g_hud_sel_count = 0;
        tick();
        wait_ms(60);
    };
    auto placed = [] {
        tap(A);
        CHECK(last(kWM_LBUTTONUP).x == int(g_cursor_x));
        factories[0] = {};
        g_hud_placing = 0;
        tick();
        wait_ms(60);
    };
    auto prompt = [] { return std::string(battlefield_prompt(clock_ns, -1)); };

    // Y, A, Y: home, placed on the suggested site, back in the fight.
    front();
    test_site_x = 700;
    test_site_y = 260;
    pick_up();
    CHECK(base_jumps == 1 && test_view_x == 5000 && cursor_at(700, 260));
    CHECK(prompt() == "A/ZR PLACE  Y BASE  DPAD MOVE  B CANCEL");
    placed();
    CHECK(test_view_x == 5000 && !g_hud_sel_count && !views_returned);
    CHECK(prompt() == "Y GO BACK  A SELECT  R BUILD  L MORE");
    tap(Y);
    CHECK(test_view_x == 300 && test_view_y == 200 && views_returned == 1 && g_hud_sel_count == 7);
    clean();
    centered = 0;
    tap(Y);
    CHECK(views_returned == 1 && centered == 1); // Only once, then it centers on the units again

    // B puts everything back at once.
    front();
    pick_up();
    CHECK(test_view_x == 5000);
    tap(B);
    CHECK(count(kWM_RBUTTONUP) == 1);
    g_hud_placing = 0;
    tick();
    CHECK(test_view_x == 300 && g_hud_sel_count == 7);
    clean();

    // Two buildings in a row still lead back to the fight.
    front();
    pick_up();
    test_base_shown = true;
    placed();
    factories[0] = {Phase::Ready, 2};
    wait_ms(60);
    pick_up();
    CHECK(base_jumps == 1 && test_view_x == 5000);
    placed();
    tap(Y);
    CHECK(test_view_x == 300 && g_hud_sel_count == 7);
    clean();

    // Picking new units ends the trip, and so does time.
    for (bool late : {false, true}) {
        front();
        pick_up();
        placed();
        if (late)
            wait_ms(20100);
        else
            g_test_selected = g_hud_sel_count = 2;
        views_returned = centered = 0;
        tap(Y);
        CHECK(!views_returned && centered == !late && base_jumps == 1 + late);
        clean();
    }

    // With the base in view nothing moves and the units stay selected. A second
    // tap on the site is not an order for them.
    front();
    test_base_shown = true;
    move_pointer(500, 300);
    pick_up();
    CHECK(!base_jumps && test_view_x == 300 && cursor_at(500, 300));
    placed();
    CHECK(g_hud_sel_count == 7);
    logbook.clear();
    tap(A);
    wait_ms(60);
    CHECK(!count(kWM_RBUTTONDOWN));
    wait_ms(400);
    tap(A);
    CHECK(count(kWM_RBUTTONDOWN) == 1);
    clean();

    // Y steps through the bases with the building in hand, with or without L.
    // The first jump decides where the way back leads.
    front();
    pick_up();
    tap(Y);
    CHECK(base_jumps == 2 && test_view_x == 5900 && g_hud_placing && !count(kWM_LBUTTONDOWN));
    tap(L | Y);
    CHECK(base_jumps == 3 && test_view_x == 5000);
    tick(A);
    tick(A | Y); // Y instead of letting go: no building on the old site
    tick(A);
    tick();
    CHECK(!count(kWM_LBUTTONDOWN));
    // Moving the cursor at once beats the suggestion. It is not pulled back.
    test_site_x = 200;
    tick(Y);
    push(60, 32767, 0);
    const float moved = g_cursor_x;
    wait_ms(60);
    CHECK(g_cursor_x == moved && moved > 230);
    placed();
    tap(Y);
    CHECK(test_view_x == 300);
    clean();

    // No free site: the cursor waits in the middle of the view.
    front();
    test_site_x = test_site_y = -1;
    move_pointer(1225, 249);
    pick_up();
    CHECK(cursor_at(int(tactical_center_x()), int(tactical_center_y())));

    // The D-pad moves the building by a square, repeats, and scrolls at the edge.
    recalled = 0;
    const int x = int(g_cursor_x), y = int(g_cursor_y);
    tap(Right);
    CHECK(cursor_at(x + 30, y));
    tap(Down);
    CHECK(cursor_at(x + 30, y + 15));
    for (int ms = 0; ms < 700; ms += step_ms)
        tick(HidNpadButton_Left);
    tick();
    CHECK(g_cursor_x <= x - 60 && g_cursor_x >= x - 120);
    move_pointer(int(pointer_area(true).x) + 5, y);
    const int scrolled = test_view_x;
    tap(HidNpadButton_Left);
    CHECK(cursor_at(int(pointer_area(true).x) + 5, y) && std::abs(test_view_x - scrolled + 30) <= 1);
    CHECK(!recalled && !count(kWM_LBUTTONDOWN));

    // The large radar works with a building in hand. A goes there and places nothing.
    move_pointer(400, 300);
    tap(Minus);
    CHECK(radar.active() && g_hud_placing && prompt() == "RADAR  A GO THERE  B CLOSE");
    radar_jumps = 0;
    tap(A);
    CHECK(!radar.active() && radar_jumps == 1 && cursor_at(400, 300));
    wait_ms(60);
    CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    for (u64 close : {B, ZL, Minus}) {
        tap(Minus);
        tap(close);
        CHECK(!radar.active() && !count(kWM_RBUTTONDOWN)); // Still in hand
    }
    tap(B);
    CHECK(count(kWM_RBUTTONUP) == 1);
    g_hud_placing = 0;
    tick();
    clean();

    // From the wheel, and with nothing else to do Y is the way home.
    front();
    last_tab = 0;
    test_site_x = 700;
    test_site_y = 260;
    tick(R);
    wait_ms(40, R);
    tap(Right, R);
    CHECK(wheel.ready);
    tap(ZR, R);
    CHECK(kept_units == 7);
    g_test_selected = g_hud_sel_count = 0;
    g_hud_placing = ra2switch::TargetPlacement;
    wait_ms(60);
    CHECK(base_jumps == 1 && cursor_at(700, 260));
    placed();
    tap(Y);
    CHECK(test_view_x == 300 && g_hud_sel_count == 7);
    g_test_selected = g_hud_sel_count = 0;
    wait_ms(60);
    base_jumps = 0;
    move_pointer(420, 310);
    tap(Y);
    CHECK(base_jumps == 1 && test_view_x == 5000 && cursor_at(420, 310) && !count(kWM_KEYDOWN));

    // The third quick tap on a unit takes its type from the whole map.
    test_view_x = test_view_y = 0;
    test_own_x = 420;
    test_own_y = 310;
    wait_ms(600);
    logbook.clear();
    types_selected = 0;
    for (int i = 0; i < 3; ++i) {
        tap(A);
        wait_ms(80);
    }
    CHECK(count(kWM_LBUTTONDOWN) == 2 && types_selected == 1 && !strcmp(notice, "ALL OF THIS TYPE  14"));
    wait_ms(600);
    tap(A);
    wait_ms(80);
    CHECK(count(kWM_LBUTTONDOWN) == 3 && types_selected == 1);
    test_bases = 0;
    test_base_shown = true;
    test_site_x = test_site_y = -1;
    test_view_x = test_view_y = 0;
    factories[0] = {};
    construction = {};
    trip = {};
    wait_ms(1300);
    no_units();
    clean();
    puts("PASS base trips, one-square steps, radar while placing and selecting a type");
}

void input_conflicts()
{
    stage("Deselect, stop and interrupted holds");
    int cleared = clear_selection;
    wait_ms(180, B);
    tick();
    CHECK(clear_selection == cleared + 1 && !count(kWM_KEYDOWN));
    wait_ms(550, B);
    tick();
    CHECK(clear_selection == cleared + 1 && count(kWM_KEYDOWN) == 1 && last(kWM_KEYDOWN).key == 'S');
    tick(B);
    wait_ms(350, B | R);
    tick();
    CHECK(clear_selection == cleared + 1 && count(kWM_KEYDOWN) == 1);
    clean();

    stage("A new gesture never inherits a queued order's modifiers");
    move_pointer(450, 330);
    tap(L | X);
    tap(ZR);
    CHECK(!last(kWM_LBUTTONDOWN).ctrl && !last(kWM_LBUTTONDOWN).shift);
    tap(L | ZR);
    CHECK(keys[kVK_SHIFT]);
    logbook.clear();
    tap(ZL);
    clean();
    CHECK(count(kWM_RBUTTONUP) == 1);
    CHECK(!last(kWM_RBUTTONUP).ctrl && !last(kWM_RBUTTONUP).shift);
    // A selection can end in the same poll as a new order. Neither
    // gesture may inherit the other's modifiers during engine dispatch.
    for (u64 selection : {u64(ZR), u64(A), u64(L | ZR)})
        for (u64 order : {u64(ZL), u64(L | ZL), u64(L | X)}) {
            logbook.clear();
            tick(selection);
            tick(order);
            CHECK(last(kWM_LBUTTONUP).shift == bool(selection & L));
            CHECK(keys[kVK_SHIFT] == bool(selection & L) && !keys[kVK_CONTROL]);
            if ((selection | order) & L)
                CHECK(!count(kWM_RBUTTONDOWN));
            run_frame();
            CHECK(count(kWM_RBUTTONUP) == 1);
            CHECK(!last(kWM_RBUTTONUP).shift && !last(kWM_RBUTTONUP).ctrl && !dispatched_attack);
            run_frame();
            CHECK(dispatched_attack == bool(order & L));
            clean();
        }
    tick(L | ZR);
    tick(ZL);
    logbook.clear();
    dialog = true;
    tick();
    dialog = false;
    clean();
    CHECK(!count(kWM_RBUTTONDOWN));
    tick(L | ZR);
    tick(L | ZR | Plus);
    dialog = true;
    tick(L | ZR);
    CHECK(!keys[kVK_SHIFT] && !g_lbutton_down);
    dialog = false;
    tick(L | ZR);
    CHECK(!selecting && !l_modifier_held);
    clean();

    stage("A group is recalled at once, before an order pressed with or after it");
    for (u64 order : {u64(ZL), u64(L | ZL), u64(L | X)}) {
        const bool attack = order & L;
        for (bool overlap : {false, true}) {
            recalled = assigned = 0;
            logbook.clear();
            tick(Right);
            CHECK(recalled == 2);
            tick(order | (overlap ? Right : 0));
            CHECK(count(kWM_RBUTTONDOWN) == 1 && last(kWM_RBUTTONDOWN).recalled_group == 2);
            CHECK(attacks() == attack);
            wait_ms(400, Right);
            CHECK(!assigned);
            clean();
        }
        // Behind a click of the same frame the group waits its turn, and so
        // does the order given to it.
        recalled = 0;
        logbook.clear();
        tick(ZR);
        tick(Right);
        CHECK(!recalled && group_pending == 1 && count(kWM_LBUTTONUP) == 1);
        tick((order & ~L) | Right | (order & L));
        run_frame();
        CHECK(recalled == 2 && group_pending < 0);
        CHECK(count(kWM_RBUTTONDOWN) == 1 && last(kWM_RBUTTONDOWN).recalled_group == 2);
        clean();
    }
    // A missing group must not send the units still selected.
    empty_group = 3;
    recalled = 0;
    logbook.clear();
    tick(Down | ZL);
    CHECK(!count(kWM_RBUTTONDOWN) && !recalled && !strcmp(notice, "GROUP EMPTY  L+DPAD SAVES"));
    tick();
    tick(ZR);
    tick(Down);
    tick(Down | ZL);
    run_frame();
    empty_group = 0;
    clean();

    stage("Instant L + D-pad group save and non-clobbering modifiers");
    assigned = 0;
    g_hud_sel_count = 0;
    tap(L | Right);
    CHECK(!assigned && notice && !strcmp(notice, "SELECT UNITS FIRST"));
    g_hud_sel_count = 3;
    tap(L | Right);
    CHECK(assigned == 2 && notice && !strcmp(notice, "GROUP 2 SAVED"));
    g_hud_sel_count = 0;
    clean();
    // Wheels, the D-pad, L+A and plain Y in the same frame must not turn a queued
    // attack-move into a plain order before the game handles it.
    auto poll_same_frame = [&](u64 buttons) {
        clock_ns += 1000000ull;
        u64 change = held ^ buttons;
        held = buttons;
        poll_controls(change & held, change & ~held, held, {}, {});
    };
    for (u64 followup : {u64(R), u64(Minus), u64(Right), u64(L | A), u64(Y)}) {
        logbook.clear();
        move_pointer(450, 330);
        poll_same_frame(L | ZL);
        CHECK(attack_mode);
        poll_same_frame(followup);
        CHECK(attack_mode && undispatched);
        run_frame();
        CHECK(dispatched_attack);
        tick();
        if (radar.active())
            tap(Minus);
        clean();
        CHECK(!attack_mode && !keys[kVK_CONTROL] && !keys[kVK_SHIFT]);
    }
    // Consecutive X (+5) production taps in the same frame keep Shift held for both clicks.
    tick(R);
    wait_ms(40, R);
    tap(L, R);
    wait_ms(40, R);
    tap(L, R);
    wait_ms(40, R);
    CHECK(wheel.layer == Wheel::Items && wheel.tab == 2);
    logbook.clear();
    poll_same_frame(R | X);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_LBUTTONDOWN).shift && keys[kVK_SHIFT]);
    poll_same_frame(R);
    poll_same_frame(R | X);
    CHECK(count(kWM_LBUTTONDOWN) == 2 && last(kWM_LBUTTONDOWN).shift && keys[kVK_SHIFT]);
    clean();

    stage("Confirm with either stick and keep the map pointer steady until release");
    for (bool left : {false, true}) {
        tick(R);
        wait_ms(40, R);
        CHECK(wheel.layer == Wheel::Items && wheel.size() >= 4);
        auto target = wheel.icons[3];
        auto c = wheel.center(3);
        int dx = (c.x - wheel.x) * 210, dy = (c.y - wheel.y) * 210;
        int before = pans;
        float px = g_cursor_x, py = g_cursor_y;
        for (u64 button : {u64(R), u64(R | ZR), u64(0)})
            tick(button, left ? 0 : dx, left ? 0 : dy, left ? dx : 0, left ? dy : 0);
        CHECK(g_cursor_x == px && g_cursor_y == py && pans == before);
        clean();
        CHECK(!wheel.layer && count(kWM_LBUTTONDOWN) == 1);
        CHECK(last(kWM_LBUTTONDOWN).x == target.x && last(kWM_LBUTTONDOWN).y == target.y);
        logbook.clear();
    }

    stage("Sidebar clicks remain right-clicks even with L held");
    active_tab = 0;
    factories[0] = {Phase::Building, 1};
    auto &base = construction.lines[0];
    CHECK(base.enqueue(1));
    move_pointer(1225, 249);
    tap(L | X);
    CHECK(base.size == 1 && !count(kWM_RBUTTONDOWN) && !count(kWM_KEYDOWN));
    tap(ZL);
    CHECK(!count(kWM_RBUTTONDOWN) && !base.size);
    tick(L | ZL);
    tick();
    CHECK(count(kWM_RBUTTONDOWN) == 1 && count(kWM_RBUTTONUP) == 1 && !last(kWM_RBUTTONDOWN).ctrl);
    factories[0] = {};
    clean();
    puts("PASS dual-stick wheel confirmation and sidebar click isolation");
}

void building_lines()
{
    stage("Independent construction queues and quick placement");
    construction = {};
    starts.clear();
    requested_site = -1;
    g_hud_sel_count = 6;
    factories[0] = {Phase::Building, 0};
    factories[1] = {Phase::Building, 100};
    auto &base = construction.lines[0];
    auto &defense = construction.lines[1];
    auto choose = [](int tab, int slot, u64 button, bool release = true) {
        tick(R);
        while (wheel.tab != tab)
            tap(L, R);
        wait_ms(40, R);
        for (int i = 0; i < slot; ++i)
            tap(Right, R);
        CHECK(wheel.layer == Wheel::Items && wheel.tab == tab && wheel.slot == slot);
        tap(button, R);
        if (release)
            tick();
    };
    active_tab = 0;
    move_pointer(1225, 249);
    tap(ZR);
    CHECK(base.size == 1 && !selecting);
    tap(ZL);
    CHECK(!base.size);
    // L brings the cursor here, so it does not change what a click does.
    wait_ms(80, L | A);
    tick();
    CHECK(base.size == 1 && !selecting);
    tap(ZL);
    CHECK(!base.size);
    wait_ms(80, ZR);
    tick();
    CHECK(base.size == 1 && !selecting);
    tap(ZL);
    CHECK(!base.size);
    move_pointer(515, 316);
    // The five-unit shortcut must never start construction or activate a defense.
    choose(0, 1, X);
    choose(1, 1, X);
    CHECK(!base.size && !defense.size && !count(kWM_LBUTTONDOWN));
    choose(0, 1, ZR);
    CHECK(!wheel.layer && base.size == 1);
    choose(1, 1, ZR);
    choose(0, 2, A);
    choose(0, 1, ZR);
    CHECK(base.size == 3 && defense.size == 1 && base.count(1) == 2);
    choose(0, 1, ZL, false);
    CHECK(wheel.layer && wheel.queued[1] == 1 && base.ids[0] == 1 && base.ids[1] == 2);
    tick();
    CHECK(!wheel.layer && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    factories[0].phase = Phase::Held;
    wait_ms(80);
    CHECK(base.size == 2 && starts.empty());
    choose(0, 0, ZR);
    CHECK(!wheel.layer && count(kWM_LBUTTONDOWN) == 1 && base.size == 2);
    clean();
    factories[0].phase = Phase::Ready;
    wait_ms(40);
    // Confirming a Ready building inside the wheel closes the wheel for placement.
    choose(0, 0, ZR, false);
    CHECK(!wheel.layer);
    tick();
    clean();
    factories[1].phase = Phase::Ready;
    wait_ms(40);
    active_tab = 3;
    tap(Y);
    CHECK(requested_site == 1 && active_tab == 3 && g_hud_placing);
    tap(ZL);
    g_hud_placing = 0;
    wait_ms(60);
    CHECK(starts.empty() && construction.ready() == 1);
    tap(Y);
    tap(ZR);
    factories[1] = {};
    g_hud_placing = 0;
    wait_ms(75);
    CHECK(starts.size() == 1 && starts[0].first == 1 && starts[0].second == 101 && active_tab == 3);
    CHECK(defense.size == 0 && base.size == 2);
    tap(Y);
    CHECK(requested_site == 0 && g_hud_placing);
    tap(ZR);
    g_hud_placing = 0;
    factories[0] = {};
    // While paused, or if the game's event queue is full, wait without
    // losing the order. Revalidate each entry before trying to start it.
    dialog = true;
    wait_ms(150);
    CHECK(base.size == 2);
    queue_blocked = true;
    dialog = false;
    wait_ms(150);
    CHECK(base.size == 2 && starts.size() == 1);
    unavailable = 1;
    queue_blocked = false;
    wait_ms(140);
    CHECK(base.size == 0 && starts.size() == 2 && starts[1].second == 2);
    CHECK(active_tab == 3);
    unavailable = -1;
    for (int i = 0; i < base.limit; ++i)
        CHECK(base.enqueue(i));
    choose(0, 0, ZR, false);
    CHECK(wheel.layer && wheel.full && base.size == base.limit && base.ids[base.limit - 1] == base.limit - 1);
    tick();
    CHECK(!wheel.layer);
    construction = {};
    factories[0] = factories[1] = {};
    requested_site = -1;
    g_hud_sel_count = 0;
    clean();
    puts("PASS independent queues, FIFO, cancellation, holds, quick place, limits and tech loss");
}

void held_wheels()
{
    for (bool commands : {false, true}) {
        const u64 button = R;
        auto open = [&] { commands ? open_commands() : tick(R); };
        stage("Both wheels open on press and close on release at any duration");
        auto layer = commands ? Wheel::Commands : Wheel::Items;
        for (int duration : {0, 100, 290, 310, 700}) {
            open();
            CHECK(wheel.layer == layer && wheel_button == button && !strcmp(wheel.release_hint, "RELEASE R"));
            wait_ms(duration, button);
            CHECK(wheel.layer == layer);
            tick();
            CHECK(!wheel.layer && !wheel_button && !wheel.release_hint);
        }

        // Releasing on the confirm frame must not order, drag or select the army.
        for (u64 confirm : {A, ZR}) {
            int calls = army;
            open();
            wait_ms(50, button);
            int before = pans;
            float px = g_cursor_x;
            tick(confirm, 32767, 0, 32767);
            tick(confirm, 32767, 0, 32767);
            CHECK(!wheel.layer && !selecting && !count(kWM_LBUTTONDOWN) && army == calls);
            CHECK(px == g_cursor_x && pans == before);
            clean();

            // Explicit confirmation while held fires once per press.
            // Production stays open while held; Commands closes on execute.
            open();
            wait_ms(50, button);
            wait_ms(80, button | confirm);
            wait_ms(80, button);
            CHECK(commands ? !wheel.layer : wheel.layer == Wheel::Items);
            tick();
            CHECK(!wheel.layer && !wheel_button);
            CHECK(army == calls + commands);
            CHECK(count(kWM_LBUTTONDOWN) == !commands);
            CHECK(count(kWM_LBUTTONUP) == !commands);
            clean();
            logbook.clear();
        }
    }

    // Switching wheels transfers the hold, even if the old opener
    // is still physically down when the new one is pressed.
    tick(R);
    tick(R | L);
    tick(R);
    CHECK(wheel.layer == Wheel::Items && wheel_button == R);
    tick();
    CHECK(!wheel.layer);

    // L pressed after R still cycles the build tabs; L held first opens the
    // commands. Minus goes from either wheel straight to the large radar.
    for (bool commands : {false, true}) {
        commands ? open_commands() : tick(R);
        CHECK(wheel.layer == (commands ? Wheel::Commands : Wheel::Items));
        tick(R | Minus);
        CHECK(!wheel.layer && !wheel_button && radar.active());
        tick(R);
        CHECK(!wheel.layer && radar.active());
        tick();
        tap(Minus);
        CHECK(!wheel.layer && !radar.active());
        clean();
    }

    // A pending sidebar refresh cannot turn an aborted gesture into an order.
    tick(R);
    wheel_refresh = true;
    wheel_input(A, {}, {}, clock_ns, false);
    CHECK(pending_production.action);
    tick();
    CHECK(!wheel.layer && !pending_production.action);
    run_frame();
    tick(R);
    wait_ms(40, R);
    tick();
    CHECK(!count(kWM_LBUTTONDOWN));
    clean();
    puts("PASS hold-only wheels, release safety, explicit confirmation and button handoff");
}

void command_wheel()
{
    stage("Fixed command positions, unavailable actions and changes before confirmation");
    constexpr unsigned hotkeys[] = {0, 0, 0, 'K', 'L', 'G', 'X', 0};
    g_hud_sel_count = 2;
    std::vector<uint16_t> src(1280 * 720, 0x7bef), dst(src);
    for (int i = 0; i < ra2switch::CommandCount; ++i) {
        logbook.clear();
        int before = army;
        bool slow = g_slowmo;
        open_commands();
        CHECK(wheel.layer == Wheel::Commands && wheel.size() == 8);
        for (int j = 0; j < i; ++j)
            tap(Right, R);
        CHECK(wheel.slot == i);
        auto c = wheel.center(i);
        CHECK(compute_radial_slice(c.x - wheel.x, c.y - wheel.y, 8) == i);
        // Lose the target after opening. Both confirmation buttons must be inert.
        available_commands.enabled[i] = false;
        tap(ZR, R);
        tap(A, R);
        CHECK(wheel.layer == Wheel::Commands && wheel.slot == i && !wheel.commands.enabled[i]);
        CHECK(!count(kWM_KEYDOWN) && army == before && g_slowmo == slow);
        dst = src;
        ra2switch::draw_wheel(wheel, dst.data(), 1280, 720, src.data(), 1280);
        auto disabled = dst;
        available_commands.enabled[i] = true;
        ra2_switch_commands(&wheel.commands);
        dst = src;
        ra2switch::draw_wheel(wheel, dst.data(), 1280, 720, src.data(), 1280);
        bool label_changed = false;
        for (int y = c.y - 7; y < c.y + 7; ++y)
            for (int x = c.x - 42; x <= c.x + 42; ++x)
                label_changed |= dst[y * 1280 + x] != disabled[y * 1280 + x];
        CHECK(label_changed);
        tap(i % 2 ? A : ZR, R);
        CHECK(!wheel.layer);
        CHECK(army == before + (i < 2));
        CHECK(g_slowmo == (slow != (i == ra2switch::Slow)));
        if (hotkeys[i])
            CHECK(count(kWM_KEYDOWN) == 1 && last(kWM_KEYDOWN).key == hotkeys[i]);
        if (i == ra2switch::ForceFire) {
            CHECK(force_fire_target && !count(kWM_LBUTTONDOWN));
            tap(B);
        }
        clean();
    }
    open_commands();
    tap(HidNpadButton_Left, R);
    tap(ZR, R);
    tick();
    CHECK(!g_slowmo);
    g_hud_sel_count = 0;
    puts("PASS all eight fixed commands, disabled labels and revalidation");
}

// Orders to a large group: attack-move, its own units in the way, boxes and the large radar.
void combat()
{
    stage("L turns every order into an attack-move and shows its cursor");
    no_units();
    clean();
    g_hud_sel_count = g_test_selected = 6;
    g_hud_mobile = true;
    move_pointer(450, 330);
    tick(L);
    CHECK(attack_mode);
    wait_ms(100, L);
    CHECK(attack_mode);
    tick();
    CHECK(!attack_mode);
    // Not over the sidebar, whose clicks are plain.
    move_pointer(g_game_w - 80, 300);
    wait_ms(60, L);
    CHECK(!attack_mode);
    move_pointer(450, 330);
    for (u64 order : {u64(ZL), u64(X)}) {
        // L can be let go at once, and the click still counts as ordered.
        logbook.clear();
        tick(L);
        tick(L | order);
        tick();
        run_frame();
        CHECK(count(kWM_RBUTTONUP) == 1 && dispatched_attack && !attack_mode);
        CHECK(!last(kWM_RBUTTONUP).ctrl && !last(kWM_RBUTTONUP).shift);
        clean();
        // One order after the other while L stays down.
        tick(L);
        for (int i = 0; i < 3; ++i) {
            dispatched_attack = false;
            tick(L | order);
            tick(L);
            run_frame();
            CHECK(dispatched_attack && attack_mode);
        }
        clean();
    }
    // L pressed behind a plain order must not turn that into an attack-move.
    dispatched_attack = true;
    tick(ZL);
    tick(L);
    run_frame();
    CHECK(!dispatched_attack && attack_mode);
    clean();
    // Adding to the selection is no order.
    dispatched_attack = true;
    wait_ms(60, L);
    logbook.clear();
    tick(L | ZR);
    tick(L);
    run_frame();
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).shift && !dispatched_attack && attack_mode);
    clean();
    // Neither are menus, wheels and targeting.
    tick(L);
    dialog = true;
    tick(L);
    CHECK(!attack_mode);
    dialog = false;
    clean();
    g_hud_placing = ra2switch::TargetSuperweapon;
    tick(L);
    tick(L);
    CHECK(!attack_mode);
    g_hud_placing = 0;
    tick();
    clean();
    tick(L);
    tick(L | R);
    CHECK(wheel.layer && !attack_mode);
    tap(B);
    clean();

    stage("The units of a selected group are not in the way of its orders");
    test_group_member = true;
    test_own_x = 520;
    test_own_y = 310;
    auto approach = [](u64 buttons = 0) {
        move_pointer(490, 304);
        while (g_cursor_x < 508)
            tick(buttons, 14000);
        tick(buttons);
        wait_ms(200, buttons);
    };
    approach();
    CHECK(!cursor_lock.target && int(g_cursor_y) == 304);
    // With L the cursor finds them, to take one out of the group.
    approach(L);
    CHECK(cursor_lock.target == &test_units[0] && cursor_at(520, 310));
    clean();
    // A friend beside them is still easy to pick.
    test_friend_x = 516;
    test_friend_y = 304;
    approach();
    CHECK(cursor_lock.target == &test_units[1]);
    test_friend_x = test_friend_y = -1;
    clean();
    // On one of them A sends the group there, and ZR picks that unit out.
    move_pointer(520, 310);
    wait_ms(600);
    logbook.clear();
    tap(A);
    clean();
    CHECK(count(kWM_RBUTTONUP) == 1 && !count(kWM_LBUTTONDOWN) && last(kWM_RBUTTONUP).x == 520 && !dispatched_attack);
    logbook.clear();
    tap(ZR);
    clean();
    CHECK(count(kWM_LBUTTONUP) == 1 && !count(kWM_RBUTTONDOWN));
    // Alone it is one selected unit, and tapping it again selects its type.
    wait_ms(600);
    g_hud_sel_count = g_test_selected = 0;
    const int types = types_selected;
    logbook.clear();
    tap(A);
    g_hud_sel_count = g_test_selected = 1;
    wait_ms(60);
    tap(A);
    g_hud_sel_count = g_test_selected = 6;
    wait_ms(60);
    tap(A);
    clean();
    CHECK(count(kWM_LBUTTONUP) == 2 && !count(kWM_RBUTTONDOWN) && types_selected == types + 1);
    // A single unit, or a group elsewhere, is selected with A as before.
    wait_ms(600);
    test_group_member = false;
    logbook.clear();
    tap(A);
    clean();
    CHECK(count(kWM_LBUTTONUP) == 1 && !count(kWM_RBUTTONDOWN));

    stage("A box around fighters leaves the harvesters out, an added one does not");
    no_units();
    g_hud_sel_count = g_test_selected = 6;
    auto box = [](u64 buttons) {
        move_pointer(400, 300);
        tick(buttons & L);
        for (int ms = 0; ms < 300; ms += step_ms)
            tick(buttons, 24000, 8000);
        tick(buttons & L);
        clean();
    };
    workers_left = 0;
    for (u64 button : {u64(A), u64(ZR)}) {
        const int before = workers_left;
        box(button);
        CHECK(workers_left == before + 1);
        box(button | L);
        CHECK(workers_left == before + 1);
        tap(button);
        clean();
        CHECK(workers_left == before + 1);
    }

    stage("The large radar moves the group, attacks or only looks");
    test_radar_online = true;
    struct {
        u64 button;
        bool mobile, order, attack;
    } const cases[] = {{ZL, true, true, false}, {X, true, true, true}, {L | ZL, true, true, true},
                       {L | X, true, true, true}, {ZL, false, true, false}, {X, false, false, false}};
    for (auto &c : cases) {
        g_hud_mobile = c.mobile;
        move_pointer(450, 330);
        tap(Minus);
        CHECK(radar.active());
        wait_ms(60, c.button & L);
        CHECK(!attack_mode);
        dispatched_attack = !c.attack;
        logbook.clear();
        const int jumps = radar_jumps;
        tick(c.button);
        tick();
        run_frame();
        CHECK(count(kWM_RBUTTONUP) == c.order && radar_jumps == jumps && !count(kWM_LBUTTONDOWN) && !count(kWM_KEYDOWN));
        CHECK(radar.active() == !c.order);
        if (c.order) {
            CHECK(dispatched_attack == c.attack);
            CHECK(last(kWM_RBUTTONUP).x >= test_radar_x && last(kWM_RBUTTONUP).x < test_radar_x + test_radar_w);
        } else {
            tap(B);
        }
        clean();
    }
    g_hud_mobile = false;
    no_units();
    move_pointer(450, 330);
    clean();
    puts("PASS combat: attack-move cursor, orders through a group, harvesters left out, radar attack");
}

void force_fire()
{
    stage("One-shot force fire, explicit confirmation and cancellation");
    g_hud_sel_count = 2;
    move_pointer(500, 300);
    test_enemy_x = 520;
    test_enemy_y = 310;
    auto arm = [] {
        logbook.clear();
        open_commands();
        tick(R, 32767);
        CHECK(wheel.slot == ra2switch::ForceFire);
        tick(R | ZR, 32767);
        wait_ms(60, ZR);
        tick();
        CHECK(!wheel.layer && force_fire_target && !count(kWM_LBUTTONDOWN));
        CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR FORCE FIRE  B/ZL CANCEL"));
        CHECK(int(g_cursor_x) == 500 && int(g_cursor_y) == 300 && !cursor_lock.target);
    };
    for (u64 cancel : {B, ZL, Plus}) {
        arm();
        tick(A);
        tick(A | cancel);
        clean();
        CHECK(!force_fire_target && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    }
    arm();
    tick(ZR);
    available_commands.enabled[ra2switch::ForceFire] = false;
    tick();
    CHECK(!force_fire_target && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    CHECK(notice && !strcmp(notice, "FORCE FIRE UNAVAILABLE"));
    available_commands.enabled[ra2switch::ForceFire] = true;
    clean();
    for (u64 confirm : {A, ZR}) {
        arm();
        wait_ms(60, confirm);
        CHECK(!count(kWM_LBUTTONDOWN));
        tick();
        CHECK(!force_fire_target && count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1);
        auto shot = last(kWM_LBUTTONUP);
        CHECK(shot.x == 500 && shot.y == 300 && shot.ctrl && !shot.shift && keys[kVK_CONTROL]);
        if (confirm == A) {
            run_frame();
            CHECK(!keys[kVK_CONTROL]);
        }
        tick(ZL);
        CHECK(!last(kWM_RBUTTONUP).ctrl && !last(kWM_RBUTTONUP).shift);
        clean();
    }
    g_hud_sel_count = 0;
    test_enemy_x = test_enemy_y = -1;
    puts("PASS one-shot force fire, unsnapped aim, target loss and cancellation");
}

void interruptions()
{
    stage("Transitions: held controls across pause and resume");
    const u64 inputs[] = {A, B, X, Y, L, R, ZL, Down, Right, Minus, ZR};
    int cases = 0;
    for (u64 in_game : inputs)
        for (u64 in_menu : inputs) {
            CHECK(!wheel.layer);
            tick(in_game);
            tick(in_game | Plus);
            set_dialog_box(800, 600);
            dialog = true;
            tick(in_game);
            tick();
            wait_ms(65);
            tick(in_menu);
            tick(in_menu | Plus);
            set_dialog_box(0, 0);
            dialog = false;
            tick(in_menu);
            tick();
            clean();
            CHECK(!wheel.layer && !selecting);
            ++cases;
        }
    printf("PASS %d pause/resume input pairs\n", cases);
}
void stress()
{
    stage("Random input chords and interrupted gestures");
    std::mt19937 rng(119);
    const u64 buttons[] = {
        A, B, X, Y, L, R, ZL, Down, Right, HidNpadButton_ZR, HidNpadButton_Left, HidNpadButton_Up};
    for (int i = 0; i < 2000; ++i) {
        u64 first = buttons[rng() % 12], second = buttons[rng() % 12];
        int branch = rng() % 5;
        if (branch == 1)
            g_hud_placing = 1;
        active_tab = rng() % 4;
        tick(first);
        tick(first | second);
        tick(second);
        tick();
        g_hud_placing = 0;
        wait_ms(85);
        CHECK(!wheel.layer);
        clean();
        CHECK(!selecting && !stop_held && !select_shift && !l_modifier_held && group_pending < 0 && !press.button &&
              !placement_cancel && !placement_pressed);
        logbook.clear();
    }
    puts("PASS 2000 seeded control transitions");
}
void production()
{
    stage("Production layers: no factory, naval yard only, mixed factories");
    clean();
    totals[0] = totals[1] = totals[2] = totals[3] = 0;
    last_tab = 0;
    tick(R);
    tap(A, R);
    CHECK(wheel.layer == Wheel::Categories && !count(kWM_LBUTTONDOWN));
    tap(B, R);
    CHECK(!wheel.layer);
    tick();
    totals[3] = 3;
    tick(R);
    wait_ms(40, R);
    CHECK(wheel.layer == Wheel::Items && wheel.tab == 3 && active_tab == 3 && wheel.size() == 3);
    // Cycling the only available tab must not reset a later page or its focus.
    totals[3] = 19;
    tap(Down, R);
    tap(Right, R);
    for (u64 cycle : {L, Y}) {
        tap(cycle, R);
        CHECK(wheel.layer == Wheel::Items && wheel.tab == 3 && wheel.page == 1 && wheel.slot == 1);
    }
    tick();
    totals[0] = 4;
    totals[1] = 2;
    totals[2] = 6;
    totals[3] = 19;
    last_tab = 0;
    tick(R);
    CHECK(wheel.layer == Wheel::Items && active_tab == 0);
    // Only the active building can be put on hold with ZL.
    factories[0] = {Phase::Building, 0};
    tick(R);
    CHECK(wheel.can_hold && !wheel.held && !wheel.ready);
    tap(Right, R);
    CHECK(!wheel.can_hold && wheel.busy);
    factories[0] = {Phase::Held, 0};
    tap(HidNpadButton_Left, R);
    CHECK(!wheel.can_hold && wheel.held);
    factories[0] = {};
    tick(R);
    // In the overview cycle from the highlighted category, even if locked.
    tap(B, R);
    tap(Right, R);
    CHECK(wheel.layer == Wheel::Categories && wheel.tab == 1 && active_tab == 0);
    tap(L, R);
    CHECK(wheel.layer == Wheel::Items && wheel.tab == 2 && active_tab == 2);
    totals[1] = 0;
    tap(B, R);
    tap(HidNpadButton_Left, R);
    CHECK(wheel.layer == Wheel::Categories && wheel.tab == 1 && active_tab == 2);
    tap(Y, R);
    CHECK(wheel.layer == Wheel::Items && wheel.tab == 0 && active_tab == 0);
    tap(L, R);
    CHECK(wheel.tab == 2);
    tap(Y, R);
    CHECK(wheel.tab == 0);
    tap(Y, R);
    CHECK(wheel.tab == 3);
    tap(L, R);
    CHECK(wheel.tab == 0);
    totals[1] = 2;
    // L cycles forward through all 4 columns; Y cycles backward.
    tap(L, R);
    CHECK(wheel.layer == Wheel::Items && active_tab == 1);
    tap(L, R);
    CHECK(active_tab == 2);
    tap(L, R);
    CHECK(active_tab == 3);
    tap(Y, R);
    CHECK(active_tab == 2);
    tap(L, R);
    CHECK(active_tab == 3);
    wait_ms(40, R);
    // Simulated mixed vehicle list: first slot tank, ninth ship, nineteenth aircraft.
    for (int index : {0, 8, 18}) {
        if (index) {
            tick(R);
            for (int page = 0; page < index / 8; ++page)
                tap(Down, R);
            wait_ms(45, R);
        }
        while (wheel.slot != index % 8)
            tap(Right, R);
        CHECK(wheel.page * 8 + wheel.slot == index);
        auto slot = wheel.icons[wheel.slot];
        CHECK(slot.x > 0 && slot.y > 0);
        tap(A, R);
        tick();
        wait_ms(35);
        CHECK(!wheel.layer);
        Event click = last(kWM_LBUTTONDOWN);
        CHECK(click.x == slot.x && click.y == slot.y);
        CHECK(top[3] + 2 * ((click.y - 249) / 50) + (click.x - 1161) / 64 == index);
    }
    CHECK(scrolls > 0);
    // A destroyed factory contracts the list, then empties it.
    tick(R);
    tap(Down, R);
    tap(Right, R);
    totals[3] = 1;
    tick(R);
    CHECK(wheel.slot == 0 && wheel.page == 0);
    totals[3] = 0;
    tick(R);
    CHECK(wheel.layer == Wheel::Categories);
    tap(B, R);
    clean();
    totals[3] = 19;
    top[3] = 0;
    stage("Stick selection, opening at all edges, exact cursor restoration");
    std::vector<uint16_t> src(1280 * 720, 0x7bef), dst(src);
    for (int x : {0, 640, 1279})
        for (int y : {0, 360, 719}) {
            move_pointer(x, y);
            last_tab = 0;
            tick(R);
            CHECK(wheel.layer == Wheel::Items);
            tap(B, R);
            CHECK(wheel.layer == Wheel::Categories);
            tick(R, 32767, 0);
            CHECK(wheel.tab == 1);
            for (int i = 0; i < 4; i++) {
                auto c = wheel.center(i);
                CHECK(compute_radial_slice(c.x - wheel.x, c.y - wheel.y, wheel.size()) == i);
                const float sx = wheel.x + (c.x - wheel.x) * wheel.scale, sy = wheel.y + (c.y - wheel.y) * wheel.scale;
                const float hx = 41 * wheel.scale, hy = 34 * wheel.scale;
                CHECK(sx > hx && sy > hy && sx + hx < 1112 && sy + hy < 688);
            }
            ra2switch::draw_wheel(wheel, dst.data(), 1280, 720, src.data(), 1280);
            tick(R | ZR, 0, 32767);
            tick(R);
            wait_ms(40, R);
            CHECK(wheel.layer == Wheel::Items && wheel.tab == 2);
            ra2switch::draw_wheel(wheel, dst.data(), 1280, 720, src.data(), 1280);
            tick(R | A, 0, 32767);
            tick();
            wait_ms(40);
            CHECK(last(kWM_LBUTTONDOWN).x == 1225 && last(kWM_LBUTTONDOWN).y == 299);
            CHECK(!wheel.layer && g_cursor_x == x && g_cursor_y == y);
            clean();
        }
    CHECK(dst != src && count(kWM_LBUTTONDOWN) == 9);
    puts("PASS four categories, mixed queue, scrolling, factory loss and nine wheel anchors");
}

void capacity()
{
    // Exercise every possible last page, including a full ten-page tab.
    tick(R);
    wait_ms(40, R);
    logbook.clear();
    wheel_refresh = true;
    wheel_input(A, {}, {}, clock_ns, false);
    CHECK(count(kWM_LBUTTONDOWN) == 0);
    run_frame();
    wait_ms(40, R);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && wheel.layer == Wheel::Items);
    tick();
    tick(R);
    wheel_refresh = true;
    wheel_input(A, {}, {}, clock_ns, false);
    wheel_input(Right, {}, {}, clock_ns, false);
    run_frame();
    wait_ms(40, R);
    CHECK(count(kWM_LBUTTONDOWN) == 1);
    tick(R | HidNpadButton_StickR, 0, 0, 32767);
    int prior = pans;
    tick(0, 0, 0, 32767);
    CHECK(pans == prior);
    tick();
    clean();
    int clicks = 0;
    for (int &n : totals)
        n = 75;
    for (int tab = 0; tab < 4; tab++) {
        for (int n = 1; n <= 75; n++) {
            totals[tab] = n;
            auto open = [&](int page) {
                tick(R);
                while (wheel.tab != tab)
                    tap(L, R);
                CHECK(wheel.tab == tab && wheel.layer == Wheel::Items);
                for (int p = 0; p < page; ++p)
                    tap(Down, R);
                wait_ms(40, R);
            };
            for (int index = 0; index < n; index++) {
                int start = index / 8 * 8, i = index % 8;
                open(index / 8);
                CHECK(wheel.layer == Wheel::Items && wheel.page == index / 8);
                CHECK(wheel.size() == std::min(n - start, 8));
                for (int k = 0; k < i; ++k)
                    tap(Right, R);
                CHECK(wheel.slot == i);
                auto c = wheel.center(i);
                CHECK(compute_radial_slice(c.x - wheel.x, c.y - wheel.y, wheel.size()) == i);
                logbook.clear();
                tap(ZR, R);
                tick();
                wait_ms(35);
                CHECK(!wheel.layer && count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1);
                auto e = last(kWM_LBUTTONDOWN);
                CHECK(active_tab == tab && top[tab] + 2 * ((e.y - 249) / 50) + (e.x - 1161) / 64 == index);
                ++clicks;
            }
            open((n - 1) / 8);
            tap(Down, R);
            CHECK(wheel.page == 0);
            tap(HidNpadButton_Up, R);
            CHECK(wheel.page == (n - 1) / 8);
            tick();
            clean();
        }
    }
    printf("PASS %d production selections across four tabs with 1 to 75 entries\n", clicks);
}

void graphics_and_aim()
{
    stage("Two graphics presets, tactical zoom and UI boundaries");
    using G = ra2switch::Graphics;
    CHECK(std::size(G::presets) == 2 && graphics.current == G::presets[0]);
    CHECK(graphics.sharpness() == .35f && graphics.effects() == 13);
    // Fast pan and precision aim share the stick buttons with the preset shortcut.
    for (auto [pan, aim] : {std::pair{30000, 0}, {0, 16000}, {30000, 16000}}) {
        tick(HidNpadButton_StickL, aim, 0, pan);
        tick(HidNpadButton_StickL | HidNpadButton_StickR, aim, 0, pan);
        tick();
        CHECK(graphics.current == G::presets[0]);
    }
    tap(HidNpadButton_StickL | HidNpadButton_StickR);
    CHECK(graphics.current == G::presets[1] && !graphics.effects() && !graphics.sharpness());
    tap(HidNpadButton_StickL | HidNpadButton_StickR);
    CHECK(graphics.current == G::presets[0]);
    CHECK(!G::valid(0, 3));
    CHECK(graphics.value(G::art_row) == 0 && !G::valid(G::art_row, 3));
    graphics.set_value(G::art_row, 1);
    graphics.begin(); // Cancel
    CHECK(graphics.value(G::art_row) == 0);
    for (int choice : {1, 2, 0}) {
        graphics.set_value(G::art_row, choice);
        graphics.accept();
        graphics.cycle();
        graphics.cycle();
        graphics.begin();
        CHECK(graphics.value(G::art_row) == choice);
        CHECK((G::art_path(choice) == nullptr) == (choice == 2));
    }
    for (int strength : {1, 2, 0}) {
        graphics.begin();
        graphics.set_value(5, strength);
        graphics.accept();
        CHECK(graphics.effects() == 13 + 16 * strength && graphics.zoom.factor() == 1);
    }
    // Through the levels and back, stopping at both ends.
    for (auto [key, zoom] : {std::pair{X, 1.5}, {X, 2.}, {X, 2.}, {Y, 1.5}, {Y, 1.}, {Y, 1.}}) {
        tap(HidNpadButton_StickL | key);
        zoom_request.apply();
        CHECK(std::abs(test_zoom - zoom) < 1e-9);
    }
    CHECK(!count(kWM_KEYDOWN));
    graphics.begin();
    graphics.set_value(G::zoom_row, 2);
    CHECK(graphics.value(G::zoom_row) == 2 && graphics.zoom.factor() == 1.0);
    graphics.begin();
    CHECK(graphics.value(G::zoom_row) == 0);
    graphics.set_value(G::zoom_row, 2);
    graphics.accept();
    CHECK(graphics.zoom.factor() == 2.0);
    // Two quick taps count from the level that is on its way.
    test_zoom = 1;
    tap(HidNpadButton_StickL | X);
    tap(HidNpadButton_StickL | X);
    zoom_request.apply();
    CHECK(test_zoom == 2.0);
    // After fine steps the buttons continue at the next level.
    CHECK(graphics.zoom.step(1.15, true) == 1.5 && graphics.zoom.step(1.15, false) == 1.0);
    CHECK(graphics.zoom.step(1.75, true) == 2.0 && graphics.zoom.step(1.75, false) == 1.5);
    CHECK(graphics.zoom.step(1.5 - 1e-12, true) == 2.0 && graphics.zoom.step(1.5 + 1e-12, false) == 1.0);
    graphics.begin();
    graphics.set_value(G::zoom_row, 0);
    graphics.set_value(G::steps_row, 1);
    graphics.accept();
    tap(HidNpadButton_StickL | Y);
    zoom_request.apply();
    CHECK(std::abs(test_zoom - 2.0 / 1.15) < .00001);
    // The default layout has the map stick on the right, so it zooms with the D-pad.
    test_zoom = 1;
    graphics = {};
    CHECK(graphics.cursor_on_left() && graphics.cursor_scale() == 1.5f && graphics.button_help());
    recalled = 0;
    for (auto key : {HidNpadButton_Up, HidNpadButton_Down}) {
        tap(HidNpadButton_StickR | key);
        zoom_request.apply();
        CHECK(std::abs(test_zoom - (key == HidNpadButton_Up ? 1.5 : 1.0)) < 1e-9);
    }
    CHECK(!recalled);
    // The three rows for the controls: cancel, accept, save and load, old files.
    using G = ra2switch::Graphics;
    {
        G saved;
        CHECK(!G::valid(G::controls_row, 2) && G::valid(G::controls_row + 1, 2) && !G::valid(G::controls_row + 3, 0));
        saved.begin();
        saved.set_value(G::controls_row, 1);
        saved.begin();
        CHECK(saved.value(G::controls_row) == 0);
        char dir[] = "/tmp/switch-controls-XXXXXX";
        CHECK(mkdtemp(dir));
        saved.load(dir);
        for (int row = 0; row < 3; ++row)
            saved.set_value(G::controls_row + row, row == 1 ? 2 : 1 - G{}.controls[row]);
        CHECK(saved.accept());
        G read;
        read.load(dir);
        CHECK(read.controls == saved.controls && !read.cursor_on_left() && read.cursor_scale() == 2.f && !read.button_help());
        const std::string path = std::string(dir) + "/switch-graphics.cfg";
        for (const char *text : {"v4 1 2 0 1 0 1 1 2 1\n", "v5 1 2 0 1 0 1 1 2 1 0 3 1\n", "v5 1 2 0 1 0 1 1 2 1 0\n"}) {
            FILE *f = fopen(path.c_str(), "w");
            fputs(text, f);
            fclose(f);
            G old;
            old.load(dir);
            // The 2x of an older file is still 2x.
            CHECK(old.controls == G{}.controls && old.zoom.factor() == (text[1] == '4' ? 2. : 1.));
        }
        for (auto [text, zoom] : {std::pair{"v5 1 2 0 1 0 0 1 2 1 0 1 1\n", 1.}, {"v5 1 2 0 1 0 2 1 2 1 0 1 1\n", 2.},
                                  {"v6 1 2 0 1 0 1 1 2 1 0 1 1\n", 1.5}, {"v6 1 2 0 1 0 2 1 2 1 0 1 1\n", 2.}}) {
            FILE *f = fopen(path.c_str(), "w");
            fputs(text, f);
            fclose(f);
            G one;
            one.load(dir);
            CHECK(one.zoom.factor() == zoom && one.zoom.fine == 1);
            one.accept();
            G two;
            two.load(dir);
            CHECK(two.zoom.factor() == zoom);
        }
        // Any effect may change without losing the HD artwork.
        G custom;
        CHECK(custom.shows_artwork());
        for (int row = 0; row < 6; ++row)
            for (int v = 0; G::valid(row, v); ++v) {
                custom.begin();
                custom.set_value(row, v);
                custom.accept();
                CHECK(custom.shows_artwork());
            }
        custom.current = G::presets[1];
        CHECK(!custom.shows_artwork());
        remove(path.c_str());
        rmdir(dir);
    }
    graphics.controls[0] = graphics.pending_controls[0] = 1;
    test_zoom = 1;
    map_view.full = {0, 0, 1112, 688};
    map_view.crop(.4, .6, 1112 / 1.5, 688 / 1.5);
    CHECK(map_view.one_and_a_half() && map_view.shows_artwork());
    for (auto [zoom, hd] : {std::pair{1., false}, {1.15, false}, {1.52, false}, {1.75, false}, {2., true}}) {
        map_view.crop(0, 0, 1112 / zoom, 688 / zoom);
        CHECK(map_view.shows_artwork() == hd && !map_view.one_and_a_half());
    }
    map_view.crop(.4, .6, 556, 344);
    CHECK(map_view.valid(1280, 720) && !map_view.valid(800, 600));
    CHECK(map_view.shows_game_pixel(0, 0) && map_view.shows_game_pixel(555, 343));
    CHECK(!map_view.shows_game_pixel(556, 343) && !map_view.shows_game_pixel(555, 344));
    move_pointer(601, 357);
    tap(ZR);
    CHECK(last(kWM_LBUTTONUP).x == 301 && last(kWM_LBUTTONUP).y == 179);
    tap(ZL);
    CHECK(last(kWM_RBUTTONUP).x == 301 && last(kWM_RBUTTONUP).y == 179);
    move_pointer(1112, 220);
    tap(ZR);
    CHECK(last(kWM_LBUTTONUP).x == 1112 && last(kWM_LBUTTONUP).y == 220);
    move_pointer(650, 688);
    tap(ZR);
    CHECK(last(kWM_LBUTTONUP).x == 650 && last(kWM_LBUTTONUP).y == 688);

    // At 2x, clicking a pixel just beyond the crop would hit the command bar.
    map_view.crop(0, 0, 556, 344);
    g_hud_sel_count = 1;
    test_enemy_x = 400;
    test_enemy_y = 348;
    move_pointer(800, 685);
    auto nudge = [] {
        tick(0, 7000);
        tick(0, -7000);
        wait_ms(60);
    };
    nudge();
    CHECK(!cursor_lock.target && std::abs(g_cursor_x - 800) < 2 && std::abs(g_cursor_y - 685) < 2);
    tap(ZL);
    CHECK(last(kWM_RBUTTONUP).x == 400 && last(kWM_RBUTTONUP).y == 342);
    // On an enemy inside it, the cursor and the click both land on its spot.
    test_enemy_y = 337;
    nudge();
    CHECK(cursor_lock.target && tactical_rect().contains(int(g_cursor_x), int(g_cursor_y)));
    int sx = int(g_cursor_x), sy = int(g_cursor_y);
    map_view.to_game(sx, sy);
    CHECK(sx == test_enemy_x && sy == test_enemy_y);
    tap(ZL);
    CHECK(last(kWM_RBUTTONUP).x == 400 && last(kWM_RBUTTONUP).y == 337);
    test_enemy_x = test_enemy_y = -1;
    g_hud_sel_count = 0;
    move_pointer(800, 685);
    int before = pans;
    tick(ZR);
    for (int ms = 0; ms < 300; ms += step_ms)
        tick(ZR, 0, 32767);
    CHECK(selecting);
    tick();
    CHECK(pans > before && g_cursor_y == 687);
    CHECK(last(kWM_LBUTTONUP).x == 400 && last(kWM_LBUTTONUP).y == 343);
    move_pointer(650, 688);
    tick(L | ZR);
    CHECK(!keys[kVK_SHIFT] && !drag_from_map);
    tick();
    int clicks = count(kWM_RBUTTONDOWN);
    tap(L | X);
    CHECK(count(kWM_RBUTTONDOWN) == clicks);
    set_dialog_box(800, 600);
    tick();
    tap(A);
    clean();
    CHECK(last(kWM_LBUTTONUP).x == 400 && last(kWM_LBUTTONUP).y == 300);
    set_dialog_box(0, 0);
    tick();
    for (double zoom : {1., 1.15, 1.5, 2., 3.}) {
        map_view.crop(0, 0, 1112 / zoom, 688 / zoom);
        for (int i = 0; i < 1112; ++i) {
            int x = i, y = i % 688;
            map_view.to_game(x, y);
            CHECK(x >= 0 && x < 1112 && y >= 0 && y < 688);
            map_view.to_screen(x, y);
            CHECK(std::abs(x - i) <= 1 && std::abs(y - i % 688) <= 1);
        }
    }
    map_view = {};
    clean();
    puts("PASS two presets, control settings, zoomed clicks and UI boundaries");
}

void wheel_pixels()
{
    constexpr int width = 1280, height = 720, pitch = 1312;
    constexpr uint16_t untouched = 0x321f;
    std::vector<uint16_t> src(pitch * height);
    for (int j = 0; j < 48; ++j)
        for (int k = 0; k < 60; ++k)
            src[(240 + j) * pitch + 1130 + k] = 0x9000 + j * 60 + k;
    for (int n = 0; n <= 8; n++) {
        Wheel w{};
        w.layer = n ? Wheel::Items : Wheel::Categories;
        w.anchor(0, 0, width, height);
        w.total = n;
        std::vector<uint16_t> dst(width * height, untouched);
        std::vector<bool> occupied(dst.size());
        for (int i = -1; i < w.size(); i++) {
            auto c = i < 0 ? Wheel::Icon{w.x, w.y} : w.center(i);
            int r = i < 0 ? 86 : Wheel::tile;
            if (i >= 0)
                w.icons[i] = {1160, 264};
            for (int j = -r; j <= r; j++) {
                int dx = Wheel::span(r, j);
                for (int x = c.x - dx; x <= c.x + dx; x++) {
                    CHECK(std::abs(x - w.x) <= Wheel::span(Wheel::radius - 9, c.y + j - w.y));
                    auto p = (c.y + j) * width + x;
                    CHECK(!occupied[p]);
                    occupied[p] = true;
                }
            }
        }
        ra2switch::draw_wheel(w, dst.data(), width, height, src.data(), pitch);
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
                if (std::abs(x - w.x) > Wheel::span(Wheel::radius, y - w.y))
                    CHECK(dst[y * width + x] == untouched);
        std::vector<uint16_t> hud(ra2switch::hud_width * ra2switch::hud_height);
        CHECK(ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch) == ra2switch::hud_height);
        auto centered = w;
        centered.x = ra2switch::hud_width / 2;
        centered.y = ra2switch::hud_height / 2;
        std::vector<uint16_t> reference(hud.size());
        ra2switch::draw_wheel(centered, reference.data(), width, height, src.data(), pitch, ra2switch::hud_width);
        CHECK(reference == hud);
        // Every source pixel, including both bottom corners of each name, must survive.
        for (int i = 0; i < n; i++) {
            auto c = w.center(i);
            for (int j = 0; j < 48; j++)
                for (int k = 0; k < 60; k++) {
                    int y = c.y - 24 + j, x = c.x - 30 + k;
                    CHECK(dst[y * width + x] == src[(240 + j) * pitch + 1130 + k]);
                    CHECK(hud[(y - w.y + ra2switch::hud_height / 2) * ra2switch::hud_width +
                              x - w.x + ra2switch::hud_width / 2] == dst[y * width + x]);
                }
        }
    }
    // Both navigation layers must have unique icons without a visible
    // sidebar. Redrawing a disabled tile must not leave the old icon lit.
    constexpr int stride = ra2switch::hud_width;
    constexpr int center = (ra2switch::hud_height / 2) * stride + stride / 2;
    std::vector<uint16_t> hud(stride * ra2switch::hud_height);
    std::vector<std::vector<uint16_t>> symbols;
    Wheel w;
    w.total = 8;
    for (auto layer : {Wheel::Commands, Wheel::Categories}) {
        w.layer = layer;
        for (int i = 0; i < w.size(); ++i) {
            if (layer == Wheel::Commands)
                w.slot = i;
            else
                w.tab = i;
            auto c = w.center(i);
            auto picture = [&](bool enabled) {
                if (layer == Wheel::Commands)
                    w.commands.enabled[i] = enabled;
                else
                    w.available[i] = enabled;
                CHECK(ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch) == ra2switch::hud_height);
                std::vector<uint16_t> result;
                for (int j = -29; j < 1; ++j) {
                    auto row = hud.data() + center + (c.y + j) * stride + c.x - 19;
                    result.insert(result.end(), row, row + 38);
                }
                return result;
            };
            auto lit = picture(true);
            CHECK(std::find(symbols.begin(), symbols.end(), lit) == symbols.end());
            CHECK(lit != picture(false) && lit == picture(true));
            symbols.push_back(lit);
        }
    }

    // The overview button and both cycle directions stay visible on page ten.
    w = {};
    w.layer = Wheel::Items;
    w.tab = 3;
    w.total = 8;
    w.release_hint = "RELEASE R";
    ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch);
    auto single_page = hud;
    w.total = 75;
    w.page = 9;
    ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch);
    for (int j = 0; j < 33; ++j) {
        int left = center + j * stride - 55;
        CHECK(std::equal(hud.begin() + left, hud.begin() + left + 111, single_page.begin() + left));
    }
    CHECK(hud[center + 9 * stride - 52] == ra2switch::wheel_art::steel);
    CHECK(hud[center + 23 * stride - 51] == ra2switch::wheel_art::amber);
    CHECK(hud[center + 23 * stride + 5] == ra2switch::wheel_art::amber);
    int footer = center + 51 * stride - 42;
    CHECK(!std::equal(hud.begin() + footer, hud.begin() + footer + 85, single_page.begin() + footer));

    // The static dial cannot cache a queue count or a build clock.
    w = {};
    w.layer = Wheel::Items;
    w.total = 1;
    w.icons[0] = {1160, 264};
    int item = center - Wheel::orbit * stride;
    ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch);
    auto blank = hud[item + 30 * stride - 16];
    w.queued[0] = 75;
    src[264 * pitch + 1160] = 0xabcd;
    ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch);
    CHECK(hud[item + 30 * stride - 16] != blank && hud[item] == 0xabcd);
    w.queued[0] = 0;
    ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch);
    CHECK(hud[item + 30 * stride - 16] == blank);

    // Reuse the same upload buffer through a change of side. The dial,
    // hub and unselected buttons follow the faction, never the portraits.
    using ra2switch::WheelFaction;
    w.total = 8;
    w.available[1] = 1;
    w.commands.enabled[1] = true;
    for (auto layer : {Wheel::Commands, Wheel::Categories, Wheel::Items}) {
        w.layer = layer;
        auto other = w.center(1);
        for (auto faction : {WheelFaction::Allied, WheelFaction::Soviet, WheelFaction::Yuri, WheelFaction::Allied}) {
            w.faction = faction;
            ra2switch::draw_hud(w, hud.data(), width, height, src.data(), pitch);
            auto check_color = [&](uint16_t pixel) {
                int r = pixel >> 11, g = (pixel >> 6) & 31, b = pixel & 31;
                if (faction == WheelFaction::Soviet)
                    CHECK(r > b && r > g);
                else if (faction == WheelFaction::Yuri)
                    CHECK(b > r && r > g);
                else
                    CHECK(b > g && g > r);
            };
            check_color(hud[center + 96 * stride + 48]);
            check_color(hud[center + 4 * stride]);
            check_color(hud[center + other.y * stride + other.x - 36]);
            CHECK(hud[item + Wheel::tile - 10] == ra2switch::wheel_art::amber);
            if (layer == Wheel::Items)
                CHECK(hud[item] == 0xabcd);
        }
    }
    puts("PASS faction wheels, 12 distinct icons, disabled states, live portraits and queue badges");
}

void movie_cursor()
{
    stage("Cursor still while playing video");
    g_in_play = false;
    g_dialog_w = g_dialog_h = 0;
    g_dialog_screen = 0;
    dialog = false;
    movie = false;
    g_game_w = 800;
    g_game_h = 600;
    g_cursor_x = 400.0f;
    g_cursor_y = 300.0f;
    tick(0, 32767, 0);
    CHECK(g_cursor_x > 400);

    float x_before = g_cursor_x, y_before = g_cursor_y;
    movie = true;
    tick(0, 32767, 32767);
    CHECK(g_cursor_x == x_before && g_cursor_y == y_before);

    // A cutscene in the middle of a mission stops the battlefield too.
    g_in_play = true;
    CHECK(!battlefield_active());
    tick(0, 32767, 0);
    CHECK(g_cursor_x == x_before);
    movie = false;
    CHECK(battlefield_active());
    g_game_w = 1280;
    g_game_h = 720;
    puts("PASS cursor still while playing video");
}

void touch_and_full_radar()
{
    stage("Direct sidebar radar touch and the large radar on Minus");
    g_in_play = true;
    dialog = false;
    movie = false;
    g_hud_placing = 0;
    test_radar_online = true;
    radar_jumps = 0;
    last_radar_x = last_radar_y = -1;
    move_pointer(450, 330);
    clean();

    // Fingers count once the buttons have rested for a moment.
    auto rest = [] { wait_ms(300); };
    rest();
    // Direct touch & drag on the sidebar radar jumps without moving the map cursor.
    tick(0, 0, 0, 0, 0, {true, 1140, 70});
    CHECK(radar_jumps == 1 && last_radar_x == 1140 && last_radar_y == 70 && !radar.active());
    CHECK(int(g_cursor_x) == 450 && int(g_cursor_y) == 330);
    tick(0, 0, 0, 0, 0, {true, 1210, 120});
    CHECK(radar_jumps == 2 && last_radar_x == 1210 && last_radar_y == 120);
    tick(0, 0, 0, 0, 0, {});

    // Touching the battlefield is not a radar jump (see map_touch_gestures).
    tick(0, 0, 0, 0, 0, {true, 300, 300});
    CHECK(radar_jumps == 2);
    wait_ms(200);
    move_pointer(450, 330);

    // Offline radar refuses Minus and shows feedback.
    test_radar_online = false;
    CHECK(!strstr(battlefield_prompt(clock_ns, -1), "MINUS"));
    tap(Minus);
    CHECK(!radar.active() && !wheel.layer && notice && !strcmp(notice, "RADAR OFFLINE"));
    test_radar_online = true;
    clean();

    // Minus opens the 5x expanded radar (700x540 centered in 1112x688) on the press.
    logbook.clear();
    tick(Minus);
    CHECK(radar.active());
    tick();
    CHECK(radar.active() && !wheel.layer && radar.dw == 700 && radar.dh == 540);
    for (bool mobile : {true, false}) {
        g_hud_mobile = mobile;
        CHECK(!strcmp(battlefield_prompt(clock_ns, -1),
                      mobile ? "RADAR  A GO THERE  ZL MOVE  X ATTACK  B CLOSE" : "RADAR  A GO THERE  B CLOSE"));
    }

    // Touch & drag inside the expanded radar maps back to exact sidebar radar pixels, and release closes.
    rest();
    int before_jumps = radar_jumps;
    int tx0 = radar.dx + 100, ty0 = radar.dy + 50; // 100/5=20, 50/5=10 -> (1146, 59)
    tick(0, 0, 0, 0, 0, {true, tx0, ty0});
    CHECK(radar.active() && radar_jumps == before_jumps + 1);
    CHECK(last_radar_x == test_radar_x + 20 && last_radar_y == test_radar_y + 10);
    int tx1 = radar.dx + 600, ty1 = radar.dy + 400; // 600/5=120, 400/5=80 -> (1246, 129)
    tick(0, 0, 0, 0, 0, {true, tx1, ty1});
    CHECK(radar.active() && radar_jumps == before_jumps + 2);
    CHECK(last_radar_x == test_radar_x + 120 && last_radar_y == test_radar_y + 80);
    tick(0, 0, 0, 0, 0, {});
    CHECK(!radar.active());
    CHECK(int(g_cursor_x) == 450 && int(g_cursor_y) == 330);

    // Touching outside the expanded radar dismisses it without jumping.
    tap(Minus);
    rest();
    CHECK(radar.active());
    before_jumps = radar_jumps;
    tick(0, 0, 0, 0, 0, {true, 20, 20});
    CHECK(!radar.active() && radar_jumps == before_jumps);
    tick(0, 0, 0, 0, 0, {});

    // Controller fallback (docked): stick aims inside radar, A/ZR jumps and closes, ZL orders and closes.
    tap(Minus);
    CHECK(radar.active());
    for (int ms = 0; ms < 160; ms += step_ms)
        tick(0, 32767, 0);
    before_jumps = radar_jumps;
    tap(A);
    CHECK(!radar.active() && radar_jumps == before_jumps + 1 && last_radar_x > test_radar_x + test_radar_w / 2);

    tap(Minus);
    logbook.clear();
    tap(ZL);
    CHECK(!radar.active() && count(kWM_RBUTTONUP) == 1);
    CHECK(last(kWM_RBUTTONUP).x >= test_radar_x && last(kWM_RBUTTONUP).x < test_radar_x + test_radar_w);
    CHECK(last(kWM_RBUTTONUP).y >= test_radar_y && last(kWM_RBUTTONUP).y < test_radar_y + test_radar_h);

    // Going offline while open closes automatically.
    tap(Minus);
    CHECK(radar.active());
    test_radar_online = false;
    tick();
    CHECK(!radar.active());
    test_radar_online = true;
    clean();

    // It fires nothing on the map, closes on a second press and with B, and the
    // command it replaces stays off Minus.
    logbook.clear();
    tap(Minus);
    CHECK(radar.active());
    tap(Minus);
    CHECK(!radar.active() && !wheel.layer);
    tap(Minus);
    tap(B);
    CHECK(!radar.active() && !wheel.layer);
    CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN) && !count(kWM_KEYDOWN));
    // It also opens while something is being targeted. ZL gives no order then.
    g_hud_placing = ra2switch::TargetSuperweapon;
    tap(Minus);
    CHECK(radar.active() && !wheel.layer);
    tap(ZL);
    CHECK(!radar.active() && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    g_hud_placing = 0;
    tick();
    // A box being drawn is finished first.
    tick(A);
    for (int ms = 0; ms < 200; ms += step_ms)
        tick(A, 32767);
    CHECK(selecting);
    tick(A | Minus);
    CHECK(!selecting && count(kWM_LBUTTONUP) == 1 && radar.active());
    tick();
    tap(Minus);
    clean();

    // Closing the large radar with Minus must not leak a simultaneous button to the map.
    tap(Minus);
    CHECK(radar.active());
    logbook.clear();
    tick(Minus | ZL);
    CHECK(!radar.active() && !count(kWM_RBUTTONDOWN));
    clean();

    // Direct sidebar touch outside the radar queues buildings or clicks cameos without moving map cursor.
    move_pointer(450, 330);
    active_tab = 0;
    factories[0] = {Phase::Building, 1};
    construction = {};
    rest();
    logbook.clear();
    // Buttons act when the finger lifts, if it stayed where it was.
    for (bool slides : {true, false}) {
        tick(0, 0, 0, 0, 0, {true, 1225, 249});
        CHECK(!construction.lines[0].size);
        tick(0, 0, 0, 0, 0, {true, 1225, slides ? 300 : 255});
        tick(0, 0, 0, 0, 0, {true, 1225, 249});
        tick(0, 0, 0, 0, 0, {});
        CHECK(construction.lines[0].size == !slides && int(g_cursor_x) == 450 && int(g_cursor_y) == 330);
    }
    construction = {};
    factories[0] = {};
    CHECK(!count(kWM_LBUTTONDOWN));
    tick(0, 0, 0, 0, 0, {true, 1180, 200});
    CHECK(!count(kWM_LBUTTONDOWN));
    tick(0, 0, 0, 0, 0, {});
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_LBUTTONDOWN).x == 1180 && last(kWM_LBUTTONDOWN).y == 200);
    run_frame();
    CHECK(int(g_cursor_x) == 450 && int(g_cursor_y) == 330);
    CHECK(last(kWM_MOUSEMOVE).x == 450 && last(kWM_MOUSEMOVE).y == 330);
    clean();

    // Force Move (L3 + ZL): sends Alt + right-click without enemy snap and does not trigger last alert on L3 release.
    g_hud_sel_count = 2;
    move_pointer(500, 300);
    test_enemy_x = 515;
    test_enemy_y = 305;
    logbook.clear();
    tick(HidNpadButton_StickL);
    tick(HidNpadButton_StickL | ZL);
    CHECK(count(kWM_RBUTTONUP) == 1 && last(kWM_RBUTTONUP).alt && !last(kWM_RBUTTONUP).ctrl && !last(kWM_RBUTTONUP).shift);
    CHECK(last(kWM_RBUTTONUP).x == 500 && last(kWM_RBUTTONUP).y == 300);
    tick();
    CHECK(!count(kWM_KEYDOWN) || last(kWM_KEYDOWN).key != kVK_SPACE);
    clean();
    CHECK(!keys[kVK_MENU]);
    test_enemy_x = test_enemy_y = -1;
    g_hud_sel_count = 0;

    // Menu touch clicks/drags controls, and focused text fields open swkbd on tap or X (Y = Backspace).
    dialog = true;
    g_game_w = 800;
    g_game_h = 600;
    logbook.clear();
    tick(0, 0, 0, 0, 0, {true, 320, 240});
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_LBUTTONDOWN).x == 320 && last(kWM_LBUTTONDOWN).y == 240);
    tick(0, 0, 0, 0, 0, {true, 360, 240});
    CHECK(last(kWM_MOUSEMOVE).x == 360 && last(kWM_MOUSEMOVE).y == 240);
    wait_ms(60, 0);
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).x == 360 && last(kWM_LBUTTONUP).y == 240);
    test_text_focused = true;
    test_focus_x = 400;
    test_focus_y = 200;
    keyboard_opens = 0;
    tick(0, 0, 0, 0, 0, {true, 405, 198});
    CHECK(keyboard_opens == 1);
    wait_ms(200);
    tap(X);
    CHECK(keyboard_opens == 2);
    wait_ms(200);
    // Whatever closed the keyboard must not reach the dialog, even when the
    // console briefly reports nothing. Fresh presses work after it is let go.
    for (u64 button : {u64(Plus), u64(B), u64(A), u64(Minus)})
        for (bool gap : {false, true}) {
            tap(X);
            logbook.clear();
            if (gap)
                tick();
            wait_ms(400, button);
            tick();
            CHECK(!count(kWM_KEYDOWN) && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
            tap(button);
            CHECK(count(kWM_KEYDOWN) + count(kWM_LBUTTONDOWN) + count(kWM_RBUTTONDOWN) == 1);
            clean();
        }
    // The same for a finger on the keyboard's OK button.
    tap(X);
    logbook.clear();
    for (int ms = 0; ms < 400; ms += step_ms)
        tick(0, 0, 0, 0, 0, {true, 600, 500});
    tick();
    CHECK(!count(kWM_LBUTTONDOWN));
    tick(0, 0, 0, 0, 0, {true, 600, 500});
    CHECK(count(kWM_LBUTTONDOWN) == 1);
    clean();
    // Opening it while A, a direction or Plus is held leaves nothing pressed.
    tick(A | Down | Plus);
    tick(A | Down | Plus | X);
    clean();
    wait_ms(200);
    logbook.clear();
    tap(Y);
    CHECK(count(kWM_CHAR) == 1 && last(kWM_CHAR).key == kVK_BACK);
    // Keyboard text replaces the whole field wherever the caret was, accents included.
    for (size_t start : {size_t(0), size_t(3), size_t(6)}) {
        std::string field = "J\xF6rg 1";
        size_t caret = start;
        logbook.clear();
        replace_text(int(field.size()), "M\u00fcller \u00c9\u00df");
        for (const Event &e : logbook) { // As the games' NewEdit window procedure
            if (e.msg == kWM_KEYDOWN && e.key == kVK_END)
                caret = field.size();
            else if (e.msg == kWM_KEYDOWN && e.key == kVK_BACK && caret)
                field.erase(--caret, 1);
            else if (e.msg == kWM_CHAR && e.key > 31)
                field.insert(caret++, 1, char(e.key));
        }
        CHECK(field == "M\xFCller \xC9\xDF");
    }
    char utf8[32];
    text_to_utf8("J\xF6rg \xFF", utf8);
    CHECK(!strcmp(utf8, "J\u00f6rg \u00ff") && text_supported(utf8) && text_supported(""));
    for (const char *bad : {"\u0141", "\u20ac", "\u65e5", "\U0001F600", "a\xC3", "\xC2\x80", "a\nb"})
        CHECK(!text_supported(bad));
    test_text_focused = false;
    // A movie that starts under a finger releases the click, so the next tap works.
    tick(0, 0, 0, 0, 0, {true, 320, 240});
    movie = true;
    tick(0, 0, 0, 0, 0, {true, 320, 240});
    clean();
    movie = false;
    tick();
    logbook.clear();
    tick(0, 0, 0, 0, 0, {true, 320, 240});
    CHECK(count(kWM_LBUTTONDOWN) == 1);
    clean();
    dialog = false;
    g_game_w = 1280;
    g_game_h = 720;
    clean();
    // A finger still down when its sidebar button opens or closes a dialog is not a second tap.
    rest();
    tick(0, 0, 0, 0, 0, {true, 1180, 200});
    logbook.clear();
    for (bool open : {true, false}) {
        dialog = open;
        for (int i = 0; i < 5; ++i)
            tick(0, 0, 0, 0, 0, {true, 1180, 200});
        CHECK(!count(kWM_LBUTTONDOWN));
    }
    tick();
    CHECK(!count(kWM_LBUTTONDOWN));
    clean();
    puts("PASS direct sidebar/menu touch, swkbd, Force Move and the large radar on Minus");
}

void menu_dpad()
{
    stage("D-pad in menus: from button to button, held, wrapped, clicked");
    using namespace ::ra2port::menu_nav;
    const Direction Left = Direction::Left, Up = Direction::Up, Right = Direction::Right, Down = Direction::Down;
    g_in_play = false;
    dialog = movie = false;
    g_game_w = 800;
    g_game_h = 600;
    tick();
    // The main menu: a column of buttons at the right, the last one at the bottom.
    test_controls = {{644, 199, 800, 241}, {644, 241, 800, 283}, {644, 283, 800, 325}, {644, 493, 800, 535}};
    g_cursor_x = 400.0f;
    g_cursor_y = 210.0f;
    auto at = [&](int i) { return test_controls[i].contains(int(g_cursor_x), int(g_cursor_y)); };
    tap(HidNpadButton_Right);
    CHECK(at(0) && !count(kWM_KEYDOWN));
    clean();
    CHECK(last(kWM_MOUSEMOVE).x == 722 && last(kWM_MOUSEMOVE).y == 220); // the game lights the button up
    tap(HidNpadButton_Down);
    CHECK(at(1));
    tap(HidNpadButton_Down);
    tap(HidNpadButton_Down);
    CHECK(at(3));
    tap(HidNpadButton_Down);
    CHECK(at(0)); // around to the top
    tap(HidNpadButton_Up);
    CHECK(at(3));
    tap(HidNpadButton_Left);
    CHECK(at(3)); // nothing there
    logbook.clear();
    tap(A);
    clean();
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_LBUTTONDOWN).x == 722 && last(kWM_LBUTTONDOWN).y == 514);

    // Held, it goes on after a moment and stops at the last one.
    g_cursor_y = 210.0f;
    menu_repeats = 0;
    tick(HidNpadButton_Down);
    CHECK(at(1));
    wait_ms(300, HidNpadButton_Down);
    CHECK(at(1) && !menu_repeats);
    wait_ms(600, HidNpadButton_Down);
    CHECK(at(3) && menu_repeats >= 3 && menu_repeats <= 8);
    const int slow = menu_repeats;
    wait_ms(1200, HidNpadButton_Down);
    CHECK(at(3) && menu_repeats - slow > 12); // a long list goes by faster
    tick();
    menu_repeats = 0;
    wait_ms(500);
    CHECK(!menu_repeats && !count(kWM_KEYDOWN));

    // A new press takes over from a held one, and letting go of the old one does not stop it.
    tick(HidNpadButton_Down);
    tick(HidNpadButton_Down | HidNpadButton_Up);
    CHECK(last_jump == Up);
    wait_ms(600, HidNpadButton_Up);
    CHECK(last_jump == Up && menu_repeats > 0);
    tick();

    // Not while the click button is held (a slider being dragged), and a tap right after a click is not lost.
    g_cursor_x = 700.0f;
    g_cursor_y = 210.0f;
    tick(A);
    menu_jumps = 0;
    tick(A | HidNpadButton_Down);
    wait_ms(600, A | HidNpadButton_Down);
    CHECK(!menu_jumps && at(0) && g_lbutton_down);
    tick(HidNpadButton_Down);
    tick();
    tap(A);
    logbook.clear();
    tick(HidNpadButton_Down);
    CHECK(at(1) && menu_jumps == 1);
    if (count(kWM_LBUTTONUP))
        CHECK(last(kWM_LBUTTONUP).y == 210); // the click ends where it was made
    tick();
    clean();

    // The sticks take over from where it is, and a new screen forgets the held button.
    tick(HidNpadButton_Down);
    tick(HidNpadButton_Down, 0, 0, -32767, 0);
    CHECK(g_cursor_x < 722);
    g_in_play = true;
    g_game_w = 1280;
    g_game_h = 720;
    tick(HidNpadButton_Down);
    menu_jumps = 0;
    dialog = true;
    wait_ms(700, HidNpadButton_Down);
    CHECK(!menu_jumps);
    tick();
    tap(HidNpadButton_Up);
    CHECK(menu_jumps == 1);
    dialog = false;
    tick();
    clean();

    // A screen without controls, and a video, get the arrow keys.
    g_in_play = false;
    g_game_w = 800;
    g_game_h = 600;
    tick();
    for (bool video : {false, true}) {
        movie = video;
        if (!video)
            test_controls.clear();
        logbook.clear();
        tick(HidNpadButton_Left);
        CHECK(last(kWM_KEYDOWN).key == 0x25 && !count(kWM_KEYUP));
        tick();
        CHECK(last(kWM_KEYUP).key == 0x25);
        test_controls = {{644, 199, 800, 241}};
    }
    movie = false;
    test_controls.clear();
    g_in_play = true;
    g_game_w = 1280;
    g_game_h = 720;
    tick();
    clean();

    // Two columns: rows line up across, a wide slider leads to the nearer checkbox, everything is within reach.
    const std::vector<Box> page = {{40, 60, 440, 80}, {40, 100, 220, 120}, {250, 101, 440, 121}, {40, 140, 440, 160},
                                   {40, 200, 440, 400}, {644, 199, 800, 224}, {644, 224, 800, 249}, {644, 502, 800, 527}};
    CHECK(next(page, page[0], 60, Down, 0) == 1 && next(page, page[0], 400, Down, 0) == 2);
    CHECK(next(page, page[1], 110, Right, 1) == 2 && next(page, page[2], 111, Left, 2) == 1);
    CHECK(next(page, page[1], 110, Down, 1) == 3 && next(page, page[3], 300, Up, 3) == 2);
    CHECK(next(page, page[6], 722, Down, 6) == 7 && next(page, page[7], 722, Up, 7) == 6);
    CHECK(next(page, page[5], 211, Left, 5) == 4 && next(page, page[4], 240, Right, 4) == 6);
    CHECK(next(page, page[4], 240, Down, 4) == 7 && next(page, page[0], 240, Up, 0) == -1);
    for (int start = 0; start < int(page.size()); ++start) {
        std::vector<int> seen = {start};
        for (size_t i = 0; i < seen.size(); ++i)
            for (Direction d : {Left, Up, Right, Down}) {
                const Box &b = page[seen[i]];
                const int to = next(page, b, d == Up || d == Down ? (b.x0 + b.x1) / 2 : (b.y0 + b.y1) / 2, d, seen[i]);
                if (to >= 0 && std::find(seen.begin(), seen.end(), to) == seen.end())
                    seen.push_back(to);
            }
        CHECK(seen.size() == page.size());
    }
    puts("PASS D-pad between a menu's buttons, repeat, wrap, arrow keys without controls");
}

void map_touch_gestures()
{
    stage("Touch the battlefield: select, order, pan, box and cancel");
    const TouchPoint none{};
    auto poll = [](TouchPoint a = {}, TouchPoint b = {}, u64 buttons = 0) { touch_tick(a, b, buttons); };
    auto hold = [&](int ms, TouchPoint a = {}, TouchPoint b = {}, u64 buttons = 0) {
        for (int t = 0; t < ms; t += step_ms)
            poll(a, b, buttons);
    };
    auto finger = [](int x, int y, uint32_t id = 7) { return TouchPoint{true, x, y, id}; };
    auto touch_at = [&](int x, int y, u64 buttons = 0) {
        hold(60, finger(x, y), none, buttons);
        hold(140, none, none, buttons);
    };
    auto select = [](int count) { g_hud_sel_count = g_test_selected = count; };
    move_pointer(640, 360);
    select(0);
    wait_ms(500);

    // Nothing selected: a near miss still finds the soldier, bottom right corner included.
    for (auto at : {std::pair{400, 300}, std::pair{1095, 670}}) {
        test_own_x = at.first;
        test_own_y = at.second;
        logbook.clear();
        touch_at(at.first - 15, at.second - 15);
        CHECK(count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1 && !count(kWM_RBUTTONDOWN));
        CHECK(last(kWM_LBUTTONDOWN).x == at.first && last(kWM_LBUTTONUP).y == at.second);
        CHECK(int(g_cursor_x) == at.first && int(g_cursor_y) == at.second);
    }
    // A tap only selects. Orders take L, so a stray finger sends nobody away.
    select(3);
    test_own_x = 400;
    test_own_y = 300;
    test_enemy_x = 800;
    test_enemy_y = 200;
    logbook.clear();
    move_pointer(640, 360);
    touch_at(600, 500);
    touch_at(815, 215);
    CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN) && int(g_cursor_x) == 640);
    touch_at(402, 301);
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).x == 400 && !last(kWM_LBUTTONUP).shift);
    touch_at(600, 500, L);
    CHECK(count(kWM_RBUTTONUP) == 1 && last(kWM_RBUTTONUP).x == 600 && last(kWM_RBUTTONUP).y == 500);
    CHECK(!last(kWM_RBUTTONUP).ctrl && !last(kWM_RBUTTONUP).shift);
    touch_at(815, 215, L);
    CHECK(count(kWM_RBUTTONUP) == 2 && last(kWM_RBUTTONUP).x == 800 && last(kWM_RBUTTONUP).y == 200);
    // L and one of the player's own: add it, or enter it.
    touch_at(402, 301, L);
    CHECK(count(kWM_RBUTTONUP) == 2 && count(kWM_LBUTTONUP) == 2 && last(kWM_LBUTTONUP).shift);
    clean();
    wait_ms(500);
    test_own_transport = true;
    touch_at(402, 301, L);
    CHECK(count(kWM_RBUTTONUP) == 3 && count(kWM_LBUTTONUP) == 2);
    test_own_transport = false;
    clean();
    wait_ms(500);
    // There is room to move close to a friend.
    touch_at(424, 300, L);
    CHECK(count(kWM_RBUTTONUP) == 4 && last(kWM_RBUTTONUP).x == 424);
    // A tap in the very corner must not leave the map scrolling.
    test_view_locked = false;
    touch_at(0, 0, L);
    CHECK(int(g_cursor_x) == 1 && int(g_cursor_y) == 1 && last(kWM_MOUSEMOVE).x == 1);
    // A long press that never moves was going to be a box. It does nothing.
    logbook.clear();
    hold(600, finger(400, 300));
    hold(140);
    CHECK(!count(kWM_RBUTTONDOWN) && !count(kWM_LBUTTONDOWN));
    // A quick second tap on the same unit is a double click, even a little off.
    logbook.clear();
    hold(50, finger(400, 300));
    hold(66);
    hold(50, finger(406, 306));
    hold(140);
    CHECK(count(kWM_LBUTTONUP) == 2 && !count(kWM_RBUTTONDOWN));
    CHECK(last(kWM_LBUTTONUP).x == 400 && last(kWM_LBUTTONUP).y == 300);

    // Swipe: the map follows the finger, with no click and no cursor jump.
    logbook.clear();
    int view_x = test_view_x, view_y = test_view_y;
    for (int i = 0; i <= 20; ++i)
        poll(finger(700 - 10 * i, 400 + 5 * i));
    hold(200);
    CHECK(std::abs(test_view_x - view_x - 200) <= 1 && std::abs(test_view_y - view_y + 100) <= 1);
    CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    // A swipe may end over the sidebar without pressing it.
    for (int i = 0; i <= 20; ++i)
        poll(finger(1000 + 10 * i, 250));
    hold(200);
    CHECK(!count(kWM_LBUTTONDOWN));

    // Hold, then drag: a box that stays on the map.
    logbook.clear();
    hold(450, finger(300, 200));
    CHECK(!count(kWM_LBUTTONDOWN) && notice && !strcmp(notice, "DRAG TO SELECT"));
    for (int i = 0; i <= 20; ++i)
        poll(finger(300 + 45 * i, 200 + 10 * i));
    CHECK(count(kWM_LBUTTONDOWN) == 1 && last(kWM_LBUTTONDOWN).x == 300 && g_lbutton_down);
    poll(finger(1200, 400));
    CHECK(g_lbutton_down && !count(kWM_RBUTTONDOWN));
    hold(200);
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).x == 1111 && last(kWM_LBUTTONUP).y == 400);
    clean();

    // Two-finger tap, whichever finger lifts first, or a hair apart.
    for (int order : {0, 1, 2}) {
        int before = clear_selection;
        logbook.clear();
        auto a = finger(500, 300, 1), b = finger(640, 330, 2);
        hold(40, a);
        if (order == 2)
            hold(33);
        hold(60, order == 2 ? b : a, order == 2 ? none : b);
        if (order < 2)
            hold(33, order ? a : b);
        hold(200);
        CHECK(clear_selection == before + 1 && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    }

    // Placing a building: the finger moves the site, a button builds it. Two
    // fingers cancel.
    g_hud_placing = ra2switch::TargetPlacement;
    logbook.clear();
    poll(finger(500, 350));
    CHECK(int(g_cursor_x) == 500 && int(g_cursor_y) == 350);
    hold(200);
    hold(450, finger(500, 350));
    for (int i = 0; i <= 10; ++i)
        poll(finger(500 + 10 * i, 350));
    CHECK(int(g_cursor_x) == 600);
    hold(200);
    CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    tap(A);
    CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).x == 600 && last(kWM_LBUTTONUP).y == 350);
    wait_ms(300);
    logbook.clear();
    hold(60, finger(500, 300, 1), finger(640, 330, 2));
    hold(200);
    CHECK(count(kWM_RBUTTONUP) == 1 && !count(kWM_LBUTTONDOWN));
    // Pausing halfway places nothing.
    logbook.clear();
    hold(450, finger(500, 350));
    poll(finger(560, 350));
    dialog = true;
    hold(60, finger(560, 350));
    dialog = false;
    hold(300, finger(560, 350));
    hold(200);
    CHECK(!count(kWM_LBUTTONUP));
    g_hud_placing = 0;
    clean();

    // Force Fire takes the exact spot, on a button.
    select(3);
    force_fire_target = true;
    logbook.clear();
    touch_at(810, 210);
    CHECK(force_fire_target && !count(kWM_LBUTTONDOWN));
    tap(ZR);
    CHECK(last(kWM_LBUTTONUP).ctrl && last(kWM_LBUTTONUP).x == 810 && !force_fire_target);
    clean();

    // The command bar still clicks. A mission intro ignores the finger.
    wait_ms(300);
    logbook.clear();
    touch_at(120, 705);
    clean();
    CHECK(count(kWM_LBUTTONDOWN) == 1 && count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONDOWN).x == 120);
    clean();
    test_view_locked = true;
    logbook.clear();
    touch_at(600, 500);
    CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    test_view_locked = false;

    // A box in progress ends cleanly when the wheel, a stick box or a menu takes over.
    for (int way : {0, 1}) {
        wait_ms(300);
        hold(450, finger(300, 200));
        poll(finger(400, 300));
        CHECK(g_lbutton_down);
        if (way)
            dialog = true;
        hold(60, finger(420, 320), none, way ? 0 : R);
        CHECK(way || !g_lbutton_down);
        dialog = false;
        hold(100, finger(420, 320));
        clean();
    }
    // Double-tap the sidebar radar for the big one, then tap where to go.
    wait_ms(500);
    int jumps = radar_jumps;
    hold(50, finger(1180, 100));
    hold(80);
    CHECK(radar_jumps > jumps && !radar.active());
    jumps = radar_jumps;
    hold(50, finger(1182, 102));
    CHECK(radar.active() && radar_jumps == jumps);
    hold(200);
    CHECK(radar.active());
    logbook.clear();
    hold(50, finger(radar.dx + 100, radar.dy + 50));
    hold(300);
    CHECK(!radar.active() && radar_jumps > jumps && last_radar_x == test_radar_x + 20);
    CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    // Two slow taps are two jumps.
    hold(50, finger(1180, 100));
    hold(500);
    hold(50, finger(1180, 100));
    hold(60);
    CHECK(!radar.active());
    // Closing it by touching outside does not order units there.
    wait_ms(500);
    hold(50, finger(1180, 100));
    hold(80);
    hold(50, finger(1180, 100));
    hold(50);
    CHECK(radar.active());
    logbook.clear();
    hold(100, finger(20, 20));
    hold(300);
    CHECK(!radar.active() && !count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN));
    test_own_x = test_own_y = test_enemy_x = test_enemy_y = -1;
    select(0);
    clean();
    puts("PASS battlefield touch gestures and double-tap radar");
}

void touch_beside_buttons()
{
    stage("A thumb on the screen while playing with the buttons does nothing");
    no_units();
    test_own_x = 600;
    test_own_y = 400;
    const TouchPoint thumb{true, 600, 400, 3};
    struct Use {
        u64 buttons;
        int stick;
    };
    for (Use use : {Use{ZL, 0}, Use{Down, 0}, Use{0, 20000}, Use{HidNpadButton_StickL, 0}}) {
        wait_ms(400);
        move_pointer(300, 200);
        // The finger lands while a button or stick is in use, or just after.
        for (int delay : {0, 100}) {
            tick(use.buttons, 0, 0, use.stick);
            tick();
            wait_ms(delay);
            logbook.clear();
            for (int ms = 0; ms < 700; ms += step_ms)
                touch_tick(thumb, {}, 0);
            wait_ms(200);
            CHECK(!count(kWM_LBUTTONDOWN) && !count(kWM_RBUTTONDOWN) && int(g_cursor_x) == 300);
        }
        // Or was there before: it is dropped, sidebar buttons included.
        for (TouchPoint point : {thumb, TouchPoint{true, 1180, 200, 4}}) {
            wait_ms(400);
            touch_tick(point, {}, 0);
            touch_tick(point, {}, use.buttons ? use.buttons : u64(ZL));
            tick();
            logbook.clear();
            wait_ms(200);
            CHECK(!count(kWM_LBUTTONDOWN) && !g_lbutton_down);
        }
    }
    // Half a second after the last button touch works again. L counts as part
    // of a touch, not as playing with the buttons.
    for (u64 modifier : {u64(0), u64(L)}) {
        wait_ms(500);
        logbook.clear();
        for (int ms = 0; ms < 60; ms += step_ms)
            touch_tick(thumb, {}, modifier);
        wait_ms(200, modifier);
        CHECK(count(kWM_LBUTTONUP) == 1 && last(kWM_LBUTTONUP).x == 600);
        tick();
        clean();
    }
    no_units();
    clean();
    puts("PASS touch stays out of the way of the buttons");
}

} // namespace
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--trace"))
            trace = true;
        else if (!strcmp(argv[i], "--mission"))
            frame_ns = 33333333;
        else
            step_ms = atoi(argv[i]);
    CHECK(step_ms >= 1 && step_ms <= 33);
    // The tests below put the cursor on the right stick. stick_layout() has the default.
    graphics.controls[0] = graphics.pending_controls[0] = 1;
    play();
    stage("Simulated match with event-driven feedback");
    Match{}.run();
    production();
    ergonomics();
    army_shortcut();
    analog_controls();
    native_cursor();
    boxes();
    stick_layout();
    help_line();
    map_edges();
    placement_safety();
    base_trips();
    input_conflicts();
    building_lines();
    trace = false;
    held_wheels();
    command_wheel();
    force_fire();
    combat();
    interruptions();
    stress();
    graphics_and_aim();
    wheel_pixels();
    movie_cursor();
    menu_dpad();
    touch_and_full_radar();
    map_touch_gestures();
    touch_beside_buttons();
    capacity();
    printf("PASS simulated %s at %d ms per poll\n", frame_ns > 17000000 ? "mission" : "skirmish", step_ms);
}
