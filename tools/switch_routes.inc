// SPDX-License-Identifier: GPL-3.0-or-later
#include "route_cache.hpp"
namespace {
ra2switch::RouteCache routes[SUBZONE_COUNT];
int route_frame;
}

// The graph can change within a simulation tick, e.g. when a wall breaks.
extern "C" void ra2_invalidate_routes()
{
    for (auto &level : routes) level.clear();
}
