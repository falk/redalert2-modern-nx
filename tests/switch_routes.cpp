// SPDX-License-Identifier: GPL-3.0-or-later
// c++ -std=c++17 tests/switch_routes.cpp -o /tmp/routes && /tmp/routes
#include "../platform/switch/route_cache.hpp"
#include <cassert>

int main()
{
    ra2switch::RouteCache cache{};
    unsigned short parent[] = {7, 8, 9}, other[] = {7, 4, 9};
    unsigned short ids[] = {1, 4, 2};
    cache.remember(0, 1, 2, parent, 3, ids, 3);
    ids[1] = 3;
    auto hit = cache.find(0, 1, 2, parent, 3);
    assert(hit && hit->ids[1] == 4);
    assert(!cache.find(1, 1, 2, parent, 3));
    assert(!cache.find(0, 2, 1, parent, 3));
    assert(!cache.find(0, 1, 2, parent, 2));
    assert(!cache.find(0, 1, 2, other, 3));

    int stamps[] = {7, 7, 7, 7, 7};
    int count = 0;
    unsigned short dst[] = {0, 0, 0, 99};
    hit->restore(dst, count, stamps, 42);
    assert(count == 3 && dst[0] == 1 && dst[1] == 4 && dst[2] == 2 && dst[3] == 99);
    assert(stamps[0] == 7 && stamps[1] == 42 && stamps[2] == 42 &&
           stamps[3] == 7 && stamps[4] == 42);

    cache.clear();
    assert(!cache.find(0, 1, 2, parent, 3));
    for (int i = 0; i < cache.slots; ++i)
        cache.remember(i, 1, 2, nullptr, 0, ids, 3);
    assert(cache.find(0, 1, 2, nullptr, 0));
    cache.remember(cache.slots, 1, 2, nullptr, 0, ids, 3);
    assert(cache.find(0, 1, 2, nullptr, 0));
    assert(!cache.find(1, 1, 2, nullptr, 0));
    assert(cache.find(cache.slots, 1, 2, nullptr, 0));
    cache.clear();
    cache.remember(0, 1, 2, nullptr, 0, ids, cache.limit + 1);
    assert(!cache.find(0, 1, 2, nullptr, 0));
}
