// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wheel_icons.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ra2switch
{
struct ProductionWheel {
    enum Layer { Closed, Categories, Items, Commands } layer = Closed;
    WheelFaction faction = WheelFaction::Allied;
    int x = 0, y = 0, tab = 0, slot = 0, page = 0, total = 0;
    int available[4]{};
    ra2switch::Commands commands;
    int queued[8]{}, waiting[2]{}, latest = -1;
    const char *prompt = nullptr;
    const char *release_hint = nullptr;
    bool building = false, busy = false, ready = false, held = false, full = false, can_hold = false;
    char name[24]{}; // the item in focus, in the characters the font has
    int cost = 0;
    struct Icon {
        int x = 0, y = 0;
    } icons[8];
    static constexpr int radius = 246, orbit = 146, tile = 58;
    float scale = 1; // on screen. The artwork is drawn once, at its own size.
    int size() const { return layer == Categories ? 4 : std::clamp(total - page * 8, 0, 8); }
    int selected() const { return layer == Categories ? tab : slot; }
    void anchor(int px, int py, int w, int h)
    {
        // As large as fits, up to a third over its own size.
        w -= 168;
        h -= 32;
        scale = std::clamp(std::min(w / (2.f * radius), h / (2.f * 215)), 1.f, 4.f / 3);
        const int rx = int(std::ceil(radius * scale)), ry = int(std::ceil(215 * scale));
        x = std::clamp(px, rx, std::max(rx, w - rx));
        y = std::clamp(py, ry, std::max(ry, h - ry));
    }
    Icon center(int index) const
    {
        // Input and rendering agree on the angles of partial pages.
        const float angle = 6.283185307f * index / std::max(1, size());
        return {x + int(std::lround(orbit * std::sin(angle))), y - int(std::lround(orbit * std::cos(angle)))};
    }
    static int span(int r, int dy)
    {
        int d = std::abs(dy);
        return d * 1000 > 866 * r ? -1 : r - (d * 578 + 999) / 1000;
    }
};

constexpr int hud_width = 512, hud_height = 448;
constexpr int status_height = 68; // the strip at the bottom of the map without the wheel

namespace wheel_art
{
constexpr uint16_t rgb(unsigned hex)
{
    return uint16_t(((hex >> 8) & 0xf800) | ((hex >> 5) & 0x07e0) | ((hex >> 3) & 31));
}

constexpr uint16_t ink = rgb(0x030a14), white = rgb(0xe4f6ff),
                   steel = rgb(0x9ebcd2), amber = rgb(0xffc33e), pale = rgb(0xffefb5),
                   muted = rgb(0x70869b), warm = rgb(0x57340e);

// Only the interface metal and lighting change faction. Amber always means
// focus, and disabled icons keep the same neutral contrast on every side.
struct Palette {
    WheelFaction faction;
    constexpr uint16_t shade(unsigned allied, unsigned soviet, unsigned yuri) const
    {
        return rgb(faction == WheelFaction::Soviet ? soviet : faction == WheelFaction::Yuri ? yuri : allied);
    }

    uint16_t accent     = shade(0x7adfff, 0xff9180, 0xe29cff);
    uint16_t shadow     = shade(0x367aa5, 0xc53532, 0x9f4ed3);
    uint16_t lamp       = shade(0x2380a1, 0xd72a26, 0x993add);
    uint16_t field      = shade(0x091928, 0x290d13, 0x1d0e31);
    uint16_t scanline   = shade(0x07121f, 0x1c090e, 0x130920);
    uint16_t grid       = shade(0x10283b, 0x42161d, 0x34184a);
    uint16_t ring       = shade(0x18394f, 0x612029, 0x4c246c);
    uint16_t track      = shade(0x2a5a71, 0x983436, 0x783c9f);
    uint16_t tick       = shade(0x396079, 0x9f4142, 0x814da5);
    uint16_t major      = shade(0x5794ae, 0xff6957, 0xc27df0);
    uint16_t bevel      = shade(0x779bb4, 0xe98177, 0xc28ce9);
    uint16_t frame      = shade(0x3c596f, 0x99332f, 0x703e9a);
    uint16_t edge       = shade(0x33475e, 0x752324, 0x562b77);
    uint16_t recess     = shade(0x172b3b, 0x401016, 0x32154d);
    uint16_t inset      = shade(0x28445f, 0x7f2429, 0x522677);
    uint16_t base       = shade(0x142738, 0x360e14, 0x27133b);
    uint16_t highlight  = shade(0x1e3851, 0x731d24, 0x501e7a);
    uint16_t face       = shade(0x172e46, 0x57121a, 0x3b155e);
    uint16_t caption    = shade(0x0d1e30, 0x390e15, 0x250e40);
    uint16_t header     = shade(0x17334a, 0x61161c, 0x43186b);
    uint16_t hub        = shade(0x091725, 0x230b11, 0x180b2a);
    uint16_t divider    = shade(0x40718b, 0xbd4d48, 0x9652bf);
    uint16_t separator  = shade(0x304b60, 0x743031, 0x633883);
    uint16_t portrait   = shade(0x496780, 0xb4584d, 0x975ac4);
};

// Precompute each dial at renderer startup. Live sidebar pixels are copied
// separately so build clocks, captions and the original artwork stay intact.
struct Dial {
    using Wheel = ProductionWheel;
    Palette palette;
    uint16_t pixels[hud_width * hud_height]{};
    static constexpr int ticks = 120;
    struct Tick { int x, y; };
    Tick marks[ticks]{};

    explicit Dial(WheelFaction faction) : palette{faction}
    {
        const auto &p = palette;
        constexpr int cx = hud_width / 2, cy = hud_height / 2;
        auto at = [&](int dx, int dy) -> uint16_t & {
            return pixels[(cy + dy) * hud_width + cx + dx];
        };

        // Recessed scope with a ruled grid under the dial. Keep contrast low
        // here so empty slots on a short page don't look like buttons.
        for (int j = -213; j <= 213; ++j) {
            int dx = Wheel::span(Wheel::radius, j);
            for (int i = -dx; i <= dx; ++i) {
                int d = std::min(dx - std::abs(i), (213 - std::abs(j)) * 1155 / 1000);
                int r2 = i * i + j * j;
                bool grid = i % 24 == 0 || j % 24 == 0;
                uint16_t c = grid ? p.grid : (j & 1) ? p.scanline : p.field;
                for (int r : {96, 123, 146, 170, 192, 201})
                    if (std::abs(r2 - r * r) < r)
                        c = r == 146 || r == 201 ? p.track : p.ring;
                if (r2 > 203 * 203)
                    c = (i + j) & 4 ? p.recess : p.shade(0x112332, 0x2d0b10, 0x220e3b);
                if (d < 2) c = ink;
                else if (d == 2) c = j < 0 ? white : rgb(0x65819a);
                else if (d < 6) c = j < 0 ? rgb(0x6a829a) : rgb(0x314254);
                else if (d == 6) c = rgb(0x142232);
                else if (d < 9) c = ink;
                else if (d == 9) c = p.shade(0x367293, 0xdf3834, 0xa655e1);
                at(i, j) = c;
            }
        }

        // Graduations around the outer track. The selected bearing is
        // marked in amber on top of these in draw_wheel.
        for (int i = 0; i < ticks; ++i) {
            float angle = 6.283185307f * i / ticks;
            auto point = [=](int r) {
                return Tick{int(std::lround(r * std::sin(angle))), -int(std::lround(r * std::cos(angle)))};
            };
            for (int r = i % 5 ? 195 : 190; r <= 199; ++r) {
                auto pos = point(r);
                at(pos.x, pos.y) = i % 5 ? p.tick : p.major;
            }
            marks[i] = point(196);
        }

        // Corner fasteners and recessed signal lamps.
        for (int sign : {-1, 1}) {
            for (int side : {-1, 1}) {
                for (int j = -5; j <= 5; ++j)
                    for (int i = -5; i <= 5; ++i) {
                        int d = i * i + j * j;
                        if (d <= 25)
                            at(sign * 113 + i, side * 197 + j) =
                                d >= 16 || i + j == 0 ? ink : j < 0 ? steel : rgb(0x435f73);
                    }
                for (int j = 0; j < 6; ++j)
                    for (int i = 0; i < 3; ++i)
                        for (int k = 0; k < 10; ++k)
                            at(sign * (58 + i * 15 + k + j), side * (194 + j)) =
                                j == 0 || j == 5 || !k || k == 9 ? ink : j == 3 ? p.accent : p.lamp;
            }
        }
        for (int sign : {-1, 1})
            for (int j = -21; j <= 21; ++j)
                for (int i = 0; i < 7; ++i)
                    at(sign * (213 + i - std::abs(j) / 2), j) =
                        i > 0 && i < 6 && j % 6 > -3 && j % 6 < 3 ? rgb(0x456880) : ink;
    }
};

inline const Dial &dial(WheelFaction faction)
{
    static const Dial allied{WheelFaction::Allied}, soviet{WheelFaction::Soviet}, yuri{WheelFaction::Yuri};
    return faction == WheelFaction::Soviet ? soviet : faction == WheelFaction::Yuri ? yuri : allied;
}
} // namespace wheel_art

// Draw on the GPU upload buffer, keeping the DirectDraw source untouched.
// One full 60x48 cameo, including its bottom caption and live progress,
// fits inside the narrowest part of the frame used by the image.
inline void draw_wheel(const ProductionWheel &w, uint16_t *dst, int width, int height, const uint16_t *src,
                       int pitch, int dst_stride = 0, bool hud = false)
{
    if (!dst_stride) dst_stride = width;
    using Wheel = ProductionWheel;
    using namespace wheel_art;
    if (!src || !dst || width < 500 || height < 440)
        return;
    const auto &plate = dial(w.faction);
    const auto &colors = plate.palette;
    const uint16_t dark = 0x0842, light = 0xe73c, gold = 0xfe60;
    auto box = [&](int x, int y, int a, int b, uint16_t color) {
        for (int j = y; j < y + b; ++j)
            std::fill_n(dst + j * dst_stride + x, a, color);
    };
    auto hex = [&](int x, int y, int r, uint16_t upper, uint16_t lower) {
        for (int j = -r; j <= r; j++) {
            int dx = Wheel::span(r, j);
            if (dx >= 0)
                box(x - dx, y + j, 2 * dx + 1, 1, j < 0 ? upper : lower);
        }
    };
    auto bezel = [&](int x, int y, int r, bool active, bool enabled = true) {
        const bool hub = r > Wheel::tile;
        const uint16_t top = active ? pale : hub ? steel : enabled ? colors.bevel : rgb(0x485d72);
        hex(x, y, r, ink, ink);
        hex(x, y, r - 2, top, active ? rgb(0xe38a18) : colors.edge);
        hex(x, y, r - 3, active ? amber : colors.frame, active ? rgb(0xa8590c) : colors.recess);
        hex(x, y, r - 6, ink, ink);
        hex(x, y, r - 7, active ? rgb(0x9b560f) : colors.inset, active ? warm : colors.base);
        for (int j = -r; j <= r; ++j) {
            int dx = Wheel::span(r - 8, j);
            if (dx < 0)
                continue;
            uint16_t face;
            if (hub)
                face = j < -30 ? colors.header : colors.hub;
            else if (!enabled)
                face = j < 5 ? rgb(0x192331) : rgb(0x101822);
            else if (active)
                face = j < -23 ? rgb(0x754112) : j < 5 ? warm : rgb(0x392309);
            else
                face = j < -23 ? colors.highlight : j < 5 ? colors.face : colors.caption;
            box(x - dx, y + j, 2 * dx + 1, 1, face);
        }
        if (active) {
            // Side pointers remain distinct on monochrome displays.
            for (int sign : {-1, 1})
                for (int i = 0; i < 8; ++i)
                    box(x + sign * (r - 9 - i), y - 7 + i, 1, 15 - 2 * i, amber);
        }
    };
    auto text = [&](int cx, int y, const char *str, int height, uint16_t color, int max_width = 512) {
        // Keep the 5x7 font on the pixel grid. The compact size doubles
        // the top, middle and bottom rows for 10px secondary hints.
        static constexpr uint8_t font[][7] = {
            {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {15, 16, 16, 16, 16, 16, 15},
            {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
            {15, 16, 16, 19, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14},
            {7, 2, 2, 2, 2, 18, 12},      {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
            {17, 27, 21, 21, 17, 17, 17}, {17, 25, 25, 21, 19, 19, 17}, {14, 17, 17, 17, 17, 17, 14},
            {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
            {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
            {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},
            {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},     {14, 17, 19, 21, 25, 17, 14},
            {4, 12, 4, 4, 4, 4, 14},      {14, 17, 1, 2, 4, 8, 31},     {30, 1, 1, 14, 1, 1, 30},
            {2, 6, 10, 18, 31, 2, 2},     {31, 16, 16, 30, 1, 1, 30},   {14, 16, 16, 30, 17, 17, 14},
            {31, 1, 2, 4, 8, 8, 8},       {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
            {1, 1, 2, 4, 8, 16, 16}, {0, 4, 4, 31, 4, 4, 0}};
        int n = 0;
        while (str[n])
            ++n;
        if (!n) return;
        const int step = std::min(height == 14 ? 12 : 8, (max_width + 2) / n);
        const int glyph = std::min(10, step - 1);
        int x = cx - ((n - 1) * step + glyph) / 2;
        int cols[] = {0, (glyph + 2) / 5, (2 * glyph + 2) / 5, (3 * glyph + 2) / 5, (4 * glyph + 2) / 5, glyph};
        constexpr int tall[] = {0, 2, 4, 6, 8, 10, 12, 14}, compact[] = {0, 2, 3, 4, 6, 7, 8, 10};
        const int *rows = height == 14 ? tall : compact;
        for (int i = 0; i < n; ++i, x += step) {
            char c = str[i];
            if (c == ' ')
                continue;
            int k = c == '/' ? 36 : c == '+' ? 37 : c >= 'A' && c <= 'Z' ? c - 'A'
                                              : c >= '0' && c <= '9' ? 26 + c - '0' : -1;
            if (k < 0)
                continue;
            for (int j = 0; j < 7; ++j) {
                // A glyph dot spans one or two pixels in each direction.
                // Its corners cover it completely, including compact text.
                auto upper = dst + (y + rows[j]) * dst_stride + x;
                auto lower = dst + (y + rows[j + 1] - 1) * dst_stride + x;
                for (int b = 0; b < 5; ++b) {
                    if (!(font[k][j] & (16 >> b)))
                        continue;
                    upper[cols[b]] = upper[cols[b + 1] - 1] = color;
                    lower[cols[b]] = lower[cols[b + 1] - 1] = color;
                }
            }
        }
    };
    if (!w.layer) {
        // Above the two progress bars at the bottom of the map. The game's own
        // messages have the top.
        int top = 24;
        auto status = [&](const char *str, uint16_t color) {
            int length = 0;
            while (str[length])
                ++length;
            int size = std::min(12 * length + 14, hud_width - 15);
            box(15, top, size, 22, dark);
            box(15, top, 3, 22, color);
            text(16 + size / 2, top + 4, str, 14, color, std::max(1, size - 14));
            top -= 23;
        };
        if (w.prompt)
            status(w.prompt, gold);
        if (w.waiting[0] || w.waiting[1]) {
            char counts[32];
            snprintf(counts, sizeof counts, "QUEUE  BASE %d  DEF %d", w.waiting[0], w.waiting[1]);
            status(counts, light);
        }
        return;
    }
    if (!hud && (w.x < Wheel::radius || w.y < 215 || w.x + Wheel::radius >= width || w.y + 215 >= height))
        return;
    int x = w.x, y = w.y;
    if (hud) {
        std::copy_n(plate.pixels, hud_width * hud_height, dst);
    } else {
        for (int j = -213; j <= 213; ++j) {
            int dx = Wheel::span(Wheel::radius, j);
            auto row = plate.pixels + (hud_height / 2 + j) * hud_width + hud_width / 2;
            std::copy_n(row - dx, 2 * dx + 1, dst + (y + j) * dst_stride + x - dx);
        }
    }

    const char *names[] = {"BASE", "DEFENSE", "INFANTRY", "VEHICLES"};
    const bool root = w.layer == Wheel::Categories;
    const bool command = w.layer == Wheel::Commands;
    static constexpr const char *actions[] = {"SCREEN", "ARMY", "FORCE", "REPAIR", "SELL", "GUARD", "SCATTER", "SLOW"};
    static constexpr const char *help[] = {"ON SCREEN", "COMBAT UNITS", "AIM ON MAP", "REPAIR MODE",
                                           "SELL MODE", "GUARD AREA", "SCATTER", "SLOW MOTION"};
    int count = w.size();
    if (!count)
        return;
    const int bearing = (w.selected() * Dial::ticks + count / 2) / count;
    // Flank the active tile, leaving the center of the track clear for
    // its pointed corners at every bearing, including seven-item pages.
    for (int sign : {-1, 1})
        for (int i = 4; i <= 6; ++i) {
            auto p = plate.marks[(bearing + i * sign + Dial::ticks) % Dial::ticks];
            int r = 7 - i;
            box(x + p.x - r, y + p.y - r, r * 2 + 1, r * 2 + 1, i == 4 ? pale : amber);
        }

    auto symbol = [&](int cx, int cy, const Symbol &icon, bool active, bool enabled) {
        const uint16_t hi = !enabled ? muted : active ? pale : white;
        const uint16_t mid = !enabled ? rgb(0x526576) : active ? amber : colors.accent;
        const uint16_t lo = !enabled ? rgb(0x354754) : active ? rgb(0xc37314) : colors.shadow;
        for (int j = 0; j < 15; ++j) {
            for (int i = 0; i < 19; ++i) {
                char p = icon.row[j][i];
                if (p == '.') continue;
                int left = cx - 19 + 2 * i, top = cy - 15 + 2 * j;
                if (j == 14 || icon.row[j + 1][i] == '.')
                    box(left, top + 2, 2, 2, ink);
                box(left, top, 2, 2, p == '#' ? hi : p == '+' ? mid : lo);
            }
        }
    };
    for (int i = 0; i < count; ++i) {
        auto c = w.center(i), icon = w.icons[i];
        bool active = i == w.selected();
        bool enabled = command ? w.commands.enabled[i] : !root || w.available[i];
        bezel(c.x, c.y, Wheel::tile, active, enabled);
        if (command || root) {
            const bool two_lines = command && i == ForceFire;
            symbol(c.x, c.y - (two_lines ? 21 : 14), command ? commands[i] : categories[i], active, enabled);
            const char *label = command ? actions[i] : names[i];
            const auto color = !enabled ? muted : active ? pale : white;
            text(c.x, c.y + (two_lines ? 0 : 7), label, 14, color, 73);
            if (two_lines)
                text(c.x, c.y + 16, "FIRE", 14, color, 73);
            if (active)
                box(c.x - 12, c.y + (two_lines ? 34 : 30), 25, 3, amber);
            continue;
        }

        // Every source pixel matters, including the name and build clock.
        const int left = icon.x - 30, top = icon.y - 24;
        box(c.x - 32, c.y - 26, 64, 52, active ? amber : colors.portrait);
        box(c.x - 31, c.y - 25, 62, 50, ink);
        if (left >= 0 && top >= 0 && left + 60 <= width && top + 48 <= height) {
            for (int j = 0; j < 48; ++j)
                std::copy_n(src + (top + j) * pitch + left, 60, dst + (c.y - 24 + j) * dst_stride + c.x - 30);
        } else {
            text(c.x, c.y - 7, "WAIT", 14, muted);
        }
        if (w.queued[i]) {
            char qty[12];
            snprintf(qty, sizeof qty, "Q %d", w.queued[i]);
            box(c.x - 19, c.y + 27, 39, 15, amber);
            text(c.x, c.y + 29, qty, 10, ink);
        } else if (active) {
            box(c.x - 12, c.y + 32, 25, 3, amber);
        }
    }
    // At the top level, show which button to release. Inside a tab,
    // show the 4-column indicator (Base, Defense, Infantry, Vehicles).
    bezel(x, y, 85, false);
    if (w.layer == Wheel::Items) {
        for (int t = 0; t < 4; ++t) {
            int px = x - 38 + t * 20;
            uint16_t pill = t == w.tab ? amber : w.available[t] ? colors.accent : rgb(0x243444);
            box(px, y - 61, 16, 4, pill);
        }
    }
    if (w.layer == Wheel::Items && w.name[0]) {
        // One line if it is short, else two, split at the space nearest the middle.
        const int length = int(std::char_traits<char>::length(w.name));
        int split = 0;
        for (int i = 1; i < length; ++i)
            if (w.name[i] == ' ' && std::abs(2 * i - length) < std::abs(2 * split - length))
                split = i;
        if (length <= 8) {
            text(x, y - 51, w.name, 14, colors.accent, 91);
        } else if (!split) {
            text(x, y - 49, w.name, 10, colors.accent, 91);
        } else {
            char first[sizeof w.name];
            std::copy_n(w.name, split, first);
            first[split] = 0;
            text(x, y - 55, first, 10, colors.accent, 91);
            text(x, y - 43, w.name + split + 1, 10, colors.accent, 91);
        }
    } else {
        text(x, y - 51, command ? "COMMANDS" : root ? "PRODUCTION" : names[w.tab], 14, colors.accent, 91);
    }
    box(x - 53, y - 30, 107, 1, colors.divider);
    auto key = [&](int cy, const char *button, const char *label, uint16_t color) {
        int bw = button[1] ? 30 : 19;
        int length = 0;
        while (label[length]) ++length;
        int tw = std::min(length * 12 - 2, 84);
        int start = x - (bw + 7 + tw) / 2;
        box(start + 2, cy - 3, bw - 4, 20, color);
        box(start, cy - 1, bw, 16, color);
        text(start + bw / 2, cy, button, 14, ink);
        text(start + bw + 7 + tw / 2, cy, label, 14, color, tw);
    };
    bool unavailable = (command && !w.commands.enabled[w.slot]) || (root && !w.available[w.tab]);
    if (unavailable || (w.layer == Wheel::Items && w.full && !w.ready && !w.held)) {
        text(x, y - 19, command ? "UNAVAILABLE" : root ? "LOCKED" : "FULL", 14, amber, 126);
    } else {
        const char *action = command || (!root && w.tab == 1 && !w.building) ? "USE"
                             : root    ? "OPEN"
                             : w.ready ? "PLACE"
                             : w.held  ? "RESUME"
                             : w.busy  ? "QUEUE"
                                       : "BUILD";
        char priced[24];
        if (!command && !root && w.cost > 0 && !w.ready && !w.held) {
            snprintf(priced, sizeof priced, "%s %d", action, w.cost);
            action = priced;
        }
        key(y - 19, "ZR", action, pale);
    }
    if (command || root) {
        if (w.release_hint)
            text(x, y + 7, w.release_hint, 14, white, 118);
        else
            key(y + 7, "B", "CLOSE", steel);
        box(x - 53, y + 29, 107, 1, colors.separator);
        const char *hint = command ? help[w.slot] : w.tab == 3 ? "LAND SEA AIR" : "L/Y TABS";
        text(x, y + 36, hint, 14, amber, 92);
    } else {
        // Keep category navigation visible even when the footer shows pages.
        key(y + 3, "B", "ALL TABS", steel);
        text(x, y + 23, "L NEXT Y PREV", 10, amber, 104);
        box(x - 50, y + 35, 101, 1, colors.separator);
        text(x, y + 38,
             w.queued[w.slot]    ? "ZL REMOVE ONE"
             : w.ready || w.held ? "ZL CANCEL"
             : w.can_hold        ? "ZL HOLD"
             : w.tab >= 2        ? "X+5 ZL CANCEL"
             : w.full            ? ""
                                 : "A CONFIRM",
             10, white, 96);
        if (w.total > 8) {
            char pages[40];
            snprintf(pages, sizeof pages, "UP/DN %d/%d", w.page + 1, (w.total + 7) / 8);
            text(x, y + 51, pages, 10, amber, 84);
        } else if (w.release_hint) {
            text(x, y + 51, w.release_hint, 10, amber, 84);
        }
    }
}

// Separate RGB565 layer so the tactical crop never magnifies or duplicates
// the wheel and notifications. Only upload the rows used this frame.
inline int draw_hud(ProductionWheel wheel, uint16_t *dst, int width, int height,
                    const uint16_t *src, int pitch)
{
    if (!src || !dst || width < 500 || height < 440 ||
        (!wheel.layer && !wheel.prompt && !wheel.waiting[0] && !wheel.waiting[1]))
        return 0;
    int rows = wheel.layer ? hud_height : status_height;
    if (!wheel.layer)
        std::fill_n(dst, rows * hud_width, uint16_t(0));
    else {
        wheel.x = hud_width / 2;
        wheel.y = hud_height / 2;
    }
    draw_wheel(wheel, dst, width, height, src, pitch, hud_width, true);
    return rows;
}
} // namespace ra2switch
