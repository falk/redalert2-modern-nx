// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <algorithm>
#include <cstdio>
#include <string>

namespace ra2switch
{
struct Graphics {
    struct Option {
        const char *label, *help;
        int count;
        const char *values[4];
    };
    inline static constexpr Option options[] = {
        {"Scaling", "Sharp keeps pixel edges clear at fractional zoom.", 3, {"Nearest", "Linear", "Sharp"}},
        {"RCAS sharpening",
         "Adaptive sharpening for units, terrain and text.",
         4,
         {"Off", "Low", "Medium", "High"}},
        {"Debanding", "Smooth gradients in smoke, water and fog.", 2, {"Off", "On"}},
        {"Selective glow", "Add a halo to bright lights and explosions.", 2, {"Off", "On"}},
        {"Vibrance", "Increase contrast and boost muted colors.", 2, {"Off", "On"}},
        {"Desktop CRT", "Tight beam focus, and subtle scanlines at 2x. Map only.", 3, {"Off", "Light", "Medium"}},
        {"Map zoom", "Set the map size now and for new games. The interface stays at 1x.", 3, {"1x", "1.5x", "2x"}},
        {"Zoom steps", "The zoom buttons go through 1x, 1.5x and 2x or in smaller steps.", 2, {"Normal", "Fine"}},
        {"HD artwork", "Shows at 1.5x and 2x map zoom, not with Original. OK loads it.", 3,
         {"Waifu2x", "Yuri HD-2D", "Off"}},
        {"Cursor stick", "The stick that moves the cursor. The other one moves the map.", 2, {"Left", "Right"}},
        {"Cursor size", "Size of the game's cursor. It stays the same at any map zoom.", 3, {"1x", "1.5x", "2x"}},
        {"Button help", "Show what the buttons do now at the bottom of the map.", 2, {"Off", "On"}}};
    using Settings = std::array<int, 6>;
    inline static constexpr Settings presets[] = {
        {2, 1, 1, 0, 1, 0}, {0, 0, 0, 0, 0, 0}};
    Settings current = presets[0], pending = current;
    // Zoom is independent of the two appearance presets.
    struct Zoom {
        int level = 0, fine = 0;
        double factor() const { return 1.0 + .5 * level; }
        double step(double current, bool in) const
        {
            if (fine)
                return std::clamp(current * (in ? 1.15 : 1.0 / 1.15), 1.0, 2.0);
            // The next level from here, also after fine steps. The game
            // multiplies its zoom, so allow for rounding.
            constexpr double slack = 1e-6;
            if (in) return current < 1.5 - slack ? 1.5 : 2.0;
            return current > 1.5 + slack ? 1.5 : 1.0;
        }
    } zoom, pending_zoom;
    static constexpr int zoom_row = 6, steps_row = 7, art_row = 8, controls_row = 9;
    int artwork = 0, pending_artwork = 0;
    // The controls are independent of the presets too.
    using Controls = std::array<int, 3>;
    Controls controls{0, 1, 1}, pending_controls = controls;
    bool cursor_on_left() const { return controls[0] == 0; }
    float cursor_scale() const { return 1.f + .5f * controls[1]; }
    bool button_help() const { return controls[2] != 0; }
    static const char *art_path(int choice)
    {
        if (choice == 0) return "sdmc:/switch/redalert2_saves/enhanced.r2hd";
        if (choice == 1) return "sdmc:/switch/redalert2_saves/yuri-hd2d.r2hd";
        return nullptr;
    }
    bool zoom_edited = false;
    void begin()
    {
        pending = current;
        pending_zoom = zoom;
        pending_artwork = artwork;
        pending_controls = controls;
        zoom_edited = false;
    }
    int value(int i) const
    {
        if (!valid(i, 0)) return 0;
        if (i == art_row) return pending_artwork;
        if (i >= controls_row) return pending_controls[i - controls_row];
        return i == zoom_row ? pending_zoom.level : i == steps_row ? pending_zoom.fine : pending[i];
    }
    void set_value(int i, int v)
    {
        if (!valid(i, v)) return;
        if (i == zoom_row) {
            pending_zoom.level = v;
            zoom_edited = true;
        } else if (i == steps_row)
            pending_zoom.fine = v;
        else if (i == art_row)
            pending_artwork = v;
        else if (i >= controls_row)
            pending_controls[i - controls_row] = v;
        else
            pending[i] = v;
    }
    std::string file;
    static bool valid(int i, int v) { return i >= 0 && i < int(std::size(options)) && v >= 0 && v < options[i].count; }
    void load(const char *dir)
    {
        file = std::string(dir) + "/switch-graphics.cfg";
        FILE *f = fopen(file.c_str(), "r");
        if (!f)
            return;
        Settings s{};
        Zoom z;
        Controls c{0, 1, 1};
        int version = 0, art = 0;
        int n = fscanf(f, "v%2d %2d %2d %2d %2d %2d %2d %2d %2d %2d %2d %2d %2d", &version, &s[0], &s[1], &s[2],
                       &s[3], &s[4], &z.level, &z.fine, &s[5], &art, &c[0], &c[1], &c[2]);
        fclose(f);
        if (!((version == 1 && n == 6) || (version == 2 && n == 8) || (version == 3 && n == 9) ||
              (version == 4 && n == 10) || ((version == 5 || version == 6) && n == 13)) || !valid(art_row, art))
            return;
        for (int i = 0; i < int(c.size()); ++i)
            if (!valid(controls_row + i, c[i]))
                return;
        for (int i = 0; i < int(s.size()); ++i)
            if (!valid(i, s[i]))
                return;
        if (!valid(zoom_row, z.level) || !valid(steps_row, z.fine)) return;
        // Up to version 5 the levels were 1x, 2x and 3x.
        if (version < 6 && z.level) z.level = 2;
        current = s;
        zoom = z;
        artwork = art;
        controls = c;
        begin();
    }
    bool accept()
    {
        current = pending;
        zoom = pending_zoom;
        artwork = pending_artwork;
        controls = pending_controls;
        if (file.empty())
            return false;
        FILE *f = fopen(file.c_str(), "w");
        if (!f)
            return false;
        int n = fprintf(f, "v6 %d %d %d %d %d %d %d %d %d %d %d %d\n", current[0], current[1], current[2], current[3],
                        current[4], zoom.level, zoom.fine, current[5], artwork, controls[0], controls[1], controls[2]);
        return fclose(f) == 0 && n > 0;
    }
    // The HD artwork row alone decides, whatever the effects are set to. Only
    // the Original preset, for comparing, also hides the artwork.
    bool shows_artwork() const { return current != presets[1]; }
    void cycle()
    {
        current = current == presets[0] ? presets[1] : presets[0];
    }
    float sharpness() const
    {
        constexpr float levels[] = {0.f, 0.35f, 0.70f, 1.f};
        return levels[current[1]];
    }
    int effects() const
    {
        return current[2] + 2 * current[3] + 4 * current[4] + (current[0] == 2 ? 8 : 0) + 16 * current[5];
    }
};
} // namespace ra2switch
