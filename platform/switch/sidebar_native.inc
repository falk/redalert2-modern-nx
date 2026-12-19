// SPDX-License-Identifier: GPL-3.0-or-later
// Included by both games alongside their native sidebar geometry helpers.
static int sw_visible_icons()
{
#ifdef SWITCH_YR_SIDEBAR
    return Map.GetVisibleCameoCount();
#else
    return Map.Get_Doubled_Row_Count();
#endif
}

// Use the game's tab switch, which updates the active gadgets and
// invalidates the sidebar. A disabled tab must never capture the pointer.
extern "C" int ra2_switch_open_tab(int tab)
{
    if (!PlayerPtr || !TacticalMap || tab < 0 || tab >= 4)
        return 0;
    if (Map.Column[tab].BuildableCount <= 0)
        return 0;
#ifdef SWITCH_YR_SIDEBAR
    Map.SetTab(tab);
#else
    Map.Select_Tab(tab);
#endif
    Map.Flag_To_Redraw();
    return Map.ActiveTabIndex == tab;
}

extern "C" int ra2_switch_tab_count(int tab)
{
    if (!PlayerPtr || !TacticalMap || tab < 0 || tab >= 4)
        return 0;
    return Map.Column[tab].BuildableCount;
}

// Resolve an absolute production index to the gadget currently drawing
// that entry. Scroll by rows only when the requested page is off screen.
extern "C" int ra2_switch_sidebar(int tab, int index, int reveal, int *x, int *y)
{
    int count = ra2_switch_tab_count(tab);
    if (index < 0 || index >= count || Map.ActiveTabIndex != tab)
        return 0;
    SidebarClass::StripClass &col = Map.Column[tab];
    if (!col.AllowedToDraw || col.IsScrolling || col.Scroller)
        return 0;
    int shown = sw_visible_icons();
    int first = col.TopIndex * 2;
    int slot = index - first;
    if (slot < 0 || slot >= shown) {
        if (reveal && shown >= 2) {
            int rows = slot < 0 ? (-slot + 1) / 2 : (slot - shown) / 2 + 1;
            col.Scroll(slot < 0, rows);
        }
        return 0;
    }
    if (slot >= 60)
        return 0;
    RB_Centre(SidebarClass::StripClass::SelectButton[tab * 60 + slot], x, y);
    return 1;
}

extern "C" int ra2_switch_query_hud(int *bldg_pct, int *bldg_ready, int *unit_pct, int *unit_ready,
                                    int *placing, int *sel_count)
{
    int bp = -1, br = 0, up = -1, ur = 0;

    for (int strip = 0; strip < 4; ++strip) {
        SidebarClass::StripClass &col = Map.Column[strip];
        bool is_bldg = (strip == 0 || strip == 1);
        for (int idx = 0; idx < col.BuildableCount; ++idx) {
            FactoryClass *fac = col.Buildables[idx].Factory;
            if (!fac)
                continue;
            int comp = fac->Completion(); // 0..54
            int pct = (comp * 100) / 54;
            if (pct > 100)
                pct = 100;
            bool done = fac->Has_Completed();
            if (is_bldg) {
                if (done) {
                    br = 1;
                    bp = 100;
                } else if (!br && pct > bp) {
                    bp = pct;
                }
            } else {
                if (done) {
                    ur = 1;
                    up = 100;
                } else if (!ur && pct > up) {
                    up = pct;
                }
            }
        }
    }

    if (bldg_pct)
        *bldg_pct = bp;
    if (bldg_ready)
        *bldg_ready = br;
    if (unit_pct)
        *unit_pct = up;
    if (unit_ready)
        *unit_ready = ur;
    if (placing) {
        *placing = Map.PendingObject != NULL || Map.IsTargettingMode != SUPER_NONE || Map.IsSellMode ||
                   Map.IsRepairMode;
#ifdef SWITCH_YR_SIDEBAR
        if (Map.PendingObjectPtr != NULL)
            *placing = 1;
#endif
    }
    if (sel_count)
        *sel_count = CurrentObject.Count();
    return 1;
}

#include "construction.hpp"
#include "commands.hpp"
#include "session.h"
#include "unit.h"
#include "unittype.h"
#ifdef SWITCH_YR_SIDEBAR
#include "_rules.h"
#include "rules.h"
bool __fastcall Planning_Active(void);
extern Coord DAT_00B0FE10;
extern Coord DAT_00B0FE38;
#else
#include "planmgr.h"
#endif
#include "building.h"
#include "event.h"
#include "queue.h"
#include "vox.h"

// Follow the native sidebar across campaigns, skirmishes and loaded saves.
extern "C" ra2switch::WheelFaction ra2_switch_wheel_faction()
{
    using ra2switch::WheelFaction;
#ifdef SWITCH_YR_SIDEBAR
    if (Scen && Scen->PlayerSideIndex == 2)
        return WheelFaction::Yuri;
    if (Scen && Scen->PlayerSideIndex == 1)
        return WheelFaction::Soviet;
#else
    if (Scen && !Scen->IsGDI)
        return WheelFaction::Soviet;
#endif
    return WheelFaction::Allied;
}

#ifdef SWITCH_YR_SIDEBAR
void __fastcall Group_Assign(int group);
void __fastcall FUN_007311C0(int group);
namespace Unsorted
{
extern bool MoveFeedback;
}
#endif

extern "C" void ra2_switch_deselect_all()
{
    if (TacticalMap)
        Unselect_All();
}

// Mirror the native Select All Combatants filter. Campaign missions can
// give the player control of units from more than one house.
static bool sw_player_combatant(TechnoClass *unit)
{
    if (!unit || !unit->IsActive || unit->IsInLimbo || !unit->House)
        return false;
    if (Session.Type == GAME_NORMAL ? !unit->House->IsPlayerControl : unit->House != PlayerPtr)
        return false;
    if (unit->Fetch_RTTI() == RTTI_BUILDING || (unit->IsALoaner && unit->Can_Player_Move()))
        return false;
    const auto *type = unit->Techno_Type_Class();
    if (!type || !type->IsSelectableCombatant)
        return false;
#ifdef SWITCH_YR_SIDEBAR
    return unit->CanBeSelectedNow() && !unit->IsBeingWarpedOut();
#else
    return unit->CanBeSelected();
#endif
}

static bool sw_on_screen(TechnoClass *unit)
{
    Point2D pixel;
    return TacticalMap->Coord_To_Pixel(unit->Center_Coord(), pixel) && pixel.X >= 0 && pixel.Y >= 0 &&
           pixel.X < TacticalRect.Width && pixel.Y < TacticalRect.Height;
}

extern "C" int ra2_switch_select_army(int all_map)
{
    if (!PlayerPtr || !TacticalMap || Map.PendingObject)
        return 0;
#ifdef SWITCH_YR_SIDEBAR
    bool &voice = Unsorted::MoveFeedback;
#else
    bool &voice = AllowVoice;
#endif
    const bool saved_voice = voice;
    bool started = false;
    for (int i = 0; i < Technos.Count(); ++i) {
        TechnoClass *unit = Technos[i];
        if (!sw_player_combatant(unit) || (!all_map && !sw_on_screen(unit)))
            continue;
        // Keep the existing selection if the shortcut has no targets.
        if (!started) {
            Unselect_All();
            started = true;
        }
        if (unit->Select())
            voice = false;
    }
    voice = saved_voice;
    return started ? CurrentObject.Count() : 0;
}

// Query only while the command wheel is visible. Never alter the selection
// to test a command, especially Screen and Army, which deselect before acting.
extern "C" void ra2_switch_commands(ra2switch::Commands *out)
{
    using namespace ra2switch;
    *out = {};
    if (!PlayerPtr || !TacticalMap)
        return;
    bool *enabled = out->enabled;
    enabled[Slow] = Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH;
    enabled[Repair] = enabled[Sell] = PlayerPtr->CurBuildings > 0 && !Map.PendingObject;
    enabled[Base] = PlayerPtr->CurBuildings > 0;
#ifdef SWITCH_YR_SIDEBAR
    if (!enabled[Base]) {
        Coord base = PlayerPtr->Get_Base_Coord();
        enabled[Base] = !(base == DAT_00B0FE10) && !(base == DAT_00B0FE38);
    }
#endif
    for (int i = 0; i < Technos.Count() && !(enabled[Screen] && enabled[Base]); ++i) {
        TechnoClass *unit = Technos[i];
        if (!enabled[Base] && unit && unit->IsActive && !unit->IsInLimbo && unit->House == PlayerPtr &&
            unit->Fetch_RTTI() == RTTI_UNIT) {
            UnitClass *vehicle = (UnitClass *)unit;
#ifdef SWITCH_YR_SIDEBAR
            for (int k = 0; k < Rule->BaseUnit.Count(); ++k)
                if (Rule->BaseUnit[k] == vehicle->Class)
                    enabled[Base] = true;
#else
            enabled[Base] = vehicle->Class && vehicle->Class->DeploysInto != NULL;
#endif
        }
        if (!enabled[Screen] && sw_player_combatant(unit)) {
            enabled[Army] = true;
            enabled[Screen] = sw_on_screen(unit);
        }
    }

    // Match the native Guard and Scatter handlers, including mixed selections.
    for (int i = 0; i < CurrentObject.Count(); ++i) {
        ObjectClass *object = CurrentObject[i];
        if (!object || !(object->AbstractFlags & 1))
            continue;
        bool mobile = object->Can_Player_Move();
        enabled[Scatter] |= mobile;
        bool guard = mobile && object->Can_Player_Fire();
#ifdef SWITCH_YR_SIDEBAR
        guard = guard && object->RTTI != RTTI_BUILDING;
        if (object->RTTI == RTTI_UNIT) {
            UnitClass *unit = (UnitClass *)object;
            guard = guard || unit->SlaveManager || (unit->Class && unit->Class->Harvester);
        }
#endif
        enabled[Guard] |= guard;
        if (enabled[Guard] && enabled[Scatter])
            break;
    }
#ifdef SWITCH_YR_SIDEBAR
    enabled[Guard] &= !Planning_Active();
#else
    enabled[Guard] &= !Planning_Is_Active();
#endif
}

extern "C" bool ra2_switch_group(int group, bool assign)
{
    if (!PlayerPtr || !TacticalMap || group < 1 || group > 4)
        return false;
    // The native commands clear the previous selection or group first.
    // Avoid losing it on an empty slot or an accidental long press.
    for (int i = 0; i < Technos.Count(); ++i) {
        TechnoClass *unit = Technos[i];
        if (!unit || !unit->IsActive || unit->IsInLimbo || !unit->House || !unit->House->Is_Player_Control())
            continue;
        if (assign) {
            if (!unit->IsSelected)
                continue;
            Group_Assign(group);
        } else {
            if (unit->Group != group - 1)
                continue;
#ifdef SWITCH_YR_SIDEBAR
            FUN_007311C0(group); // SelectTeamCommandClass::Execute
#else
            Group_Select(group);
#endif
        }
        return true;
    }
    return false;
}

extern "C" int ra2_switch_build_id(int tab, int index)
{
    if (tab < 0 || tab > 1 || index < 0 || index >= ra2_switch_tab_count(tab))
        return -1;
    auto const &entry = Map.Column[tab].Buildables[index];
    return entry.BuildableType == RTTI_BUILDINGTYPE ? entry.BuildableID : -1;
}

// A direct click and a wheel confirmation enqueue the same type. Only
// intercept visible construction gadgets, never the radar or superweapons.
extern "C" int ra2_switch_build_at(int x, int y, int *tab)
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput)
        return -1;
    *tab = Map.ActiveTabIndex;
    if (*tab < 0 || *tab > 1)
        return -1;
    auto &column = Map.Column[*tab];
    if (!column.AllowedToDraw || column.IsScrolling || column.Scroller)
        return -1;
    int shown = sw_visible_icons();
    for (int i = 0; i < shown && i < 60; ++i) {
        auto const &button = SidebarClass::StripClass::SelectButton[*tab * 60 + i];
        if (x >= button.X && x < button.X + button.Width && y >= button.Y && y < button.Y + button.Height)
            return ra2_switch_build_id(*tab, column.TopIndex * 2 + i);
    }
    return -1;
}

static FactoryClass *sw_construction_factory(int tab)
{
    return PlayerPtr->Fetch_Factory(RTTI_BUILDINGTYPE, false, tab == 1 ? 5 : 0);
}

extern "C" void ra2_switch_factory(int tab, ra2switch::Factory *out)
{
    using ra2switch::Phase;
    *out = {};
    if (!PlayerPtr || !TacticalMap || tab < 0 || tab > 1)
        return;
    FactoryClass *factory = sw_construction_factory(tab);
    TechnoClass *item = factory ? factory->Get_Object() : NULL;
    if (item && item->Fetch_RTTI() == RTTI_BUILDING) {
        out->id = ((BuildingClass *)item)->Class->HeapID;
        out->phase = factory->Has_Completed()  ? Phase::Ready
                     : factory->Is_Suspended() ? Phase::Held
                                               : Phase::Building;
        return;
    }
    int category = tab == 1 ? 5 : 0;
#ifdef SWITCH_YR_SIDEBAR
    bool pending = PlayerPtr->FUN_00500700(RTTI_BUILDINGTYPE, false, category);
#else
    bool pending = PlayerPtr->Is_Production_Pending(RTTI_BUILDINGTYPE, false, category);
#endif
    if (pending || (factory && factory->Has_Production_Target()))
        out->phase = Phase::Pending;
}

// Dispatch deferred orders through the normal simulation event queue. Never
// change tabs or synthesize a click behind the player's cursor on the map.
extern "C" ra2switch::StartResult ra2_switch_start_build(int tab, int id)
{
    using ra2switch::StartResult;
    if (tab < 0 || tab > 1 || id < 0)
        return StartResult::Unavailable;
    int count = ra2_switch_tab_count(tab);
    int slot = 0;
    while (slot < count && ra2_switch_build_id(tab, slot) != id)
        ++slot;
    if (slot == count)
        return StartResult::Unavailable;
    ra2switch::Factory factory;
    ra2_switch_factory(tab, &factory);
    if (factory.phase != ra2switch::Phase::Idle || IgnoreInput)
        return StartResult::Retry;
    TechnoTypeClass const *type = Fetch_Techno_Type(RTTI_BUILDINGTYPE, id);
    if (!type)
        return StartResult::Unavailable;
#ifdef SWITCH_YR_SIDEBAR
    if (PlayerPtr->FUN_0050B370(type))
        return StartResult::Unavailable;
#else
    if (PlayerPtr->Is_Build_Limited(type))
        return StartResult::Unavailable;
#endif
    if (!OutList.Add(EventClass(PlayerPtr->HeapID, EventClass::PRODUCE, RTTI_BUILDINGTYPE, id, type->Naval)))
        return StartResult::Retry;
    int category = Map.Column[tab].Buildables[slot].IsAlt;
#ifdef SWITCH_YR_SIDEBAR
    PlayerPtr->FUN_005005B0(RTTI_BUILDINGTYPE, type->Naval, category);
    VoxClass::Play("EVA_Building", -1, -1);
#else
    PlayerPtr->Set_Production_Pending(RTTI_BUILDINGTYPE, type->Naval, category);
    Queue_Speech("EVA_Building", -1, -1);
#endif
    Map.Column[tab].Flag_To_Redraw();
    return StartResult::Started;
}

extern "C" bool ra2_switch_place_ready(int tab)
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput || tab < 0 || tab > 1 || Map.PendingObject)
        return false;
    FactoryClass *factory = sw_construction_factory(tab);
    if (!factory || !factory->Has_Completed())
        return false;
    TechnoClass *pending = factory->Get_Object();
    if (!pending || pending->Fetch_RTTI() != RTTI_BUILDING)
        return false;
    BuildingClass *builder = pending->Who_Can_Build_Me(false, false);
    return builder && PlayerPtr->Manual_Place(builder, (BuildingClass *)pending);
}
