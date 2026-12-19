// SPDX-License-Identifier: GPL-3.0-or-later
// Shared by the libnx host and the deterministic desktop input simulator.
// Win32 message & virtual-key constants used by user32.cpp / RA2.
constexpr uint32_t kWM_CLOSE = 0x0010;
constexpr uint32_t kWM_ACTIVATEAPP = 0x001C;
constexpr uint32_t kWM_KEYDOWN = 0x0100;
constexpr uint32_t kWM_KEYUP = 0x0101;
constexpr uint32_t kWM_MOUSEMOVE = 0x0200;
constexpr uint32_t kWM_LBUTTONDOWN = 0x0201;
constexpr uint32_t kWM_LBUTTONUP = 0x0202;
constexpr uint32_t kWM_RBUTTONDOWN = 0x0204;
constexpr uint32_t kWM_RBUTTONUP = 0x0205;

constexpr uint32_t kMK_LBUTTON = 0x0001;
constexpr uint32_t kMK_RBUTTON = 0x0002;

constexpr uint32_t kVK_RETURN = 0x0D;
constexpr uint32_t kVK_SHIFT = 0x10;
constexpr uint32_t kVK_CONTROL = 0x11;
constexpr uint32_t kVK_ESCAPE = 0x1B;
constexpr uint32_t kVK_SPACE = 0x20;
constexpr uint32_t kVK_LEFT = 0x25;
constexpr uint32_t kVK_UP = 0x26;
constexpr uint32_t kVK_RIGHT = 0x27;
constexpr uint32_t kVK_DOWN = 0x28;

ra2switch::MapView map_view;
bool battlefield_active();
inline LPARAM make_lparam(int x, int y)
{
    if (map_view.shown.w && battlefield_active())
        map_view.to_game(x, y);
    return (LPARAM)(((uint32_t)(y & 0xFFFF) << 16) | (uint32_t)(x & 0xFFFF));
}

ra2switch::Graphics graphics;

// Combine quick presses before the next simulation frame. Both engines consume
// relative factors, so send just one factor against the last committed zoom.
struct ZoomRequest {
    double target = 0, x = 0, y = 0;
    void apply()
    {
        if (!target) return;
        double current = ra2_native_zoom();
        if (current > 0 && current != target)
            ra2_native_zoom_by(target / current, x, y);
        target = 0;
    }
} zoom_request;

int g_game_w = 800;
int g_game_h = 600;
float g_cursor_x = 400.0f;
float g_cursor_y = 300.0f;
bool g_lbutton_down = false;
bool g_rbutton_down = false;
bool g_show_cursor_overlay = false;
uint64_t g_last_pump_tick = 0;

// Enhancements state (referenced by ra2/glue/zoom_native.inc & mainopt_native.inc)
bool g_in_play = false;
int g_dialog_screen = 0;
int g_dialog_w = 0, g_dialog_h = 0;

// The scenario stays alive during the options dialog, but Main_Loop is
// suspended. The dialog owns input and needs the menu presentation pump.
bool battlefield_active()
{
    return g_in_play && !g_dialog_w && !g_dialog_screen && !ra2port_menu_shown();
}

// Handheld-first console-RTS ergonomics state
bool g_center_reticle = false; // Free pointer by default. Double-click R3 to lock.
float g_reticle_off_x = 0.0f;  // Right-stick micro-aim offset around tactical center
float g_reticle_off_y = 0.0f;

using Wheel = ra2switch::ProductionWheel;
Wheel wheel;
int last_tab[2] = {0, 2};
int wheel_press_x = 0, wheel_press_y = 0;
bool wheel_refresh = false;
// A second tap can arrive before the first frame of a new tab or page.
struct PendingProduction {
    uint64_t action = 0, deadline = 0;
    int tab = 0, index = 0, count = 0, building_id = -1;
} pending_production;
uint64_t pending_open_until = 0;
constexpr u64 select_buttons = HidNpadButton_A | HidNpadButton_ZR;
constexpr u64 shoulders = HidNpadButton_L | HidNpadButton_R;
constexpr u64 wheel_buttons = shoulders | HidNpadButton_Minus;
u64 wheel_button = 0;
constexpr u64 dpad[] = {HidNpadButton_Up, HidNpadButton_Right, HidNpadButton_Down, HidNpadButton_Left};
bool selecting = false;
bool order_held = false, stop_held = false;
uint64_t order_start = 0, stop_start = 0;
int group_held = -1;
uint64_t group_start = 0;
bool g_l3_used = false;
uint64_t g_r3_press_ns = 0, g_last_r3_tap_ns = 0;
bool suppress_pan = false, suppress_aim = false;
ra2switch::Construction construction;
using ra2switch::Phase;
const char *notice = nullptr;
uint64_t notice_until = 0;
void feedback(const char *message)
{
    notice = message;
    notice_until = armTicksToNs(armGetSystemTick()) + 1250000000ULL;
}

// Tactical slow motion and production HUD
bool g_slowmo = false;
int g_hud_placing = 0;
int g_hud_sel_count = 0;

constexpr uint64_t menu_frame_ns = 16666666;
bool menu_cursor_dirty = false;
bool menu_motion_pending = false;
uint64_t last_motion_tick = 0;
void pump_menu_frame();

void post_mouse_move(int x, int y)
{
    HWND w = ra2port::main_window();
    if (!w)
        return;
    WPARAM flags = (g_lbutton_down ? kMK_LBUTTON : 0) | (g_rbutton_down ? kMK_RBUTTON : 0);
    ra2port::post_message(w, kWM_MOUSEMOVE, flags, make_lparam(x, y));
}

void post_lbutton(bool down, int x, int y)
{
    if (g_lbutton_down == down)
        return;
    g_lbutton_down = down;
    ra2port::set_key_state(0x01, down);
    HWND w = ra2port::main_window();
    if (!w)
        return;
    WPARAM flags = (g_lbutton_down ? kMK_LBUTTON : 0) | (g_rbutton_down ? kMK_RBUTTON : 0);
    ra2port::post_message(w, down ? kWM_LBUTTONDOWN : kWM_LBUTTONUP, flags, make_lparam(x, y));
}

// A short tap must still read as down when the dialog handles its
// queued press. Keep the release coordinates even if the stick moves.
uint64_t menu_press_tick = 0;
bool menu_release_pending = false;
int menu_release_x = 0, menu_release_y = 0;

void finish_menu_click()
{
    if (!menu_release_pending)
        return;
    menu_release_pending = false;
    post_lbutton(false, menu_release_x, menu_release_y);
}

void menu_click(bool down, int x, int y)
{
    if (down) {
        finish_menu_click();
        menu_press_tick = armGetSystemTick();
        post_mouse_move(x, y);
        menu_motion_pending = false;
        post_lbutton(true, x, y);
    } else {
        menu_release_x = x;
        menu_release_y = y;
        menu_release_pending = true;
        if (armTicksToNs(armGetSystemTick() - menu_press_tick) >= 50000000)
            finish_menu_click();
    }
}

void post_rbutton(bool down, int x, int y)
{
    if (g_rbutton_down == down)
        return;
    g_rbutton_down = down;
    ra2port::set_key_state(0x02, down);
    HWND w = ra2port::main_window();
    if (!w)
        return;
    WPARAM flags = (g_lbutton_down ? kMK_LBUTTON : 0) | (g_rbutton_down ? kMK_RBUTTON : 0);
    ra2port::post_message(w, down ? kWM_RBUTTONDOWN : kWM_RBUTTONUP, flags, make_lparam(x, y));
}

void post_key(uint32_t vk, bool down)
{
    ra2port::set_key_state((int)vk, down);
    HWND w = ra2port::main_window();
    if (!w)
        return;
    ra2port::post_message(w, down ? kWM_KEYDOWN : kWM_KEYUP, vk, down ? 1 : (1u << 30) | (1u << 31));
}

void tap_key(uint32_t vk)
{
    post_key(vk, true);
    post_key(vk, false);
}

inline float tactical_center_x()
{
    return (float)std::max(100, (g_game_w - 168) / 2);
}
inline float tactical_center_y()
{
    return (float)std::max(100, g_game_h / 2);
}

bool menu_keys[256]{};
enum class ControlMode { Menu, Pause, Map, Drag, Production, Placement, Commands };
ControlMode control_mode = ControlMode::Menu;
u64 blocked_buttons = 0;
bool sidebar_shift = false;
bool sidebar_pressed = false;
bool sidebar_cancel = false;
bool attack_modifiers = false;
bool drag_from_map = false;

void release_production()
{
    if (sidebar_pressed)
        post_lbutton(false, wheel_press_x, wheel_press_y);
    if (sidebar_cancel)
        post_rbutton(false, wheel_press_x, wheel_press_y);
    if (sidebar_shift)
        post_key(kVK_SHIFT, false);
    if (sidebar_pressed || sidebar_cancel)
        post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
    sidebar_pressed = sidebar_cancel = sidebar_shift = false;
}

void update_construction()
{
    if (battlefield_active() && construction.update())
        feedback("ORDER UNAVAILABLE");
}

// Keep synthetic clicks and modifiers held through game dispatch.
void finish_control_frame()
{
    release_production();
    if (attack_modifiers) {
        post_key(kVK_SHIFT, false);
        post_key(kVK_CONTROL, false);
        attack_modifiers = false;
    }
    wheel_refresh = false;
}
bool placement_pressed = false;
bool placement_cancel = false;

void move_pointer(int x, int y)
{
    g_cursor_x = std::clamp(x, 0, g_game_w - 1);
    g_cursor_y = std::clamp(y, 0, g_game_h - 1);
    g_show_cursor_overlay = true;
    post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
}

int compute_radial_slice(float rx, float ry, int slices, int previous = -1)
{
    // A little slack at the inner rim and at the edges of a slice lets
    // the thumb settle without delaying a deliberate direction change.
    const float threshold = previous < 0 ? 0.28f : 0.22f;
    if (slices <= 0 || rx * rx + ry * ry < threshold * threshold)
        return -1;
    constexpr float turn = 6.283185307f;
    float angle = atan2f(rx, -ry);
    if (angle < 0)
        angle += turn;
    const float step = turn / slices;
    if (previous >= 0) {
        float distance = fabsf(angle - previous * step);
        if (std::min(distance, turn - distance) < step * 0.5f + turn * (3.f / 360.f))
            return previous;
    }
    return int(angle / step + 0.5f) % slices;
}

// Keep the physical direction separate from the highlighted icon. D-pad
// steps and page changes should survive until the thumb actually moves.
struct WheelStick {
    int slice = -1;
    bool carried = false;

    void read(HidAnalogStickState stick, int slices)
    {
        int next = compute_radial_slice(stick.x / 32767.f, -stick.y / 32767.f, slices, slice);
        if (next != slice)
            carried = false;
        slice = next;
    }
};

struct WheelAim {
    WheelStick left, right;
    int slices = 0;

    int read(HidAnalogStickState lstick, HidAnalogStickState rstick, int count)
    {
        if (slices != count) {
            left = right = {};
            slices = count;
        }
        left.read(lstick, slices);
        right.read(rstick, slices);
        if (right.slice >= 0) {
            // Releasing aim must not select the direction we were panning.
            left.carried = true;
            return right.carried ? -1 : right.slice;
        }
        return left.carried ? -1 : left.slice;
    }

    void carry() { left.carried = right.carried = true; }
} wheel_aim;

void close_wheel()
{
    // Do not release a just-posted sidebar click until game dispatch.
    // Suppress only the sticks still deflected when leaving the wheel.
    suppress_pan = suppress_aim = wheel.layer != Wheel::Closed;
    wheel = {};
    wheel_button = 0;
    pending_production = {};
    pending_open_until = 0;
    wheel_aim = {};
}

void show_categories(int tab)
{
    pending_production = {};
    wheel.layer = Wheel::Categories;
    wheel.tab = tab;
    wheel.page = wheel.slot = 0;
    wheel.anchor((int)g_cursor_x, (int)g_cursor_y, g_game_w, g_game_h);
    wheel_aim = {};
    pending_open_until = 0;
}

void refresh_wheel()
{
    if (!wheel.layer || wheel.layer == Wheel::Commands)
        return;
    for (int i = 0; i < 4; i++)
        wheel.available[i] = ra2_switch_tab_count(i);
    if (wheel.layer == Wheel::Items) {
        wheel.total = wheel.available[wheel.tab];
        if (!wheel.total)
            show_categories(wheel.tab);
        else {
            wheel.page = std::min(wheel.page, (wheel.total - 1) / 8);
            wheel.slot = std::min(wheel.slot, wheel.size() - 1);
        }
    }
    wheel.building = false;
    wheel.busy = wheel.held = wheel.ready = wheel.full = false;
    if (wheel.layer != Wheel::Items)
        return;
    if (wheel.tab < 2)
        construction.observe(wheel.tab);
    for (int i = 0; i < wheel.size(); ++i) {
        wheel.queued[i] = 0;
        auto &icon = wheel.icons[i];
        icon = {};
        int index = wheel.page * 8 + i;
        ra2_switch_sidebar(wheel.tab, index, 1, &icon.x, &icon.y);
        int id = ra2_switch_build_id(wheel.tab, index);
        if (id >= 0) {
            const auto &line = construction.lines[wheel.tab];
            wheel.queued[i] = line.count(id);
            if (i == wheel.slot) {
                wheel.building = true;
                wheel.busy = line.factory.phase != Phase::Idle || line.size;
                wheel.full = line.size == line.limit;
                wheel.ready = line.factory.id == id && line.factory.phase == Phase::Ready;
                wheel.held = line.factory.id == id && line.factory.phase == Phase::Held;
            }
        }
    }
}

bool open_items(int tab)
{
    if (!ra2_switch_open_tab(tab))
        return false;
    pending_production = {};
    wheel.layer = Wheel::Items;
    wheel.tab = last_tab[tab / 2] = tab;
    wheel.slot = wheel.page = 0;
    wheel_refresh = true;
    pending_open_until = 0;
    refresh_wheel();
    return true;
}

void choose_icon(int x, int y, bool shift, bool cancel)
{
    if (x <= 0 || y <= 0 || x >= g_game_w || y >= g_game_h)
        return;
    release_production();
    wheel_press_x = x;
    wheel_press_y = y;
    post_mouse_move(x, y);
    sidebar_shift = shift;
    if (shift)
        post_key(kVK_SHIFT, true);
    if (cancel) {
        post_rbutton(true, x, y);
        sidebar_cancel = true;
    } else {
        post_lbutton(true, x, y);
        sidebar_pressed = true;
    }
}

void place_ready()
{
    construction.observe(0);
    construction.observe(1);
    int tab = construction.ready();
    if (tab < 0 || !ra2_switch_place_ready(tab)) {
        feedback("NO BUILDING READY");
        return;
    }
    g_hud_placing = 1;
    notice = nullptr;
    if (g_cursor_x >= g_game_w - 168)
        move_pointer((int)tactical_center_x(), (int)tactical_center_y());
    else
        post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
}

void issue_command(int slot)
{
    switch (slot) {
    case ra2switch::Screen:
        ra2_switch_select_army(0);
        break;
    case ra2switch::Army:
        if (int count = ra2_switch_select_army(1)) {
            static char selected[32];
            snprintf(selected, sizeof selected, "ARMY  %d SELECTED", count);
            feedback(selected);
        } else {
            feedback("NO COMBAT UNITS");
        }
        break;
    case ra2switch::Base:
        if (!ra2_switch_cycle_base())
            tap_key('H');
        break;
    case ra2switch::Repair:
        tap_key('K');
        break;
    case ra2switch::Sell:
        tap_key('L');
        break;
    case ra2switch::Guard:
        tap_key('G');
        break;
    case ra2switch::Scatter:
        tap_key('X');
        break;
    case ra2switch::Slow:
        g_slowmo = !g_slowmo;
        ra2_switch_set_slowmo(g_slowmo);
        break;
    }
}

// Let the game's sidebar handle initial production, resume, placement
// and active-order cancellation. Only consume operations on waiting jobs.
enum class QueueAction { Native, Added, Removed, Full };
QueueAction edit_queue(int tab, int id, bool cancel)
{
    if (id < 0 || tab < 0 || tab > 1)
        return QueueAction::Native;
    construction.observe(tab);
    auto &line = construction.lines[tab];
    if (cancel)
        return line.remove_last(id) ? QueueAction::Removed : QueueAction::Native;
    if (line.factory.id == id && (line.factory.phase == Phase::Held || line.factory.phase == Phase::Ready))
        return QueueAction::Native;
    if (line.factory.phase == Phase::Idle && !line.size)
        return QueueAction::Native;
    return line.enqueue(id) ? QueueAction::Added : QueueAction::Full;
}

bool sidebar_queue_action(int x, int y, bool cancel)
{
    if (x < g_game_w - 168)
        return false;
    int tab = -1;
    int id = ra2_switch_build_at(x, y, &tab);
    QueueAction result = edit_queue(tab, id, cancel);
    if (result == QueueAction::Full)
        feedback("QUEUE FULL");
    return result != QueueAction::Native;
}

void confirm_item(u64 action, int index, Wheel::Icon icon)
{
    int id = ra2_switch_build_id(wheel.tab, index);
    bool cancel = action & HidNpadButton_ZL;
    auto result = edit_queue(wheel.tab, id, cancel);
    if (result == QueueAction::Native)
        choose_icon(icon.x, icon.y, (action & HidNpadButton_X) && wheel.tab >= 2 && !cancel, cancel);
    if (!cancel && result != QueueAction::Full)
        close_wheel();
    else
        refresh_wheel();
}

// A wheel lives only for the press that opened it. A new press can
// switch wheels, but the other shoulder can browse production tabs
// without taking ownership of the original hold.
void update_wheel_button(u64 down, u64 held)
{
    if (wheel_button && !(held & wheel_button))
        close_wheel();
    if (down & HidNpadButton_Minus) {
        wheel_button = HidNpadButton_Minus;
        wheel.release_hint = "RELEASE MINUS";
    } else if ((down & shoulders) && !(wheel_button & shoulders)) {
        wheel_button = (down & HidNpadButton_R) ? HidNpadButton_R : HidNpadButton_L;
        wheel.release_hint = wheel_button == HidNpadButton_L ? "RELEASE L" : "RELEASE R";
    }
}

// L and R focus their category pair. A or ZR enters the highlighted tab.
void wheel_input(u64 down, HidAnalogStickState lstick, HidAnalogStickState rstick, uint64_t now_ns)
{
    refresh_wheel();
    if (down & HidNpadButton_Minus) {
        if (wheel.layer == Wheel::Commands) {
            close_wheel();
            return;
        }
        show_categories(0);
        wheel.layer = Wheel::Commands;
        wheel.total = ra2switch::CommandCount;
        ra2_switch_commands(&wheel.commands);
        return;
    }
    if (down & (HidNpadButton_Y | HidNpadButton_StickR)) {
        close_wheel();
        return;
    }
    if (down & HidNpadButton_B) {
        if (wheel.layer == Wheel::Items)
            show_categories(wheel.tab);
        else
            close_wheel();
        refresh_wheel();
        return;
    }
    if (down & shoulders) {
        int group = (down & HidNpadButton_R) ? 1 : 0;
        bool same = wheel.layer && wheel.tab / 2 == group;
        int target = same ? wheel.tab : last_tab[group];
        if (same && wheel.layer == Wheel::Items)
            target ^= 1;
        if (!ra2_switch_tab_count(target) && ra2_switch_tab_count(target ^ 1))
            target ^= 1;
        if (!wheel.layer || wheel.layer == Wheel::Commands || (!same && wheel.layer == Wheel::Categories))
            show_categories(target);
        else if (!open_items(target))
            show_categories(target);
        refresh_wheel();
        return;
    }
    if (!wheel.layer)
        return;
    int axis = wheel_aim.read(lstick, rstick, wheel.size());
    int delta = !!(down & HidNpadButton_Right) - !!(down & HidNpadButton_Left);
    int page = !!(down & HidNpadButton_Down) - !!(down & HidNpadButton_Up);
    if (wheel.layer == Wheel::Categories || wheel.layer == Wheel::Commands)
        delta += page;
    else if (page && wheel.total > 8) {
        int pages = (wheel.total + 7) / 8;
        pending_production = {};
        wheel.page = (wheel.page + page + pages) % pages;
        wheel.slot = 0;
        wheel_refresh = true;
        refresh_wheel();
        return;
    }
    int &focus = wheel.layer == Wheel::Categories ? wheel.tab : wheel.slot;
    int previous = focus;
    if (delta) {
        focus = (focus + wheel.size() + delta) % wheel.size();
        wheel_aim.carry();
    } else if (axis >= 0)
        focus = axis;
    if (previous != focus) {
        pending_open_until = 0;
        refresh_wheel();
    }
    if (wheel.layer == Wheel::Commands) {
        if (down & select_buttons) {
            // The selection or a factory may have disappeared since the last frame.
            ra2_switch_commands(&wheel.commands);
            int slot = wheel.slot;
            if (!wheel.commands.enabled[slot])
                return;
            close_wheel();
            issue_command(slot);
        }
        return;
    }
    if (wheel.layer == Wheel::Categories) {
        if (down & select_buttons)
            pending_open_until = now_ns + 1500000000ULL;
        if (pending_open_until && now_ns <= pending_open_until && wheel.available[wheel.tab])
            open_items(wheel.tab);
        return;
    }
    const int index = wheel.page * 8 + wheel.slot;
    auto &pending = pending_production;
    if (down & (select_buttons | HidNpadButton_X | HidNpadButton_ZL))
        pending = {down,  now_ns + 250000000ULL, wheel.tab,
                   index, wheel.total,           ra2_switch_build_id(wheel.tab, index)};
    if (!pending.action)
        return;
    if (now_ns > pending.deadline || pending.tab != wheel.tab || pending.index != index ||
        pending.count != wheel.total || pending.building_id != ra2_switch_build_id(wheel.tab, index)) {
        pending = {};
        return;
    }
    auto icon = wheel.icons[wheel.slot];
    if (wheel_refresh || !icon.x || !icon.y)
        return;
    u64 action = pending.action;
    pending = {};
    confirm_item(action, index, icon);
}

// A mode change owns releases from the previous mode. A held button
// cannot become a fresh command in a dialog or on returning to the map.
void transition_to(ControlMode next, u64 held)
{
    if (next == control_mode)
        return;
    const bool was_menu = control_mode == ControlMode::Menu || control_mode == ControlMode::Pause;
    const bool menu = next == ControlMode::Menu || next == ControlMode::Pause;
    if (menu || was_menu) {
        finish_menu_click();
        release_production();
        finish_control_frame();
        post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        post_rbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        if (was_menu) {
            for (uint32_t key : {kVK_LEFT, kVK_RIGHT, kVK_UP, kVK_DOWN, kVK_RETURN})
                if (menu_keys[key]) {
                    post_key(key, false);
                    menu_keys[key] = false;
                }
        }
        selecting = false;
        close_wheel();
        g_r3_press_ns = g_last_r3_tap_ns = 0;
        if (next == ControlMode::Map && control_mode == ControlMode::Menu)
            move_pointer((int)tactical_center_x(), (int)tactical_center_y());
        blocked_buttons |= held & ~u64(HidNpadButton_Plus);
    }
    if (next == ControlMode::Placement) {
        if (selecting)
            post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        selecting = false;
    }
    if (control_mode == ControlMode::Placement) {
        if (placement_pressed)
            post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        if (placement_cancel)
            post_rbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        placement_pressed = placement_cancel = false;
    }
    if (next != ControlMode::Map && next != ControlMode::Drag) {
        order_held = stop_held = false;
        group_held = -1;
    }
    control_mode = next;
}

bool attack_aiming(uint64_t now)
{
    return order_held && now - order_start >= 300000000ULL;
}

void fire_attack_move(int cx, int cy)
{
    post_key(kVK_CONTROL, true);
    post_key(kVK_SHIFT, true);
    post_rbutton(true, cx, cy);
    post_rbutton(false, cx, cy);
    attack_modifiers = true;
}

struct StickMotion {
    float x, y;
};

StickMotion stick_motion(HidAnalogStickState stick)
{
    constexpr float deadzone = 0.16f;
    const float x = stick.x / 32767.f, y = -stick.y / 32767.f;
    const float radius2 = x * x + y * y;
    if (radius2 <= deadzone * deadzone)
        return {};
    // Curve speed once, preserving the angle even at very small tilts.
    const float radius = sqrtf(radius2);
    const float t = (std::min(radius, 1.f) - deadzone) / (1.f - deadzone);
    const float scale = (0.35f * t + 0.65f * t * t * t) / radius;
    return {x * scale, y * scale};
}

// Only ZR owns battlefield clicks and drags. A selects the army regardless
// of pointer position, including over a production icon.
void map_buttons(u64 down, u64 held, int cx, int cy, uint64_t now)
{
    if (selecting && !(held & HidNpadButton_ZR)) {
        post_lbutton(false, cx, cy);
        selecting = false;
        down &= ~u64(HidNpadButton_A);
    }
    if ((down & HidNpadButton_ZR) && !selecting) {
        order_held = stop_held = false;
        group_held = -1;
        release_production();
        if (sidebar_queue_action(cx, cy, false))
            return;
        drag_from_map = cx < g_game_w - 168;
        selecting = true;
        post_lbutton(true, cx, cy);
    }
    if (selecting)
        return;
    if (down & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_ZL | HidNpadButton_X | HidNpadButton_Y))
        group_held = -1;
    if (down & HidNpadButton_B) {
        if (order_held) {
            order_held = false;
            return;
        }
        stop_held = true;
        stop_start = now;
    }
    if (stop_held) {
        if (now - stop_start >= 300000000ULL) {
            tap_key('S');
            stop_held = false;
        } else if (!(held & HidNpadButton_B)) {
            ra2_switch_deselect_all();
            stop_held = false;
        }
        return;
    }
    if (down & HidNpadButton_ZL) {
        // Sidebar actions are right clicks even if the player holds ZL.
        if (cx >= g_game_w - 168) {
            if (sidebar_queue_action(cx, cy, true))
                return;
            post_rbutton(true, cx, cy);
            post_rbutton(false, cx, cy);
            return;
        }
        order_held = true;
        order_start = now;
    }
    if (order_held) {
        if (!(held & HidNpadButton_ZL)) {
            // A gesture started on the map must never right-click a sidebar icon.
            bool attack = attack_aiming(now);
            order_held = false;
            if (cx >= g_game_w - 168)
                return;
            if (attack)
                fire_attack_move(cx, cy);
            else {
                post_rbutton(true, cx, cy);
                post_rbutton(false, cx, cy);
            }
        }
        return;
    }
    if (down & HidNpadButton_A) {
        issue_command(ra2switch::Army);
        return;
    }
    if (down & HidNpadButton_Y) {
        place_ready();
        return;
    }
    if (down & HidNpadButton_X)
        tap_key('D');
    if (group_held < 0) {
        for (int i = 0; i < 4; i++)
            if (down & dpad[i]) {
                group_held = i;
                group_start = now;
                break;
            }
    }
    if (group_held >= 0) {
        if (now - group_start >= 450000000ULL) {
            static const char *saved[] = {"GROUP 1 SAVED", "GROUP 2 SAVED", "GROUP 3 SAVED", "GROUP 4 SAVED"};
            if (g_hud_sel_count > 0 && ra2_switch_group(group_held + 1, true)) {
                feedback(saved[group_held]);
            } else
                feedback("SELECT UNITS FIRST");
            group_held = -1;
        } else if (!(held & dpad[group_held])) {
            if (!ra2_switch_group(group_held + 1, false))
                feedback("GROUP EMPTY");
            group_held = -1;
        }
    }
}

void poll_controls(u64 kDown, u64 kUp, u64 kHeld, HidAnalogStickState lstick, HidAnalogStickState rstick)
{
    uint64_t now = armGetSystemTick();
    float dt = (float)armTicksToNs(now - g_last_pump_tick) * 1e-9f;
    g_last_pump_tick = now;
    if (dt > 0.05f)
        dt = 0.05f;

    auto [lx, ly] = stick_motion(lstick);
    auto [rx, ry] = stick_motion(rstick);

    const bool battlefield = battlefield_active();
    if (battlefield && g_hud_placing && wheel.layer)
        close_wheel();
    ControlMode next = !battlefield                     ? (g_in_play ? ControlMode::Pause : ControlMode::Menu)
                       : g_hud_placing                  ? ControlMode::Placement
                       : wheel.layer == Wheel::Commands ? ControlMode::Commands
                       : wheel.layer                    ? ControlMode::Production
                       : selecting                      ? ControlMode::Drag
                                                        : ControlMode::Map;
    transition_to(next, kHeld & ~kDown);
    kDown &= ~blocked_buttons;
    kUp &= ~blocked_buttons;
    blocked_buttons &= kHeld;
    kHeld &= ~blocked_buttons;
    int cx = (int)g_cursor_x;
    int cy = (int)g_cursor_y;
    if (kDown & HidNpadButton_Plus) {
        if (wheel.layer || g_hud_placing)
            g_l3_used = true;
        if (wheel.layer) {
            close_wheel();
            cx = (int)g_cursor_x;
            cy = (int)g_cursor_y;
        }
        kDown = HidNpadButton_Plus;
        order_held = stop_held = false;
        group_held = -1;
    }
    // Release before another control mode moves the cursor or takes over A.
    if (selecting && (!battlefield || (kDown & (wheel_buttons | HidNpadButton_Plus)))) {
        post_lbutton(false, cx, cy);
        selecting = false;
    }

    if (menu_release_pending && (battlefield || armTicksToNs(now - menu_press_tick) >= 50000000))
        finish_menu_click();
    if (!battlefield) {
        // ---- Menu controls ----
        if (!g_in_play && g_slowmo) {
            g_slowmo = false;
            ra2_switch_set_slowmo(0);
        }

        const bool use_left = lx * lx + ly * ly > rx * rx + ry * ry;
        float cur_dx = use_left ? lx : rx;
        float cur_dy = use_left ? ly : ry;
        if (cur_dx != 0.0f || cur_dy != 0.0f) {
            float cursor_speed = 650.0f;
            g_cursor_x = std::clamp(g_cursor_x + cur_dx * cursor_speed * dt, 0.0f, (float)(g_game_w - 1));
            g_cursor_y = std::clamp(g_cursor_y + cur_dy * cursor_speed * dt, 0.0f, (float)(g_game_h - 1));
            if (!g_show_cursor_overlay || cx != (int)g_cursor_x || cy != (int)g_cursor_y) {
                menu_cursor_dirty = true;
                menu_motion_pending = true;
            }
            g_show_cursor_overlay = true;
            cx = (int)g_cursor_x;
            cy = (int)g_cursor_y;
        }
        if ((kDown & select_buttons) && !(kHeld & select_buttons & ~kDown))
            menu_click(true, cx, cy);
        if ((kUp & select_buttons) && !(kHeld & select_buttons))
            menu_click(false, cx, cy);
        if (kDown & (HidNpadButton_B | HidNpadButton_ZL))
            post_rbutton(true, cx, cy);
        if ((kUp & (HidNpadButton_B | HidNpadButton_ZL)) && !(kHeld & (HidNpadButton_B | HidNpadButton_ZL))) {
            post_rbutton(false, cx, cy);
        }
        auto menu_key = [&](u64 button, uint32_t key) {
            if (kDown & button) {
                post_key(key, true);
                menu_keys[key] = true;
            }
            if ((kUp & button) && menu_keys[key]) {
                post_key(key, false);
                menu_keys[key] = false;
            }
        };
        menu_key(HidNpadButton_Left, kVK_LEFT);
        menu_key(HidNpadButton_Right, kVK_RIGHT);
        menu_key(HidNpadButton_Up, kVK_UP);
        menu_key(HidNpadButton_Down, kVK_DOWN);
        menu_key(HidNpadButton_Minus, kVK_RETURN);
    } else {
        // ---- Handheld-first Console-RTS Controls ----
        uint64_t now_ns = armTicksToNs(now);

        const bool opening = !g_hud_placing && (kDown & wheel_buttons);
        bool l3_held = (kHeld & HidNpadButton_StickL) != 0;
        if (kDown & HidNpadButton_StickL)
            g_l3_used = false;
        if (wheel.layer || opening || (l3_held && (kDown & HidNpadButton_StickR)))
            g_l3_used = true;
        // Zoom with the opposite thumb. L3 + D-pad would require two left thumbs.
        if (l3_held && !wheel.layer && !opening && (kDown & (HidNpadButton_X | HidNpadButton_Y))) {
            double current = zoom_request.target ? zoom_request.target : ra2_native_zoom();
            double next = graphics.zoom.step(current, (kDown & HidNpadButton_X) != 0);
            zoom_request = {next, cx - map_view.full.x, cy - map_view.full.y};
            g_l3_used = true;
            kDown &= ~(HidNpadButton_X | HidNpadButton_Y);
        }
        if ((kUp & HidNpadButton_StickL) && !g_l3_used)
            tap_key(kVK_SPACE);
        if (!wheel.layer && !opening) {
            if (lx == 0 && ly == 0)
                suppress_pan = false;
            if (rx == 0 && ry == 0)
                suppress_aim = false;
            if (suppress_pan)
                lx = ly = 0;
            if (suppress_aim)
                rx = ry = 0;
        }

        // Preserve fractional pan at high poll rates.
        static float pan_x = 0, pan_y = 0;
        if (!wheel.layer && !opening && (lx != 0.0f || ly != 0.0f)) {
            if (l3_held)
                g_l3_used = true;
            float pan_speed = (l3_held ? 1800.0f : 900.0f) * map_view.scale();
            pan_x += lx * pan_speed * dt;
            pan_y += ly * pan_speed * dt;
            int pdx = (int)pan_x, pdy = (int)pan_y;
            pan_x -= pdx;
            pan_y -= pdy;
            if (pdx != 0 || pdy != 0) {
                ra2_native_scroll_map(cx, cy, pdx, pdy);
            }
        }

        // Count completed, stationary clicks so repeated precision aiming
        // cannot toggle center lock. Precision itself starts on press.
        if (l3_held || selecting || g_hud_placing || wheel.layer || opening || suppress_aim || rx || ry) {
            g_r3_press_ns = g_last_r3_tap_ns = 0;
        } else if (kDown & HidNpadButton_StickR) {
            g_r3_press_ns = now_ns;
        } else if ((kUp & HidNpadButton_StickR) && g_r3_press_ns) {
            if (now_ns - g_r3_press_ns >= 300000000ull) {
                g_last_r3_tap_ns = 0;
            } else if (g_last_r3_tap_ns && now_ns - g_last_r3_tap_ns < 350000000ull) {
                g_center_reticle = !g_center_reticle;
                g_reticle_off_x = 0.0f;
                g_reticle_off_y = 0.0f;
                if (g_center_reticle) {
                    g_cursor_x = tactical_center_x();
                    g_cursor_y = tactical_center_y();
                    post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
                }
                g_last_r3_tap_ns = 0;
                fprintf(stderr, "host_switch: reticle = %s\n",
                        g_center_reticle ? "center-locked" : "free-cursor");
            } else {
                g_last_r3_tap_ns = now_ns;
            }
            g_r3_press_ns = 0;
        }

        if (wheel.layer || opening) {
            order_held = stop_held = false;
            group_held = -1;
            // Handle release inside the wheel branch. A simultaneous A/ZR
            // cannot confirm the old choice, select the army or start a drag.
            update_wheel_button(kDown, kHeld);
            auto previous = wheel.layer;
            int previous_tab = wheel.tab, previous_page = wheel.page;
            if (wheel.layer || opening)
                wheel_input(kDown, lstick, rstick, now_ns);
            if (wheel.layer && (previous != wheel.layer || previous_page != wheel.page ||
                                (previous_tab != wheel.tab && wheel.layer == Wheel::Items))) {
                wheel_aim.read(lstick, rstick, wheel.size());
                wheel_aim.carry();
            }
            if (!wheel.layer) {
                suppress_pan = lx != 0 || ly != 0;
                suppress_aim = rx != 0 || ry != 0;
            }
        } else {
            if (g_center_reticle && !selecting) {
                const int old_x = cx, old_y = cy;
                // Center-locked reticle with Right Stick micro-aim offset (up to +-130px) + magnetic
                // object snap
                const float max_off = 130.0f;
                float target_ox = rx * max_off;
                float target_oy = ry * max_off;
                float lerp_k = std::min(1.0f, dt * 16.0f);
                g_reticle_off_x += (target_ox - g_reticle_off_x) * lerp_k;
                g_reticle_off_y += (target_oy - g_reticle_off_y) * lerp_k;

                float raw_x = tactical_center_x() + g_reticle_off_x;
                float raw_y = tactical_center_y() + g_reticle_off_y;

                // Soft magnetic snap toward nearest selectable unit/building within 26 px (disabled
                // during placement)
                int snap_x = 0, snap_y = 0, aim_x = int(raw_x), aim_y = int(raw_y);
                map_view.to_game(aim_x, aim_y);
                if (!g_hud_placing &&
                    ra2_switch_nearest_object(aim_x, aim_y, int(26 * map_view.scale()), &snap_x, &snap_y)) {
                    map_view.to_screen(snap_x, snap_y);
                    raw_x = raw_x * 0.45f + (float)snap_x * 0.55f;
                    raw_y = raw_y * 0.45f + (float)snap_y * 0.55f;
                }
                g_cursor_x = std::clamp(raw_x, 0.0f, (float)(g_game_w - 170));
                g_cursor_y = std::clamp(raw_y, 0.0f, (float)(g_game_h - 1));
                g_show_cursor_overlay = true;
                cx = (int)g_cursor_x;
                cy = (int)g_cursor_y;
                if (cx != old_x || cy != old_y)
                    post_mouse_move(cx, cy);
            } else {
                // Free pointer. Hold R3 for precision.
                if (rx != 0.0f || ry != 0.0f) {
                    bool precision = (kHeld & HidNpadButton_StickR) != 0;
                    float cursor_speed = precision ? 290.0f : 650.0f;
                    // No magnetic acceleration: the same stick input has
                    // the same travel over units, terrain and building sites.
                    int limit = g_game_w - ((selecting && drag_from_map) ? 169 : 1);
                    g_cursor_x = std::clamp(g_cursor_x + rx * cursor_speed * dt, 0.0f, (float)limit);
                    g_cursor_y = std::clamp(g_cursor_y + ry * cursor_speed * dt, 0.0f, (float)(g_game_h - 1));
                    g_show_cursor_overlay = true;
                    if (cx != (int)g_cursor_x || cy != (int)g_cursor_y)
                        post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
                    cx = (int)g_cursor_x;
                    cy = (int)g_cursor_y;
                }
            }

            if (g_hud_placing) {
                constexpr u64 cancel_buttons = HidNpadButton_B | HidNpadButton_ZL;
                if (kDown & cancel_buttons) {
                    post_lbutton(false, cx, cy);
                    placement_pressed = false;
                    post_rbutton(true, cx, cy);
                    placement_cancel = true;
                } else if (!placement_cancel && (kDown & select_buttons)) {
                    post_lbutton(true, cx, cy);
                    placement_pressed = true;
                }
                if (placement_pressed && !(kHeld & select_buttons)) {
                    post_lbutton(false, cx, cy);
                    placement_pressed = false;
                }
                if (placement_cancel && !(kHeld & cancel_buttons)) {
                    post_rbutton(false, cx, cy);
                    placement_cancel = false;
                }
            } else {
                map_buttons(kDown, kHeld, cx, cy, now_ns);
            }
        }
    }

    // Global Plus hotkey (Esc / Options menu)
    if (kDown & HidNpadButton_Plus)
        post_key(kVK_ESCAPE, true);
    if (kUp & HidNpadButton_Plus)
        post_key(kVK_ESCAPE, false);

    // L3 + R3 toggles Enhanced and Original for this session.
    if ((kHeld & HidNpadButton_StickL) && (kDown & HidNpadButton_StickR)) {
        graphics.cycle();
        if (battlefield)
            feedback(graphics.current == graphics.presets[0] ? "ENHANCED" : "ORIGINAL");
        menu_cursor_dirty = true;
    }

    if (!battlefield) {
        // Stick samples accumulate continuously. Deliver only the latest
        // position to the dialog, leaving time for paint and movie timers.
        if (menu_motion_pending && !menu_release_pending &&
            armTicksToNs(now - last_motion_tick) >= menu_frame_ns) {
            post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
            last_motion_tick = now;
            menu_motion_pending = false;
        }
        pump_menu_frame();
    } else {
        menu_cursor_dirty = menu_motion_pending = false;
    }
}

void set_dialog_box(int width, int height)
{
    static float saved_x, saved_y;
    static int saved_w, saved_h;
    if (width > 0 && height > 0) {
        if (!g_dialog_w) {
            if (wheel.layer)
                close_wheel();
            post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
            post_rbutton(false, (int)g_cursor_x, (int)g_cursor_y);
            saved_x = g_cursor_x;
            saved_y = g_cursor_y;
            saved_w = g_game_w;
            saved_h = g_game_h;
        }
        g_game_w = g_dialog_w = width;
        g_game_h = g_dialog_h = height;
        g_cursor_x = width * 0.5f;
        g_cursor_y = height * 0.5f;
        g_show_cursor_overlay = true;
        menu_motion_pending = true;
    } else if (g_dialog_w) {
        finish_menu_click();
        post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        post_rbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        g_dialog_w = g_dialog_h = 0;
        g_game_w = saved_w;
        g_game_h = saved_h;
        g_cursor_x = saved_x;
        g_cursor_y = saved_y;
        menu_motion_pending = false;
        post_mouse_move((int)saved_x, (int)saved_y);
    }
}
