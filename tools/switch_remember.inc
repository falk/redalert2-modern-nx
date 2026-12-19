// SPDX-License-Identifier: GPL-3.0-or-later
            if (reusable) {
#ifdef RA2_SWITCH_VERIFY_PATHS
                // Recompute every hit, including Test_Cell_Walk calls outside
                // the full-path verifier. Compare before using the cached IDs.
                if (hit) {
                    if (length != hit->length || memcmp(ids, hit->ids, length * sizeof(*ids))) {
                        fprintf(stderr, "A* corridor mismatch level=%d from=%d to=%d\n",
                                subzone_level, start_subzone, end_subzone);
                        fflush(stderr);
                        __builtin_trap();
                    }
                    ++route_hits;
                    hit->restore(ids, length, final_ids, UniqueID);
                    continue;
                }
                ++route_misses;
#endif
                cache.remember(mzone, start_subzone, end_subzone, parent, parents, ids, length);
            }
