// SPDX-License-Identifier: GPL-3.0-or-later
// Diagnostic builds only. Find_Path clears its search queues and advances
// its visit stamp at entry. The shared result is overwritten on every call.
#include "scenario.h"
#include <stdio.h>
#include <string.h>

namespace {
bool verify_reference, verify_running;
unsigned path_requests, path_failures, path_skips, route_hits, route_misses, open_checks, denied_skips;

template<class SearchFn>
PathStruct *verify_paths(Cell const &from, Cell const &to, SearchFn search)
{
    verify_running = true;
    unsigned char rng[sizeof(Scen->RandomNumber)];
    if (Scen) memcpy(rng, &Scen->RandomNumber, sizeof rng);
    verify_reference = true;
    PathStruct *ref = search();
    int length = ref ? ref->Length : 0;
    int cost = ref ? ref->Cost : 0;
    FacingType commands[2000];
    unsigned heights[2000];
    bool ok = !Scen || !memcmp(rng, &Scen->RandomNumber, sizeof rng);
    if (ref) {
        if (length < 1 || length > 2000) __builtin_trap();
        memcpy(commands, ref->Command, sizeof(*commands) * length);
        memcpy(heights, ref->Height, sizeof(*heights) * (length - 1));
    }
    verify_reference = false;
    PathStruct *actual = search();
    verify_running = false;
    ok = ok && (!Scen || !memcmp(rng, &Scen->RandomNumber, sizeof rng));
    ok = ok && bool(ref) == bool(actual);
    if (actual) {
        ok = ok && length == actual->Length && cost == actual->Cost &&
             !memcmp(commands, actual->Command, sizeof(*commands) * length) &&
             !memcmp(heights, actual->Height, sizeof(*heights) * (length - 1));
    }
    ++path_requests;
    path_failures += !actual;
    if (!ok) {
        fprintf(stderr, "A* mismatch #%u (%d,%d) -> (%d,%d)\n",
                path_requests, from.X, from.Y, to.X, to.Y);
        fflush(stderr);
        __builtin_trap();
    }
    if (path_requests == 1 || path_requests % 100 == 0) {
        fprintf(stderr, "A* matched=%u no_path=%u visited_skips=%u cached=%u misses=%u open=%u denied=%u\n",
                path_requests, path_failures, path_skips, route_hits, route_misses, open_checks, denied_skips);
        fflush(stderr);
    }
    return actual;
}
}
