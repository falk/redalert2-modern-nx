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
        {"Desktop CRT", "Tight beam focus and subtle scanlines at 2x and 3x. Map only.", 3, {"Off", "Light", "Medium"}},
        {"Map zoom", "Set the map size now and for new games. The interface stays at 1x.", 3, {"1x", "2x", "3x"}},
        {"Zoom steps", "L3 + X/Y switches between 1x and 2x or zooms in smaller steps.", 2, {"Integer", "Fine"}},
        {"HD artwork", "Use Enhanced and 2x or 3x map zoom. OK loads the selected pack.", 3,
         {"Waifu2x", "Yuri HD-2D", "Off"}}};
    using Settings = std::array<int, 6>;
    inline static constexpr Settings presets[] = {
        {2, 1, 1, 0, 1, 0}, {0, 0, 0, 0, 0, 0}};
    Settings current = presets[0], pending = current;
    // Zoom is independent of the two appearance presets.
    struct Zoom {
        int level = 0, fine = 0;
        double factor() const { return level + 1.0; }
        double step(double current, bool in) const
        {
            double limit = level == 2 ? 3.0 : 2.0;
            if (fine)
                return std::clamp(current * (in ? 1.15 : 1.0 / 1.15), 1.0, limit);
            return in ? (current < 2.0 ? 2.0 : limit) : (current > 2.0 ? 2.0 : 1.0);
        }
    } zoom, pending_zoom;
    static constexpr int zoom_row = 6, steps_row = 7, art_row = 8;
    int artwork = 0, pending_artwork = 0;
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
        zoom_edited = false;
    }
    int value(int i) const
    {
        if (!valid(i, 0)) return 0;
        if (i == art_row) return pending_artwork;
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
        int version = 0, art = 0;
        int n = fscanf(f, "v%2d %2d %2d %2d %2d %2d %2d %2d %2d %2d", &version, &s[0], &s[1], &s[2],
                       &s[3], &s[4], &z.level, &z.fine, &s[5], &art);
        fclose(f);
        if (!((version == 1 && n == 6) || (version == 2 && n == 8) || (version == 3 && n == 9) ||
              (version == 4 && n == 10 && valid(art_row, art))))
            return;
        for (int i = 0; i < int(s.size()); ++i)
            if (!valid(i, s[i]))
                return;
        if (!valid(zoom_row, z.level) || !valid(steps_row, z.fine)) return;
        current = s;
        zoom = z;
        artwork = art;
        begin();
    }
    bool accept()
    {
        current = pending;
        zoom = pending_zoom;
        artwork = pending_artwork;
        if (file.empty())
            return false;
        FILE *f = fopen(file.c_str(), "w");
        if (!f)
            return false;
        int n = fprintf(f, "v4 %d %d %d %d %d %d %d %d %d\n", current[0], current[1], current[2], current[3], current[4],
                        zoom.level, zoom.fine, current[5], artwork);
        return fclose(f) == 0 && n > 0;
    }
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
