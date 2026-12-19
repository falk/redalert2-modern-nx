// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Cell_Shadow(false) reads the centre and the eight surrounding IsMapped
// flags. Index by (x+y, x) so both passes keep MapClass::Iterate's order.
// Use coordinates only. Loading a new map can recycle the cell pointers.
namespace SwitchShroud {
struct Changes {
    static constexpr int side = 512;
    unsigned long long bits[2 * side * side / 64];
    bool full;

    void mark(int x, int y) {
        if (full) return;
        for (int j = y - 1; j <= y + 1; ++j) {
            for (int i = x - 1; i <= x + 1; ++i) {
                if (unsigned(i) >= side || unsigned(j) >= side) continue;
                unsigned k = (i + j) * side + i;
                bits[k / 64] |= 1ULL << (k % 64);
            }
        }
    }

    template<class Visit>
    void each(Visit visit) const {
        for (unsigned w = 0; w < sizeof(bits)/sizeof(bits[0]); ++w) {
            for (auto mask = bits[w]; mask; mask &= mask - 1) {
                unsigned k = w * 64 + __builtin_ctzll(mask);
                int x = k % side;
                visit(x, int(k / side) - x);
            }
        }
    }
};

inline Changes pending = {{}, true};
template<class C> inline void changed(C const &cell) {
    pending.mark(cell.X, cell.Y);
}

template<class Lookup, class Action>
inline bool refresh(Lookup lookup, Action action) {
    if (pending.full) {
        pending = {};
        return false;
    }
    // A callback can queue changes for the next refresh.
    static Changes batch;
    batch = pending;
    pending = {};
    for (int pass = 0; pass < 2; ++pass) {
        batch.each([&](int x, int y) {
            if (auto cell = lookup(x, y)) action(cell, pass);
        });
    }
    return true;
}
}
