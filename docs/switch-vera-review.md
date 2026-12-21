# VERA20K and the Switch port

This review uses VERA20K [ba083663](https://github.com/YuriPlanet/vera20k/tree/ba0836636f65f9dbe287ae96009766ab23ad194b) and the two A* profiles from the grey Switch Lite. The [art importer](switch-controls.md#importing-yuri-hd-2d-20) can be used without adopting any of VERA's simulation code.

## Movement and campaign safety

[Corridor A*](https://github.com/YuriPlanet/vera20k/blob/ba0836636f65f9dbe287ae96009766ab23ad194b/src/sim/pathfinding/README.md#corridor-a) can return a prefix of a route, relax the zone boundary and prefer straight travel. [Batching](https://github.com/YuriPlanet/vera20k/blob/ba0836636f65f9dbe287ae96009766ab23ad194b/src/sim/movement/path_batch.rs#L1-L38) searches against shared world state and can defer individual requests. A stable processing order across workers still allows different results from an engine that processes one unit at a time against changing occupancy.

Campaign teams [move to scripted waypoints](../vendor/ra2-rebuild/src/team.cpp#L2268). Scenarios can respond to [entry, line crossings and timers](../vendor/ra2-rebuild/src/tevent.cpp#L277). A change in routing or arrival time can therefore change which events fire. No campaign failure was reproduced in this investigation. Keep original movement for campaign, saved games, and replay compatibility. A different routing mode would need separate validation.

## Where to spend the frame budget

The first scripted hunt produced these measurements. Runs differed in unit count despite using the same game seed. Neither run measures VERA itself.

| Lite measurement at loop 141 | With cell admission timing | With counts only for cell admission |
| --- | ---: | ---: |
| Units requesting paths | 22 | 20 |
| Distinct start and goal pairs | 18 | 18 |
| Hierarchical search | 2.78 ms | 2.35 ms |
| Detailed search | 7.62 ms | 6.69 ms |
| Total A* | 10.42 ms | 9.06 ms |
| Whole submission interval | 29.82 ms | 26.63 ms |

Even ideal parallelism over three workers with no scheduling cost would save about 6–7 ms on the search portion alone, assuming evenly balanced workers. Real workers also need private queues, visited tables and node storage. The existing [search](../vendor/ra2-rebuild/src/findpath.cpp#L131) shares scratch state and [collision avoidance](../vendor/ra2-rebuild/src/astar.cpp#L825) can temporarily modify live map cells. Running the current function concurrently would race.

1. For a low-risk rendering test, pass the actual blit window to [the enhanced sprite hook](../ra2/sdk/switch_detail.h#L31). Compare the output against the current path pixel by pixel during partial redraws, scrolling and overlapping effects. VERA instead [samples separate GPU textures](https://github.com/YuriPlanet/vera20k/blob/ba0836636f65f9dbe287ae96009766ab23ad194b/src/render/hd_art.rs#L1-L24). Using its images alone leaves our CPU processing costs in place.
2. The Switch search now skips visited non-destination neighbours before [cell admission](../vendor/ra2-rebuild/src/astar.cpp#L398). See the measured results below.
3. Before caching corridors, log the actual zone endpoints, movement restrictions, threats, and map revisions. Four distinct goals did not imply four interchangeable routes. Do not share decisions about occupied cells across units.
4. For any proposed path change, replay identical captured requests and compare directions, costs, unit positions, mission events and simulation state across ticks. Compare frame intervals in uninstrumented builds on hardware separately from correctness testing. A seed alone did not reproduce the same starting army on the Lite.

## Large hunt on the grey Switch Lite

The [stress script](../tests/switch_hunt.orders) adds 58 units and two enemy buildings to the starting skirmish. Two RA2 runs with Enhanced 2× had identical spawn logs and hunt counts of 68, 68, 68 and 67. The first run used the previous Switch code with its existing cost deferral. The second used the [new shortcut](../tools/switch_astar.py).

| Time in ms | Previous | Updated |
| --- | ---: | ---: |
| Work on first hunt | 48.94 | 44.28 |
| First hunt frame interval | 52.82 | 48.02 |
| Second hunt interval | 16.67 | 16.69 |
| Third hunt interval | 16.64 | 16.62 |
| Fourth hunt interval | 16.67 | 16.66 |

These are single observations. Another updated run started with 70 eligible units and took 55.27 ms on the first hunt. The later hunt orders retask already active units.

In a separate diagnostic run, each request in the first hunt ran in previous, updated, updated, previous order on the same thread. Two timed passes per version took 1,083,298 and 858,296 counter ticks at 19.2 MHz. That gives **28.21 ms and 22.35 ms** per batch. Including one further untimed pass each, cell-entry calls fell from 30,699 to 21,228 per batch. Repetition warms the cache, so use the frame measurements above for actual pacing.

The original loop discards an already visited cell even when entry succeeds. A failed entry can end the search only at the destination. The Switch path checks the visit stamp for the correct height layer first and skips the non-destination case before loading costs, subzones or occupancy. At the destination it preserves the original movement-cost comparison and blocked-goal logic. Costs for new nodes retain the original arithmetic, including tunnel distance. The queue, tie order, search limits, hierarchical corridor and order timing are unchanged.

If a future movement implementation adds side effects to cell entry, review this shortcut again. The [comparison build](switch-controls.md#checking-pathfinding) checks the result and random state. Campaign replay also exercises scripts and world state.

### Regression results

The Linux diagnostic build replayed RA2 Allied 1 and Soviet 8 to their recorded wins at ticks 13,871 and 5,480. Separate Allied 1 runs using the original and optimized searches individually produced identical `--soak 1` output for all 13,871 simulation frames. These digests cover unit types, owners, coordinates, health, missions, credits and random state. Other game state can differ without changing these fields.

The Switch diagnostic builds also compared requests in emulation. RA2 logged 6,200 matching searches and Yuri’s Revenge logged 2,300 during the large hunt test. The YR hunt orders reached 71, 71, 70 and 70 units. Campaign replays here cover RA2 only.

## What happens during the first hunt

On the grey Lite with the 2× Waifu2x pack, the [hunt script](../tests/switch_hunt.orders) reached 70 eligible units. Timers accumulated in memory and logged after the measured frames. This trace took 55.34 ms on loop 141. The previous run with 70 units took 55.27 ms. The rows below partition a single presentation interval. Times for child calls are included in their parent.

| Work in loop 141 | ms |
| --- | ---: |
| 74 full A* requests including hierarchy, path recovery and smoothing | 26.54 |
| [Target selection](../vendor/ra2-rebuild/src/techno.cpp#L3109), 70 calls to Target_Something_Nearby | 9.67 |
| [Finding an attack position](../vendor/ra2-rebuild/src/foot.cpp#L1227), 70 calls to FootClass::Approach_Target | 6.76 |
| Remaining simulation | 2.79 |
| [Game rendering](../vendor/ra2-rebuild/src/gscreen.cpp#L397), including 2.94 ms drawing objects | 5.72 |
| Other work before presentation | 0.27 |
| [Preparing the enhanced image](../platform/switch/asset_pack.cpp#L233) | 2.44 |
| Upload and submission | 0.96 |
| Waiting for a graphics buffer or display image | 0.19 |

The [hunt command](../ra2/glue/harness_native.inc#L185) took 0.063 ms in loop 140. The simulation processed the new missions on the following loop. Rendering took 5.72 ms on both loops 140 and 141. Composition alone took 2.43 ms and 2.44 ms, respectively. These are CPU timings. The graphics queue runs asynchronously.

The hierarchy also serves short walkability tests during attack approach. There were 144 hierarchical calls and 74 full path requests. Adding the entire hierarchy time to the full search or approach time would double count work. On loop 160 there were 43 full requests consuming 16.31 ms of a 28.67 ms interval, with no target selection calls. That later spike needs separate attention.

### AI call counts

A second diagnostic run added timers inside the targeting and rendering code. It reached the same 70-unit hunt with 74 full path requests. The extra instrumentation raised the measured interval to 57.30 ms. The rows below cover the entire frame and overlap. For example, evaluating a target can call the weapon selection code.

| Function | Calls | Inclusive ms |
| --- | ---: | ---: |
| Greatest_Threat (TechnoClass) | 70 | 10.37 |
| Evaluate_Object | 3,430 | 8.74 |
| Target_Threat | 1,120 | 0.64 |
| Area_Modify | 1,120 | 0.13 |
| In_Range (all TechnoClass overloads) | 6,514 | 5.31 |
| Can_Fire (TechnoClass) | 3,500 | 2.89 |
| Combat_Damage | 11,541 | 2.41 |
| What_Weapon_Should_I_Use (TechnoClass) | 8,432 | 1.29 |
| UnitClass::Draw_It | 45 | 2.10 |
| Audio_Service | 1 | 0.05 |

The [ground target scan](../vendor/ra2-rebuild/src/techno.cpp#L3240) traverses the object list per attacker. Its ally filter can repeatedly ask for the same attacker's combat damage. The first experiment should measure computing that value lazily once per scan, preserving candidate order and verifying that weapon state is stable. Candidate evaluations can depend on disguise and randomness, so sharing a chosen target across units would require additional correctness work.

The [attack position sweep](../vendor/ra2-rebuild/src/foot.cpp#L1345) tests up to 25 angles per radius and may try eight adjacent positions around a blocked cell. The next measurement should count identical range queries within a single approach before considering reuse. Include position height and weapon identity and preserve the order of occupancy and walkability tests.

## Targeting and parallelism on the Switch Lite

The standard build caches the attacker's healing predicate for one target scan
and weapon range for exact XYZ matches during one approach. The range lookup
compares four entries per bucket using ARM vector instructions. Candidate order,
cell admission, movement and random decisions remain sequential. Enhanced
composition processes eight RGB565 pixels per NEON batch and distributes large
crops across two persistent workers and the calling thread. Each band owns its
output rows and sprite stamps. The caller waits before returning the frame.

The optional `RA2_SWITCH_SPECULATIVE_PATHS=ON` experiment uses private search
queues and stamps for the middle and fine hierarchy levels. It checks every
ID in the predicted parent path before accepting a result. Failed predictions
fall back to the original search. The 70-unit test accepted 1,115 of 1,342
middle-level attempts and 848 of 972 fine-level attempts by query 4,096.
The prototype leaves regular cell search sequential. Keep it disabled in
normal builds while the independent benefit remains uncertain.

### Hunt profile

Use `RA2_SWITCH_COMBAT_TEST=ON` and set `RA2_SWITCH_COMBAT_ORDERS` to the
absolute path of `tests/switch_hunt.orders`. The table shows milliseconds for
the first hunt response, loop 141, from separate instrumented hardware runs.
Engine timers overlap, and different spawn counts affect comparisons.

| Measurement | Previous (70) | Standard (68) | Experimental (70) |
| --- | ---: | ---: | ---: |
| Presentation interval | 55.34 | 45.52 | 48.15 |
| Target selection | 9.45 | 7.36 | 8.72 |
| Attack positioning | 6.76 | 1.07 | 2.45 |
| Full path search | 26.54 | 24.64 | 25.91 |
| Regular search | 18.04 | 17.17 | 18.27 |
| Hierarchy | 8.80 | 7.70 | 7.96 |
| Enhanced composition | 2.44 | 1.20 | 1.10 |

For replay checks, enable `RA2_SWITCH_VERIFY_PATHS=ON` in a diagnostic
build. Each request compares success, cost, length, movement commands,
heights and scenario RNG with the original search. Run the same recorded
mission with `ra2/tests/ra2_campaign.py --soak 1` on baseline and candidate
binaries, using separate work directories. Compare all lines beginning with
`soak-` and check the recorded victory tick. Diagnostic timers and reference
searches must be disabled when measuring normal gameplay.

With function timers removed, both standard tests issued the first hunt to
68 units. The earlier build took 48.02 ms and the updated build took 44.87 ms
(6.6% lower). In the updated run, one of the first 1,440 presentation intervals
exceeded 18 ms. The windows covering cursor and wheel movement peaked at
16.78 ms. A separate instrumented run recorded 92.69 ms in the first wheel
window. That outlier did not recur in the clean run or the speculative run.
Its cause remains unknown. The combat harness now retains the longest
presentation interval per loop so additional presents cannot hide a stall.

On Linux the baseline, standard changes and experimental hierarchy produced
identical per-frame simulation digests and victory ticks for RA2 Allied 1
(13,871), Allied 7 (8,436) and Soviet 8 (5,480). Those checks cover the
recorded missions only. Yuri's Revenge campaign compatibility remains untested.

## Regional route reuse and open ground

The Switch builds now store 32 successful, nontrivial routes per subzone
level for the current simulation tick. The key includes the ordered start
and end, movement zone and complete ordered parent corridor. A hit restores
the active path prefix and the membership stamps for this search. The
remaining path buffer retains the same contents as in the original loop.
Changes to the subzone graph, map resets and save loads invalidate all levels.
Searches with threat costs or banned edges bypass the cache.

The detailed search still runs per unit. On level, empty ground it checks
live terrain cost, infantry tethering and vehicle locomotor rules directly.
Reservations, overlays, bridges, tunnels, trains and unusual movement rules
go through the full admission code. No unit's final path is reused by another.

### Switch Lite results

A fresh pair of 68-unit runs used identical spawn logs and hunt counts
(68, 68, 68, 67), Waifu2x at 2× and no function timers. The first interval
fell from 44.205 to 38.934 ms. The later hunt intervals were 16.663,
16.659 and 16.691 ms. Only the first hunt exceeded 18 ms in the first
1,440 intervals. This still misses the 16.67 ms target under simultaneous orders.

Separate profiles with matching call counts show where the savings came from.
The baseline is the earlier standard profile. Hierarchy timing also includes
standalone walking distance checks, so the rows overlap.

| Loop 141 | Calls | Earlier (ms) | Updated (ms) |
| --- | ---: | ---: | ---: |
| Full path requests | 72 | 24.64 | 18.75 |
| Regional search | 140 | 7.70 | 2.65 |
| Detailed search | 72 | 17.17 | 16.11 |

The Switch diagnostic builds in emulation logged at least 7,200 matching
RA2 path requests and 4,300 in Yuri's Revenge, including over 1.58 million
individual open-ground comparisons in total. The diagnostic build repeats
work to check results and is unsuitable for performance measurements.

On Linux the diagnostic and single-search builds won Allied 1, Allied 7
and Soviet 8 at the original ticks (13,871, 8,436 and 5,480). All target
mission digests agreed. During the first single-search run the harness
reported 45 differing simulation hashes on ticks 99–143 of Allied 5 while
advancing to Allied 7. RNG hashes and unit counts still agreed. Repeating
the baseline and candidate with per-unit logging on ticks 98–100 reproduced
the baseline exactly, including all 4,737 unit records across those missions.
The original transient difference remains unexplained. This is partial
campaign coverage and does not include Yuri's Revenge campaign replays.

## Search marks and refused cells

The detailed search keeps the visited marks for the ground and bridge layers
of a cell in one 16-byte record (`compact` in [the generator](../tools/switch_astar.py)).
It skips a neighbour before loading its `CellClass` when a second look could
only reject it again:

- Both layers are visited. A cell without a bridge has one layer, so visiting
  it or finding it outside the corridor closes both.
- Entry was refused earlier in the same search. The record also holds the
  search height and the height, bridge and ramp of the cell the step came
  from, because `Can_Reach` reads them. A different approach is checked again.
  Steps from or into tunnel cells are never remembered.

The destination is never skipped because a blocked destination ends the
search. Queue order, costs and the order of new nodes are unchanged. Nothing
is kept between searches. The verifier repeats the entry check for every
remembered refusal and stops if one would now be allowed. If a cell entry rule
starts to depend on the direction of travel, extend the key.

On a desktop PC, 60 extra units on hunt orders made 659 requests in Allied 3
and 739 in Soviet 3. Taking the fastest of nine repeats per request, total
search time fell from 29.55 to 25.78 ms and from 26.55 to 23.06 ms (13%).
Each request returned the same route length, expanded the same number of
nodes, and the simulation digests agreed. Full entry checks fell by about a
third. Prefetching neighbours and bypassing `Get_Movement_Cost` on open ground
gave no further gain and were left out. The Switch has not been timed yet.
