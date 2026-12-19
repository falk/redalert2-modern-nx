// SPDX-License-Identifier: GPL-3.0-or-later
#include "../ra2/sdk/switch_shroud.h"
#include <cassert>
#include <random>

struct Tile {
    bool mapped, visible, hide;
    int shadow, x, y;
};
constexpr int size = 96;
static Tile board[size][size];

static Tile *lookup(int x, int y) {
    return x+y > 48 && x+y <= 140 && x-y < 48 && y-x < 48 ? &board[y][x] : nullptr;
}

static int shadow(int x, int y) {
    if (!board[y][x].mapped) return board[y][x].visible ? -1 : -2;
    int mask = 0;
    for (int j = y-1; j <= y+1; ++j)
        for (int i = x-1; i <= x+1; ++i)
            mask = mask * 2 + board[j][i].mapped;
    return mask;
}

int main() {
    using namespace SwitchShroud;
    std::mt19937 rng(401);
    int last = -1;
    auto visit = [&](Tile *tile, int pass) {
        int x = tile->x, y = tile->y;
        int order = (pass * size * 2 + x + y) * size + x;
        assert(order > last);
        last = order;
        if (pass) tile->shadow = shadow(x, y);
        else if (tile->hide) tile->mapped = tile->visible = tile->hide = false;
    };
    assert(!refresh(lookup, visit));
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            board[y][x] = {false, false, false, -2, x, y};
    for (int n = 0; n < 300; ++n) {
        for (int i = 0; i < 80; ++i) {
            int x = rng() % size, y = rng() % size;
            auto &t = board[y][x];
            t.mapped = rng() & 1;
            t.visible = rng() & 1;
            t.hide = rng() & 1;
            pending.mark(x, y);
        }
        last = -1;
        assert(refresh(lookup, visit));
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (auto t = lookup(x, y)) assert(!t->hide && t->shadow == shadow(x, y));
    }
    last = -1;
    assert(refresh(lookup, visit) && last == -1);

    // A visibility callback can touch a distant tile during pass one.
    // The new area must survive for the following refresh.
    pending.mark(26, 26);
    int visits = 0;
    bool sparse = refresh(lookup, [&](Tile *t, int pass) {
        ++visits;
        if (!pass && t->x == 26 && t->y == 26) pending.mark(60, 60);
        assert(t->x < 30);
    });
    assert(sparse && visits == 18);
    visits = 0;
    sparse = refresh(lookup, [&](Tile *t, int) {
        ++visits;
        assert(t->x >= 59 && t->y >= 59);
    });
    assert(sparse && visits == 18);
    pending.mark(26, 26);
    pending.full = true;
    assert(!refresh(lookup, visit));
    assert(refresh(lookup, visit) && last == -1);
}
