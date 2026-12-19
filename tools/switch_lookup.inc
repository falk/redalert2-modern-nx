// SPDX-License-Identifier: GPL-3.0-or-later
            auto &cache = routes[subzone_level];
            const unsigned short *parent = is_coarse ? nullptr : HierSubzonePath[subzone_level+1];
            int parents = is_coarse ? 0 : HierSubzonePathCount[subzone_level+1];
            const auto *hit = reusable ?
                cache.find(mzone, start_subzone, end_subzone, parent, parents) : nullptr;
            auto &length = HierSubzonePathCount[subzone_level];
            auto *ids = HierSubzonePath[subzone_level];
#ifndef RA2_SWITCH_VERIFY_PATHS
            if (hit) {
                hit->restore(ids, length, final_ids, UniqueID);
                continue;
            }
#endif
