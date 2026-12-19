// SPDX-License-Identifier: GPL-3.0-or-later
// Included only in the A* diagnostic unit. During one hierarchical query
// the game thread freezes the graph, movement rules and threat values. No
// worker calls cell admission, changes occupancy or consumes scenario RNG.
#include "workers.hpp"
#include <stdio.h>
namespace {
struct RoutePrediction {
    PriorityQueueClass<AStarHierarchicalNode> queue{10000};
    AStarHierarchicalNode nodes[10000];
    // Subzone IDs are nonnegative signed shorts. Stamps are local to
    // this worker and never alias the game's visited tables.
    int opened[32768] = {}, final[32768] = {}, parent[32768] = {};
    float cost[32768];
    int stamp = 0, expectedCount = 0;
    unsigned short expected[500], path[SUBZONE_COUNT][500];
    int lengths[SUBZONE_COUNT];
    bool solved = false;
    bool matches(const unsigned short *ids, int count) const {
        if (!solved || count != expectedCount) return false;
        for (int i=0; i<count; ++i) if (ids[i]!=expected[i]) return false;
        return true;
    }
    void remember(const unsigned short *ids, int count) {
        expectedCount = count;
        for (int i=0; i<count; ++i) expected[i]=ids[i];
    }
};
}
