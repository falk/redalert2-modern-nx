// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string.h>

namespace ra2switch {
// One cache per subzone level. Only the game thread uses it. Keep the keys
// together so misses don't have to walk through 16 pairs of 500-cell paths.
struct RouteCache {
    static constexpr int slots = 32, limit = 500;
    struct Key {
        int zone, start, end, parents;
        unsigned age;
    };
    struct Route {
        unsigned short parent[limit], ids[limit];
        int length;
        void restore(unsigned short *dst, int &count, int *on_path, int stamp) const {
            // Like the original search, only overwrite the active prefix.
            count = length;
            for (int i = 0; i < length; ++i) {
                dst[i] = ids[i];
                on_path[ids[i]] = stamp;
            }
        }
    };
    Key keys[slots];
    Route routes[slots];
    int used;
    unsigned clock;

    void clear() { used = 0; clock = 0; }

    const Route *find(int zone, int start, int end, const unsigned short *parent, int parents) {
        for (int i = 0; i < used; ++i) {
            Key &k = keys[i];
            if (k.start != start || k.end != end || k.zone != zone || k.parents != parents)
                continue;
            if (parents && memcmp(routes[i].parent, parent, parents * sizeof(*parent)))
                continue;
            k.age = ++clock;
            return &routes[i];
        }
        return nullptr;
    }

    void remember(int zone, int start, int end, const unsigned short *parent, int parents,
                  const unsigned short *ids, int length) {
        if (length <= 0 || length > limit || parents < 0 || parents > limit) return;
        int i = used;
        if (used < slots) ++used;
        else {
            i = 0;
            for (int j = 1; j < slots; ++j)
                if (keys[j].age < keys[i].age) i = j;
        }
        keys[i] = {zone, start, end, parents, ++clock};
        Route &r = routes[i];
        if (parents) memcpy(r.parent, parent, parents * sizeof(*parent));
        memcpy(r.ids, ids, length * sizeof(*ids));
        r.length = length;
    }
};
}
