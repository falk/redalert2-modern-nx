// SPDX-License-Identifier: GPL-3.0-or-later
// No maps when the build has none (tools/original_layouts.py writes the strong
// definitions into gen/original_layouts.cpp for the game). In a file of their own:
// GCC takes the value of a weak constant it can see as final, and original_save.cpp
// then found no map for any type (Switch: no saved game could be loaded).
#include "ra2port/original_layouts.hpp"

extern "C" __attribute__((weak)) const OriginalLayoutOp ra2port_original_ops[1] = {};
extern "C" __attribute__((weak)) const OriginalLayout ra2port_original_layouts[1] = {};
extern "C" __attribute__((weak)) const unsigned ra2port_original_layout_count = 0;
extern "C" __attribute__((weak)) const char *const ra2port_original_vtable_names[1] = {nullptr};
