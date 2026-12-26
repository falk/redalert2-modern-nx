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
#include "../platform/switch/production_wheel.hpp"
#include "../platform/switch/graphics.hpp"
#include "../platform/switch/map_view.hpp"

#include "../platform/switch/construction.hpp"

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
bool trace = false, dialog = false, movie = false;
struct Event {
    unsigned msg, key;
    int x, y;
    bool shift, ctrl;
    int recalled_group;
};
std::vector<Event> logbook;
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
    logbook.push_back({msg, key, int(pos & 65535), int(pos >> 16), keys[16], keys[17], recalled});
    if (trace && msg != 0x200)
        printf("  %6llu ms  %03x key/flags=%u  (%d,%d)%s%s\n", (unsigned long long)(clock_ns / 1000000), msg,
               key, logbook.back().x, logbook.back().y, keys[16] ? " shift" : "", keys[17] ? " ctrl" : "");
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
void ra2_native_scroll_map(int, int, int dx, int dy)
{
    pans += abs(dx) + abs(dy);
}
double test_zoom = 1.0;
double ra2_native_zoom() { return test_zoom; }
void ra2_native_zoom_by(double factor, double, double) { test_zoom *= factor; }
void ra2_switch_set_slowmo(int) {}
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
int ra2_switch_cycle_base()
{
    return 0;
}
int test_enemy_x = -1, test_enemy_y = -1;
int ra2_switch_nearest_object(int, int, int, int *, int *)
{
    return 0;
}
int ra2_switch_nearest_enemy(int cx, int cy, int radius_px, int *ox, int *oy)
{
    if (test_enemy_x < 0)
        return 0;
    int dx = test_enemy_x - cx, dy = test_enemy_y - cy;
    if (dx * dx + dy * dy >= radius_px * radius_px)
        return 0;
    if (ox) *ox = test_enemy_x;
    if (oy) *oy = test_enemy_y;
    return 1;
}

#include "../platform/switch/controls.inc"

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) {                                                                                       \
            fprintf(stderr, "FAIL line %d: %s  t=%llu ms mode=%d held=%llx cursor=(%.1f,%.1f)\n", __LINE__,  \
                    #expr, (unsigned long long)(clock_ns / 1000000), int(control_mode),                      \
                    (unsigned long long)held, g_cursor_x, g_cursor_y);                                       \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

void tick(u64 buttons = 0, int rx = 0, int ry = 0, int lx = 0, int ly = 0)
{
    static u64 frame_deadline = clock_ns + 16666666;
    clock_ns += step_ms * 1000000ull;
    if (clock_ns >= frame_deadline && battlefield_active()) {
        finish_control_frame();
        update_construction();
        frame_deadline = clock_ns + 16666666;
    }
    u64 change = held ^ buttons;
    held = buttons;
    poll_controls(change & held, change & ~held, held, {lx, -ly}, {rx, -ry});
    CHECK(g_cursor_x >= 0 && g_cursor_y >= 0 && g_cursor_x < g_game_w && g_cursor_y < g_game_h);
    CHECK(keys[1] == g_lbutton_down && keys[2] == g_rbutton_down);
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
            return std::abs(d) < 1.9f ? 0 : int(std::copysign(std::abs(d) > 24 ? 32767 : 12000, d));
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
    CHECK(g_center_reticle);
    g_game_w = 1280;
    g_game_h = 720;
    g_in_play = true;
    tick();
    // Switch to free-cursor mode for coordinate-aiming tests below (center-reticle is tested in analog_controls).
    tap(HidNpadButton_StickR);
    tap(HidNpadButton_StickR);
    CHECK(!g_center_reticle);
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
    CHECK(count(kWM_RBUTTONUP) == 1 && !last(kWM_RBUTTONDOWN).ctrl);
    tick(L);
    tap(ZL, L);
    tick();
    CHECK(count(kWM_RBUTTONUP) == 2 && last(kWM_RBUTTONDOWN).ctrl && last(kWM_RBUTTONDOWN).shift);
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
    int before = pans;
    tick(0, 0, 0, 32767);
    CHECK(pans == before && g_cursor_x > 400);
    tick(A | Down);
    int release_x = g_cursor_x;
    set_dialog_box(0, 0);
    CHECK(last(kWM_LBUTTONUP).x == release_x);
    dialog = false;
    tick(A | Down);
    tick();
    CHECK(g_cursor_x == oldx && g_game_w == 1280);
    clean();
    stage("Cancel placement without issuing an order, ignore Y with no ready building");
    g_hud_placing = 1;
    wait_ms(350, B);
    tick();
    CHECK(count(kWM_RBUTTONDOWN) == 1 && !last(kWM_RBUTTONDOWN).ctrl && !count(kWM_KEYDOWN));
    g_hud_placing = 0;
    tap(Y);
    CHECK(!wheel.layer && !g_hud_placing && !count(kWM_LBUTTONDOWN) && !count(kWM_KEYDOWN));
    CHECK(notice && !strcmp(notice, "NO BUILDING READY"));
    stage("Group buttons and hold-to-open command wheel");
    wait_ms(400, Right);
    tick();
    CHECK(assigned == 2 && recalled == 0);
    tap(Right);
    CHECK(recalled == 2);
    tick(Minus);
    CHECK(wheel.layer == Wheel::Commands);
    tap(ZR, Minus);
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
    // A 4:3 deflection beyond the circular rim still travels at 650 px/s.
    int dx = last(kWM_LBUTTONUP).x - last(kWM_LBUTTONDOWN).x;
    int dy = last(kWM_LBUTTONUP).y - last(kWM_LBUTTONDOWN).y;
    float travel = 0.65f * ((220 + step_ms - 1) / step_ms * step_ms);
    CHECK(pans > prior && std::abs(dx - travel * .8f) < 1.1f && std::abs(dy - travel * .6f) < 1.1f);
    // L + ZL issues instant attack-move with zero hold delay; L + ZR adds to selection.
    grip(L);
    CHECK(l_modifier_held && !count(kWM_RBUTTONDOWN));
    for (int ms = 0; ms < 120; ms += step_ms)
        grip(L, 14000, 0, 0, 20000);
    int destination = int(g_cursor_x);
    grip(L | ZL);
    grip(0);
    CHECK(last(kWM_RBUTTONUP).x == destination && last(kWM_RBUTTONUP).ctrl && last(kWM_RBUTTONUP).shift);
    clean();
    // L + ZR additive drag holds Shift until ZR is released, even if L is released early.
    grip(L | ZR);
    CHECK(keys[kVK_SHIFT] && selecting);
    grip(ZR, 16000, 0);
    CHECK(keys[kVK_SHIFT] && selecting);
    grip(0);
    CHECK(keys[kVK_SHIFT] && !selecting && last(kWM_LBUTTONUP).shift);
    finish_control_frame();
    CHECK(!keys[kVK_SHIFT]);
    clean();
    // X deploys, L + X issues attack-move, L + B stops and L + Y jumps to base.
    logbook.clear();
    grip(X);
    CHECK(!count(kWM_RBUTTONDOWN) && last(kWM_KEYDOWN).key == 'D');
    grip(L);
    grip(L | X);
    CHECK(count(kWM_RBUTTONDOWN) == 1 && last(kWM_RBUTTONUP).ctrl && last(kWM_RBUTTONUP).shift);
    grip(L | B);
    CHECK(last(kWM_KEYDOWN).key == 'S');
    grip(L | Y);
    CHECK(last(kWM_KEYDOWN).key == 'H');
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
    grip(ZR);
    for (int ms = 0; ms < 120; ms += step_ms)
        grip(ZR, -32767, 0);
    grip(0);
    CHECK(pans > prior);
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
    CHECK(selecting && g_lbutton_down && army == before);
    tick(A, 20000, 0);
    CHECK(selecting && g_cursor_x > 516);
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
    tick(Minus);
    tick(Minus | A);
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
        float speed = stick_motion({raw, 0}).x;
        CHECK(radius <= .20f ? speed == 0 : speed > 0);
        if (radius >= .92f)
            CHECK(std::abs(speed - 1.f) < .001f);
        for (int i = 0; i < 360; ++i) {
            float x = std::cos(i * rad), y = std::sin(i * rad);
            auto v = stick_motion({int(std::lround(raw * x)), int(std::lround(-raw * y))});
            CHECK(std::abs(v.x - speed * x) < .0001f && std::abs(v.y - speed * y) < .0001f);
        }
    }

    // Enemy target snap on ZL attack orders within 32 screen pixels.
    g_hud_sel_count = 3;
    move_pointer(500, 300);
    test_enemy_x = 520;
    test_enemy_y = 310;
    int sx, sy;
    for (u64 button : {HidNpadButton_StickR, L, Minus}) {
        tick(button);
        CHECK(!assisted_target(sx, sy));
        tick();
    }
    g_hud_placing = 1;
    tick();
    CHECK(!assisted_target(sx, sy));
    g_hud_placing = 0;
    tick();
    CHECK(assisted_target(sx, sy) && sx == 520 && sy == 310);
    logbook.clear();
    tap(ZL);
    CHECK(last(kWM_RBUTTONUP).x == sx && last(kWM_RBUTTONUP).y == sy);
    CHECK(last(kWM_MOUSEMOVE).x == 500 && last(kWM_MOUSEMOVE).y == 300);
    // A precise ground order bypasses the nearby enemy without toggling modes.
    for (int i = 0; i < 2; ++i) {
        tap(HidNpadButton_StickR | ZL);
        CHECK(last(kWM_RBUTTONUP).x == 500 && last(kWM_RBUTTONUP).y == 300 && !g_center_reticle);
    }
    // Distant enemy (> 32 screen px) does not hijack a ground move order.
    move_pointer(400, 300);
    tick();
    CHECK(!assisted_target(sx, sy));
    logbook.clear();
    tap(ZL);
    CHECK(last(kWM_RBUTTONUP).x == 400 && last(kWM_RBUTTONUP).y == 300);
    test_enemy_x = test_enemy_y = -1;
    g_hud_sel_count = 0;

    // Two quick fine adjustments must not be interpreted as a double click.
    constexpr u64 R3 = HidNpadButton_StickR;
    move_pointer(420, 310);
    for (int i = 0; i < 2; ++i) {
        tick(R3);
        tick(R3, 23170, 23170);
        tick();
        CHECK(!g_center_reticle);
    }
    CHECK(std::abs(std::hypot(g_cursor_x - 420, g_cursor_y - 310) - .58f * step_ms) < .001f);
    tap(R3);
    tap(R3);
    CHECK(g_center_reticle);
    tap(R3);
    tap(R3);
    CHECK(!g_center_reticle);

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
    tick(Minus, 0, 0, -32767);
    tick(Minus, 32767, 0, -32767);
    CHECK(wheel.slot == 2);
    tick(Minus, 0, 0, -32767);
    CHECK(wheel.slot == 2);
    tick(Minus, 0, 0, 0, 32767);
    CHECK(wheel.slot == 4);
    tick(Minus);

    auto steer = [&](int angle, int radius = 30000, u64 buttons = 0) {
        tick(Minus | buttons, int(radius * std::sin(angle * rad)), int(-radius * std::cos(angle * rad)));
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
    tick(Minus, 0, 32767, -32767);
    tick(Minus | ZR, 0, 0, -32767);
    CHECK(!wheel.layer && last(kWM_KEYDOWN).key == 'L');
    clean();
    puts("PASS circular stick response, precision clicks, menu priority and stable wheel directions");
}

void centered_selection()
{
    stage("Centered reticle, steady taps and deliberate drags");
    constexpr u64 R3 = HidNpadButton_StickR;
    tap(R3);
    tap(R3);
    CHECK(g_center_reticle && !strcmp(battlefield_prompt(clock_ns, -1), "CENTER RETICLE"));
    g_hud_sel_count = 2;
    test_enemy_x = int(tactical_center_x()) + 15;
    test_enemy_y = int(tactical_center_y());
    tick();
    CHECK(int(g_cursor_x) == test_enemy_x);
    tick(R3 | ZL);
    CHECK(g_cursor_x == tactical_center_x() && last(kWM_RBUTTONUP).x == int(tactical_center_x()));
    tick();
    CHECK(int(g_cursor_x) == test_enemy_x);
    // The default reticle also drops its hover snap while aiming Force Fire.
    tick(Minus);
    tick(Minus, 32767);
    tap(ZR, Minus);
    tick();
    CHECK(force_fire_target && g_cursor_x == tactical_center_x());
    tap(B);
    test_enemy_x = test_enemy_y = -1;
    g_hud_sel_count = 0;
    for (u64 select : {u64(A), u64(ZR), u64(L | ZR)}) {
        for (int ms = 0; ms < 300; ms += step_ms)
            tick(0, 32767, 0);
        tick(select, 32767, 0);
        auto press = last(kWM_LBUTTONDOWN);
        CHECK(press.x > tactical_center_x() + 120);
        for (int ms = 0; ms < 64; ms += step_ms)
            tick(select, 31000, 3000);
        tick(0, 32767, 0);
        CHECK(last(kWM_LBUTTONUP).x == press.x && last(kWM_LBUTTONUP).y == press.y);
        CHECK(keys[kVK_SHIFT] == bool(select & L));
        clean();
    }
    for (bool recenter : {false, true}) {
        tick(ZR, 32767, 0);
        auto press = last(kWM_LBUTTONDOWN);
        if (recenter)
            tick(ZR);
        for (int ms = 0; ms < 120; ms += step_ms)
            tick(ZR, recenter ? 32767 : 0, recenter ? 0 : 32767);
        tick();
        auto release = last(kWM_LBUTTONUP);
        CHECK(recenter ? release.x > press.x + 60 : release.y > press.y + 60);
    }
    tap(R3);
    tap(R3);
    CHECK(!g_center_reticle && !strcmp(battlefield_prompt(clock_ns, -1), "FREE CURSOR"));
    clean();
    puts("PASS centered taps with a held stick, drag handoff and precise orders");
}

void placement_safety()
{
    stage("Placement cancellation, pause and off-map clicks");
    g_hud_placing = ra2switch::TargetSell;
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR SELL  B/ZL CANCEL"));
    g_hud_placing = ra2switch::TargetRepair;
    CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR REPAIR  B/ZL CANCEL"));
    g_hud_placing = 0;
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
    tick(ZR);
    CHECK(!last(kWM_LBUTTONDOWN).ctrl && !last(kWM_LBUTTONDOWN).shift);
    tick();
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
            finish_control_frame();
            CHECK(count(kWM_RBUTTONUP) == 1);
            CHECK(last(kWM_RBUTTONUP).shift == bool(order & L) && last(kWM_RBUTTONUP).ctrl == bool(order & L));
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

    stage("Group recall precedes an order pressed as the D-pad is released");
    for (u64 order : {u64(ZL), u64(L | ZL), u64(L | X)}) {
        recalled = 0;
        logbook.clear();
        wait_ms(90, Right);
        CHECK(!recalled);
        tick(order);
        CHECK(count(kWM_RBUTTONDOWN) == 1 && last(kWM_RBUTTONDOWN).recalled_group == 2);
        CHECK(last(kWM_RBUTTONUP).ctrl == bool(order & L) && last(kWM_RBUTTONUP).shift == bool(order & L));
        clean();

        // A missing group must not redirect this order to the previous selection.
        empty_group = 3;
        logbook.clear();
        wait_ms(90, Down);
        tap(order);
        CHECK(!count(kWM_RBUTTONDOWN) && recalled == 2 && notice && !strcmp(notice, "GROUP EMPTY"));
        empty_group = 0;
        clean();
    }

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
    wait_ms(80, L | A);
    tick();
    CHECK(!base.size && !selecting && last_army_scope == 0);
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
    for (u64 button : {R, Minus}) {
        stage("Both wheels open on press and close on release at any duration");
        auto layer = button == Minus ? Wheel::Commands : Wheel::Items;
        const char *hint = button == Minus ? "RELEASE MINUS" : "RELEASE R";
        for (int duration : {0, 100, 290, 310, 700}) {
            tick(button);
            CHECK(wheel.layer == layer && wheel_button == button && !strcmp(wheel.release_hint, hint));
            wait_ms(duration, button);
            CHECK(wheel.layer == layer);
            tick();
            CHECK(!wheel.layer && !wheel_button && !wheel.release_hint);
        }

        // Releasing on the confirm frame must not order, drag or select the army.
        for (u64 confirm : {A, ZR}) {
            int calls = army;
            tick(button);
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
            tick(button);
            wait_ms(50, button);
            wait_ms(80, button | confirm);
            wait_ms(80, button);
            CHECK((button == Minus) ? !wheel.layer : wheel.layer == Wheel::Items);
            tick();
            CHECK(!wheel.layer && !wheel_button);
            CHECK(army == calls + (button == Minus));
            CHECK(count(kWM_LBUTTONDOWN) == (button != Minus));
            CHECK(count(kWM_LBUTTONUP) == (button != Minus));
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

    tick(R);
    tick(R | Minus);
    tick(Minus);
    CHECK(wheel.layer == Wheel::Commands && wheel_button == Minus);
    tick(Minus | R);
    tick(R);
    CHECK(wheel.layer == Wheel::Items && wheel_button == R);
    tick();
    CHECK(!wheel.layer);

    // A pending sidebar refresh cannot turn an aborted gesture into an order.
    tick(R);
    wheel_refresh = true;
    wheel_input(A, {}, {}, clock_ns);
    CHECK(pending_production.action);
    tick();
    CHECK(!wheel.layer && !pending_production.action);
    finish_control_frame();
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
        tick(Minus);
        CHECK(wheel.layer == Wheel::Commands && wheel.size() == 8);
        for (int j = 0; j < i; ++j)
            tap(Right, Minus);
        CHECK(wheel.slot == i);
        auto c = wheel.center(i);
        CHECK(compute_radial_slice(c.x - wheel.x, c.y - wheel.y, 8) == i);
        // Lose the target after opening. Both confirmation buttons must be inert.
        available_commands.enabled[i] = false;
        tap(ZR, Minus);
        tap(A, Minus);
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
        tap(i % 2 ? A : ZR, Minus);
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
    tick(Minus);
    tap(HidNpadButton_Left, Minus);
    tap(ZR, Minus);
    tick();
    CHECK(!g_slowmo);
    g_hud_sel_count = 0;
    puts("PASS all eight fixed commands, disabled labels and revalidation");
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
        tick(Minus);
        tick(Minus, 32767);
        CHECK(wheel.slot == ra2switch::ForceFire);
        tick(Minus | ZR, 32767);
        wait_ms(60, ZR);
        tick();
        CHECK(!wheel.layer && force_fire_target && !count(kWM_LBUTTONDOWN));
        CHECK(!strcmp(battlefield_prompt(clock_ns, -1), "A/ZR FORCE FIRE  B/ZL CANCEL"));
        int sx, sy;
        CHECK(!assisted_target(sx, sy));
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
            finish_control_frame();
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
        CHECK(!selecting && !stop_held && !select_shift && !l_modifier_held && group_held < 0 &&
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
                CHECK(c.x > 41 && c.y > 34 && c.x + 41 < 1112 && c.y + 34 < 688);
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
    wheel_input(A, {}, {}, clock_ns);
    CHECK(count(kWM_LBUTTONDOWN) == 0);
    finish_control_frame();
    wait_ms(40, R);
    CHECK(count(kWM_LBUTTONDOWN) == 1 && wheel.layer == Wheel::Items);
    tick();
    tick(R);
    wheel_refresh = true;
    wheel_input(A, {}, {}, clock_ns);
    wheel_input(Right, {}, {}, clock_ns);
    finish_control_frame();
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
    for (auto key : {X, X, Y, Y}) {
        tap(HidNpadButton_StickL | key);
        zoom_request.apply();
        CHECK(test_zoom == (key == X ? 2.0 : 1.0));
    }
    CHECK(!count(kWM_KEYDOWN));
    graphics.begin();
    graphics.set_value(G::zoom_row, 2);
    CHECK(graphics.value(G::zoom_row) == 2 && graphics.zoom.factor() == 1.0);
    graphics.begin();
    CHECK(graphics.value(G::zoom_row) == 0);
    graphics.set_value(G::zoom_row, 2);
    graphics.accept();
    tap(HidNpadButton_StickL | X);
    tap(HidNpadButton_StickL | X);
    zoom_request.apply();
    CHECK(test_zoom == 3.0);
    tap(HidNpadButton_StickL | Y);
    zoom_request.apply();
    CHECK(test_zoom == 2.0);
    graphics.begin();
    graphics.set_value(G::zoom_row, 0);
    graphics.set_value(G::steps_row, 1);
    graphics.accept();
    tap(HidNpadButton_StickL | Y);
    zoom_request.apply();
    CHECK(std::abs(test_zoom - 2.0 / 1.15) < .00001);
    graphics = {};
    test_zoom = 1;
    map_view.full = {0, 0, 1112, 688};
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
    int sx, sy;
    tick();
    CHECK(!assisted_target(sx, sy));
    tap(ZL);
    CHECK(last(kWM_RBUTTONUP).x == 400 && last(kWM_RBUTTONUP).y == 342);
    test_enemy_y = 337;
    tick();
    CHECK(assisted_target(sx, sy) && tactical_rect().contains(sx, sy));
    map_view.to_game(sx, sy);
    CHECK(sx == test_enemy_x && sy == test_enemy_y);
    tap(ZL);
    CHECK(last(kWM_RBUTTONUP).x == 400 && last(kWM_RBUTTONUP).y == 337);
    CHECK(last(kWM_MOUSEMOVE).x == 400 && last(kWM_MOUSEMOVE).y == 342);
    test_enemy_x = test_enemy_y = -1;
    g_hud_sel_count = 0;
    int before = pans;
    tick(ZR);
    for (int ms = 0; ms < 120; ms += step_ms)
        tick(ZR, 0, 32767);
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
    puts("PASS two presets, zoomed clicks, UI boundaries and reticle alignment");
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
    stage("Cursor hidden while playing video");
    g_in_play = false;
    g_dialog_w = g_dialog_h = 0;
    g_dialog_screen = 0;
    dialog = false;
    movie = false;
    g_game_w = 800;
    g_game_h = 600;
    g_cursor_x = 400.0f;
    g_cursor_y = 300.0f;
    g_show_cursor_overlay = false;
    tick(0, 32767, 0);
    CHECK(g_show_cursor_overlay && cursor_overlay_visible());

    float x_before = g_cursor_x, y_before = g_cursor_y;
    movie = true;
    CHECK(!cursor_overlay_visible());
    tick(0, 32767, 32767);
    CHECK(!cursor_overlay_visible());
    CHECK(g_cursor_x == x_before && g_cursor_y == y_before);

    // Mid-mission cutscene hides both cursor overlay and battlefield mode.
    g_in_play = true;
    CHECK(!battlefield_active() && !cursor_overlay_visible());
    tick(0, 32767, 0);
    CHECK(!cursor_overlay_visible() && g_cursor_x == x_before);

    // Restores when video finishes.
    movie = false;
    CHECK(battlefield_active() && cursor_overlay_visible());
    g_game_w = 1280;
    g_game_h = 720;
    puts("PASS cursor hidden while playing video");
}

} // namespace
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--trace"))
            trace = true;
        else
            step_ms = atoi(argv[i]);
    CHECK(step_ms >= 1 && step_ms <= 33);
    play();
    stage("Simulated match with event-driven feedback");
    Match{}.run();
    production();
    ergonomics();
    army_shortcut();
    analog_controls();
    centered_selection();
    placement_safety();
    input_conflicts();
    building_lines();
    trace = false;
    held_wheels();
    command_wheel();
    force_fire();
    interruptions();
    stress();
    graphics_and_aim();
    wheel_pixels();
    movie_cursor();
    capacity();
    printf("PASS simulated skirmish at %d ms per poll\n", step_ms);
}
