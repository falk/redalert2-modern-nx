// SPDX-License-Identifier: GPL-3.0-or-later
// Shared by the libnx host and the deterministic desktop input simulator.
// Win32 message & virtual-key constants used by user32.cpp / RA2.
constexpr uint32_t kWM_CLOSE = 0x0010;
constexpr uint32_t kWM_ACTIVATEAPP = 0x001C;
constexpr uint32_t kWM_KEYDOWN = 0x0100;
constexpr uint32_t kWM_KEYUP = 0x0101;
constexpr uint32_t kWM_CHAR = 0x0102;
constexpr uint32_t kWM_MOUSEMOVE = 0x0200;
constexpr uint32_t kWM_LBUTTONDOWN = 0x0201;
constexpr uint32_t kWM_LBUTTONUP = 0x0202;
constexpr uint32_t kWM_RBUTTONDOWN = 0x0204;
constexpr uint32_t kWM_RBUTTONUP = 0x0205;

constexpr uint32_t kMK_LBUTTON = 0x0001;
constexpr uint32_t kMK_RBUTTON = 0x0002;

constexpr uint32_t kVK_BACK = 0x08;
constexpr uint32_t kVK_RETURN = 0x0D;
constexpr uint32_t kVK_SHIFT = 0x10;
constexpr uint32_t kVK_CONTROL = 0x11;
constexpr uint32_t kVK_MENU = 0x12;
constexpr uint32_t kVK_ESCAPE = 0x1B;
constexpr uint32_t kVK_SPACE = 0x20;
constexpr uint32_t kVK_END = 0x23;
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
constexpr u64 radar_button = HidNpadButton_Minus;
u64 wheel_button = 0;
u64 select_button = 0;
constexpr u64 dpad[] = {HidNpadButton_Up, HidNpadButton_Right, HidNpadButton_Down, HidNpadButton_Left};
constexpr u64 group_buttons = dpad[0] | dpad[1] | dpad[2] | dpad[3];
bool selecting = false;     // the left button is down: a box, or a sidebar click
bool drag_from_map = false; // it is a box
bool select_shift = false;
bool l_modifier_held = false;
bool precision_held = false;
bool stop_held = false;
uint64_t stop_start = 0;
uint64_t last_army_tap_ns = 0;
// "L3" and "R3" below are the clicks of the map stick and the cursor stick,
// whichever side the player put them on.
bool g_l3_used = false;
uint64_t g_l3_press_ns = 0;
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

// Tactical slow motion, radar overlay and production HUD
bool g_slowmo = false;
int g_hud_placing = 0;
int g_hud_sel_count = 0;
bool g_hud_mobile = false, g_hud_deploys = false, g_hud_rally = false; // what is selected
// Unlike the native targeting modes, Force Fire belongs to the controller
// until a shot is confirmed. No engine modifiers are held while aiming.
bool force_fire_target = false;
ra2switch::RadarOverlay radar;
float radar_saved_x = 0.0f, radar_saved_y = 0.0f;
// Kept across mode changes, so a held finger is never a new press in a dialog.
bool touch_down_prev = false;
bool menu_touch = false;
bool sidebar_radar_touch = false;
bool overlay_radar_touch = false;
uint64_t radar_tap_ns = 0; // the last tap on the sidebar radar
// A finger on the sidebar's buttons. They act when it lifts, if it stayed put.
struct SidebarTouch {
    bool down = false;
    int x = 0, y = 0;
} sidebar_touch;

bool switch_text_input_active();
bool switch_focus_at(int x, int y);
void switch_open_keyboard();
extern "C" int ra2port_menu_jump(int direction, int repeat, int *x, int *y);
extern "C" int ra2port_menu_back(int *x, int *y);

struct TouchPoint {
    bool down = false;
    int x = 0, y = 0;
    uint32_t id = 0;
};

bool targeting()
{
    return force_fire_target || g_hud_placing;
}

// Placing a building often interrupts a fight elsewhere. If none of the base is
// in view, the camera goes home by itself, onto a free site. Cancelling brings
// back the view and the units. After placing, Y does.
struct HomeTrip {
    bool placing = false;   // a building is in hand
    bool away = false;      // the camera has left the view it returns to
    bool cancelled = false; // the player put the building back
    int aim_frames = 0;     // the cursor still has to go to the site
    uint64_t until = 0;     // how long Y leads back
} trip;
constexpr uint64_t trip_ns = 20000000000ULL;
uint64_t placed_ns = 0; // when and where the last building went down
int placed_x = 0, placed_y = 0;

bool way_back(uint64_t now)
{
    return trip.away && !trip.placing && !g_hud_sel_count && now < trip.until;
}

const char *battlefield_prompt(uint64_t now_ns, int ready_tab)
{
    if (radar.active())
        return targeting() || !g_hud_mobile ? "RADAR  A GO THERE  B CLOSE" : "RADAR  A GO THERE  ZL MOVE  X ATTACK  B CLOSE";
    if (force_fire_target)
        return "A/ZR FORCE FIRE  B/ZL CANCEL";
    if (g_hud_placing == ra2switch::TargetSell)
        return "A/ZR SELL  Y BASE  B/ZL CANCEL";
    if (g_hud_placing == ra2switch::TargetRepair)
        return "A/ZR REPAIR  Y BASE  B/ZL CANCEL";
    if (g_hud_placing == ra2switch::TargetSuperweapon)
        return "A/ZR TARGET  MINUS RADAR  B/ZL CANCEL";
    if (g_hud_placing == ra2switch::TargetPower)
        return "A/ZR POWER  B/ZL CANCEL";
    if (g_hud_placing == ra2switch::TargetWaypoint)
        return "A/ZR WAYPOINT  B/ZL CANCEL";
    if (g_hud_placing)
        return "A/ZR PLACE  Y BASE  DPAD MOVE  B CANCEL";
    if (notice && now_ns < notice_until)
        return notice;
    int vx, vy;
    const bool help = graphics.button_help() && ra2_switch_view(&vx, &vy); // Not while a mission locks input
    if (help && l_modifier_held)
        return g_hud_sel_count ? "ZR ADD  X ATTACK  A SCREEN  Y BASE  R COMMANDS" : "A SCREEN  Y BASE  R COMMANDS";
    if (ready_tab >= 0)
        return ready_tab ? "Y PLACE DEFENSE" : "Y PLACE STRUCTURE";
    if (!help)
        return nullptr;
    static char line[64];
    if (selecting && drag_from_map)
        return "RELEASE TO SELECT";
    if (way_back(now_ns))
        snprintf(line, sizeof line, "Y GO BACK  A SELECT  R BUILD  L MORE");
    else if (!g_hud_sel_count)
        snprintf(line, sizeof line, "A SELECT  R BUILD%s  L MORE",
                 ra2_switch_radar_rect(&vx, &vy, nullptr, nullptr) ? "  MINUS RADAR" : "");
    else
        snprintf(line, sizeof line, "%d SELECTED%s%s  B CLEAR", g_hud_sel_count,
                 g_hud_mobile ? "  A ORDER" : g_hud_rally ? "  ZL RALLY POINT" : "", g_hud_deploys ? "  X DEPLOY" : "");
    if (ra2_switch_alert())
        strcat(line, graphics.cursor_on_left() ? "  R3 ALERT" : "  L3 ALERT");
    return line;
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

void post_char(uint32_t ch)
{
    HWND w = ra2port::main_window();
    if (!w)
        return;
    ra2port::post_message(w, kWM_CHAR, ch, 1);
}

void tap_backspace()
{
    post_key(kVK_BACK, true);
    post_char(kVK_BACK);
    post_key(kVK_BACK, false);
}

// The Switch keyboard uses UTF-8. The games' text fields take one byte per
// character, and both kinds of field agree on ASCII and U+00A0 to U+00FF.
// Returns 0 at the end of the text and -1 for a character they cannot hold.
int next_text_char(const char *&p)
{
    const auto byte = [](char c) { return static_cast<unsigned char>(c); };
    const unsigned c = byte(*p);
    if (!c)
        return 0;
    ++p;
    if (c < 0x80)
        return c >= 0x20 && c != 0x7F ? int(c) : -1;
    unsigned code = c;
    int tail = 0;
    for (; (byte(*p) & 0xC0) == 0x80; ++p, ++tail)
        code = (c & 0x1F) << 6 | (byte(*p) & 0x3F);
    return (c == 0xC2 || c == 0xC3) && tail == 1 && code >= 0xA0 ? int(code) : -1;
}

bool text_supported(const char *utf8)
{
    int c;
    while ((c = next_text_char(utf8)) > 0) {}
    return c == 0;
}

// out needs room for two bytes per character and the terminator.
void text_to_utf8(const char *text, char *out)
{
    for (; *text; ++text) {
        const auto c = static_cast<unsigned char>(*text);
        if (c >= 0xA0) {
            *out++ = char(0xC0 | c >> 6);
            *out++ = char(0x80 | (c & 0x3F));
        } else if (c >= 0x20 && c < 0x7F) {
            *out++ = char(c);
        }
    }
    *out = '\0';
}

// Backspace only deletes to the left, so move the caret to the end first.
void replace_text(int old_length, const char *utf8)
{
    tap_key(kVK_END);
    for (int i = 0; i < old_length; ++i)
        tap_backspace();
    while (int c = next_text_char(utf8))
        if (c > 0)
            post_char(uint32_t(c));
}

// Use the original screen rectangle even at fractional zoom. Before the
// first map callback, reserve the standard sidebar and command bar.
ra2switch::MapView::Rect tactical_rect()
{
    if (map_view.full.w > 0 && map_view.full.h > 0)
        return map_view.full;
    return {0, 0, float(g_game_w - 168), float(g_game_h - 32)};
}

// Both engines keep scrolling while the pointer rests on the outermost pixel
// of the screen, even after the stick is released or the finger lifts.
ra2switch::MapView::Rect pointer_area(bool map_only)
{
    const auto r = map_only ? tactical_rect() : ra2switch::MapView::Rect{0, 0, float(g_game_w), float(g_game_h)};
    const float left = std::max(r.x, 1.f), top = std::max(r.y, 1.f);
    return {left, top, std::min(r.x + r.w, g_game_w - 1.f) - left, std::min(r.y + r.h, g_game_h - 1.f) - top};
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
// The D-pad button held in a menu, which jumps from control to control.
struct MenuPad {
    u64 button = 0;
    uint64_t since_ns = 0, next_ns = 0;
} menu_pad;
enum class ControlMode { Menu, Pause, Map, Drag, Production, Placement, Commands, Radar };
ControlMode control_mode = ControlMode::Menu;
u64 blocked_buttons = 0;
bool touch_blocked = false;
// The console can report no input for a moment after the Switch keyboard closes.
constexpr uint64_t keyboard_quiet_ns = 150000000;
uint64_t input_resume_ns = 0;
bool sidebar_shift = false;
bool sidebar_pressed = false;
bool sidebar_cancel = false;
bool attack_order = false; // an attack-move is on its way to the engine
bool force_fire_ctrl = false;
bool force_move_alt = false;

// Both engines read live modifiers during dispatch. Keep an additive
// selection's Shift and the order that follows it on separate frames.
bool selection_pending = false;
bool box_pending = false; // the selection is a new box
struct MapOrder {
    int x = -1, y = -1;
    bool attack_move = false;
    bool force_move = false;
    void post() const;
} after_selection;
// Clicks reach the game with the next frame, but a group is recalled at once.
// Behind a click of the same frame it has to wait, or it would get the order.
bool clicks_posted = false;
int group_pending = -1;
bool recall_group(int index);
bool type_pending = false; // the third tap on a unit
void select_type();
void aim_at_site();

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

// Holding L shows the games' attack-move cursor, since every order is one then.
// The engine reads the mode when it handles the queued click, so L pressed or
// let go in between must not change what was ordered.
void update_attack_mode()
{
    const bool aiming = l_modifier_held && !clicks_posted && control_mode == ControlMode::Map && battlefield_active() &&
                        tactical_rect().contains(int(g_cursor_x), int(g_cursor_y));
    ra2_switch_attack_mode(attack_order || aiming);
}

// Both engines query live modifier state while handling the queued mouse-up.
// Retain the modifier through dispatch, but never lend it to a new gesture.
void release_map_modifiers()
{
    if (select_shift)
        post_key(kVK_SHIFT, false);
    if (force_fire_ctrl)
        post_key(kVK_CONTROL, false);
    if (force_move_alt)
        post_key(kVK_MENU, false);
    attack_order = force_fire_ctrl = force_move_alt = select_shift = false;
    update_attack_mode();
}

void follow_target();
void track_box();
void finish_scrolled_box();

// Runs after the game has handled its messages and drawn the frame.
void finish_control_frame()
{
    release_production();
    if (!selecting) {
        release_map_modifiers();
        finish_scrolled_box();
        if (box_pending && battlefield_active())
            ra2_switch_leave_workers();
        selection_pending = clicks_posted = box_pending = false;
        if (group_pending >= 0 && battlefield_active())
            recall_group(group_pending);
        group_pending = -1;
        if (type_pending && battlefield_active())
            select_type();
        type_pending = false;
        if (after_selection.x >= 0 && battlefield_active() && !targeting() && !wheel.layer && !radar.active())
            after_selection.post();
        after_selection = {};
    }
    track_box();
    follow_target();
    aim_at_site();
    update_attack_mode();
    wheel_refresh = false;
}
bool placement_pressed = false;
bool placement_cancel = false;

// The cursor is always drawn where it acts. Close to a unit it jumps onto it,
// in plain sight, and takes the shape the game gives it there. It never acts
// on something it isn't drawn on, and never slows the stick down.
struct CursorLock {
    const void *target = nullptr;        // the unit it sits on
    const void *left = nullptr;          // just steered off this one, so don't jump back
    float left_x = 0, left_y = 0;
    float free_x = 0, free_y = 0;        // where the stick has taken it
    bool moving = false;
    uint64_t moved_ns = 0, query_ns = 0; // last motion and last search
} cursor_lock;
constexpr uint64_t settle_ns = 120000000ULL;

void set_cursor(float x, float y)
{
    const int old_x = int(g_cursor_x), old_y = int(g_cursor_y);
    g_cursor_x = x;
    g_cursor_y = y;
    if (old_x != int(x) || old_y != int(y))
        post_mouse_move(int(x), int(y));
}

void move_pointer(int x, int y)
{
    cursor_lock = {};
    g_cursor_x = std::clamp(x, 0, g_game_w - 1);
    g_cursor_y = std::clamp(y, 0, g_game_h - 1);
    post_mouse_move((int)g_cursor_x, (int)g_cursor_y);
}

// A press on the map acts on release, at the point or unit it started on. Held
// and moved, it becomes a selection box from that point.
struct WorldPoint {
    float x = 0, y = 0;
};
struct MapPress {
    u64 button = 0;
    bool add = false;             // keep the current selection
    uint64_t start = 0;
    WorldPoint at;                // stays on the ground if the map scrolls
    const void *target = nullptr; // the unit the cursor sat on
} press;
struct SelectionBox {
    WorldPoint from, to;
    int view_x = 0, view_y = 0;
    bool add = false, scrolled = false;
} selection_box;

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

void close_radar(bool suppress_sticks = true)
{
    if (!radar.open)
        return;
    radar = {};
    overlay_radar_touch = false;
    if (suppress_sticks)
        suppress_pan = suppress_aim = true;
    if (radar_saved_x >= 0.0f && radar_saved_y >= 0.0f) {
        move_pointer(int(radar_saved_x), int(radar_saved_y));
    }
}

bool open_radar()
{
    int rx = 0, ry = 0, rw = 0, rh = 0;
    if (!ra2_switch_radar_rect(&rx, &ry, &rw, &rh)) {
        feedback("RADAR OFFLINE");
        return false;
    }
    radar_saved_x = g_cursor_x;
    radar_saved_y = g_cursor_y;
    radar.open = true;
    radar.fit(rx, ry, rw, rh, tactical_rect());
    if (!radar.active()) {
        radar = {};
        feedback("RADAR OFFLINE");
        return false;
    }
    overlay_radar_touch = false;
    g_cursor_x = float(radar.dx + radar.dw / 2);
    g_cursor_y = float(radar.dy + radar.dh / 2);
    return true;
}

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
    wheel.name[0] = 0;
    wheel.cost = 0;
    if (wheel.layer != Wheel::Items)
        return;
    ra2_switch_item(wheel.tab, wheel.page * 8 + wheel.slot, wheel.name, sizeof wheel.name, &wheel.cost);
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

// Before anything that can start a placement, which clears the selection.
void keep_selection()
{
    if (targeting())
        return;
    if (g_hud_sel_count)
        trip = {}; // The player has moved on
    if (!trip.away)
        ra2_switch_keep_selection();
}

void choose_icon(int x, int y, bool shift, bool cancel)
{
    if (x <= 0 || y <= 0 || x >= g_game_w || y >= g_game_h)
        return;
    keep_selection();
    release_map_modifiers();
    const bool keep_shift = shift && sidebar_shift;
    if (sidebar_pressed)
        post_lbutton(false, wheel_press_x, wheel_press_y);
    if (sidebar_cancel)
        post_rbutton(false, wheel_press_x, wheel_press_y);
    if (sidebar_shift && !keep_shift)
        post_key(kVK_SHIFT, false);
    sidebar_pressed = sidebar_cancel = false;
    sidebar_shift = keep_shift;
    wheel_press_x = x;
    wheel_press_y = y;
    post_mouse_move(x, y);
    if (shift && !keep_shift) {
        post_key(kVK_SHIFT, true);
        sidebar_shift = true;
    }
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
    keep_selection();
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

// Y while placing, L + Y at any time. A building in hand comes along, onto a
// free site if there is one.
void go_to_base()
{
    const bool placing = g_hud_placing == ra2switch::TargetPlacement;
    if (placing && !trip.away)
        ra2_switch_keep_view();
    const int found = ra2_switch_cycle_base();
    if (!found)
        feedback("NO BASE");
    if (!found || !placing)
        return;
    trip.away = true;
    trip.aim_frames = found == 2 ? 2 : 0;
    move_pointer(int(tactical_center_x()), int(tactical_center_y()));
}

// The view stops at the edge of the map, so the site can be off its middle.
// That shows once the game has drawn it.
void aim_at_site()
{
    if (!trip.aim_frames)
        return;
    --trip.aim_frames;
    int x, y;
    if (!trip.placing || !battlefield_active() || radar.active() || !ra2_switch_site(&x, &y))
        return;
    map_view.to_screen(x, y);
    if (pointer_area(true).contains(x, y))
        move_pointer(x, y);
}

void go_back()
{
    ra2_switch_return_view();
    ra2_switch_return_selection();
    trip = {};
}

void update_trip(uint64_t now)
{
    const bool placing = g_hud_placing == ra2switch::TargetPlacement;
    if (placing == trip.placing)
        return;
    if (placing) {
        if (now >= trip.until)
            trip = {}; // Else this is the next of several buildings
        trip.placing = true;
        if (!ra2_switch_base_shown())
            go_to_base();
        return;
    }
    placed_ns = now;
    trip.placing = false;
    trip.aim_frames = 0;
    if (trip.away && trip.cancelled) {
        go_back();
    } else if (trip.away) {
        trip.until = now + trip_ns;
    } else {
        ra2_switch_return_selection();
        trip = {};
    }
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
        release_map_modifiers();
        if (!tactical_rect().contains(int(g_cursor_x), int(g_cursor_y)))
            move_pointer(int(tactical_center_x()), int(tactical_center_y()));
        tap_key('K');
        break;
    case ra2switch::Sell:
        release_map_modifiers();
        if (!tactical_rect().contains(int(g_cursor_x), int(g_cursor_y)))
            move_pointer(int(tactical_center_x()), int(tactical_center_y()));
        tap_key('L');
        break;
    case ra2switch::Guard:
        release_map_modifiers();
        tap_key('G');
        break;
    case ra2switch::Scatter:
        release_map_modifiers();
        tap_key('X');
        break;
    case ra2switch::Slow:
        g_slowmo = !g_slowmo;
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
    bool targeting_super = !cancel && wheel.tab == 1 && id < 0;
    auto result = edit_queue(wheel.tab, id, cancel);
    if (result == QueueAction::Native) {
        if ((placing_ready || targeting_super) && !tactical_rect().contains(int(g_cursor_x), int(g_cursor_y))) {
            g_cursor_x = tactical_center_x();
            g_cursor_y = tactical_center_y();
        }
        choose_icon(icon.x, icon.y, (action & HidNpadButton_X) && wheel.tab >= 2 && !cancel, cancel);
    }
    if (placing_ready)
        close_wheel();
    else
        refresh_wheel();
}

// Both wheels are hold-to-open: hold R for the 4-tab production wheel, or L and
// then R for the command wheel. Releasing R closes either.
void update_wheel_button(u64 down, u64 held)
{
    if (wheel_button && !(held & wheel_button))
        close_wheel();
    if ((down & HidNpadButton_R) && wheel_button != HidNpadButton_R) {
        wheel_button = HidNpadButton_R;
        wheel.release_hint = "RELEASE R";
    }
}

// Hold R opens directly into the last active production tab across all 4 columns
// (Base, Defense, Infantry, Vehicles). While holding R, tap L to cycle forward
// through available tabs, Y to cycle backward, or B to open the 4-tab overview.
void wheel_input(u64 down, HidAnalogStickState lstick, HidAnalogStickState rstick, uint64_t now_ns,
                 bool open_commands)
{
    refresh_wheel();
    if (open_commands) {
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

// Positions on the map that stay put while the camera moves, in game pixels.
WorldPoint to_world(float x, float y)
{
    int vx = 0, vy = 0;
    ra2_switch_view(&vx, &vy);
    const auto &full = map_view.full, &shown = map_view.shown;
    if (shown.w > 0 && shown.h > 0) {
        x = shown.x + (x - full.x) * shown.w / full.w;
        y = shown.y + (y - full.y) * shown.h / full.h;
    }
    return {x + vx, y + vy};
}

WorldPoint world_to_game(WorldPoint at)
{
    int vx = 0, vy = 0;
    ra2_switch_view(&vx, &vy);
    return {at.x - vx, at.y - vy};
}

WorldPoint world_to_screen(WorldPoint at)
{
    at = world_to_game(at);
    const auto &full = map_view.full, &shown = map_view.shown;
    if (shown.w > 0 && shown.h > 0) {
        at.x = full.x + (at.x - shown.x) * full.w / shown.w;
        at.y = full.y + (at.y - shown.y) * full.h / shown.h;
    }
    return at;
}

WorldPoint cursor_on_map() { return to_world(int(g_cursor_x) + .5f, int(g_cursor_y) + .5f); }

void release_selection(int cx, int cy)
{
    if (!selecting)
        return;
    post_lbutton(false, cx, cy);
    selection_pending = drag_from_map;
    box_pending = drag_from_map && !selection_box.add;
    selecting = false;
    select_button = 0;
    int vx = 0, vy = 0;
    auto &box = selection_box;
    if (drag_from_map && ra2_switch_view(&vx, &vy) && (vx != box.view_x || vy != box.view_y)) {
        box.to = cursor_on_map();
        box.scrolled = true;
    }
}

bool escape_down = false; // by Plus

void release_menu_keys()
{
    menu_pad = {};
    for (uint32_t key : {kVK_LEFT, kVK_RIGHT, kVK_UP, kVK_DOWN, kVK_RETURN})
        if (menu_keys[key]) {
            post_key(key, false);
            menu_keys[key] = false;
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
        press = {};
        finish_menu_click();
        release_selection((int)g_cursor_x, (int)g_cursor_y);
        finish_control_frame();
        post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        post_rbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        if (was_menu)
            release_menu_keys();
        close_wheel();
        close_radar(false);
        menu_touch = sidebar_radar_touch = false;
        sidebar_touch = {};
        selection_box = {};
        if (next == ControlMode::Map && control_mode == ControlMode::Menu)
            move_pointer((int)tactical_center_x(), (int)tactical_center_y());
        blocked_buttons |= held & ~u64(HidNpadButton_Plus);
    }
    if (next == ControlMode::Placement || next == ControlMode::Radar) {
        release_selection((int)g_cursor_x, (int)g_cursor_y);
        press = {};
    }
    if (next != ControlMode::Map)
        cursor_lock = {};
    if (control_mode == ControlMode::Placement)
        placement_pressed = placement_cancel = false;
    if (next != ControlMode::Map && next != ControlMode::Drag) {
        stop_held = false;
        l_modifier_held = false;
        last_army_tap_ns = 0;
    }
    control_mode = next;
}

struct StickMotion {
    float x, y;
};

// `aim`: more speed in the middle of the throw, for the cursor. The map keeps
// a softer start.
StickMotion stick_motion(HidAnalogStickState stick, bool aim)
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
    const float scale = (aim ? 0.30f * t + 0.70f * t * t : 0.20f * t + 0.80f * t * t * t) / radius;
    return {x * scale, y * scale};
}

// Where the unit is in the frame on screen. False once it is gone, hidden or
// outside the map view. At zoom the engine also draws a margin beyond that.
bool target_on_screen(const void *target, int &x, int &y)
{
    if (!target || !ra2_switch_follow(target, &x, &y))
        return false;
    map_view.to_screen(x, y);
    return pointer_area(true).contains(x, y);
}

enum class Seek { Any, Orders };
void seek_target(uint64_t now, Seek kind = Seek::Any)
{
    auto &lock = cursor_lock;
    lock.query_ns = now;
    // With units selected, leave room to send them close to each other. With
    // none, empty ground has no use and the jump can reach far.
    const bool selection = g_hud_sel_count > 0;
    const int own = kind == Seek::Orders ? 0 : selection ? 20 : 48;
    const int enemy = selection && !l_modifier_held ? 36 : 0;
    int x = int(lock.free_x), y = int(lock.free_y), tx = 0, ty = 0;
    const void *target = nullptr;
    if (tactical_rect().contains(x, y)) {
        map_view.to_game(x, y);
        auto reach = [](int r) { return r ? std::max(1, int(r * map_view.scale())) : 0; };
        target = ra2_switch_snap(x, y, reach(own), reach(enemy), l_modifier_held, lock.target, lock.left, &tx, &ty);
        if (target) {
            map_view.to_screen(tx, ty);
            if (!pointer_area(true).contains(tx, ty))
                target = nullptr;
        }
    }
    lock.target = target;
    if (target)
        set_cursor(float(tx), float(ty));
    else
        set_cursor(lock.free_x, lock.free_y);
}

bool settling(uint64_t now)
{
    return cursor_lock.moved_ns && now - cursor_lock.moved_ns < settle_ns;
}

// A press while the cursor is still moving means the unit it is passing.
void settle_now(uint64_t now, Seek kind = Seek::Any)
{
    if (settling(now) && !cursor_lock.target && !precision_held)
        seek_target(now, kind);
}

// Keep the cursor on its unit as either of them, or the map, moves.
void follow_target()
{
    auto &lock = cursor_lock;
    if (!lock.target || control_mode != ControlMode::Map || !battlefield_active())
        return;
    int x, y;
    if (!target_on_screen(lock.target, x, y)) {
        lock.target = nullptr;
        return;
    }
    set_cursor(float(x), float(y));
    if (!lock.moving) {
        lock.free_x = float(x);
        lock.free_y = float(y);
    }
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
    if (force_move) {
        post_key(kVK_MENU, true);
        force_move_alt = true;
    }
    attack_order = attack_move;
    right_click_at(x, y);
    clicks_posted = true;
    update_attack_mode();
}

bool recall_group(int index)
{
    if (ra2_switch_group(index + 1, false))
        return true;
    feedback("GROUP EMPTY  L+DPAD SAVES");
    after_selection = {}; // Not for the units still selected
    return false;
}

void confirm_target(int x, int y)
{
    if (!tactical_rect().contains(x, y))
        return;
    release_map_modifiers();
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
    post_lbutton(true, x, y);
    post_lbutton(false, x, y);
}

void pan_map(float dx, float dy, float distance);
// The D-pad moves a building or target by one square.
struct TargetPad {
    u64 button = 0;
    uint64_t next_ns = 0;
} target_pad;

void step_target(u64 down, u64 held, uint64_t now)
{
    static constexpr u64 pad[] = {HidNpadButton_Left, HidNpadButton_Up, HidNpadButton_Right, HidNpadButton_Down};
    if (!(held & target_pad.button))
        target_pad = {};
    int direction = -1;
    for (int i = 0; i < 4; ++i) {
        if (down & pad[i]) {
            target_pad = {pad[i], now + 350000000ULL};
            direction = i;
        } else if (target_pad.button == pad[i] && now >= target_pad.next_ns) {
            target_pad.next_ns = now + 90000000ULL;
            direction = i;
        }
    }
    int x = int(g_cursor_x), y = int(g_cursor_y);
    if (direction < 0 || !tactical_rect().contains(x, y))
        return;
    trip.aim_frames = 0;
    map_view.to_game(x, y);
    if (!ra2_switch_next_cell(direction, &x, &y))
        return;
    map_view.to_screen(x, y);
    if (pointer_area(true).contains(x, y))
        move_pointer(x, y);
    else
        pan_map(x - g_cursor_x, y - g_cursor_y, 1.f);
}

void placement_buttons(u64 down, u64 held, int cx, int cy, uint64_t now)
{
    if (down & HidNpadButton_Y) {
        placement_pressed = false;
        go_to_base();
        return;
    }
    if ((down | held) & group_buttons) {
        step_target(down, held, now);
        cx = int(g_cursor_x);
        cy = int(g_cursor_y);
    }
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
            placement_cancel = trip.cancelled = true;
            release_map_modifiers();
            right_click_at(int(tactical_center_x()), int(tactical_center_y()));
        }
    }
    if (!(held & cancel_buttons))
        placement_cancel = false;
    if (!placement_cancel && (down & select_buttons))
        placement_pressed = tactical_rect().contains(cx, cy);
    if (placement_pressed && !(held & select_buttons)) {
        placement_pressed = trip.cancelled = false;
        placed_x = cx;
        placed_y = cy;
        confirm_target(cx, cy);
    }
}

void issue_order(const MapOrder &order)
{
    if (group_pending >= 0 || (selection_pending && (select_shift || order.attack_move || order.force_move))) {
        after_selection = order;
        return;
    }
    release_map_modifiers();
    order.post();
}

void hold_shift_to_add()
{
    release_map_modifiers();
    post_key(kVK_SHIFT, true);
    select_shift = true;
}

void select_at(int x, int y, bool add)
{
    release_map_modifiers();
    if (add)
        hold_shift_to_add();
    const int cx = int(g_cursor_x), cy = int(g_cursor_y);
    if (x != cx || y != cy)
        post_mouse_move(x, y);
    post_lbutton(true, x, y);
    post_lbutton(false, x, y);
    if (x != cx || y != cy)
        post_mouse_move(cx, cy);
    selection_pending = clicks_posted = true;
}

// A selects or orders, whichever the game's cursor offers. ZR only selects.
void finish_press()
{
    if (!press.button)
        return;
    const MapPress tap = press;
    press = {};
    int x, y;
    if (!target_on_screen(tap.target, x, y)) {
        const WorldPoint at = world_to_screen(tap.at);
        x = int(floorf(at.x));
        y = int(floorf(at.y));
        if (!tactical_rect().contains(x, y))
            return;
    }
    int gx = x, gy = y;
    map_view.to_game(gx, gy);
    ra2switch::TapAction action;
    if (!ra2_switch_tap_action(gx, gy, &action))
        return;
    // The game selects a unit's type in view on the second tap. A third one
    // takes that type from the whole map.
    static MapPress last;
    static int taps = 0, last_x = 0, last_y = 0;
    const bool same = tap.start - last.start < 500000000ULL &&
                      (tap.target ? tap.target == last.target
                                  : std::hypot(float(x - last_x), float(y - last_y)) < 8.f);
    // Within a selected group A orders to the ground. ZR picks out a unit, and
    // so does A while it is still counting taps on that unit.
    const bool order = tap.button == HidNpadButton_A && action.order && !(same && taps && action.member);
    taps = order || tap.add || !action.object ? 0 : same ? taps + 1 : 1;
    last = tap;
    last_x = x;
    last_y = y;
    if (order) {
        // A second tap on the site of a new building must not send the units there.
        if (tap.start - placed_ns >= 400000000ULL || std::hypot(float(x - placed_x), float(y - placed_y)) >= 16.f)
            issue_order({x, y});
    } else if (taps > 2) {
        type_pending = true;
    } else {
        select_at(x, y, tap.add);
    }
}

void select_type()
{
    if (const int count = ra2_switch_select_type()) {
        static char selected[32];
        snprintf(selected, sizeof selected, "ALL OF THIS TYPE  %d", count);
        feedback(selected);
    }
}

void begin_box()
{
    const auto area = pointer_area(true);
    const WorldPoint at = world_to_screen(press.at);
    const int x = int(std::clamp(at.x, area.x, area.x + area.w - 1));
    const int y = int(std::clamp(at.y, area.y, area.y + area.h - 1));
    selection_box = {press.at, {}, 0, 0, press.add};
    ra2_switch_view(&selection_box.view_x, &selection_box.view_y);
    if (press.add)
        hold_shift_to_add();
    else
        release_map_modifiers();
    selecting = drag_from_map = true;
    select_button = press.button;
    l_modifier_held = false;
    press = {};
    cursor_lock = {};
    post_mouse_move(x, y);
    post_lbutton(true, x, y);
    post_mouse_move(int(g_cursor_x), int(g_cursor_y));
}

// The engine keeps the box's first corner in screen space. Pin it to the map.
void track_box()
{
    if (!selecting || !drag_from_map)
        return;
    const WorldPoint from = world_to_game(selection_box.from);
    ra2_switch_box_corner(int(floorf(from.x)), int(floorf(from.y)));
}

// After a box that scrolled the map, add the units no longer drawn.
void finish_scrolled_box()
{
    if (!selection_box.scrolled)
        return;
    const WorldPoint a = world_to_game(selection_box.from), b = world_to_game(selection_box.to);
    if (battlefield_active())
        ra2_switch_select_box(int(floorf(a.x)), int(floorf(a.y)), int(floorf(b.x)), int(floorf(b.y)),
                              selection_box.add);
    selection_box = {};
}

// Quick presses stay taps however fast the cursor is moving.
bool press_became_box(uint64_t now)
{
    if (now - press.start < 140000000ULL)
        return false;
    const WorldPoint at = world_to_screen(press.at);
    // The engine starts its box after more than 4 of its own pixels.
    const float travel = std::max(12.f, 6.f / map_view.scale());
    return std::hypot(g_cursor_x + .5f - at.x, g_cursor_y + .5f - at.y) >= travel;
}

void map_buttons(u64 down, u64 held, uint64_t now, bool panning)
{
    const bool l_mod = (held & HidNpadButton_L) != 0;
    l_modifier_held = l_mod && !selecting;
    int cx = int(g_cursor_x), cy = int(g_cursor_y);
    if (selecting && !(held & select_button))
        release_selection(cx, cy);
    if (selecting)
        return;
    constexpr u64 all = select_buttons | order_buttons | HidNpadButton_B | HidNpadButton_Y | group_buttons;
    if (press.button) {
        if (!(held & press.button) || (down & all & ~press.button)) {
            finish_press();
        } else {
            if (press_became_box(now))
                begin_box();
            return;
        }
    }

    // B clears the selection when it is let go, or as soon as another button
    // follows. Held, it stops the units instead.
    if (down & HidNpadButton_B) {
        if (l_mod) {
            release_map_modifiers();
            tap_key('S');
            feedback("STOP");
        } else {
            stop_held = true;
            stop_start = now;
        }
        down &= ~u64(HidNpadButton_B);
    }
    if (stop_held) {
        if (!(held & HidNpadButton_B) || (down & all)) {
            ra2_switch_deselect_all();
            g_hud_sel_count = 0;
            stop_held = false;
        } else if (now - stop_start >= 250000000ULL) {
            release_map_modifiers();
            tap_key('S');
            feedback("STOP");
            stop_held = false;
        }
    }

    // Groups come first, so a group and an order pressed together work.
    static const char *saved[] = {"GROUP 1 SAVED", "GROUP 2 SAVED", "GROUP 3 SAVED", "GROUP 4 SAVED"};
    for (int i = 0; i < 4; ++i) {
        if (!(down & dpad[i]))
            continue;
        if (l_mod) {
            const bool done = g_hud_sel_count > 0 && ra2_switch_group(i + 1, true);
            feedback(done ? saved[i] : "SELECT UNITS FIRST");
        } else if (clicks_posted || selection_pending) {
            group_pending = i;
        } else if (!recall_group(i)) {
            down &= ~order_buttons;
        }
        break;
    }

    // The sidebar and command bar take plain clicks, with or without L.
    if (!tactical_rect().contains(cx, cy)) {
        const u64 select_down = down & HidNpadButton_ZR ? u64(HidNpadButton_ZR) : down & HidNpadButton_A;
        if (select_down) {
            release_production();
            release_map_modifiers();
            if (sidebar_queue_action(cx, cy, false))
                return;
            keep_selection();
            selecting = true;
            drag_from_map = false;
            select_button = select_down;
            l_modifier_held = false;
            post_lbutton(true, cx, cy);
            return;
        }
        if (down & HidNpadButton_ZL) {
            release_map_modifiers();
            if (!sidebar_queue_action(cx, cy, true))
                right_click_at(cx, cy);
            return;
        }
        if (l_mod)
            down &= ~u64(HidNpadButton_X); // No attack-move onto a button
    }

    if ((down & HidNpadButton_ZL) || (l_mod && (down & HidNpadButton_X))) {
        // The same click makes the map scroll faster, so not while it does.
        const bool force_move = !l_mod && !panning && (held & HidNpadButton_StickL);
        if (!l_mod && !force_move)
            settle_now(now, Seek::Orders);
        issue_order({int(g_cursor_x), int(g_cursor_y), l_mod, force_move});
        return;
    }
    if (down & HidNpadButton_X) {
        release_map_modifiers();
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
    if (down & select_buttons) {
        settle_now(now);
        press.button = down & HidNpadButton_ZR ? u64(HidNpadButton_ZR) : u64(HidNpadButton_A);
        press.add = l_mod;
        press.start = now;
        press.at = cursor_on_map();
        press.target = cursor_lock.target;
        return;
    }
    if (down & HidNpadButton_Y) {
        construction.observe(0);
        construction.observe(1);
        if (l_mod)
            go_to_base();
        else if (construction.ready() >= 0)
            place_ready_building();
        else if (way_back(now))
            go_back();
        else if (!ra2_switch_center_selection())
            go_to_base();
    }
}

void pan_map(float dx, float dy, float distance)
{
    // Preserve fractional travel across fast polls and zoom levels.
    static float pan_x = 0, pan_y = 0;
    const float scale = map_view.scale();
    pan_x += dx * distance * scale;
    pan_y += dy * distance * scale;
    const int px = int(pan_x), py = int(pan_y);
    pan_x -= px;
    pan_y -= py;
    if (px || py)
        ra2_native_scroll_map(int(g_cursor_x), int(g_cursor_y), px, py);
}

// `cross`: may leave the map view for the sidebar and the command bar.
void aim_pointer(StickMotion aim, float dt, uint64_t now, bool precision, bool panning, bool cross)
{
    auto &lock = cursor_lock;
    static float full_tilt = 0, edge_time = 0; // seconds
    const bool drag = selecting && drag_from_map;
    const bool busy = press.button || selecting || targeting() || precision;
    const float tilt = std::hypot(aim.x, aim.y);
    if (panning) { // The map slides away under the cursor
        lock = {};
        lock.moved_ns = now;
    }
    if (tilt == 0) {
        full_tilt = edge_time = 0;
        if (lock.moving || panning) {
            lock.moving = false;
            if (!lock.target) {
                lock.free_x = g_cursor_x;
                lock.free_y = g_cursor_y;
            }
        }
        if (!panning && !busy && !lock.target && settling(now) && now - lock.query_ns >= 15000000ULL)
            seek_target(now);
        return;
    }
    trip.aim_frames = 0;
    if (!lock.moving) {
        // Leaving a unit takes no extra push.
        lock.moving = true;
        lock.left = lock.target;
        lock.left_x = lock.free_x = g_cursor_x;
        lock.left_y = lock.free_y = g_cursor_y;
        lock.target = nullptr;
    }
    // Crossing the screen speeds up, short corrections stay steady.
    full_tilt = tilt >= .9f && !precision ? full_tilt + dt : 0.f;
    const float speed = precision ? 290.f : 900.f + 540.f * std::clamp((full_tilt - .15f) / .35f, 0.f, 1.f);
    const bool map_only = drag || !cross;
    const auto bounds = pointer_area(map_only);
    // The arrow hangs to the lower right of its tip. Keep it on the screen.
    const float right = bounds.x + bounds.w - (map_only ? 1.f : 26.f);
    const float bottom = bounds.y + bounds.h - (map_only ? 1.f : 16.f);
    lock.free_x = std::clamp(lock.free_x + aim.x * speed * dt, bounds.x, right);
    lock.free_y = std::clamp(lock.free_y + aim.y * speed * dt, bounds.y, bottom);
    lock.moved_ns = now;
    if (lock.left && std::hypot(lock.free_x - lock.left_x, lock.free_y - lock.left_y) > 44.f)
        lock.left = nullptr;

    // Pushing against the border scrolls the map.
    auto edge = [](float pos, float low, float high, float push) {
        return (pos <= low + 1 && push < 0) || (pos >= high - 1 && push > 0) ? push : 0.f;
    };
    const bool on_map = map_only || tactical_rect().contains(int(lock.free_x), int(lock.free_y));
    const bool scrolls = !panning && !precision && on_map && (drag || !selecting);
    const float ex = scrolls ? edge(lock.free_x, bounds.x, right, aim.x) : 0.f;
    const float ey = scrolls ? edge(lock.free_y, bounds.y, bottom, aim.y) : 0.f;
    if (ex || ey) {
        edge_time += dt;
        pan_map(ex, ey, (drag ? 700.f : 600.f + 800.f * std::min(edge_time / .6f, 1.f)) * dt);
    } else {
        edge_time = 0;
    }

    // Moving gently, hop from unit to unit. Near full tilt, fly over them.
    if (busy || panning || tilt > .75f || ex || ey) {
        lock.target = nullptr;
        set_cursor(lock.free_x, lock.free_y);
    } else if (now - lock.query_ns >= 15000000ULL) {
        seek_target(now);
    } else if (!lock.target) {
        set_cursor(lock.free_x, lock.free_y);
    }
}

// Battlefield touch, an extra beside the buttons. The gestures come from the iOS
// port (platform/sdl/touch.hpp). This decides what they mean here: a tap
// selects, L and a tap orders, a swipe pans, hold and drag draws a box, and a
// two-finger tap deselects or cancels. A building or target only moves with
// the finger. A button confirms it.
struct MapTouch {
    uint32_t seen[2]{};     // fingers down at the last poll, wherever they landed
    int seen_count = 0;
    TouchPoint gesture[2]{}; // the ones that started on the battlefield
    bool box = false;       // drawing a selection box
    bool aiming = false;    // dragging a building or target into place
    bool additive = false;  // L is held
    bool pointed = false;   // the last thing a gesture did was move the pointer
    const void *tapped = nullptr; // the last unit, for a second tap that selects its type
    int tap_x = 0, tap_y = 0;
    uint64_t tap_ns = 0;
} map_touch;

void touch_pointer(float x, float y)
{
    const auto area = pointer_area(map_touch.box || map_touch.aiming);
    x = std::clamp(x, area.x, area.x + area.w - 1);
    y = std::clamp(y, area.y, area.y + area.h - 1);
    move_pointer(int(x), int(y));
    map_touch.pointed = true;
}

void touch_tap(float tx, float ty)
{
    const int x = int(tx), y = int(ty);
    if (targeting()) {
        touch_pointer(tx, ty);
        map_touch.pointed = false;
        return;
    }
    // The command bar takes plain clicks, released after dispatch like the sidebar's.
    if (!tactical_rect().contains(x, y)) {
        release_production();
        release_map_modifiers();
        touch_pointer(tx, ty);
        map_touch.pointed = false;
        post_lbutton(true, x, y);
        wheel_press_x = x;
        wheel_press_y = y;
        sidebar_pressed = true;
        return;
    }
    // A fingertip is wider than a soldier. The cursor shows what it found.
    const uint64_t now = armTicksToNs(armGetSystemTick());
    const bool again = map_touch.tapped && now - map_touch.tap_ns < 500000000ULL &&
                       std::hypot(float(x - map_touch.tap_x), float(y - map_touch.tap_y)) < 40.f;
    const bool order = map_touch.additive && g_hud_sel_count > 0;
    int px = 0, py = 0;
    const void *target = again && target_on_screen(map_touch.tapped, px, py) ? map_touch.tapped : nullptr;
    if (!target) {
        int gx = x, gy = y;
        map_view.to_game(gx, gy);
        auto reach = [](int r) { return std::max(1, int(r * map_view.scale())); };
        target = ra2_switch_snap(gx, gy, reach(order ? 20 : 32), order ? reach(32) : 0, true, nullptr, nullptr,
                                 &px, &py);
        if (target) {
            map_view.to_screen(px, py);
            if (!pointer_area(true).contains(px, py))
                target = nullptr;
        }
        if (!target) {
            px = x;
            py = y;
        }
    }
    map_touch.tapped = target;
    map_touch.tap_x = x;
    map_touch.tap_y = y;
    map_touch.tap_ns = now;
    int gx = px, gy = py;
    map_view.to_game(gx, gy);
    ra2switch::TapAction action;
    if (!ra2_switch_tap_action(gx, gy, &action))
        return;
    if (!order && !action.object)
        return; // Only a unit or building. Bare ground keeps the selection.
    touch_pointer(float(px), float(py));
    map_touch.pointed = false;
    if (order && action.order && !action.member)
        issue_order({px, py});
    else if (action.object)
        select_at(px, py, map_touch.additive);
}

void touch_button(int button, bool down, float x, float y)
{
    map_touch.pointed = false;
    if (button == 1) { // Two-finger tap
        if (!down)
            return;
        if (force_fire_target)
            force_fire_target = false;
        else if (targeting()) {
            trip.cancelled = true;
            right_click_at(int(tactical_center_x()), int(tactical_center_y()));
        } else
            ra2_switch_deselect_all();
    } else if (down) {
        if (!tactical_rect().contains(x, y))
            return;
        if (targeting()) {
            map_touch.aiming = true;
        } else {
            map_touch.box = true;
            release_map_modifiers();
            post_lbutton(true, int(x), int(y));
        }
    } else if (map_touch.box) {
        map_touch.box = false;
        post_lbutton(false, int(g_cursor_x), int(g_cursor_y));
    } else if (map_touch.aiming) {
        map_touch.aiming = false;
    }
}

const touch::Output map_touch_output = {
    touch_pointer, touch_button,
    [](float dx, float dy, float, float) { pan_map(dx, dy, 1.f); },
    [](int, float, float) {}, [](float, float, float) {}, nullptr, nullptr, touch_tap};

// `available`: the battlefield itself has input, not a menu, wheel or radar.
void poll_map_touch(bool available, TouchPoint first, TouchPoint second, bool additive, uint64_t now_ns)
{
    const TouchPoint now_down[] = {first, second};
    const uint64_t ms = now_ns / 1000000;
    auto was_seen = [](uint32_t id) {
        return std::find(map_touch.seen, map_touch.seen + map_touch.seen_count, id) !=
               map_touch.seen + map_touch.seen_count;
    };
    map_touch.additive = additive;
    if (!available) {
        map_touch.aiming = false; // Never place something by opening a menu
        if (touch::busy())
            touch::cancel(map_touch_output);
        map_touch.gesture[0] = map_touch.gesture[1] = {};
    } else {
        // Twice the iPad's tolerance: about 2 mm of finger roll at 267 ppi.
        touch::set_slop_scale(2.f);
        touch::set_screen(g_game_w, g_game_h, 0);
        for (TouchPoint &finger : map_touch.gesture) {
            if (!finger.down)
                continue;
            const TouchPoint *live = std::find_if(now_down, now_down + 2, [&](const TouchPoint &point) {
                return point.down && point.id == finger.id;
            });
            if (live == now_down + 2) {
                finger.down = false;
                touch::finger_up(finger.id, finger.x, finger.y, ms, map_touch_output);
            } else if (live->x != finger.x || live->y != finger.y) {
                finger = *live;
                touch::finger_move(finger.id, finger.x, finger.y, ms, map_touch_output);
            }
        }
        // The sidebar and radar have their own touch controls, and a finger
        // that was already down elsewhere is not a new gesture.
        for (const TouchPoint &point : now_down) {
            if (!point.down || was_seen(point.id) || point.x >= g_game_w - 168 || selecting || press.button)
                continue;
            for (TouchPoint &finger : map_touch.gesture)
                if (!finger.down) {
                    finger = point;
                    if (targeting() && !touch::busy()) // Preview the site before the finger lifts
                        touch_pointer(point.x, point.y);
                    touch::finger_down(point.id, point.x, point.y, ms, map_touch_output);
                    break;
                }
        }
        map_touch.pointed = false;
        touch::tick(ms, map_touch_output);
        if (map_touch.pointed && !targeting())
            feedback("DRAG TO SELECT");
    }
    map_touch.seen_count = 0;
    for (const TouchPoint &point : now_down)
        if (point.down)
            map_touch.seen[map_touch.seen_count++] = point.id;
}

void poll_controls(u64 kDown, u64 kUp, u64 kHeld, HidAnalogStickState lstick, HidAnalogStickState rstick,
                   TouchPoint touch = {}, TouchPoint second_touch = {})
{
    uint64_t now = armGetSystemTick();
    float dt = (float)armTicksToNs(now - g_last_pump_tick) * 1e-9f;
    g_last_pump_tick = now;
    if (dt > 0.05f)
        dt = 0.05f;

    const bool battlefield = battlefield_active();
    if (battlefield && radar.open) {
        int rx0 = 0, ry0 = 0, rw0 = 0, rh0 = 0;
        if (!ra2_switch_radar_rect(&rx0, &ry0, &rw0, &rh0))
            close_radar(false);
        else
            radar.fit(rx0, ry0, rw0, rh0, tactical_rect());
    }
    if (battlefield && targeting() && wheel.layer)
        close_wheel();
    if (battlefield)
        update_trip(armTicksToNs(now));
    ControlMode next = !battlefield                     ? (g_in_play ? ControlMode::Pause : ControlMode::Menu)
                       : radar.active()                 ? ControlMode::Radar
                       : targeting()                    ? ControlMode::Placement
                       : wheel.layer == Wheel::Commands ? ControlMode::Commands
                       : wheel.layer                    ? ControlMode::Production
                       : selecting                      ? ControlMode::Drag
                                                        : ControlMode::Map;
    transition_to(next, kHeld & ~kDown);
    if (!touch.down && !second_touch.down)
        touch_blocked = false;
    if (armTicksToNs(now) < input_resume_ns) {
        blocked_buttons = ~u64(0);
        touch_blocked = true;
    }
    kDown &= ~blocked_buttons;
    kUp &= ~blocked_buttons;
    blocked_buttons &= kHeld;
    kHeld &= ~blocked_buttons;
    // Everything on the battlefield is written for the cursor on the right
    // stick. Put the left one in its place if the player wants it there.
    if (battlefield && graphics.cursor_on_left()) {
        std::swap(lstick, rstick);
        for (u64 *buttons : {&kDown, &kUp, &kHeld}) {
            constexpr u64 clicks = HidNpadButton_StickL | HidNpadButton_StickR;
            const u64 swapped = (*buttons & HidNpadButton_StickL ? u64(HidNpadButton_StickR) : 0) |
                                (*buttons & HidNpadButton_StickR ? u64(HidNpadButton_StickL) : 0);
            *buttons = (*buttons & ~clicks) | swapped;
        }
    }
    auto [lx, ly] = stick_motion(lstick, !battlefield || radar.active());
    auto [rx, ry] = stick_motion(rstick, true);
    const bool sticks_centered = !lx && !ly && !rx && !ry;

    // Thumbs brush the screen of a handheld. While the sticks or buttons are
    // in use, drop any touch until every finger has lifted.
    constexpr u64 actions = select_buttons | order_buttons | HidNpadButton_B | HidNpadButton_Y |
                            HidNpadButton_R | radar_button | group_buttons | HidNpadButton_Plus;
    static uint64_t pad_used_ns = 0;
    if ((kHeld & (actions | HidNpadButton_StickL | HidNpadButton_StickR)) || !sticks_centered)
        pad_used_ns = armTicksToNs(now);
    if (battlefield && !touch_blocked && (touch.down || second_touch.down || touch::busy()) && pad_used_ns &&
        armTicksToNs(now) - pad_used_ns < 250000000ULL) {
        touch_blocked = touch.down || second_touch.down;
        sidebar_touch = {};
        sidebar_radar_touch = overlay_radar_touch = false;
        poll_map_touch(false, touch, second_touch, false, armTicksToNs(now));
    }
    if (touch_blocked)
        touch.down = second_touch.down = false;
    precision_held = (kHeld & HidNpadButton_StickR) != 0;
    if (kDown & actions)
        after_selection = {};
    const bool l_held_now = (kHeld & HidNpadButton_L) != 0;
    // Only consecutive L+A presses count. Ignore the stick direction
    // pseudo-buttons libnx also reports when the player pans or aims.
    constexpr u64 gestures = actions | HidNpadButton_StickL | HidNpadButton_StickR;
    u64 pressed = kDown & gestures;
    if (pressed && !(pressed == HidNpadButton_A && (kHeld & HidNpadButton_L)))
        last_army_tap_ns = 0;
    int cx = (int)g_cursor_x;
    int cy = (int)g_cursor_y;
    if (kDown & HidNpadButton_Plus) {
        if (wheel.layer || radar.open || targeting())
            g_l3_used = true;
        if (wheel.layer) {
            close_wheel();
            cx = (int)g_cursor_x;
            cy = (int)g_cursor_y;
        }
        if (radar.open) {
            close_radar(false);
            cx = (int)g_cursor_x;
            cy = (int)g_cursor_y;
        }
        kDown = HidNpadButton_Plus;
        stop_held = false;
        l_modifier_held = false;
        press = {};
        release_map_modifiers();
    }
    if (kDown & (HidNpadButton_R | radar_button))
        finish_press();
    // Release before another control mode moves the cursor or takes over A.
    if (selecting && (!battlefield || (kDown & (HidNpadButton_R | radar_button | HidNpadButton_Plus)))) {
        release_selection(cx, cy);
    }

    if (menu_release_pending && (battlefield || armTicksToNs(now - menu_press_tick) >= 50000000))
        finish_menu_click();
    if (!battlefield) {
        // ---- Menu controls ----
        if (!g_in_play)
            g_slowmo = false;

        const bool movie = ra2port::movie_playing();
        const bool use_left = lx * lx + ly * ly > rx * rx + ry * ry;
        float cur_dx = use_left ? lx : rx;
        float cur_dy = use_left ? ly : ry;
        if (!movie && (cur_dx != 0.0f || cur_dy != 0.0f)) {
            float cursor_speed = 800.0f;
            g_cursor_x = std::clamp(g_cursor_x + cur_dx * cursor_speed * dt, 0.0f, (float)(g_game_w - 1));
            g_cursor_y = std::clamp(g_cursor_y + cur_dy * cursor_speed * dt, 0.0f, (float)(g_game_h - 1));
            if (cx != (int)g_cursor_x || cy != (int)g_cursor_y) {
                menu_cursor_dirty = true;
                menu_motion_pending = true;
            }
            cx = (int)g_cursor_x;
            cy = (int)g_cursor_y;
        }
        // The keyboard takes over input. Release everything held before it opens,
        // and ignore whatever closed it until that is let go.
        auto edit_text = [&] {
            finish_menu_click();
            post_lbutton(false, cx, cy);
            post_rbutton(false, cx, cy);
            release_menu_keys();
            if (escape_down)
                post_key(kVK_ESCAPE, escape_down = false);
            menu_touch = false;
            switch_open_keyboard();
            input_resume_ns = armTicksToNs(armGetSystemTick()) + keyboard_quiet_ns;
            kDown = kUp = 0;
        };
        // Handheld touch in menus: tap/drag controls directly, or tap an already-focused text field for swkbd.
        if (!movie) {
            if (touch.down) {
                int tx = std::clamp(touch.x, 0, g_game_w - 1);
                int ty = std::clamp(touch.y, 0, g_game_h - 1);
                if (!touch_down_prev) {
                    if (switch_text_input_active() && switch_focus_at(tx, ty)) {
                        edit_text();
                    } else {
                        menu_touch = true;
                        g_cursor_x = float(tx);
                        g_cursor_y = float(ty);
                        menu_cursor_dirty = true;
                        cx = tx;
                        cy = ty;
                        menu_click(true, tx, ty);
                    }
                } else if (menu_touch && (tx != cx || ty != cy)) {
                    g_cursor_x = float(tx);
                    g_cursor_y = float(ty);
                    menu_cursor_dirty = true;
                    cx = tx;
                    cy = ty;
                    if (g_lbutton_down)
                        post_mouse_move(tx, ty);
                    else
                        menu_motion_pending = true;
                }
            } else if (menu_touch) {
                menu_touch = false;
                menu_click(false, cx, cy);
            }
            if (switch_text_input_active()) {
                if (kDown & HidNpadButton_X)
                    edit_text();
                else if (kDown & HidNpadButton_Y)
                    tap_backspace();
            }
        } else if (menu_touch) {
            menu_touch = false;
            menu_click(false, cx, cy);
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
        // The D-pad jumps the cursor to the next button, setting or list row. On
        // screens without any it is the arrow keys.
        const u64 pad[] = {HidNpadButton_Left, HidNpadButton_Up, HidNpadButton_Right, HidNpadButton_Down};
        auto jump = [&](int direction, bool repeat) {
            finish_menu_click();
            if (movie || !ra2port_menu_jump(direction, repeat, &cx, &cy))
                return false;
            cx = std::clamp(cx, 0, g_game_w - 1);
            cy = std::clamp(cy, 0, g_game_h - 1);
            if (cx != int(g_cursor_x) || cy != int(g_cursor_y)) {
                g_cursor_x = float(cx);
                g_cursor_y = float(cy);
                menu_cursor_dirty = menu_motion_pending = true;
            }
            return true;
        };
        const uint64_t menu_ns = armTicksToNs(now);
        if (!(kHeld & menu_pad.button))
            menu_pad = {};
        for (int i = 0; i < 4; ++i) {
            const bool dragging = kHeld & select_buttons;
            if ((kDown & pad[i]) && (dragging || jump(i, false)))
                menu_pad = {dragging ? 0 : pad[i], menu_ns, menu_ns + 350000000};
            else
                menu_key(pad[i], kVK_LEFT + i);
        }
        if (menu_pad.button && menu_ns >= menu_pad.next_ns) {
            // A long list goes by faster after a while.
            const int i = int(std::find(pad, pad + 4, menu_pad.button) - pad);
            menu_pad.next_ns = menu_ns + (menu_ns - menu_pad.since_ns > 1500000000 ? 35000000 : 90000000);
            if ((kHeld & select_buttons) || !jump(i, true))
                menu_pad = {};
        }
        menu_key(HidNpadButton_Minus, kVK_RETURN);
        // Plus presses the dialog's own Back, Cancel or Resume. Without one, and
        // in movies, it is Escape (below).
        if ((kDown & HidNpadButton_Plus) && !movie && !(kHeld & select_buttons)) {
            finish_menu_click();
            const int back = ra2port_menu_back(&cx, &cy);
            if (back > 0) {
                cx = std::clamp(cx, 0, g_game_w - 1);
                cy = std::clamp(cy, 0, g_game_h - 1);
                g_cursor_x = float(cx);
                g_cursor_y = float(cy);
                menu_cursor_dirty = true;
                menu_click(true, cx, cy);
                menu_click(false, cx, cy);
            }
            if (back)
                kDown &= ~u64(HidNpadButton_Plus);
        }
        poll_map_touch(false, touch, second_touch, false, armTicksToNs(now));
    } else {
        // ---- Battlefield controls ----
        uint64_t now_ns = armTicksToNs(now);

        // Minus toggles the large radar, also out of a wheel.
        bool radar_closed_now = false;
        if ((kDown & radar_button) && !selecting) {
            if (radar.active()) {
                close_radar(!sticks_centered);
                radar_closed_now = true;
            } else {
                if (wheel.layer)
                    close_wheel();
                open_radar();
            }
            kDown &= ~u64(radar_button | HidNpadButton_R);
            g_l3_used = true;
        }

        const bool opening = !targeting() && !radar.active() && !radar_closed_now && (kDown & HidNpadButton_R);
        bool l3_held = (kHeld & HidNpadButton_StickL) != 0;
        if (kDown & HidNpadButton_StickL) {
            g_l3_used = false;
            g_l3_press_ns = now_ns;
        }
        if (wheel.layer || radar.active() || radar_closed_now || opening ||
            (l3_held && (kDown & (HidNpadButton_StickR | HidNpadButton_ZL))))
            g_l3_used = true;
        // Zoom with the other thumb: the D-pad beside a right map stick, X and Y
        // beside a left one.
        const u64 zoom_in = graphics.cursor_on_left() ? HidNpadButton_Up : HidNpadButton_X;
        const u64 zoom_out = graphics.cursor_on_left() ? HidNpadButton_Down : HidNpadButton_Y;
        if (l3_held && !wheel.layer && !radar.active() && !opening && (kDown & (zoom_in | zoom_out))) {
            double current = zoom_request.target ? zoom_request.target : ra2_native_zoom();
            double next = graphics.zoom.step(current, (kDown & zoom_in) != 0);
            zoom_request = {next, cx - map_view.full.x, cy - map_view.full.y};
            g_l3_used = true;
            kDown &= ~(zoom_in | zoom_out);
        }
        if ((kUp & HidNpadButton_StickL) && !g_l3_used && now_ns - g_l3_press_ns < 300000000ULL) {
            release_map_modifiers();
            tap_key(kVK_SPACE);
        }
        if (!wheel.layer && !radar.active() && !opening) {
            if (lx == 0 && ly == 0)
                suppress_pan = false;
            if (rx == 0 && ry == 0)
                suppress_aim = false;
            if (suppress_pan)
                lx = ly = 0;
            if (suppress_aim)
                rx = ry = 0;
        }

        if (!wheel.layer && !radar.active() && !opening && (lx || ly)) {
            if (l3_held)
                g_l3_used = true;
            pan_map(lx, ly, (l3_held ? 1800.f : 900.f) * dt);
        }

        poll_map_touch(!radar.active() && !wheel.layer && !opening && !radar_closed_now, touch, second_touch,
                       l_held_now, now_ns);

        if (radar.active()) {
            stop_held = false;
            l_modifier_held = false;
            sidebar_radar_touch = false;
            sidebar_touch = {};
            // Touch anywhere on the expanded radar to jump/scrub; lift to go.
            // Touching outside the panel dismisses it cleanly.
            if (touch.down) {
                if (!touch_down_prev) {
                    if (radar.contains(touch.x, touch.y))
                        overlay_radar_touch = true;
                    else
                        close_radar(false);
                }
                if (overlay_radar_touch && radar.active()) {
                    int tx = std::clamp(touch.x, radar.dx, radar.dx + radar.dw - 1);
                    int ty = std::clamp(touch.y, radar.dy, radar.dy + radar.dh - 1);
                    int sx = 0, sy = 0;
                    if (radar.to_source(tx, ty, sx, sy))
                        ra2_switch_radar_jump(sx, sy);
                    g_cursor_x = float(tx);
                    g_cursor_y = float(ty);
                }
            } else if (overlay_radar_touch) {
                close_radar(false);
            }
            if (radar.active()) {
                const bool use_left = lx * lx + ly * ly > rx * rx + ry * ry;
                float mdx = use_left ? lx : rx, mdy = use_left ? ly : ry;
                if (mdx != 0.0f || mdy != 0.0f) {
                    float speed = (precision_held ? 240.0f : 800.0f) * dt;
                    g_cursor_x = std::clamp(g_cursor_x + mdx * speed, float(radar.dx), float(radar.dx + radar.dw - 1));
                    g_cursor_y = std::clamp(g_cursor_y + mdy * speed, float(radar.dy), float(radar.dy + radar.dh - 1));
                }
                if (kDown & (HidNpadButton_B | HidNpadButton_R)) {
                    close_radar(!sticks_centered);
                } else if (kDown & select_buttons) {
                    int sx = 0, sy = 0;
                    if (radar.to_source(int(g_cursor_x), int(g_cursor_y), sx, sy))
                        ra2_switch_radar_jump(sx, sy);
                    close_radar(!sticks_centered);
                } else if (kDown & (targeting() || !g_hud_mobile ? u64(HidNpadButton_ZL) : order_buttons)) {
                    int sx = 0, sy = 0;
                    const bool attack = l_held_now || !(kDown & HidNpadButton_ZL);
                    if (!targeting() && radar.to_source(int(g_cursor_x), int(g_cursor_y), sx, sy)) {
                        release_map_modifiers();
                        MapOrder{sx, sy, attack}.post();
                    }
                    close_radar(!sticks_centered);
                }
            }
        } else if (wheel.layer || opening) {
            stop_held = false;
            l_modifier_held = false;
            sidebar_radar_touch = false;
            sidebar_touch = {};
            // Handle release inside the wheel branch. A simultaneous A/ZR
            // cannot confirm the old choice, select the army or start a drag.
            update_wheel_button(kDown, kHeld);
            auto previous = wheel.layer;
            int previous_tab = wheel.tab, previous_page = wheel.page;
            if (wheel.layer || opening)
                wheel_input(kDown, lstick, rstick, now_ns, opening && !wheel.layer && l_held_now);
            if (wheel.layer && (previous != wheel.layer || previous_page != wheel.page ||
                                (previous_tab != wheel.tab && wheel.layer == Wheel::Items))) {
                wheel_aim.read(lstick, rstick, wheel.size());
                wheel_aim.carry();
            }
            if (!wheel.layer) {
                suppress_pan = lx != 0 || ly != 0;
                suppress_aim = rx != 0 || ry != 0;
            }
        } else if (!radar_closed_now) {
            // Direct handheld touch on the sidebar: radar jumps/scrubs camera,
            // and tabs/cameos/buttons click cleanly without disturbing the map reticle.
            if (!selecting) {
                if (touch.down) {
                    int rx0 = 0, ry0 = 0, rw0 = 0, rh0 = 0;
                    const bool radar_online = ra2_switch_radar_rect(&rx0, &ry0, &rw0, &rh0) != 0;
                    const bool in_sidebar_radar = radar_online && touch.x >= rx0 && touch.y >= ry0 &&
                                                  touch.x < rx0 + rw0 && touch.y < ry0 + rh0;
                    const bool on_sidebar = touch.x >= g_game_w - 168 && touch.x < g_game_w &&
                                            touch.y >= 0 && touch.y < g_game_h;
                    if (!touch_down_prev) {
                        const bool twice = radar_tap_ns && now_ns - radar_tap_ns < 400000000ull;
                        radar_tap_ns = 0;
                        if (in_sidebar_radar && twice && !targeting()) {
                            touch::cancel(map_touch_output);
                            open_radar();
                        } else if (in_sidebar_radar) {
                            sidebar_radar_touch = true;
                            radar_tap_ns = now_ns;
                        } else if (on_sidebar && !targeting()) {
                            sidebar_touch = {true, touch.x, touch.y};
                        }
                    }
                    if (std::hypot(float(touch.x - sidebar_touch.x), float(touch.y - sidebar_touch.y)) > 20.f)
                        sidebar_touch = {};
                    if (sidebar_radar_touch) {
                        if (radar_online)
                            ra2_switch_radar_jump(touch.x, touch.y);
                        else
                            sidebar_radar_touch = false;
                    }
                } else {
                    sidebar_radar_touch = false;
                    if (sidebar_touch.down && !sidebar_queue_action(sidebar_touch.x, sidebar_touch.y, false))
                        choose_icon(sidebar_touch.x, sidebar_touch.y, false, false);
                    sidebar_touch = {};
                }
            } else {
                sidebar_touch = {};
            }
            if (!radar.active())
                aim_pointer({rx, ry}, dt, now_ns, precision_held, lx || ly,
                            l_held_now || !tactical_rect().contains(int(g_cursor_x), int(g_cursor_y)));
            cx = int(g_cursor_x);
            cy = int(g_cursor_y);
            if (!radar.active()) {
                if (targeting())
                    placement_buttons(kDown, kHeld, cx, cy, now_ns);
                else
                    map_buttons(kDown, kHeld, now_ns, lx || ly);
            }
        }
    }

    touch_down_prev = touch.down;

    // Global Plus hotkey (Esc / Options menu)
    if (kDown & HidNpadButton_Plus)
        post_key(kVK_ESCAPE, escape_down = true);
    if ((kUp & HidNpadButton_Plus) && escape_down)
        post_key(kVK_ESCAPE, escape_down = false);

    // Fast pan and precise aim can be used together without changing graphics.
    constexpr u64 clicks = HidNpadButton_StickL | HidNpadButton_StickR;
    if (sticks_centered && (kHeld & clicks) == clicks && (kDown & clicks)) {
        graphics.cycle();
        g_l3_used = true;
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
        update_attack_mode();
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
            if (radar.open)
                close_radar(false);
            menu_touch = sidebar_radar_touch = false;
            post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
            post_rbutton(false, (int)g_cursor_x, (int)g_cursor_y);
            saved_x = g_cursor_x;
            saved_y = g_cursor_y;
            saved_w = g_game_w;
            saved_h = g_game_h;
        }
        g_game_w = g_dialog_w = width;
        g_game_h = g_dialog_h = height;
        press = {};
        cursor_lock = {};
        g_cursor_x = width * 0.5f;
        g_cursor_y = height * 0.5f;
        menu_motion_pending = true;
    } else if (g_dialog_w) {
        finish_menu_click();
        post_lbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        post_rbutton(false, (int)g_cursor_x, (int)g_cursor_y);
        g_dialog_w = g_dialog_h = 0;
        g_game_w = saved_w;
        g_game_h = saved_h;
        menu_motion_pending = false;
        const auto area = pointer_area(false);
        move_pointer(int(std::clamp(saved_x, area.x, area.x + area.w - 1)),
                     int(std::clamp(saved_y, area.y, area.y + area.h - 1)));
    }
}
