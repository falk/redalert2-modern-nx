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
    return g_in_play && !g_dialog_w && !g_dialog_screen && !ra2port_menu_shown() && !ra2port::movie_playing();
}

bool cursor_overlay_visible()
{
    return g_show_cursor_overlay && !ra2port::movie_playing();
}

bool g_center_reticle = true;
float g_reticle_off_x = 0.0f;
float g_reticle_off_y = 0.0f;

using Wheel = ra2switch::ProductionWheel;
Wheel wheel;
int last_tab = 0;
int wheel_press_x = 0, wheel_press_y = 0;
bool wheel_refresh = false;
// A second tap can arrive before the first frame of a new tab or page.
struct PendingProduction {
    uint64_t action = 0, deadline = 0;
    int tab = 0, index = 0, count = 0, building_id = -1;
} pending_production;
uint64_t pending_open_until = 0;
constexpr u64 select_buttons = HidNpadButton_A | HidNpadButton_ZR;
constexpr u64 order_buttons = HidNpadButton_X | HidNpadButton_ZL;
constexpr u64 wheel_buttons = HidNpadButton_R | HidNpadButton_Minus;
u64 wheel_button = 0;
u64 select_button = 0;
constexpr u64 dpad[] = {HidNpadButton_Up, HidNpadButton_Right, HidNpadButton_Down, HidNpadButton_Left};
constexpr u64 group_buttons = dpad[0] | dpad[1] | dpad[2] | dpad[3];
bool selecting = false;
bool select_shift = false;
bool l_modifier_held = false;
bool precision_held = false;
bool stop_held = false;
uint64_t stop_start = 0;
uint64_t last_army_tap_ns = 0;
int group_held = -1;
uint64_t group_start = 0;
constexpr uint64_t group_save_ns = 350000000ULL;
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
// Unlike the native targeting modes, Force Fire belongs to the controller
// until a shot is confirmed. No engine modifiers are held while aiming.
bool force_fire_target = false;

bool targeting()
{
    return force_fire_target || g_hud_placing;
}

const char *battlefield_prompt(uint64_t now_ns, int ready_tab)
{
    if (force_fire_target)
        return "A/ZR FORCE FIRE  B/ZL CANCEL";
    if (g_hud_placing == ra2switch::TargetSell)
        return "A/ZR SELL  B/ZL CANCEL";
    if (g_hud_placing == ra2switch::TargetRepair)
        return "A/ZR REPAIR  B/ZL CANCEL";
    if (g_hud_placing)
        return "A/ZR CONFIRM  B/ZL CANCEL";
    if (notice && now_ns < notice_until)
        return notice;
    if (l_modifier_held)
        return "A SCREEN  ZR ADD  X/ZL ATK MOVE  Y BASE";
    if (ready_tab >= 0)
        return ready_tab ? "Y PLACE DEFENSE" : "Y PLACE STRUCTURE";
    return nullptr;
}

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

// Use the original screen rectangle even at fractional zoom. Before the
// first map callback, reserve the standard sidebar and command bar.
ra2switch::MapView::Rect tactical_rect()
{
    if (map_view.full.w > 0 && map_view.full.h > 0)
        return map_view.full;
    return {0, 0, float(g_game_w - 168), float(g_game_h - 32)};
}

float tactical_center_x()
{
    auto rect = tactical_rect();
    return rect.x + rect.w * .5f;
}

float tactical_center_y()
{
    auto rect = tactical_rect();
    return rect.y + rect.h * .5f;
}

bool menu_keys[256]{};
enum class ControlMode { Menu, Pause, Map, Drag, Production, Placement, Commands };
ControlMode control_mode = ControlMode::Menu;
u64 blocked_buttons = 0;
bool sidebar_shift = false;
bool sidebar_pressed = false;
bool sidebar_cancel = false;
bool attack_modifiers = false;
bool force_fire_ctrl = false;
bool drag_from_map = false;

// Both engines read live modifiers during dispatch. Keep an additive
// selection's Shift and an attack-move's Ctrl+Shift on separate frames.
bool selection_pending = false;
struct MapOrder {
    int x = -1, y = -1;
    bool attack_move = false;
    void post() const;
} after_selection;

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

// Both engines query live modifier state while handling the queued mouse-up.
// Retain the modifier through dispatch, but never lend it to a new gesture.
void release_map_modifiers()
{
    if (attack_modifiers || select_shift)
        post_key(kVK_SHIFT, false);
    if (attack_modifiers || force_fire_ctrl)
        post_key(kVK_CONTROL, false);
    attack_modifiers = force_fire_ctrl = select_shift = false;
}

void finish_control_frame()
{
    release_production();
    if (!selecting) {
        release_map_modifiers();
        selection_pending = false;
        if (after_selection.x >= 0 && battlefield_active() && !targeting() && !wheel.layer)
            after_selection.post();
        after_selection = {};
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
    wheel.building = wheel.can_hold = false;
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
                wheel.can_hold = line.factory.id == id && line.factory.phase == Phase::Building;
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
    const bool was_closed = wheel.layer == Wheel::Closed;
    wheel.layer = Wheel::Items;
    wheel.tab = last_tab = tab;
    wheel.slot = wheel.page = 0;
    if (was_closed) {
        wheel.anchor((int)g_cursor_x, (int)g_cursor_y, g_game_w, g_game_h);
        wheel_aim = {};
    }
    wheel_refresh = true;
    pending_open_until = 0;
    refresh_wheel();
    return true;
}

int find_available_tab(int start, int step)
{
    for (int i = 0; i < 4; ++i) {
        int tab = (start + i * step + 4) % 4;
        if (ra2_switch_tab_count(tab) > 0)
            return tab;
    }
    return -1;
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

void place_ready_building()
{
    construction.observe(0);
    construction.observe(1);
    int tab = construction.ready();
    if (tab < 0) {
        feedback("NO BUILDING READY");
        return;
    }
    if (!ra2_switch_place_ready(tab)) {
        feedback("CANNOT PLACE NOW");
        return;
    }
    g_hud_placing = ra2switch::TargetPlacement;
    notice = nullptr;
    if (!tactical_rect().contains(int(g_cursor_x), int(g_cursor_y)))
        move_pointer((int)tactical_center_x(), (int)tactical_center_y());
    else
        post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
}

void issue_command(int slot)
{
    switch (slot) {
    case ra2switch::Screen:
        if (int count = ra2_switch_select_army(0)) {
            static char selected[32];
            snprintf(selected, sizeof selected, "SCREEN  %d SELECTED", count);
            feedback(selected);
        } else {
            feedback("NO UNITS IN VIEW");
        }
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
    case ra2switch::ForceFire:
        force_fire_target = true;
        if (!tactical_rect().contains(int(g_cursor_x), int(g_cursor_y)))
            move_pointer(int(tactical_center_x()), int(tactical_center_y()));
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
        feedback(g_slowmo ? "SLOW MOTION ON" : "NORMAL SPEED");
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
    bool placing_ready = !cancel && wheel.ready;
    auto result = edit_queue(wheel.tab, id, cancel);
    if (result == QueueAction::Native)
        choose_icon(icon.x, icon.y, (action & HidNpadButton_X) && wheel.tab >= 2 && !cancel, cancel);
    if (placing_ready)
        close_wheel();
    else
        refresh_wheel();
}

// Both wheels are hold-to-open: hold R for the 4-tab production wheel,
// hold Minus for the command wheel. Releasing the opener closes the wheel.
void update_wheel_button(u64 down, u64 held)
{
    if (wheel_button && !(held & wheel_button))
        close_wheel();
    if (down & HidNpadButton_Minus) {
        wheel_button = HidNpadButton_Minus;
        wheel.release_hint = "RELEASE MINUS";
    } else if ((down & HidNpadButton_R) && wheel_button != HidNpadButton_R) {
        wheel_button = HidNpadButton_R;
        wheel.release_hint = "RELEASE R";
    }
}

// Hold R opens directly into the last active production tab across all 4 columns
// (Base, Defense, Infantry, Vehicles). While holding R, tap L to cycle forward
// through available tabs, Y to cycle backward, or B to open the 4-tab overview.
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
    if (down & HidNpadButton_StickR) {
        close_wheel();
        return;
    }
    if (down & HidNpadButton_R) {
        int target = find_available_tab(last_tab, 1);
        if (target < 0 || !open_items(target))
            show_categories(last_tab);
        refresh_wheel();
        return;
    }
    if ((down & (HidNpadButton_L | HidNpadButton_Y)) &&
        (wheel.layer == Wheel::Items || wheel.layer == Wheel::Categories)) {
        // Cycle from the highlighted category, including in the overview.
        // If this is the only tab, keep its current page and selection.
        const int step = (down & HidNpadButton_L) ? 1 : -1;
        const int target = find_available_tab((wheel.tab + step + 4) % 4, step);
        if (target >= 0 && (wheel.layer == Wheel::Categories || target != wheel.tab))
            open_items(target);
        return;
    }
    if (down & HidNpadButton_Y) {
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
    u64 action = down & (select_buttons | HidNpadButton_ZL);
    if (wheel.tab >= 2)
        action |= down & HidNpadButton_X;
    if (action)
        pending = {action, now_ns + 250000000ULL, wheel.tab, index, wheel.total,
                   ra2_switch_build_id(wheel.tab, index)};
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
    action = pending.action;
    pending = {};
    confirm_item(action, index, icon);
}

void release_selection(int cx, int cy)
{
    if (selecting) {
        post_lbutton(false, cx, cy);
        selection_pending = drag_from_map;
        selecting = false;
        select_button = 0;
    }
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
        force_fire_target = false;
        finish_menu_click();
        release_selection((int)g_cursor_x, (int)g_cursor_y);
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
        close_wheel();
        g_r3_press_ns = g_last_r3_tap_ns = 0;
        if (next == ControlMode::Map && control_mode == ControlMode::Menu)
            move_pointer((int)tactical_center_x(), (int)tactical_center_y());
        blocked_buttons |= held & ~u64(HidNpadButton_Plus);
    }
    if (next == ControlMode::Placement) {
        release_selection((int)g_cursor_x, (int)g_cursor_y);
    }
    if (control_mode == ControlMode::Placement)
        placement_pressed = placement_cancel = false;
    if (next != ControlMode::Map && next != ControlMode::Drag) {
        stop_held = false;
        l_modifier_held = false;
        group_held = -1;
        last_army_tap_ns = 0;
    }
    control_mode = next;
}

struct StickMotion {
    float x, y;
};

// A held micro-aim is a position, not a request to start moving at
// 650 px/s. Start the box on a fresh tilt or a deliberate turn (>20°).
StickMotion aim_on_press{};
bool carrying_aim(float x, float y)
{
    const auto [ax, ay] = aim_on_press;
    float dot = ax * x + ay * y;
    if (dot > 0 && fabsf(ax * y - ay * x) < .364f * dot)
        return true;
    aim_on_press = {};
    return false;
}

StickMotion stick_motion(HidAnalogStickState stick)
{
    // Joy-Con sticks have short physical throw, slight center drift, and often
    // saturate around 92% on diagonals. Use a 20% radial deadzone, 92% outer
    // saturation, and a gentle low-end curve for fine micro-aiming.
    constexpr float deadzone = 0.20f;
    constexpr float outer = 0.92f;
    const float x = stick.x / 32767.f, y = -stick.y / 32767.f;
    const float radius2 = x * x + y * y;
    if (radius2 <= deadzone * deadzone)
        return {};
    // Curve speed once, preserving the angle even at very small tilts.
    const float radius = sqrtf(radius2);
    const float t = std::min((radius - deadzone) / (outer - deadzone), 1.f);
    const float scale = (0.20f * t + 0.80f * t * t * t) / radius;
    return {x * scale, y * scale};
}

// At zoom the engine's view includes a margin of partially visible cells.
// Never turn a target in that margin into a click on the HUD.
bool snap_target(int cx, int cy, int radius, bool enemies_only, int &sx, int &sy)
{
    const auto rect = tactical_rect();
    if (!rect.contains(cx, cy))
        return false;
    map_view.to_game(cx, cy);
    int r = std::max(1, int(radius * map_view.scale()));
    auto nearest = enemies_only ? ra2_switch_nearest_enemy : ra2_switch_nearest_object;
    if (!nearest(cx, cy, r, &sx, &sy) || !map_view.shows_game_pixel(sx, sy))
        return false;
    map_view.to_screen(sx, sy);
    return rect.contains(sx, sy);
}

// Use the same search for the HUD preview and the actual ZL order.
bool assisted_target(int &sx, int &sy)
{
    return g_hud_sel_count > 0 && !precision_held && !l_modifier_held && !selecting &&
           !targeting() && !wheel.layer &&
           snap_target(int(g_cursor_x), int(g_cursor_y), 32, true, sx, sy);
}

void right_click_at(int x, int y)
{
    int cx = int(g_cursor_x), cy = int(g_cursor_y);
    if (x != cx || y != cy)
        post_mouse_move(x, y);
    post_rbutton(true, x, y);
    post_rbutton(false, x, y);
    if (x != cx || y != cy)
        post_mouse_move(cx, cy);
}

void MapOrder::post() const
{
    if (attack_move) {
        post_key(kVK_CONTROL, true);
        post_key(kVK_SHIFT, true);
        attack_modifiers = true;
    }
    right_click_at(x, y);
}

void placement_buttons(u64 down, u64 held, int cx, int cy)
{
    // Both engines commit on left release, even for sales and superweapons.
    // Arm the click locally so a cancel or pause can still discard it.
    constexpr u64 cancel_buttons = HidNpadButton_B | HidNpadButton_ZL;
    if (down & (cancel_buttons | HidNpadButton_Plus)) {
        placement_pressed = false;
        if (force_fire_target) {
            force_fire_target = false;
            return;
        }
        if (!placement_cancel && (down & cancel_buttons)) {
            placement_cancel = true;
            right_click_at(int(tactical_center_x()), int(tactical_center_y()));
        }
    }
    if (!(held & cancel_buttons))
        placement_cancel = false;
    if (!placement_cancel && (down & select_buttons))
        placement_pressed = tactical_rect().contains(cx, cy);
    if (placement_pressed && !(held & select_buttons)) {
        placement_pressed = false;
        if (tactical_rect().contains(cx, cy)) {
            if (force_fire_target) {
                force_fire_target = false;
                ra2switch::Commands live;
                ra2_switch_commands(&live);
                if (!live.enabled[ra2switch::ForceFire]) {
                    feedback("FORCE FIRE UNAVAILABLE");
                    return;
                }
                post_key(kVK_CONTROL, true);
                force_fire_ctrl = true;
            }
            post_lbutton(true, cx, cy);
            post_lbutton(false, cx, cy);
        }
    }
}

void map_buttons(u64 down, u64 held, int cx, int cy, uint64_t now, StickMotion aim)
{
    const bool l_mod = (held & HidNpadButton_L) != 0;
    l_modifier_held = l_mod && !selecting;
    if (selecting && !(held & select_button)) {
        release_selection(cx, cy);
        down &= ~select_buttons;
    }
    const u64 select_down = (down & HidNpadButton_ZR) ? u64(HidNpadButton_ZR)
                            : (!l_mod && (down & HidNpadButton_A)) ? u64(HidNpadButton_A)
                                                                   : u64(0);
    if (select_down && !selecting) {
        stop_held = false;
        group_held = -1;
        release_production();
        if (sidebar_queue_action(cx, cy, false))
            return;
        drag_from_map = tactical_rect().contains(cx, cy);
        aim_on_press = g_center_reticle ? aim : StickMotion{};
        selecting = true;
        select_button = select_down;
        l_modifier_held = false;
        if (l_mod && drag_from_map) {
            post_key(kVK_SHIFT, true);
            select_shift = true;
        }
        post_lbutton(true, cx, cy);
    }
    if (selecting)
        return;
    // A quick group tap can end in the same sample as the next order.
    // Recall before posting the click, preserving the hold-to-save threshold.
    if (group_held >= 0 && !(held & dpad[group_held]) && now - group_start < group_save_ns) {
        const int group = group_held + 1;
        group_held = -1;
        if (!ra2_switch_group(group, false)) {
            feedback("GROUP EMPTY");
            down &= ~order_buttons;
        }
    }
    if (down & (HidNpadButton_A | HidNpadButton_B | HidNpadButton_ZL | HidNpadButton_X | HidNpadButton_Y))
        group_held = -1;
    if (down & HidNpadButton_B) {
        if (l_mod) {
            tap_key('S');
            feedback("STOP");
            return;
        }
        stop_held = true;
        stop_start = now;
    }
    if (stop_held) {
        if (now - stop_start >= 250000000ULL) {
            tap_key('S');
            feedback("STOP");
            stop_held = false;
        } else if (!(held & HidNpadButton_B)) {
            ra2_switch_deselect_all();
            stop_held = false;
        }
        return;
    }
    if ((down & HidNpadButton_ZL) || (l_mod && (down & HidNpadButton_X))) {
        if (!tactical_rect().contains(cx, cy)) {
            if ((down & HidNpadButton_ZL) && !sidebar_queue_action(cx, cy, true))
                right_click_at(cx, cy);
        } else {
            int sx, sy;
            bool snap = !l_mod && assisted_target(sx, sy);
            MapOrder order{snap ? sx : cx, snap ? sy : cy, l_mod};
            if (selection_pending && (select_shift || order.attack_move))
                after_selection = order;
            else
                order.post();
        }
        return;
    }
    if (down & HidNpadButton_X) {
        tap_key('D');
        return;
    }
    if (l_mod && (down & HidNpadButton_A)) {
        if (last_army_tap_ns && now - last_army_tap_ns < 350000000ULL) {
            last_army_tap_ns = 0;
            issue_command(ra2switch::Army);
        } else {
            last_army_tap_ns = now;
            issue_command(ra2switch::Screen);
        }
        return;
    }
    if (down & HidNpadButton_Y) {
        if (l_mod) {
            if (!ra2_switch_cycle_base())
                tap_key('H');
        } else {
            place_ready_building();
        }
        return;
    }
    if (group_held < 0) {
        for (int i = 0; i < 4; i++)
            if (down & dpad[i]) {
                group_held = i;
                group_start = now;
                break;
            }
    }
    if (group_held >= 0 && now - group_start >= group_save_ns) {
        static const char *saved[] = {"GROUP 1 SAVED", "GROUP 2 SAVED", "GROUP 3 SAVED", "GROUP 4 SAVED"};
        if (g_hud_sel_count > 0 && ra2_switch_group(group_held + 1, true))
            feedback(saved[group_held]);
        else
            feedback("SELECT UNITS FIRST");
        group_held = -1;
    }
}

void pan_map(float dx, float dy, float distance)
{
    // Preserve fractional travel across fast polls and zoom levels.
    static float pan_x = 0, pan_y = 0;
    pan_x += dx * distance * map_view.scale();
    pan_y += dy * distance * map_view.scale();
    int px = int(pan_x), py = int(pan_y);
    pan_x -= px;
    pan_y -= py;
    if (px || py)
        ra2_native_scroll_map(int(g_cursor_x), int(g_cursor_y), px, py);
}

void aim_pointer(StickMotion aim, float dt, bool precision, bool panning)
{
    const auto rect = tactical_rect();
    const int old_x = int(g_cursor_x), old_y = int(g_cursor_y);
    auto [rx, ry] = aim;
    if (g_center_reticle && !selecting) {
        constexpr float reach = 130.f;
        float blend = std::min(1.f, dt * 16.f);
        g_reticle_off_x += (rx * reach - g_reticle_off_x) * blend;
        g_reticle_off_y += (ry * reach - g_reticle_off_y) * blend;
        float x = tactical_center_x() + g_reticle_off_x;
        float y = tactical_center_y() + g_reticle_off_y;
        if (!precision && !targeting()) {
            int sx, sy;
            if ((g_hud_sel_count && snap_target(int(x), int(y), 36, true, sx, sy)) ||
                snap_target(int(x), int(y), 36, false, sx, sy)) {
                float pull = std::hypot(sx - x, sy - y) <= 24.f ? 1.f : .65f;
                x += (sx - x) * pull;
                y += (sy - y) * pull;
            }
        }
        g_cursor_x = std::clamp(x, rect.x, rect.x + rect.w - 1);
        g_cursor_y = std::clamp(y, rect.y, rect.y + rect.h - 1);
    } else {
        if (selecting && carrying_aim(rx, ry))
            return;
        if (!rx && !ry)
            return;
        const bool drag = selecting && drag_from_map;
        const auto bounds = drag ? rect : ra2switch::MapView::Rect{0, 0, float(g_game_w), float(g_game_h)};
        float right = bounds.x + bounds.w - 1, bottom = bounds.y + bounds.h - 1;
        float distance = (precision ? 290.f : 650.f) * dt;
        g_cursor_x = std::clamp(g_cursor_x + rx * distance, bounds.x, right);
        g_cursor_y = std::clamp(g_cursor_y + ry * distance, bounds.y, bottom);
        // Keep both ends of a box on the map, including at the command bar.
        if (drag && !panning) {
            auto edge = [](float pos, float low, float high, float tilt) {
                return (pos <= low + 1 && tilt < 0) || (pos >= high - 1 && tilt > 0) ? tilt : 0.f;
            };
            float ex = edge(g_cursor_x, bounds.x, right, rx);
            float ey = edge(g_cursor_y, bounds.y, bottom, ry);
            if (ex || ey)
                pan_map(ex, ey, 700.f * dt);
        }
    }
    g_show_cursor_overlay = true;
    if (old_x != int(g_cursor_x) || old_y != int(g_cursor_y))
        post_mouse_move(int(g_cursor_x), int(g_cursor_y));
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
    const bool sticks_centered = !lx && !ly && !rx && !ry;

    const bool battlefield = battlefield_active();
    if (battlefield && targeting() && wheel.layer)
        close_wheel();
    ControlMode next = !battlefield                     ? (g_in_play ? ControlMode::Pause : ControlMode::Menu)
                       : targeting()                    ? ControlMode::Placement
                       : wheel.layer == Wheel::Commands ? ControlMode::Commands
                       : wheel.layer                    ? ControlMode::Production
                       : selecting                      ? ControlMode::Drag
                                                        : ControlMode::Map;
    transition_to(next, kHeld & ~kDown);
    kDown &= ~blocked_buttons;
    kUp &= ~blocked_buttons;
    blocked_buttons &= kHeld;
    kHeld &= ~blocked_buttons;
    precision_held = (kHeld & HidNpadButton_StickR) != 0;
    constexpr u64 actions = select_buttons | order_buttons | HidNpadButton_B | HidNpadButton_Y |
                            wheel_buttons | group_buttons | HidNpadButton_Plus;
    if (kDown & actions)
        after_selection = {};
    const bool follows_selection = select_shift && ((kDown & HidNpadButton_ZL) ||
                                                     ((kHeld & HidNpadButton_L) && (kDown & HidNpadButton_X)));
    if (!selecting && !follows_selection && (kDown & actions))
        release_map_modifiers();
    // Only consecutive L+A presses count. Ignore the stick direction
    // pseudo-buttons libnx also reports when the player pans or aims.
    constexpr u64 gestures = actions | HidNpadButton_StickL | HidNpadButton_StickR;
    u64 pressed = kDown & gestures;
    if (pressed && !(pressed == HidNpadButton_A && (kHeld & HidNpadButton_L)))
        last_army_tap_ns = 0;
    int cx = (int)g_cursor_x;
    int cy = (int)g_cursor_y;
    if (kDown & HidNpadButton_Plus) {
        if (wheel.layer || targeting())
            g_l3_used = true;
        if (wheel.layer) {
            close_wheel();
            cx = (int)g_cursor_x;
            cy = (int)g_cursor_y;
        }
        kDown = HidNpadButton_Plus;
        stop_held = false;
        l_modifier_held = false;
        group_held = -1;
    }
    // Release before another control mode moves the cursor or takes over A.
    if (selecting && (!battlefield || (kDown & (wheel_buttons | HidNpadButton_Plus)))) {
        release_selection(cx, cy);
    }

    if (menu_release_pending && (battlefield || armTicksToNs(now - menu_press_tick) >= 50000000))
        finish_menu_click();
    if (!battlefield) {
        // ---- Menu controls ----
        if (!g_in_play && g_slowmo) {
            g_slowmo = false;
            ra2_switch_set_slowmo(0);
        }

        const bool movie = ra2port::movie_playing();
        const bool use_left = lx * lx + ly * ly > rx * rx + ry * ry;
        float cur_dx = use_left ? lx : rx;
        float cur_dy = use_left ? ly : ry;
        if (!movie && (cur_dx != 0.0f || cur_dy != 0.0f)) {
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
        // ---- Battlefield controls ----
        uint64_t now_ns = armTicksToNs(now);

        const bool opening = !targeting() && (kDown & wheel_buttons);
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

        if (!wheel.layer && !opening && (lx || ly)) {
            if (l3_held)
                g_l3_used = true;
            pan_map(lx, ly, (l3_held ? 1800.f : 900.f) * dt);
        }

        // Count completed, stationary clicks so repeated precision aiming
        // cannot toggle center lock. Precision itself starts on press.
        if (l3_held || selecting || targeting() || wheel.layer || opening || suppress_aim || rx || ry ||
            (kDown & actions)) {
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
                feedback(g_center_reticle ? "CENTER RETICLE" : "FREE CURSOR");
                fprintf(stderr, "host_switch: reticle = %s\n",
                        g_center_reticle ? "center-locked" : "free-cursor");
            } else {
                g_last_r3_tap_ns = now_ns;
            }
            g_r3_press_ns = 0;
        }

        if (wheel.layer || opening) {
            stop_held = false;
            l_modifier_held = false;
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
            aim_pointer({rx, ry}, dt, precision_held, lx || ly);
            cx = int(g_cursor_x);
            cy = int(g_cursor_y);
            if (targeting())
                placement_buttons(kDown, kHeld, cx, cy);
            else
                map_buttons(kDown, kHeld, cx, cy, now_ns, {rx, ry});
        }
    }

    // Global Plus hotkey (Esc / Options menu)
    if (kDown & HidNpadButton_Plus)
        post_key(kVK_ESCAPE, true);
    if (kUp & HidNpadButton_Plus)
        post_key(kVK_ESCAPE, false);

    // Fast pan and precise aim can be used together without changing graphics.
    if (sticks_centered && (kHeld & HidNpadButton_StickL) && (kDown & HidNpadButton_StickR)) {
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
