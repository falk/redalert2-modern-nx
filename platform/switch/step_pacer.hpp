// SPDX-License-Identifier: GPL-3.0-or-later
// A mission runs one game step for every two display refreshes, and slower game speeds one for
// more. StepPacer waits for the next step. For the refreshes in between, it shows the last
// picture again with the cursor and the map view where the player has moved them since.
#ifndef RA2_SWITCH_STEP_PACER_HPP
#define RA2_SWITCH_STEP_PACER_HPP

#include <algorithm>
#include <stdint.h>

namespace ra2switch {

// All times are in nanoseconds.
struct StepPacer {
    static constexpr uint64_t refresh = 16666667; // the display's period at 60 Hz
    static constexpr uint64_t spare = 2500000;    // for the GPU, before the refresh that shows a picture

    enum Picture { Cursor, Map }; // only the cursor moved, or the game draws the map again

    uint64_t seen = 0;                       // when a refresh last came
    uint64_t begun = 0;                      // the refresh that began this game step
    uint64_t pictured = 0;                   // when the last picture went to the display
    uint64_t cost[2] = {2000000, 9000000};   // what each kind of picture takes, as last measured

    void submitted(uint64_t now) { pictured = now; }

    // The refresh before `now`.
    uint64_t latest(uint64_t now) const { return now < seen ? seen : seen + (now - seen) / refresh * refresh; }

    // The game always comes first: a picture that could delay the next step is left out, so a
    // battle too heavy for 60 pictures runs as if there were none in between.
    // `Display` has now(), poll(), moved(Picture), draw(Picture), has_event(), wait_event(timeout)
    // and sleep(time). The event is set at each refresh, and cleared by waiting for it.
    template <class Display> void wait(Display &display, int refreshes)
    {
        while (refreshes > 0) {
            const uint64_t now = display.now(), current = latest(now), next = current + refresh;
            // Half a period of tolerance, as no refresh comes exactly on time.
            if (current + refresh / 2 >= begun + uint64_t(refreshes) * refresh)
                break;
            // One picture for each refresh. A second would only wait in line and add delay.
            if (pictured < current) {
                display.poll();
                for (Picture kind : {Map, Cursor})
                    if (display.moved(kind) && try_draw(display, kind, next))
                        break;
            }
            seen = wait_refresh(display, next);
        }
        begun = latest(display.now());
    }

private:
    template <class Display> static uint64_t wait_refresh(Display &display, uint64_t expected)
    {
        const uint64_t start = display.now();
        if (!display.has_event()) {
            if (expected > start)
                display.sleep(expected - start);
            return expected;
        }
        // It is still set after a refresh that nobody waited for.
        if (expected > start + 1000000)
            display.wait_event(0);
        const uint64_t limit = expected + refresh / 2;
        return limit > start && display.wait_event(limit - start) ? display.now() : expected;
    }

    template <class Display> bool try_draw(Display &display, Picture kind, uint64_t next)
    {
        const uint64_t start = display.now();
        uint64_t &estimate = cost[kind];
        if (start + estimate + spare > next) {
            estimate -= estimate / 64; // or one slow picture would be the last
            return false;
        }
        display.draw(kind);
        // Rises at once, falls slowly.
        const uint64_t took = std::min(display.now() - start, refresh);
        estimate = took > estimate ? took : estimate - (estimate - took) / 8;
        return true;
    }
};

} // namespace ra2switch

#endif
