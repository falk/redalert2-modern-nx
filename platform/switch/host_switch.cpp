// SPDX-License-Identifier: GPL-3.0-or-later
// Nintendo Switch host implementation for ra2_port:
// - deko3d 2D presenter (widescreen 16:9, pixel-art or linear scaling)
// - libnx audren audio backend
// - Dual analog sticks + Joy-Con/Pro Controller buttons
// - Native enhancements hooks (ra2_enh_*)
#include "host_switch.hpp"
#include "graphics.hpp"
#include "asset_pack.hpp"
#include "workers.hpp"
#include "construction.hpp"
#include "deko_renderer.hpp"
#include "step_pacer.hpp"
#include "audio_switch.hpp"
#include "../sdl/touch.hpp"
#include "ra2port/win32_port.hpp"

#include <switch.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <pthread.h>

// Weak hooks provided by ra2/glue/ and port/src/user32.cpp.
namespace ra2port { void set_key_state(int vk, bool down); }
extern "C" int ra2port_menu_shown(void);
extern "C" int ra2port_resolve_point(const char *spec, int *x, int *y);
extern "C" int ra2port_text_input_wanted(void);
extern "C" int ra2port_focus_at(int x, int y);
extern "C" int ra2port_text_input_get(char *out, int cap);
extern "C" __attribute__((weak)) int ra2_native_new_edit_focused(void) { return 0; }
extern "C" __attribute__((weak)) int ra2_native_scroll_map(int, int, int, int) { return 0; }
extern "C" void ra2_native_zoom_by(double, double, double);
extern "C" double ra2_native_zoom(void);
extern "C" void ra2_switch_deselect_all(void);
extern "C" int ra2_switch_select_army(int);
extern "C" int ra2_switch_query_hud(int *, int *, int *, int *, int *, int *);
extern "C" bool ra2_switch_draw_map(void);
extern "C" void ra2_switch_stop_cursor_thread(void);
extern "C" int ra2port_stop_threads(void); // port/src/run_progress.cpp

extern "C" int ra2_switch_tab_count(int);
extern "C" int ra2_switch_open_tab(int);
extern "C" int ra2_switch_sidebar(int, int, int, int *, int *);

namespace {

ra2switch::DekoRenderer g_renderer;
PadState g_pad;
bool g_pad_init = false;
pthread_t g_main_thread;
bool g_main_thread_set = false;
bool g_quit_requested = false;
uint64_t g_host_init_tick = 0;
int g_render_scale = 1;
int g_hud_bldg_pct = -1;
int g_hud_bldg_ready = 0;
int g_hud_unit_pct = -1;
int g_hud_unit_ready = 0;
#include "controls.inc"

// The game's cursor picture. The game hides it briefly while it draws in its
// place, so keep showing it through those gaps.
ra2switch::NativeCursor native_cursor;
uint64_t cursor_seen_tick = 0;
bool cursor_shown = false;

bool system_cursor = true; // Windows' own cursor count, from the port's user32

void refresh_cursor()
{
    const uint64_t now = armGetSystemTick();
    const uint32_t serial = native_cursor.serial;
    if (ra2_switch_cursor(&native_cursor, radar.active(), system_cursor))
        cursor_seen_tick = now;
    const bool shown = cursor_seen_tick && armTicksToNs(now - cursor_seen_tick) < 150000000ULL;
    if (serial != native_cursor.serial || shown != cursor_shown)
        menu_cursor_dirty = true;
    cursor_shown = shown;
}

void overlay_cursor(ra2switch::DekoRenderer::OverlayState &overlay)
{
    refresh_cursor();
    if (!cursor_shown || overlay.wheel.layer || ra2port::movie_playing() || g_game_w <= 0 || g_game_h <= 0)
        return;
    overlay.cursor = &native_cursor;
    overlay.cursor_u = (g_cursor_x + .5f) / g_game_w;
    overlay.cursor_v = (g_cursor_y + .5f) / g_game_h;
    overlay.cursor_scale = graphics.cursor_scale();
}

bool switch_text_input_active()
{
    return ra2port_text_input_wanted() || ra2_native_new_edit_focused();
}

bool switch_focus_at(int x, int y)
{
    return ra2port_focus_at(x, y) != 0;
}

static void enable_hd_pack(bool enabled)
{
    if (ra2switch::assets::enable(enabled))
        ra2_switch_redraw_map();
}

static SwkbdTextCheckResult check_keyboard_text(char *text, size_t size)
{
    if (text_supported(text))
        return SwkbdTextCheckResult_OK;
    snprintf(text, size, "The game can only show Western European letters and symbols.");
    return SwkbdTextCheckResult_Bad;
}

void switch_open_keyboard()
{
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0)))
        return;
    char current[128]{};
    const int length = ra2port_text_input_get(current, int(sizeof current));
    char initial[2 * sizeof current]{};
    text_to_utf8(current, initial);
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetStringLenMax(&kbd, std::max(48, length));
    swkbdConfigSetTextCheckCallback(&kbd, check_keyboard_text);
    if (initial[0])
        swkbdConfigSetInitialText(&kbd, initial);
    ra2switch::audio_set_paused(true);
    char result[512]{};
    Result rc = swkbdShow(&kbd, result, sizeof result);
    swkbdClose(&kbd);
    ra2switch::audio_set_paused(false);
    g_last_pump_tick = armGetSystemTick();
    if (R_SUCCEEDED(rc)) {
        replace_text(length, result);
        menu_cursor_dirty = true;
    }
}

bool map_touch_to_game(int tx, int ty, int &gx, int &gy)
{
    if (g_game_w <= 0 || g_game_h <= 0)
        return false;
    float game_aspect = float(g_game_w) / float(g_game_h);
    float screen_aspect = 1280.0f / 720.0f;
    float dx = 0.0f, dy = 0.0f, dw = 1280.0f, dh = 720.0f;
    if (game_aspect > screen_aspect) {
        dh = 1280.0f / game_aspect;
        dy = (720.0f - dh) * 0.5f;
    } else if (game_aspect < screen_aspect) {
        dw = 720.0f * game_aspect;
        dx = (1280.0f - dw) * 0.5f;
    }
    if (tx < dx || ty < dy || tx >= dx + dw || ty >= dy + dh)
        return false;
    gx = std::clamp(int((tx - dx) * g_game_w / dw), 0, g_game_w - 1);
    gy = std::clamp(int((ty - dy) * g_game_h / dh), 0, g_game_h - 1);
    return true;
}

void *host_create_window(const char *title, int width, int height)
{
    (void)title;
    if (width > 0 && height > 0) {
        g_game_w = width;
        g_game_h = height;
        g_cursor_x = (float)width * 0.5f;
        g_cursor_y = (float)height * 0.5f;
        menu_motion_pending = true; // The game's pointer starts elsewhere
    }
    if (!g_renderer.init()) {
        fprintf(stderr, "host_switch: deko3d init failed\n");
    }
    if (!g_pad_init) {
        g_main_thread = pthread_self();
        g_main_thread_set = true;
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&g_pad);
        hidInitializeTouchScreen();
        g_pad_init = true;
    }
    g_last_pump_tick = armGetSystemTick();
    g_host_init_tick = g_last_pump_tick;
    // Return a non-null sentinel window handle.
    return (void *)(uintptr_t)0x53574954u;
}

void host_pump_events()
{
    if (g_main_thread_set && !pthread_equal(pthread_self(), g_main_thread)) {
        return;
    }
    if (!appletMainLoop()) {
        g_quit_requested = true;
        HWND w = ra2port::main_window();
        if (w) ra2port::post_message(w, kWM_CLOSE, 0, 0);
        return;
    }

    if (!g_pad_init) return;

    padUpdate(&g_pad);
    // Menus, the sidebar and the radar follow the first finger. The second
    // one is for battlefield gestures.
    TouchPoint touch[2];
    HidTouchScreenState ts{};
    if (hidGetTouchScreenStates(&ts, 1) > 0)
        for (int i = 0; i < std::min<int>(ts.count, 2); ++i) {
            int gx = 0, gy = 0;
            if (map_touch_to_game(int(ts.touches[i].x), int(ts.touches[i].y), gx, gy))
                touch[i] = {true, gx, gy, ts.touches[i].finger_id};
        }
    if (!battlefield_active())
        refresh_cursor();
    poll_controls(padGetButtonsDown(&g_pad), padGetButtonsUp(&g_pad), padGetButtons(&g_pad),
                  padGetStickPos(&g_pad, 0), padGetStickPos(&g_pad, 1), touch[0], touch[1]);
}

static uint32_t g_present_count = 0;
static uint32_t g_play_present_count = 0;
static int g_capture_enabled = -1;

// Lightweight Switch telemetry (boot -> menu -> skirmish load -> steady in-game FPS + fs_op counts).
static uint64_t g_load_start_tick = 0;
static unsigned long g_load_fs_start[ra2port::FS_OP_KINDS] = {};
static bool g_logged_first_frame = false;
static bool g_logged_first_play = false;
static uint64_t g_last_frame_tick = 0;
static uint64_t g_win_start_tick = 0;
static uint32_t g_win_frames = 0;
static double g_win_present_ms_sum = 0.0;
static double g_win_present_ms_max = 0.0;
static double g_win_upload_ms_sum = 0.0;
static double g_win_vsync_ms_sum = 0.0;
static double g_win_frame_ms_max = 0.0;
static uint32_t g_win_steps = 0;
static double g_win_work_ms_sum = 0.0;
static uint64_t g_last_post_present_tick = 0;
static double g_post_dts[60] = {};
static uint32_t g_post_dt_count = 0;

static void log_fs_stats(const char *tag, double elapsed_ms, const unsigned long *base)
{
    unsigned long st = ra2port::fs_op_count(ra2port::FS_STAT) - (base ? base[ra2port::FS_STAT] : 0);
    unsigned long ls = ra2port::fs_op_count(ra2port::FS_LIST) - (base ? base[ra2port::FS_LIST] : 0);
    unsigned long op = ra2port::fs_op_count(ra2port::FS_OPEN) - (base ? base[ra2port::FS_OPEN] : 0);
    unsigned long rd = ra2port::fs_op_count(ra2port::FS_READ) - (base ? base[ra2port::FS_READ] : 0);
    unsigned long sk = ra2port::fs_op_count(ra2port::FS_SEEK) - (base ? base[ra2port::FS_SEEK] : 0);
    fprintf(stderr, "perf: %s=%.1f ms | fs open=%lu read=%lu seek=%lu stat=%lu list=%lu\n",
            tag, elapsed_ms, op, rd, sk, st, ls);
    printf("perf: %s=%.1f ms | fs open=%lu read=%lu seek=%lu stat=%lu list=%lu\n",
           tag, elapsed_ms, op, rd, sk, st, ls);
}

static int g_autotest_enabled = -1;
static int g_autotest_stage = 0; // 0=SinglePlayer(@ctl=1667), 1=Skirmish(@ctl=1401), 2=StartGame(@ctl=1559), 3=done
static uint32_t g_autotest_wait_until = 30;
static bool g_autotest_btn_down = false;
static int g_autotest_x = 0, g_autotest_y = 0;

void run_script_clicks()
{
    if (g_autotest_enabled < 0) {
        FILE *f = fopen("sdmc:/switch/ra2_autotest.flag", "r");
        g_autotest_enabled = (f != nullptr) ? 1 : 0;
        if (f) fclose(f);
    }
    if (g_autotest_enabled != 1 || g_autotest_stage >= 3 || g_in_play) return;

    if (g_autotest_btn_down) {
        if (g_present_count >= g_autotest_wait_until) {
            g_autotest_btn_down = false;
            post_mouse_move(g_autotest_x, g_autotest_y);
            post_lbutton(false, g_autotest_x, g_autotest_y);
            ++g_autotest_stage;
            g_autotest_wait_until = g_present_count + 45;
        }
        return;
    }

    if (g_present_count < g_autotest_wait_until) return;

    static const char *const kSpecs[3] = { "ctl=1667", "ctl=1401", "ctl=1559" };
    static uint32_t s_seen_frame[3] = { 0, 0, 0 };
    int x = 0, y = 0;
    if (ra2port_resolve_point(kSpecs[g_autotest_stage], &x, &y)) {
        if (s_seen_frame[g_autotest_stage] == 0) {
            s_seen_frame[g_autotest_stage] = g_present_count;
            return;
        }
        // Wait 45 frames (~0.75s at 60fps) after the dialog control appears so shutter animations finish.
        if (g_present_count < s_seen_frame[g_autotest_stage] + 45) return;
        fprintf(stderr, "host_switch: autotest stage %d (%s) -> click (%d, %d) at frame %u\n",
                g_autotest_stage, kSpecs[g_autotest_stage], x, y, g_present_count);
        printf("host_switch: autotest stage %d (%s) -> click (%d, %d) at frame %u\n",
               g_autotest_stage, kSpecs[g_autotest_stage], x, y, g_present_count);
        if (g_autotest_stage == 2) {
            g_load_start_tick = armGetSystemTick();
            for (int i = 0; i < ra2port::FS_OP_KINDS; ++i) {
                g_load_fs_start[i] = ra2port::fs_op_count((ra2port::FsOp)i);
            }
        }
        g_autotest_x = x;
        g_autotest_y = y;
        post_mouse_move(x, y);
        post_lbutton(true, x, y);
        g_autotest_btn_down = true;
        g_autotest_wait_until = g_present_count + 4;
    }
}

void dump_frame_ppm(const char *path, const void *pixels, int width, int height, int pitch, int bits)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", width, height);
    const uint8_t *src = (const uint8_t *)pixels;
    for (int y = 0; y < height; ++y) {
        const uint8_t *row = src + (size_t)y * (size_t)pitch;
        if (bits == 16) {
            for (int x = 0; x < width; ++x) {
                uint16_t p = ((const uint16_t *)row)[x];
                uint8_t rgb[3] = {
                    (uint8_t)(((p >> 11) & 0x1F) * 255 / 31),
                    (uint8_t)(((p >> 5)  & 0x3F) * 255 / 63),
                    (uint8_t)((p & 0x1F) * 255 / 31),
                };
                fwrite(rgb, 1, 3, f);
            }
        } else if (bits == 32) {
            for (int x = 0; x < width; ++x) {
                const uint8_t *px = row + x * 4;
                uint8_t rgb[3] = { px[2], px[1], px[0] };
                fwrite(rgb, 1, 3, f);
            }
        }
    }
    fclose(f);
}

#ifdef RA2_SWITCH_COMBAT_TEST
#include "switch_combat.inc"
#endif

// Waits for the next game step and shows the cursor and map view moving until then.
ra2switch::StepPacer pacer;
// The last battlefield picture, and the cursor picture in it: its pixels change with the serial.
ra2switch::DekoRenderer::OverlayState shown;
uint32_t shown_cursor = 0;
bool shown_battlefield = false;

void count_picture(uint64_t started, uint64_t done);

void present_now(const void *pixels, int width, int height, int pitch, int bits)
{
    uint64_t t_now = armGetSystemTick();
    const bool battlefield = battlefield_active();
    // The engine draws the whole options panel at (0,0) in a larger
    // DirectDraw primary. Keep its original pitch when cropping the rows.
    if (g_in_play && g_dialog_w > 0 && g_dialog_h > 0 &&
        g_dialog_w <= width && g_dialog_h <= height) {
        width = g_dialog_w;
        height = g_dialog_h;
    }
    if (width > 0 && height > 0) {
        g_game_w = width;
        g_game_h = height;
    }
    ++g_present_count;
    if (!g_logged_first_frame) {
        g_logged_first_frame = true;
        double ms = (double)armTicksToNs(t_now - g_host_init_tick) * 1e-6;
        log_fs_stats("first_frame", ms, nullptr);
    }
    run_script_clicks();
    if (g_capture_enabled < 0) {
        FILE *cf = fopen("sdmc:/switch/ra2_capture.flag", "r");
        g_capture_enabled = (cf != nullptr) ? 1 : 0;
        if (cf) fclose(cf);
    }
    if (battlefield) {
        ++g_play_present_count;
        if (!g_logged_first_play) {
            g_logged_first_play = true;
            if (g_load_start_tick) {
                double load_ms = (double)armTicksToNs(t_now - g_load_start_tick) * 1e-6;
                log_fs_stats("skirmish_load", load_ms, g_load_fs_start);
            } else {
                double ms = (double)armTicksToNs(t_now - g_host_init_tick) * 1e-6;
                log_fs_stats("first_play_frame", ms, nullptr);
            }
            g_win_start_tick = t_now;
            g_last_frame_tick = t_now;
            g_win_frames = 0;
            g_win_present_ms_sum = 0.0;
            g_win_present_ms_max = 0.0;
            g_win_upload_ms_sum = 0.0;
            g_win_vsync_ms_sum = 0.0;
            g_win_frame_ms_max = 0.0;
            g_win_steps = 0;
            g_win_work_ms_sum = 0.0;
            g_last_post_present_tick = 0;
            g_post_dt_count = 0;
            fflush(stderr);
        } else {
            double dt_ms = (double)armTicksToNs(t_now - g_last_frame_tick) * 1e-6;
            g_last_frame_tick = t_now;
            if (dt_ms > g_win_frame_ms_max) g_win_frame_ms_max = dt_ms;
        }
        if (g_capture_enabled == 1 &&
            (g_play_present_count == 2 || g_play_present_count == 20 || g_play_present_count == 60)) {
            char path[128];
            snprintf(path, sizeof path, "sdmc:/switch/ra2_play_%u.ppm", g_play_present_count);
            dump_frame_ppm(path, pixels, width, height, pitch, bits);
            fprintf(stderr, "host_switch: IN-GAME frame %u (%dx%d %dbpp)\n", g_play_present_count, width, height, bits);
        }
    } else if (g_present_count % 60 == 0) {
        double ms = (double)armTicksToNs(t_now - g_host_init_tick) * 1e-6;
        fprintf(stderr, "perf: menu f=%u t=%.1fms stage=%d | fs rd=%lu sk=%lu\n",
                g_present_count, ms, g_autotest_stage,
                ra2port::fs_op_count(ra2port::FS_READ), ra2port::fs_op_count(ra2port::FS_SEEK));
        printf("perf: menu f=%u t=%.1fms stage=%d | fs rd=%lu sk=%lu\n",
               g_present_count, ms, g_autotest_stage,
               ra2port::fs_op_count(ra2port::FS_READ), ra2port::fs_op_count(ra2port::FS_SEEK));
    }
    // Poll live dual-pane production HUD state from RA2 engine once per in-game frame
    if (battlefield) {
        ra2_switch_query_hud(&g_hud_bldg_pct, &g_hud_bldg_ready,
                             &g_hud_unit_pct, &g_hud_unit_ready,
                             &g_hud_placing, &g_hud_sel_count);
        ra2_switch_selection(&g_hud_mobile, &g_hud_deploys, &g_hud_rally);
        if (force_fire_target && (g_hud_placing || !g_hud_sel_count)) {
            force_fire_target = false;
            placement_pressed = false;
        }
    }

    ra2switch::DekoRenderer::OverlayState overlay;
    overlay.menu = !battlefield;
    if (battlefield) {
        if (map_view.valid(width, height))
            overlay.map = map_view;
        if (!targeting() && wheel.layer == Wheel::Commands)
            ra2_switch_commands(&wheel.commands);
        if (radar.active())
            overlay.radar = radar;
        if (!targeting()) {
            overlay.wheel = wheel;
            if (wheel.layer)
                overlay.wheel.faction = ra2_switch_wheel_faction();
        }
        overlay.wheel.waiting[0] = construction.lines[0].size;
        overlay.wheel.waiting[1] = construction.lines[1].size;
        overlay.wheel.latest = construction.ready();
        overlay.wheel.prompt = battlefield_prompt(armTicksToNs(t_now), overlay.wheel.latest);
    }
    overlay_cursor(overlay);
    overlay.rcas_sharpness = graphics.sharpness();
    overlay.effects = graphics.effects();
    overlay.hud_bldg_frac  = battlefield ? (g_hud_bldg_ready ? 2.0f : (g_hud_bldg_pct >= 0 ? (float)g_hud_bldg_pct * 0.01f : -1.0f)) : -1.0f;
    overlay.hud_unit_frac  = battlefield ? (g_hud_unit_ready ? 2.0f : (g_hud_unit_pct >= 0 ? (float)g_hud_unit_pct * 0.01f : -1.0f)) : -1.0f;
    overlay.slowmo         = battlefield && g_slowmo;
    overlay.time_s         = (float)((double)armTicksToNs(t_now - g_host_init_tick) * 1e-9);
    const bool use_pack = battlefield && bits == 16 && graphics.shows_artwork() &&
                          overlay.map.valid(width,height) && overlay.map.shows_artwork();
    if (battlefield) enable_hd_pack(use_pack);
    if (use_pack) {
        const float scale = overlay.map.scale();
        pixels = ra2switch::assets::compose(pixels, width, height, pitch, overlay.map);
        overlay.map_detail = overlay.map.scale() / scale;
    }
    bool linear_flt = (graphics.current[0] != 0);
    uint64_t t_p0 = armGetSystemTick();
    g_renderer.present(pixels, width, height, pitch, bits, linear_flt, &overlay);
    shown = overlay;
    shown_cursor = overlay.cursor ? overlay.cursor->serial : 0;
    shown_battlefield = battlefield;
    if (battlefield) {
        const uint64_t t_p1 = armGetSystemTick();
#ifdef RA2_SWITCH_COMBAT_TEST
        if (g_last_post_present_tick)
            combat_sample(g_last_post_present_tick, t_now, t_p1);
#endif
        count_picture(t_p0, t_p1);
    }
}

// Every picture of the battlefield, with or without a new game step.
void count_picture(uint64_t t_p0, uint64_t t_p1)
{
    pacer.submitted(armTicksToNs(t_p1));
    double p_ms = (double)armTicksToNs(t_p1 - t_p0) * 1e-6;
    if (g_logged_first_play) {
        ++g_win_frames;
        if (g_last_post_present_tick != 0 && g_post_dt_count < 60) {
            g_post_dts[g_post_dt_count++] = (double)armTicksToNs(t_p1 - g_last_post_present_tick) * 1e-6;
        }
        g_last_post_present_tick = t_p1;
        g_win_present_ms_sum += p_ms;
        g_win_upload_ms_sum  += g_renderer.last_upload_ms();
        g_win_vsync_ms_sum   += g_renderer.last_vsync_wait_ms();
        if (p_ms > g_win_present_ms_max) g_win_present_ms_max = p_ms;
        if (g_win_frames == 60) {
            double win_s = (double)armTicksToNs(t_p1 - g_win_start_tick) * 1e-9;
            double fps = win_s > 0.0 ? (double)g_win_frames / win_s : 0.0;
            double avg_frame_ms = win_s * 1000.0 / (double)g_win_frames;
            double avg_pres_ms = g_win_present_ms_sum / (double)g_win_frames;
            double avg_up_ms = g_win_upload_ms_sum / (double)g_win_frames;
            double avg_vs_ms = g_win_vsync_ms_sum / (double)g_win_frames;
            double avg_game_ms = std::max(0.0, avg_frame_ms - avg_pres_ms);
            double p50 = 0.0, p95 = 0.0, p99 = 0.0, pmax = 0.0;
            int over18 = 0, over25 = 0;
            if (g_post_dt_count > 0) {
                std::sort(g_post_dts, g_post_dts + g_post_dt_count);
                p50 = g_post_dts[g_post_dt_count / 2];
                p95 = g_post_dts[(g_post_dt_count * 95) / 100];
                p99 = g_post_dts[(g_post_dt_count * 99) / 100];
                pmax = g_post_dts[g_post_dt_count - 1];
                for (uint32_t k = 0; k < g_post_dt_count; ++k) {
                    if (g_post_dts[k] > 18.0) ++over18;
                    if (g_post_dts[k] > 25.0) ++over25;
                }
            }
            const double steps = win_s > 0.0 ? g_win_steps / win_s : 0.0;
            const double work_ms = g_win_steps ? g_win_work_ms_sum / g_win_steps : 0.0;
            const double map_ms = double(pacer.cost[ra2switch::StepPacer::Map]) * 1e-6;
            if (g_autotest_enabled == 1)
                fprintf(stderr, "perf: in-game f=%u fps=%.1f game=%.2fms up=%.2fms vsync=%.2fms | pace p50=%.2f p95=%.2f p99=%.2f max=%.2f (>18ms=%d >25ms=%d) | steps=%.1f work=%.2fms map=%.2fms\n",
                    g_play_present_count, fps, avg_game_ms, avg_up_ms, avg_vs_ms, p50, p95, p99, pmax, over18, over25, steps, work_ms, map_ms);
            if (g_autotest_enabled == 1 && g_play_present_count % 1800 == 1)
                fflush(stderr);
            printf("perf: in-game f=%u fps=%.1f game=%.2fms up=%.2fms vsync=%.2fms | pace p50=%.2f p95=%.2f p99=%.2f max=%.2f (>18ms=%d >25ms=%d) | steps=%.1f work=%.2fms map=%.2fms\n",
                   g_play_present_count, fps, avg_game_ms, avg_up_ms, avg_vs_ms, p50, p95, p99, pmax, over18, over25, steps, work_ms, map_ms);
            g_win_start_tick = t_p1;
            g_win_frames = 0;
            g_win_present_ms_sum = 0.0;
            g_win_present_ms_max = 0.0;
            g_win_upload_ms_sum = 0.0;
            g_win_vsync_ms_sum = 0.0;
            g_win_frame_ms_max = 0.0;
            g_win_steps = 0;
            g_win_work_ms_sum = 0.0;
            g_post_dt_count = 0;
        }
    }
}

// Animated cursors erase, save and redraw on the primary surface. Submit the
// finished picture once at the end of Main_Loop, after all those writes.
struct PendingFrame {
    const void *pixels;
    int width, height, pitch, bits;
};
PendingFrame pending{};
uint64_t last_submit_tick = 0;

void host_frame(int)
{
    if (!pending.pixels) return;
    const PendingFrame frame = pending;
    pending = {};
    last_submit_tick = armGetSystemTick();
    menu_cursor_dirty = false;
    present_now(frame.pixels, frame.width, frame.height, frame.pitch, frame.bits);
}

void game_frame(int frame)
{
    finish_control_frame();
    update_construction();
    host_frame(frame);
#ifdef RA2_SWITCH_COMBAT_TEST
    combat_test_frame(frame);
#endif
}

void pump_menu_frame()
{
    if ((!pending.pixels && !menu_cursor_dirty) ||
        armTicksToNs(armGetSystemTick() - last_submit_tick) < menu_frame_ns) return;
    if (pending.pixels) {
        host_frame(0);
    } else {
        // Only the overlay moved. Reuse the GPU texture, without a CPU
        // framebuffer read, staging copy, or advancing the movie.
        last_submit_tick = armGetSystemTick();
        ra2switch::DekoRenderer::OverlayState overlay;
        overlay.menu = true;
        overlay.rcas_sharpness = graphics.sharpness();
        overlay.effects = graphics.effects();
        overlay_cursor(overlay);
        menu_cursor_dirty = false;
        shown_battlefield = false;
        g_renderer.present(nullptr, g_game_w, g_game_h, 0, 0, graphics.current[0] != 0, &overlay);
    }
}

// The display as StepPacer uses it, on the battlefield.
struct StepDisplay {
    static uint64_t now() { return armTicksToNs(armGetSystemTick()); }

    static Event event;
    static bool has_event()
    {
        static const bool ready = [] {
            ViDisplay display;
            const bool ok = R_SUCCEEDED(viInitialize(ViServiceType_Default)) && R_SUCCEEDED(viOpenDefaultDisplay(&display)) &&
                            R_SUCCEEDED(viGetDisplayVsyncEvent(&display, &event));
            printf("host_switch: game steps follow the %s\n", ok ? "display" : "timer");
            return ok;
        }();
        return ready;
    }
    static bool wait_event(uint64_t timeout) { return R_SUCCEEDED(eventWait(&event, timeout)); }
    static void sleep(uint64_t time) { svcSleepThread(int64_t(time)); }

    static void poll() { host_pump_events(); }

    // Where the player has moved the camera so far. If the game moves it, that waits for the next step.
    int view_x = 0, view_y = 0;
    ra2switch::DekoRenderer::OverlayState overlay;

    StepDisplay() { ra2_switch_view(&view_x, &view_y); }

    bool moved(ra2switch::StepPacer::Picture kind)
    {
        if (!shown_battlefield || !battlefield_active())
            return false;
        if (kind == ra2switch::StepPacer::Map) {
            int x = view_x, y = view_y;
            return ra2_switch_view(&x, &y) && (x != view_x || y != view_y);
        }
        overlay = shown;
        overlay.cursor = nullptr;
        overlay_cursor(overlay);
        return bool(overlay.cursor) != bool(shown.cursor) ||
               (overlay.cursor && (overlay.cursor_u != shown.cursor_u || overlay.cursor_v != shown.cursor_v ||
                                   overlay.cursor->serial != shown_cursor));
    }

    void draw(ra2switch::StepPacer::Picture kind)
    {
        if (kind == ra2switch::StepPacer::Map) {
            ra2_switch_view(&view_x, &view_y);
            track_box();
            if (ra2_switch_draw_map())
                host_frame(0);
            return;
        }
        const uint64_t start = armGetSystemTick();
        last_submit_tick = start;
        shown = overlay;
        shown_cursor = overlay.cursor ? overlay.cursor->serial : 0;
        g_renderer.present(nullptr, g_game_w, g_game_h, 0, 0, graphics.current[0] != 0, &overlay);
        count_picture(start, armGetSystemTick());
    }
};
Event StepDisplay::event;

void host_present(const void *pixels, int width, int height, int pitch, int bits)
{
    // Only the main thread submits to deko3d. Cursor thread writes are
    // already included in the primary surface when the main thread draws.
    if (g_main_thread_set && !pthread_equal(pthread_self(), g_main_thread)) return;
    pending = {pixels, width, height, pitch, bits};
    // Menus and loading screens can run without frame callbacks. Also keep
    // modal loops inside a game responsive if Main_Loop stops returning.
    const uint64_t now = armGetSystemTick();
    const uint64_t elapsed = armTicksToNs(now - last_submit_tick);
    if (elapsed >= 100000000ULL || (!battlefield_active() && elapsed >= menu_frame_ns &&
                                    armTicksToNs(now - g_last_pump_tick) >= menu_frame_ns))
        host_frame(0);
}

void host_set_relative_cursor(bool show)
{
    system_cursor = show;
}

bool host_open_audio(int rate, void (*mix)(short *out, int frames))
{
    return ra2switch::audio_open(rate, mix);
}

void host_held(bool on)
{
    ra2switch::audio_set_paused(on);
}

const ra2port::Host g_switch_host = {
    /* create_window */       host_create_window,
    /* pump_events */         host_pump_events,
    /* present */             host_present,
    /* set_relative_cursor */ host_set_relative_cursor,
    /* open_audio */          host_open_audio,
    /* frame */               game_frame,
    /* wait */                nullptr,
    /* keep_alive */          host_pump_events,
    /* held */                host_held,
    /* set_window_icon */     nullptr,
};

}  // namespace

namespace ra2switch {

void forget_surface(const void *pixels)
{
    if (pending.pixels == pixels) pending = {};
}

// Run only at startup or when confirming the dialog. Opening a new pack
// joins the old prefetch thread and releases its cache before allocating.
static bool load_artwork(int choice)
{
    if (const char *path = Graphics::art_path(choice))
        return assets::open(path);
    assets::close();
    return true;
}

void install_switch_host()
{
#ifdef RA2_SWITCH_COMBAT_TEST
    combat_test_start();
#else
    graphics.load(ra2port::write_dir());
#endif
    // The swapchain already paces normal gameplay. Avoid a second 16 ms
    // software timer racing the display. Tactical slow motion stays capped.
    setenv("RA2_NATIVE_UNCAPPED","1",1);
    if (appletGetAppletType() == AppletType_Application)
        setenv("RA2_SWITCH_RESIDENT_MIX","1",1);
    load_artwork(graphics.artwork);
    ra2port::set_host(&g_switch_host);
}

void shutdown_switch_host()
{
    // No thread may outlive the program: hbloader unmaps its code and gives its memory to the next one.
    ra2_switch_stop_cursor_thread();
    ra2port_stop_threads();
    audio_close();
    assets::close();
    ra2_workers_shutdown();
    g_renderer.shutdown();
}

bool switch_should_quit()
{
    return g_quit_requested;
}

}  // namespace ra2switch

// C++ hook expected by ra2/glue/ownrdraw_native.inc (defined in platform/sdl/enhancements.cpp).
bool ra2_enh_game_in_play() { return g_in_play; }

// ---- Enhancements & native hooks expected by ra2/glue/ ----------------------
extern "C" {

// The game has drawn the picture of this step. Show it before the step is worked out.
void ra2_switch_picture_ready(void)
{
    host_frame(0);
}

// The end of a step, in missions and skirmishes: `speed` is the game speed, in refreshes per step.
void ra2_switch_wait_step(int speed)
{
    ++g_win_steps;
    g_win_work_ms_sum += double(std::min<uint64_t>(StepDisplay::now() - pacer.begun, 1000000000)) * 1e-6;
    host_frame(0); // If the picture is still waiting
    StepDisplay display;
    pacer.wait(display, g_slowmo ? std::max(speed, 3) : speed);
    if (speed > 0)
        host_pump_events();
}

int ra2_enh_rows(void) { return (int)std::size(graphics.options); }
const char *ra2_enh_label(int i) { return graphics.valid(i,0) ? graphics.options[i].label : ""; }
const char *ra2_enh_help(int i) {
    return graphics.valid(i,0) ? graphics.options[i].help : "Select OK to apply and save the Switch graphics settings.";
}
int ra2_enh_automatic(int) { return 0; }
int ra2_enh_value_count(int i) { return graphics.valid(i,0) ? graphics.options[i].count : 0; }
const char *ra2_enh_value_name(int i, int k) { return graphics.valid(i,k) ? graphics.options[i].values[k] : ""; }
int ra2_enh_value_index(int i) { return graphics.value(i); }
void ra2_enh_set_value(int i, int k) { graphics.set_value(i, k); }
const char *ra2_enh_preset(void) {
    if(graphics.pending==graphics.presets[0])return "Enhanced";
    if(graphics.pending==graphics.presets[1])return "Original";
    return "Custom";
}
void ra2_enh_begin(void) { graphics.begin(); }
void ra2_enh_set_preset(int enhanced) { graphics.pending=graphics.presets[enhanced?0:1]; }
void ra2_enh_accept(void) {
    bool reset_zoom = graphics.zoom_edited || (graphics.zoom.fine && !graphics.pending_zoom.fine);
    if (graphics.pending_artwork != graphics.artwork &&
        !ra2switch::load_artwork(graphics.pending_artwork)) {
        fprintf(stderr, "Cannot load HD artwork %s\n", graphics.art_path(graphics.pending_artwork));
        graphics.pending_artwork = graphics.artwork;
        ra2switch::load_artwork(graphics.artwork);
        feedback("HD PACK UNAVAILABLE");
    }
    if (!graphics.accept()) fprintf(stderr,"Switch graphics settings could not be saved\n");
    if (g_in_play && reset_zoom)
        zoom_request = {graphics.zoom.factor(), map_view.full.w * .5, map_view.full.h * .5};
    menu_cursor_dirty=true;
}

// The dialog's page callbacks. Switch has the one graphics page: no Mod settings page to
// reopen, no in-process restart, no scripted mod tests.
const char *ra2_enh_title(void) { return "Enhancements"; }
const char *ra2_enh_heading(void) { return "Native additions (not in the original game)"; }
const char *ra2_enh_button_label(int slot) { return slot == 0 ? "Original" : slot == 1 ? "Enhanced" : ""; }
void ra2_enh_button(int slot) { if (slot == 0 || slot == 1) ra2_enh_set_preset(slot); }
int ra2_enh_ok(void) { ra2_enh_accept(); return 1; }
int ra2_enh_cancel(void) { return 1; }
int ra2_enh_take_reopen(void) { return 0; }
int ra2_enh_take_close_options(void) { return 0; }
int ra2_enh_test_open_options(void) { return 0; }
int ra2_enh_poll(void) { return 0; }

int ra2_enh_zoom_gestures(void) { return 0; }
void ra2_enh_set_render_scale(int scale) { g_render_scale = scale > 1 ? scale : 1; }
int ra2_enh_render_scale(void) { return g_render_scale; }
void ra2_enh_set_dialog_screen(int on) { g_dialog_screen = on; }
int ra2_enh_dialog_screen(void) { return g_dialog_screen; }
void ra2_enh_set_dialog_box(int w, int h) { set_dialog_box(w, h); }

int ra2_enh_sidebar_buttons_inside(int rows)
{
    int avail = rows - 270;
    if (avail < 52) return 1;
    int n = avail / 52;
    return n < 1 ? 1 : n;
}

int ra2_enh_sidebar_rows_for(int screen_height)
{
    return screen_height > 0 ? screen_height : 720;
}

int ra2_enh_sidebar_height(int screen_height)
{
    return screen_height > 0 ? screen_height : 720;
}

double ra2_enh_map_zoom(void) { return graphics.zoom.factor(); }
bool ra2_switch_map_pixel_visible(int x, int y) { return map_view.shows_game_pixel(x, y); }
void ra2_enh_map_view(int, int, int, int, int x, int y, int w, int h)
{
    map_view.full = {float(x), float(y), float(w), float(h)};
}
void ra2_enh_map_show(double x, double y, double w, double h)
{
    map_view.crop(x, y, w, h);
    enable_hd_pack(graphics.shows_artwork() && map_view.shows_artwork());
    if (battlefield_active())
        post_mouse_move(int(g_cursor_x), int(g_cursor_y));
}
void ra2_enh_in_play(int on) {
    if (!on) {
        if (g_in_play) fflush(stderr);
        zoom_request = {};
        map_view = {};
        ra2switch::assets::enable(false);
        construction = {};
        notice = nullptr;
        g_hud_placing = g_hud_sel_count = 0;
        trip = {};
        type_pending = false;
        force_fire_target = placement_pressed = placement_cancel = false;
        selection_pending = false;
        after_selection = {};
        last_tab = 0;
        close_wheel();
        close_radar(false);
        press = {};
        cursor_lock = {};
        menu_touch = sidebar_radar_touch = false;
    }
    g_in_play = (on != 0);
    if (g_in_play && zoom_request.target && battlefield_active()) zoom_request.apply();
}
void ra2_enh_loading(void) { ra2_enh_in_play(0); }

int ra2_enh_modern_controls(void) { return 1; }
int ra2_enh_queue_five(void) { return 1; }
int ra2_host_touch_click(void) { return 0; }
int ra2_enh_tap_clear(void) { return 0; }
// Keep upstream's default menu timer behavior independent of graphics presets.
int ra2_enh_bug_fixes(void) { return 0; }

int ra2_host_widescreen_target(int cur_w, int cur_h, int *w, int *h)
{
    if (cur_w == 1280 && cur_h == 720) return 0;
    if (w) *w = 1280;
    if (h) *h = 720;
    return 1;
}

void ra2port_exit_now(int code)
{
    ra2switch::shutdown_switch_host();
    exit(code);
}

}  // extern "C"
