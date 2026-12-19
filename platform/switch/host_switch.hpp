// SPDX-License-Identifier: GPL-3.0-or-later
// Nintendo Switch native host (deko3d + audren + Joy-Con / Pro Controller).
#ifndef RA2_SWITCH_HOST_SWITCH_HPP
#define RA2_SWITCH_HOST_SWITCH_HPP

namespace ra2switch {

void install_switch_host();
void shutdown_switch_host();
bool switch_should_quit();

}  // namespace ra2switch

#endif
