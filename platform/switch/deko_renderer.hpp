// SPDX-License-Identifier: GPL-3.0-or-later
// Native deko3d 2D framebuffer presenter for Red Alert 2 on Nintendo Switch.
#ifndef RA2_SWITCH_DEKO_RENDERER_HPP
#define RA2_SWITCH_DEKO_RENDERER_HPP

#include <stdint.h>
#include "production_wheel.hpp"
#include "map_view.hpp"
#include "native_cursor.hpp"

namespace ra2switch {

class DekoRenderer {
public:
    DekoRenderer() = default;
    ~DekoRenderer();

    bool init();
    void shutdown();

    // Update swapchain resolution if handheld/docked mode changed.
    void check_operation_mode();

    struct OverlayState {
        bool menu = false;
        ProductionWheel wheel;
        RadarOverlay radar;
        const NativeCursor *cursor = nullptr; // null hides it
        float cursor_u = 0, cursor_v = 0;     // normalized [0,1] frame coordinates
        float cursor_scale = 1.5f;            // screen pixels per texel at 720p, at any zoom
        MapView map;
        float map_detail = 1.0f; // rows in the picture per row the game drew, with HD artwork
        float rcas_sharpness = 0.0f; // > 0 enables RCAS
        int effects = 0;   // deband, glow, vibrance, sharp scaling, CRT strength
        float hud_bldg_frac = -1.0f; // -1=idle, 0..1=progress, 2=READY
        float hud_unit_frac = -1.0f; // -1=idle, 0..1=progress, 2=READY
        bool slowmo = false;
        float time_s = 0.0f;
    };

    // Present an RA2 DirectDraw surface (16-bit RGB565 or 32-bit XRGB8888) to the Switch display.
    // A null pixel buffer reuses the last texture for cursor-only updates.
    void present(const void *pixels, int width, int height, int pitch, int bits,
                 bool linear_filter = false, const OverlayState *overlay = nullptr);

    double last_upload_ms() const { return last_upload_ms_; }
    double last_vsync_wait_ms() const { return last_vsync_wait_ms_; }

    // Clear screen to a solid RGBA color (used for startup / error status).
    void present_solid(float r, float g, float b);

private:
    bool create_swapchain(int w, int h);
    void destroy_swapchain();
    bool ensure_game_texture(int w, int h, int bits);
    void destroy_game_texture();

    struct Impl;
    Impl *impl_ = nullptr;
    int screen_w_ = 1280;
    int screen_h_ = 720;
    int last_game_w_ = 0;
    int last_game_h_ = 0;
    int last_game_bits_ = 0;
    double last_upload_ms_ = 0.0;
    double last_vsync_wait_ms_ = 0.0;
};

}  // namespace ra2switch

#endif
