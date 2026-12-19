// SPDX-License-Identifier: GPL-3.0-or-later
// Nintendo Switch libnx audren audio backend for Red Alert 2.
#ifndef RA2_SWITCH_AUDIO_SWITCH_HPP
#define RA2_SWITCH_AUDIO_SWITCH_HPP

namespace ra2switch {

bool audio_open(int rate, void (*mix)(short *out, int frames));
void audio_set_paused(bool paused);
void audio_close();

}  // namespace ra2switch

#endif
