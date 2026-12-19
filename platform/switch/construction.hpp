// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Keep the bridge between the two engines and the Switch host free of game
// pointers. A sidebar index can change whenever the tech tree changes.
namespace ra2switch
{
enum class Phase { Idle, Pending, Building, Held, Ready };
struct Factory {
    Phase phase = Phase::Idle;
    int id = -1;
};
enum class StartResult { Started, Retry, Unavailable };
} // namespace ra2switch

extern "C" int ra2_switch_build_at(int x, int y, int *tab);
extern "C" int ra2_switch_build_id(int tab, int index);
extern "C" void ra2_switch_factory(int tab, ra2switch::Factory *out);
extern "C" ra2switch::StartResult ra2_switch_start_build(int tab, int id);
extern "C" bool ra2_switch_place_ready(int tab);
extern "C" bool ra2_switch_group(int group, bool assign);

namespace ra2switch
{
// The engine accepts only one building per factory, including the time
// waiting for placement. Store future orders here, never in the save file.
struct Construction {
    struct Line {
        static constexpr int limit = 75;
        int ids[limit]{};
        int size = 0;
        Factory factory;

        int count(int id) const
        {
            int n = 0;
            for (int i = 0; i < size; ++i)
                if (ids[i] == id)
                    ++n;
            return n;
        }
        bool enqueue(int id)
        {
            if (id < 0 || size == limit)
                return false;
            ids[size++] = id;
            return true;
        }
        void erase(int index)
        {
            for (int i = index + 1; i < size; ++i)
                ids[i - 1] = ids[i];
            --size;
        }
        bool remove_last(int id)
        {
            for (int i = size - 1; i >= 0; --i) {
                if (ids[i] != id)
                    continue;
                erase(i);
                return true;
            }
            return false;
        }
    } lines[2];
    int latest = -1;

    void observe(int tab)
    {
        auto &f = lines[tab].factory;
        Factory previous = f;
        ra2_switch_factory(tab, &f);
        if (f.phase == Phase::Ready && (previous.phase != Phase::Ready || previous.id != f.id))
            latest = tab;
    }
    int ready() const
    {
        if (latest >= 0 && lines[latest].factory.phase == Phase::Ready)
            return latest;
        for (int i = 0; i < 2; ++i)
            if (lines[i].factory.phase == Phase::Ready)
                return i;
        return -1;
    }
    // One dispatch at most per line and frame. The engine's pending bit
    // protects the gap between sending PRODUCE and seeing the new factory.
    bool update()
    {
        bool skipped = false;
        for (int tab = 0; tab < 2; ++tab) {
            observe(tab);
            auto &line = lines[tab];
            if (line.size && line.factory.phase == Phase::Idle) {
                auto result = ra2_switch_start_build(tab, line.ids[0]);
                if (result != StartResult::Retry)
                    line.erase(0);
                if (result == StartResult::Unavailable)
                    skipped = true;
                if (result == StartResult::Started)
                    line.factory.phase = Phase::Pending;
            }
        }
        return skipped;
    }
};
} // namespace ra2switch
