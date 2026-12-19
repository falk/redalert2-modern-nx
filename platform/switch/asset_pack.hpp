// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "map_view.hpp"

namespace ra2switch::assets {
bool open(const char *path);
void close();
void enable(bool enabled);
const void *compose(const void *src, int width, int height, int &pitch, MapView &map);
}
