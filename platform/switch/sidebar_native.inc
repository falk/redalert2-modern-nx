// SPDX-License-Identifier: GPL-3.0-or-later
// Included by both games alongside their native sidebar geometry helpers.
#include "commands.hpp"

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

// The game redraws only changed terrain, so HD terrain needs a full pass.
extern "C" void ra2_switch_redraw_map()
{
    if (PlayerPtr && TacticalMap)
        Map.Flag_To_Redraw(GS_REDRAW_ALL);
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
        using namespace ra2switch;
        *placing = Map.IsSellMode ? TargetSell
                   : Map.IsRepairMode ? TargetRepair
                   : Map.IsPowerMode ? TargetPower
                   : Map.IsWaypointMode ? TargetWaypoint
                   : Map.IsTargettingMode != SUPER_NONE ? TargetSuperweapon
                   : Map.PendingObject ? TargetPlacement : TargetNone;
#ifdef SWITCH_YR_SIDEBAR
        if (Map.PendingObjectPtr != NULL)
            *placing = TargetPlacement;
#endif
    }
    if (sel_count)
        *sel_count = CurrentObject.Count();
    return 1;
}

#include "construction.hpp"
#include "session.h"
#include "unit.h"
#include "unittype.h"
#ifdef SWITCH_YR_SIDEBAR
#include "_rules.h"
#include "rules.h"
bool __fastcall Planning_Active(void);
#else
#include "planmgr.h"
#endif
#include "building.h"
#include "event.h"
#include "queue.h"
#include "revent.h"
#include "super.h"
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
           pixel.X < TacticalRect.Width && pixel.Y < TacticalRect.Height &&
           ra2_switch_map_pixel_visible(pixel.X + TacticalRect.X, pixel.Y + TacticalRect.Y);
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

// Check availability without changing the selection. Recheck on confirmation
// since a unit can disappear while choosing a command or aiming a shot.
extern "C" void ra2_switch_commands(ra2switch::Commands *out)
{
    using namespace ra2switch;
    *out = {};
    if (!PlayerPtr || !TacticalMap)
        return;
    bool *enabled = out->enabled;
    enabled[Slow] = Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH;
    enabled[Repair] = enabled[Sell] = PlayerPtr->CurBuildings > 0 && !Map.PendingObject;
    for (int i = 0; i < Technos.Count() && !enabled[Screen]; ++i) {
        TechnoClass *unit = Technos[i];
        if (sw_player_combatant(unit)) {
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
        bool armed = object->Can_Player_Fire();
        enabled[ForceFire] |= armed;
        bool guard = mobile && armed;
#ifdef SWITCH_YR_SIDEBAR
        guard = guard && object->RTTI != RTTI_BUILDING;
        if (object->RTTI == RTTI_UNIT) {
            UnitClass *unit = (UnitClass *)object;
            guard = guard || unit->SlaveManager || (unit->Class && unit->Class->Harvester);
        }
#endif
        enabled[Guard] |= guard;
        if (enabled[Guard] && enabled[Scatter] && enabled[ForceFire])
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

static void sw_center_on(Coord const &coord)
{
    TacticalMap->Set_Tactical_Position(coord); // The view's position is its middle
    Map.Flag_To_Redraw();
}

static bool sw_own(ObjectClass *object)
{
    HouseClass *house = object->Owner_HouseClass();
    return house && house->Is_Player_Control() && object->CanBeSelected();
}

static BuildingTypeClass const *sw_building_in_hand()
{
    ObjectTypeClass const *type = Map.PendingObject;
    return type && type->RTTI == RTTI_BUILDINGTYPE ? (BuildingTypeClass const *)type : nullptr;
}

static bool sw_war_factory(BuildingTypeClass const *type) { return type->IsWeaponsFactory && !type->Naval; }

// A click on this cell places the building, by the rules of the game's own green and red squares.
static bool sw_site_legal(BuildingTypeClass const *type, Cell const &at)
{
    const Cell first = at + Map.ZoneOffset;
    const HousesType house = (HousesType)PlayerPtr->HeapID;
    // One square rules out most sites, such as land for a shipyard.
    if (!type->ToTile && !Map[first].Is_Clear_To_Build(type->Speed, (BuildingTypeClass *)type, PlayerPtr))
        return false;
    return type->Legal_Placement(first, PlayerPtr) &&
           Map.Passes_Proximity_Check(type, house, Map.CursorSize, first) &&
           Map.Passes_Shroud_Check(type, house, Map.CursorSize, first);
}

// A site worth suggesting leaves a lane around the building, and room in front
// of war factories. Their tanks drive out to the east.
static bool sw_site_roomy(BuildingTypeClass const *type, Cell const &at)
{
    const int lane = 1, exit = 3;
    const Cell first = at + Map.ZoneOffset;
    const int width = type->Width(), height = type->Height();
    for (int y = -lane; y < height + lane; ++y)
        for (int x = -exit; x < width + (sw_war_factory(type) ? exit : lane); ++x) {
            BuildingClass *other = Map[Cell(first.X + x, first.Y + y)].Cell_Building();
            if (other && (x >= -lane || (y >= 0 && y < height && sw_war_factory(other->Class))))
                return false;
        }
    return true;
}

// The free site nearest to this structure for the building in hand, roomy if
// there is such a one.
static bool sw_find_site(TechnoClass *base, Cell &site)
{
    BuildingTypeClass const *type = sw_building_in_hand();
    const Cell middle = base->Center_Coord().As_Cell();
    const int reach = type->Naval ? 22 : 12; // The shore can be far from the yard
    const int none = 1 << 30;
    int nearest = none, nearest_tight = none;
    Cell tight;
    for (int ring = 1; ring <= reach && ring * ring < nearest; ++ring)
        for (int y = -ring; y <= ring; ++y)
            for (int x = -ring; x <= ring; x += y == -ring || y == ring ? 1 : 2 * ring) {
                const Cell at(middle.X + x, middle.Y + y);
                const int distance = x * x + y * y;
                if (distance >= nearest || !sw_site_legal(type, at))
                    continue;
                if (sw_site_roomy(type, at)) {
                    nearest = distance;
                    site = at;
                } else if (distance < nearest_tight) {
                    nearest_tight = distance;
                    tight = at;
                }
            }
    if (nearest == none && nearest_tight < none)
        site = tight;
    return nearest < none || nearest_tight < none;
}

static bool sw_own_unit(TechnoClass *unit);

static Cell sw_site;
static bool sw_site_found = false;

// Shows the nearest construction yard, or an MCV. Used again without moving the
// view, it steps through the other yards and factories. With a building in hand
// it prefers those with room for it. Structures the player hasn't seen yet, which
// some missions hide on the map, don't count. Without a base it shows the units,
// nearest first. Returns 2 if ra2_switch_site knows where.
extern "C" int ra2_switch_cycle_base(void)
{
    sw_site_found = false;
    if (!PlayerPtr || !TacticalMap)
        return 0;
    static int last = 0;
    static Point2D last_view(0, 0);
    TechnoClass *list[32];
    int n = 0, yards = 0;
    // Pass 0: Construction Yards & MCVs; Pass 1: production structures.
    // Pass 2: with neither, whatever is left of the base; Pass 3: the units.
    for (int pass = 0; pass < 2 || (pass < 4 && !n); ++pass) {
        if (pass == 3 && sw_building_in_hand())
            break;
        for (int k = 0; k < Technos.Count() && n < 32; ++k) {
            TechnoClass *t = Technos[k];
            if (!t || t->IsInLimbo || !t->IsActive || t->House != PlayerPtr)
                continue;
            const RTTIType kind = t->Fetch_RTTI();
            if (kind == RTTI_BUILDING && Map.Is_Shrouded(t->Center_Coord()))
                continue;
            bool yard = false, factory = false, other = false;
            if (kind == RTTI_BUILDING && ((BuildingClass *)t)->Class) {
                yard = ((BuildingClass *)t)->Class->IsConstructionYard;
                factory = !yard && ((BuildingClass *)t)->Class->ToBuild != RTTI_NONE;
                other = ((BuildingClass *)t)->Class->IsBase;
            } else if (kind == RTTI_UNIT && ((UnitClass *)t)->Class) {
                BuildingTypeClass const *deployed = ((UnitClass *)t)->Class->DeploysInto;
                yard = deployed && deployed->IsConstructionYard;
            }
            if (pass == 0 ? yard : pass == 1 ? factory : pass == 2 ? other : sw_own_unit(t))
                list[n++] = t;
        }
        if (!pass)
            yards = n;
    }
    if (!n)
        return 0;
    const Point2D view = TacticalMap->Get_Tactical_Position();
    int first = 0;
    if (abs(view.X - last_view.X) <= 8 && abs(view.Y - last_view.Y) <= 8) {
        first = (last + 1) % n;
    } else {
        double nearest = 0;
        for (int i = 0; i < (yards ? yards : n); ++i) {
            const Point2D at = TacticalMap->Coord_To_Pixel_Absolute(list[i]->Center_Coord());
            const double dx = at.X - view.X, dy = 2. * (at.Y - view.Y), distance = dx * dx + dy * dy;
            if (!i || distance < nearest) {
                nearest = distance;
                first = i;
            }
        }
    }
    last = first;
    if (sw_building_in_hand())
        for (int i = 0; i < n && i < 6 && !sw_site_found; ++i)
            if (sw_find_site(list[(first + i) % n], sw_site)) {
                sw_site_found = true;
                last = (first + i) % n;
            }
    sw_center_on(sw_site_found ? Map[sw_site].Center_Coord() : list[last]->Center_Coord());
    last_view = TacticalMap->Get_Tactical_Position();
    return sw_site_found ? 2 : 1;
}

// The middle of a cell, in game pixels.
static bool sw_cell_pixel(Cell const &cell, int *x, int *y)
{
    Point2D pixel;
    TacticalMap->Coord_To_Pixel(Map[cell].Center_Coord(), pixel);
    *x = pixel.X + TacticalRect.X;
    *y = pixel.Y + TacticalRect.Y;
    return ra2_switch_map_pixel_visible(*x, *y);
}

extern "C" bool ra2_switch_site(int *x, int *y)
{
    return PlayerPtr && TacticalMap && !IgnoreInput && sw_site_found && sw_building_in_hand() &&
           sw_cell_pixel(sw_site, x, y);
}

// One square left, up, right or down (0 to 3) from the one under this pixel.
// Squares meet at their corners in those directions, so the steps alternate
// between the two on that side, and lead back the way they came.
extern "C" bool ra2_switch_next_cell(int direction, int *x, int *y)
{
    static const signed char steps[4][2][2] = {
        {{0, 1}, {-1, 0}}, {{-1, 0}, {0, -1}}, {{1, 0}, {0, -1}}, {{0, 1}, {1, 0}}};
    if (!PlayerPtr || !TacticalMap || IgnoreInput || direction < 0 || direction > 3)
        return false;
    Cell cell;
    Coord coord;
    ObjectClass *hit = nullptr;
    bool fog, shadow;
    Map.Resolve_Point(Point2D(*x - TacticalRect.X, *y - TacticalRect.Y), cell, coord, hit, fog, shadow);
    const signed char *step = steps[direction][(cell.X + cell.Y) & 1];
    cell = Cell(cell.X + step[0], cell.Y + step[1]);
    if (!Map.In_Local_Radar(cell))
        return false;
    sw_cell_pixel(cell, x, y);
    return true;
}

// Is a structure in view that others may be built next to?
extern "C" bool ra2_switch_base_shown()
{
    if (!PlayerPtr || !TacticalMap)
        return false;
    for (int i = 0; i < Technos.Count(); ++i) {
        TechnoClass *t = Technos[i];
        if (!t || t->IsInLimbo || !t->IsActive || !t->House || t->Fetch_RTTI() != RTTI_BUILDING)
            continue;
        BuildingTypeClass const *type = ((BuildingClass *)t)->Class;
        if (!type || !(t->House == PlayerPtr ? type->IsBase
                                             : Session.Options.BuildOffAlly && type->EligibleForAllyBuilding &&
                                                   t->House->Is_Ally(PlayerPtr)))
            continue;
        Point2D at;
        TacticalMap->Coord_To_Pixel(t->Center_Coord(), at);
        for (int side = 0; side < 5; ++side) { // Two squares outside the view still count
            static const int dx[] = {0, -90, 90, 0, 0}, dy[] = {0, 0, 0, -45, 45};
            if (ra2_switch_map_pixel_visible(at.X + TacticalRect.X + dx[side], at.Y + TacticalRect.Y + dy[side]))
                return true;
        }
    }
    return false;
}

static Point2D sw_kept_view(0, 0);
extern "C" void ra2_switch_keep_view()
{
    if (TacticalMap)
        sw_kept_view = TacticalMap->Get_Tactical_Position();
}

extern "C" void ra2_switch_return_view()
{
    if (!TacticalMap)
        return;
    TacticalMap->Set_Tactical_Position(sw_kept_view);
    Map.Flag_To_Redraw();
}

static bool sw_own_unit(TechnoClass *unit)
{
    if (!unit || !unit->IsActive || unit->IsInLimbo || !unit->House || !unit->House->Is_Player_Control() ||
        unit->Fetch_RTTI() == RTTI_BUILDING || !unit->CanBeSelected())
        return false;
#ifdef SWITCH_YR_SIDEBAR
    return unit->CanBeSelectedNow();
#else
    return true;
#endif
}

// Selects more units with a single answer from them.
template <class Wanted> static int sw_select_more(Wanted wanted)
{
#ifdef SWITCH_YR_SIDEBAR
    bool &voice = Unsorted::MoveFeedback;
#else
    bool &voice = AllowVoice;
#endif
    const bool saved_voice = voice;
    for (int i = 0; i < Technos.Count(); ++i)
        if (sw_own_unit(Technos[i]) && !Technos[i]->IsSelected && wanted(Technos[i]) && Technos[i]->Select())
            voice = false;
    voice = saved_voice;
    return CurrentObject.Count();
}

// The games clear the selection when a placement starts. These bring it back.
// The addresses are only compared with units that exist.
static const void *sw_kept_units[512];
static int sw_kept_count = 0;
extern "C" void ra2_switch_keep_selection()
{
    sw_kept_count = 0;
    for (int i = 0; i < CurrentObject.Count() && sw_kept_count < 512; ++i)
        if (CurrentObject[i] && CurrentObject[i]->Fetch_RTTI() != RTTI_BUILDING)
            sw_kept_units[sw_kept_count++] = CurrentObject[i];
}

extern "C" int ra2_switch_return_selection()
{
    if (!PlayerPtr || !TacticalMap || CurrentObject.Count() > 0 || !sw_kept_count)
        return 0;
    const int count = sw_select_more([](TechnoClass *unit) {
        const void *address = unit;
        for (int i = 0; i < sw_kept_count; ++i)
            if (sw_kept_units[i] == address)
                return true;
        return false;
    });
    sw_kept_count = 0;
    return count;
}

// Adds every unit on the map of the types already selected.
extern "C" int ra2_switch_select_type()
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput)
        return 0;
    const void *types[16];
    int n = 0;
    for (int i = 0; i < CurrentObject.Count() && n < 16; ++i) {
        if (!CurrentObject[i] || CurrentObject[i]->Fetch_RTTI() == RTTI_BUILDING || !sw_own(CurrentObject[i]))
            continue;
        const void *type = CurrentObject[i]->Class_Of();
        int k = 0;
        while (k < n && types[k] != type)
            ++k;
        if (k == n)
            types[n++] = type;
    }
    return !n ? 0 : sw_select_more([&](TechnoClass *unit) {
        const void *type = unit->Class_Of();
        for (int i = 0; i < n; ++i)
            if (types[i] == type)
                return true;
        return false;
    });
}

// One of several selected units.
static bool sw_group_member(ObjectClass *object)
{
    return CurrentObject.Count() > 1 && object->IsSelected && object->Fetch_RTTI() != RTTI_BUILDING && sw_own(object);
}

static bool sw_can_target_enemy(ObjectClass *target)
{
    for (int i = 0; i < CurrentObject.Count(); ++i) {
        ObjectClass *unit = CurrentObject[i];
        if (!unit || !unit->IsActive || unit->IsInLimbo)
            continue;
        switch (unit->What_Action(target, true)) {
        case ACTION_ATTACK:
        case ACTION_CAPTURE:
        case ACTION_SABOTAGE:
        case ACTION_DEMOLISH:
        case ACTION_IVAN_BOMB:
        case ACTION_ENTER:
        case ACTION_DAMAGE:
        case ACTION_EATEN:
        case ACTION_TOTE:
            return true;
        default:
            break;
        }
    }
    return false;
}

// A soldier stands about 20 pixels tall on the position the game gives.
static const int sw_half_height = 10;

// Where the object was last drawn, in game pixels, if that point shows and
// (unless `any`) a click there would pick this very object. The game's own test
// respects fog, cloaking and whatever stands in front.
static bool sw_aim_point(Tactical::Selectable const &entry, bool any, Point2D &out)
{
    ObjectClass *object = entry.Object;
    const Point2D feet = entry.Position - Point2D(TacticalMap->TacPixelX, TacticalMap->TacPixelY);
    Point2D spots[2];
    int count = 0;
    if (object->Fetch_RTTI() == RTTI_BUILDING && TacticalMap->Coord_To_Pixel(object->Center_Coord(), spots[0]))
        ++count;
    else if (object->Fetch_RTTI() == RTTI_INFANTRY)
        spots[count++] = feet - Point2D(0, sw_half_height);
    spots[count++] = feet;
    for (int i = 0; i < count; ++i) {
        Point2D spot = spots[i];
        if (spot.X < 0 || spot.Y < 0 || spot.X >= TacticalRect.Width || spot.Y >= TacticalRect.Height)
            continue;
        out = Point2D(spot.X + TacticalRect.X, spot.Y + TacticalRect.Y);
        if (!ra2_switch_map_pixel_visible(out.X, out.Y))
            continue;
        Cell cell;
        Coord coord;
        ObjectClass *hit = nullptr;
        bool fog, shadow;
        if (any || (Map.Resolve_Point(spot, cell, coord, hit, fog, shadow) && hit == object))
            return true;
    }
    return false;
}

static bool sw_hostile(ObjectClass *object)
{
    HouseClass *house = object->Owner_HouseClass();
    // A disguised unit stays the tree or soldier it pretends to be.
    return house && !house->Is_Player_Control() && !PlayerPtr->Is_Ally(house) &&
           !(house->Class && house->Class->IsMultiplayPassive) && !object->IsDisguisedAs(PlayerPtr) &&
           sw_can_target_enemy(object);
}

// The unit the cursor should jump onto, or null to leave it where it is. The
// radii are in game pixels, 0 leaves that side out. `keep` is the current
// target, preferred over a slightly nearer one so the cursor doesn't flicker.
// `skip` was just steered away from. Both are only compared, never followed.
// Units of the selected group only count with `members`: moving through a large
// group, the cursor would snag on every one of them.
extern "C" const void *ra2_switch_snap(int cx, int cy, int own_radius, int enemy_radius, bool members,
                                       const void *keep, const void *skip, int *x, int *y)
{
    if (!TacticalMap || !PlayerPtr || !Scen || IgnoreInput || cx < TacticalRect.X || cy < TacticalRect.Y ||
        cx >= TacticalRect.X + TacticalRect.Width || cy >= TacticalRect.Y + TacticalRect.Height)
        return nullptr;
    Cell cell;
    Coord coord;
    ObjectClass *under = nullptr;
    bool fog, shadow;
    Map.Resolve_Point(Point2D(cx - TacticalRect.X, cy - TacticalRect.Y), cell, coord, under, fog, shadow);
    // On a building the cursor already points at something. Its center can be far off.
    if (under && (under == skip || under->Fetch_RTTI() == RTTI_BUILDING))
        return nullptr;
    if (!members && under && under != keep && sw_group_member(under))
        own_radius = 0; // Don't jump from the group onto a friend beside it
    const int reach = own_radius > enemy_radius ? own_radius : enemy_radius;
    const void *best = nullptr;
    float best_score = 1.f;
    for (int i = 0; i < TacticalMap->SelectableCount; ++i) {
        Tactical::Selectable const &entry = Tactical::SelectableObjects[i];
        int dx = entry.Position.X - TacticalMap->TacPixelX + TacticalRect.X - cx;
        int dy = entry.Position.Y - TacticalMap->TacPixelY + TacticalRect.Y - cy;
        // A building's center is up to a few cells from its position.
        if (dx < -(reach + 128) || dx > reach + 128 || dy < -(reach + 96) || dy > reach + 96)
            continue;
        ObjectClass *object = entry.Object;
        if (!object || object == skip || !object->IsActive || object->IsInLimbo || !object->Is_Techno())
            continue;
        const bool own = sw_own(object);
        const int radius = own ? own_radius : enemy_radius;
        if (own && !members && object != keep && sw_group_member(object))
            continue;
        Point2D point;
        if (radius <= 0 || !sw_aim_point(entry, false, point))
            continue;
        dx = point.X - cx;
        dy = point.Y - cy;
        // Any part of the unit is as good as its middle.
        int half_width = 0, half_height = 0;
        if (object->Fetch_RTTI() == RTTI_INFANTRY) {
            half_height = sw_half_height;
        } else if (object->Fetch_RTTI() != RTTI_BUILDING) {
            const bool ship = object->TClass->Naval;
            half_width = ship ? 30 : 10;
            half_height = ship ? 14 : 8;
        }
        dx = dx > half_width ? dx - half_width : dx < -half_width ? dx + half_width : 0;
        dy = dy > half_height ? dy - half_height : dy < -half_height ? dy + half_height : 0;
        float score = float(dx * dx + dy * dy) / float(radius * radius);
        if (score >= 1.f)
            continue;
        if (object == under)
            score = 0.f; // Already on it
        else if (object == keep)
            score *= .5f;
        if ((best && score >= best_score) || (!own && !sw_hostile(object)))
            continue;
        best = object;
        best_score = score;
        *x = point.X;
        *y = point.Y;
    }
    return best;
}

// Keeps the cursor on its target as it moves. False once it is gone or hidden.
extern "C" bool ra2_switch_follow(const void *target, int *x, int *y)
{
    if (!target || !TacticalMap || !PlayerPtr || IgnoreInput)
        return false;
    for (int i = 0; i < TacticalMap->SelectableCount; ++i) {
        Tactical::Selectable const &entry = Tactical::SelectableObjects[i];
        ObjectClass *object = entry.Object;
        if (object != target)
            continue;
        if (!object->IsActive || object->IsInLimbo)
            return false;
        // Another unit may cross in front of the player's own. An enemy that
        // cloaks or disguises itself must not be given away.
        const bool own = sw_own(object);
        Point2D point;
        if ((!own && object->IsDisguisedAs(PlayerPtr)) || !sw_aim_point(entry, own, point))
            return false;
        *x = point.X;
        *y = point.Y;
        return true;
    }
    return false;
}

// The orders that make sense on the player's own units and buildings. Anything
// else there is a selection. X deploys, so a second tap can select by type.
// Recycling a unit and rigging it with a bomb destroy it, so those need ZL.
static bool sw_orders_onto_own(ActionType action)
{
    switch (action) {
    case ACTION_ENTER:
    case ACTION_HEAL:
    case ACTION_GREPAIR:
    case ACTION_HARVEST:
    case ACTION_CAPTURE:
    case ACTION_SABOTAGE:
    case ACTION_TOTE:
    case ACTION_DAMAGE:
    case ACTION_DETONATE:
    case ACTION_DISARM_BOMB:
    case ACTION_ENTER_TUNNEL:
        return true;
    default:
        return false;
    }
}

// What an order at this point is for. The units of a selected group are in the
// way of its own orders, so those go to the ground below them. Called by both
// games' ScrollClass for the cursor's shape and the order itself (fixups.json).
ObjectClass *SW_Order_Object(Cell const &cell, ObjectClass *object)
{
    if (!object || !PlayerPtr || !object->Is_Techno() || !sw_group_member(object) ||
        sw_orders_onto_own(Map.What_Action(cell, object, false)))
        return object;
    return nullptr;
}

// The games' own attack-move mode, as from their command bar: the cursor shows
// it, and every unit that can attack-move does. Ctrl + Shift only works if all
// of them can. With one that can't, such as an aircraft, Ctrl alone counts and
// the whole group fires at the ground. A click ends the mode.
#ifdef SWITCH_YR_SIDEBAR
extern bool DAT_00B0FE58; // uicmnds.cpp
#define SW_ATTACK_MODE DAT_00B0FE58
#define SW_HARVESTER Harvester
#else
extern bool AttackMoveMode; // uicmnds.cpp
#define SW_ATTACK_MODE AttackMoveMode
#define SW_HARVESTER IsToHarvest
#endif
extern "C" void ra2_switch_attack_mode(bool on)
{
    static bool ours = false; // not switched on in the command bar
    if (!SW_ATTACK_MODE)
        ours = false;
    if (on && !SW_ATTACK_MODE && PlayerPtr && TacticalMap && !IgnoreInput) {
        for (int i = 0; i < CurrentObject.Count() && !ours; ++i) {
            ObjectClass *object = CurrentObject[i];
            ours = object && object->IsActive && object->Is_Techno() && sw_own(object) &&
                   ((TechnoClass *)object)->CanAttackOnTheMove();
        }
        SW_ATTACK_MODE = ours;
    } else if (!on && ours) {
        SW_ATTACK_MODE = ours = false;
    }
}
#undef SW_ATTACK_MODE

// A box around fighters leaves out harvesters and construction vehicles.
extern "C" void ra2_switch_leave_workers()
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput)
        return;
    bool fighters = false;
    for (int i = 0; i < CurrentObject.Count() && !fighters; ++i)
        fighters = CurrentObject[i] && sw_own(CurrentObject[i]) && CurrentObject[i]->Is_Techno() &&
                   CurrentObject[i]->Fetch_RTTI() != RTTI_BUILDING &&
                   ((TechnoClass *)CurrentObject[i])->Techno_Type_Class()->IsSelectableCombatant;
    for (int i = CurrentObject.Count() - 1; fighters && i >= 0; --i) {
        ObjectClass *object = CurrentObject[i];
        if (!object || object->Fetch_RTTI() != RTTI_UNIT || !sw_own(object))
            continue;
        UnitTypeClass const *type = ((UnitClass *)object)->Class;
        if (type && !type->IsSelectableCombatant && (type->SW_HARVESTER || type->DeploysInto))
            object->Unselect();
    }
}
#undef SW_HARVESTER

static bool sw_only_buildings_selected()
{
    for (int i = 0; i < CurrentObject.Count(); ++i)
        if (CurrentObject[i] && CurrentObject[i]->Fetch_RTTI() != RTTI_BUILDING)
            return false;
    return true;
}

extern "C" bool ra2_switch_tap_action(int x, int y, ra2switch::TapAction *out)
{
    *out = {};
    Point2D pixel(x - TacticalRect.X, y - TacticalRect.Y);
    if (!TacticalMap || !PlayerPtr || !Scen || IgnoreInput || pixel.X < 0 || pixel.Y < 0 ||
        pixel.X >= TacticalRect.Width || pixel.Y >= TacticalRect.Height)
        return false;
    Cell cell;
    Coord coord;
    ObjectClass *hit = nullptr;
    bool fog, shadow;
    Map.Resolve_Point(pixel, cell, coord, hit, fog, shadow);
    out->object = hit != nullptr;
    if (CurrentObject.Count() <= 0)
        return true;
    out->member = hit && hit->Is_Techno() && sw_group_member(hit);
    hit = SW_Order_Object(cell, hit);
    ActionType action = Map.What_Action(cell, hit, false);
    HouseClass *house = hit ? hit->Owner_HouseClass() : nullptr;
    if (house && house->Is_Player_Control() && hit->CanBeSelected())
        out->order = sw_orders_onto_own(action);
    else if (!hit && sw_only_buildings_selected())
        out->order = false; // Not a new rally point, and never packing up the base
    else
        out->order = action != ACTION_NONE && action != ACTION_SELECT && action != ACTION_TOGGLE_SELECT;
    return true;
}

namespace {
struct SwRadarButtonAccess : RadarClass {
    static int button_x() { return RadarButton.X; }
};
Rect RadarClass::*sw_radar_rect_member();
template <Rect RadarClass::*M> struct SwRadarRectAccess {
    friend Rect RadarClass::*sw_radar_rect_member() { return M; }
};
template struct SwRadarRectAccess<&RadarClass::RadarRect>;
inline Rect const &sw_radar_rect() { return Map.*sw_radar_rect_member(); }
} // namespace

extern "C" int ra2_switch_radar_rect(int *x, int *y, int *w, int *h)
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput || !Map.Is_Radar_Tactical())
        return 0;
    Rect const &rect = sw_radar_rect();
    if (rect.Width <= 0 || rect.Height <= 0)
        return 0;
    int sidebar_x = SwRadarButtonAccess::button_x() - Map.RadHeight;
    if (x) *x = sidebar_x + rect.X;
    if (y) *y = rect.Y;
    if (w) *w = rect.Width;
    if (h) *h = rect.Height;
    return 1;
}

// The camera of the frame on screen. A new position only counts once drawn.
extern "C" int ra2_switch_view(int *x, int *y)
{
    if (!TacticalMap || !PlayerPtr || IgnoreInput)
        return 0;
    *x = TacticalMap->TacPixelX;
    *y = TacticalMap->TacPixelY;
    return 1;
}

// Between two game steps, as both games draw while they wait for a network game's other players.
extern "C" bool ra2_switch_draw_map()
{
    if (!TacticalMap || !PlayerPtr || SpecialDialog != 0 || !GameInFocus)
        return false;
    Map.Render();
    return true;
}

// Main_Loop calls these (fixups.json): after it draws, and to wait at the end of a step.
extern "C" void ra2_switch_picture_ready(void);
extern "C" void ra2_switch_wait_step(int speed);
void SW_Picture_Ready(void)
{
    ra2_switch_picture_ready();
}
void SW_Wait_Step(int speed)
{
    ra2_switch_wait_step(speed);
}

// Pins the first corner of a selection box to the map while the camera moves.
extern "C" void ra2_switch_box_corner(int x, int y)
{
    if (!TacticalMap || TacticalMap->RubberBandStart == Point2D(0, 0))
        return;
    Point2D point(x - TacticalRect.X, y - TacticalRect.Y);
    if (point == Point2D(0, 0))
        point.X = 1; // (0,0) means no box
    TacticalMap->RubberBandStart = point;
}

// The game only looks for units it has just drawn, so a box that scrolled the
// map needs the rest. Corners in game pixels, on screen or not.
extern "C" int ra2_switch_select_box(int x0, int y0, int x1, int y1, bool add)
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput)
        return 0;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
#ifdef SWITCH_YR_SIDEBAR
    bool &voice = Unsorted::MoveFeedback;
#else
    bool &voice = AllowVoice;
#endif
    const bool saved_voice = voice;
    bool started = add;
    for (int i = 0; i < Technos.Count(); ++i) {
        TechnoClass *unit = Technos[i];
        if (!sw_own_unit(unit))
            continue;
        Point2D pixel;
        TacticalMap->Coord_To_Pixel(unit->Center_Coord(), pixel);
        pixel.X += TacticalRect.X;
        pixel.Y += TacticalRect.Y;
        if (pixel.X < x0 || pixel.Y < y0 || pixel.X > x1 || pixel.Y > y1)
            continue;
        if (!started) {
            Unselect_All();
            started = true;
        }
        if (!unit->IsSelected && unit->Select())
            voice = false;
    }
    voice = saved_voice;
    return CurrentObject.Count();
}

// Shows the selected unit nearest to the middle of the group, so a split
// group never centers on empty ground between its halves.
extern "C" bool ra2_switch_center_selection()
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput)
        return false;
    double sx = 0, sy = 0;
    int count = 0;
    for (int i = 0; i < CurrentObject.Count(); ++i)
        if (ObjectClass *object = CurrentObject[i]) {
            Coord at = object->Center_Coord();
            sx += at.X;
            sy += at.Y;
            ++count;
        }
    if (!count)
        return false;
    sx /= count;
    sy /= count;
    ObjectClass *best = nullptr;
    double nearest = 0;
    for (int i = 0; i < CurrentObject.Count(); ++i)
        if (ObjectClass *object = CurrentObject[i]) {
            Coord at = object->Center_Coord();
            double d = (at.X - sx) * (at.X - sx) + (at.Y - sy) * (at.Y - sy);
            if (!best || d < nearest) {
                best = object;
                nearest = d;
            }
        }
    sw_center_on(best->Center_Coord());
    return true;
}

extern "C" void ra2_switch_selection(bool *mobile, bool *deploys, bool *rally)
{
    *mobile = *deploys = *rally = false;
    if (!PlayerPtr || !TacticalMap || IgnoreInput)
        return;
    // Large groups answer after a few units. This runs every frame.
    for (int i = 0; i < CurrentObject.Count() && i < 8 && !(*mobile && *deploys); ++i) {
        ObjectClass *object = CurrentObject[i];
        if (!object || !object->IsActive || object->IsInLimbo || !(object->AbstractFlags & 1))
            continue;
        if (object->Fetch_RTTI() != RTTI_BUILDING)
            *mobile |= object->Can_Player_Move();
        else if (sw_own(object)) // Does it build units?
            *rally |= ((BuildingClass *)object)->Is_Move_Override();
        *deploys |= object->What_Action(object, false) == ACTION_SELF;
    }
}

// Is there an event the game's "go to the last event" command would show?
extern "C" bool ra2_switch_alert()
{
    return PlayerPtr && TacticalMap && !IgnoreInput && RadarEventClass::RadarEvents.Count() > 0;
}

// Name and price of a sidebar entry. The wheel's font has only capitals and
// digits, so accents are dropped and other alphabets give an empty name.
extern "C" bool ra2_switch_item(int tab, int index, char *name, int size, int *cost)
{
    name[0] = 0;
    *cost = 0;
    if (index < 0 || index >= ra2_switch_tab_count(tab))
        return false;
    auto const &entry = Map.Column[tab].Buildables[index];
    wchar_t const *text = NULL;
    if (entry.BuildableType == RTTI_SPECIAL) {
        if (entry.BuildableID >= 0 && entry.BuildableID < SuperWeaponTypes.Count())
            text = SuperWeaponTypes[entry.BuildableID]->UIName;
    } else if (TechnoTypeClass const *type = Fetch_Techno_Type(entry.BuildableType, entry.BuildableID)) {
        text = type->UIName;
        *cost = type->Cost_Of(PlayerPtr);
    }
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOO*OUUUUY*S";
    int length = 0;
    for (; text && *text && length + 1 < size; ++text) {
        unsigned c = *text;
        if (c >= 'a' && c <= 'z')
            c -= 32;
        else if (c == 0xFF)
            c = 'Y';
        else if (c >= 0xC0 && c < 0x100)
            c = latin[(c - 0xC0) & 31];
        else if (c == '-' || c == '_' || c == 0xA0)
            c = ' ';
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == ' ' && length && name[length - 1] != ' '))
            name[length++] = char(c);
    }
    while (length && name[length - 1] == ' ')
        --length;
    name[length] = 0;
    return length > 0;
}

extern "C" int ra2_switch_radar_jump(int screen_x, int screen_y)
{
    if (!PlayerPtr || !TacticalMap || IgnoreInput || !Map.Is_Radar_Tactical())
        return 0;
    Rect const &rect = sw_radar_rect();
    if (rect.Width <= 0 || rect.Height <= 0)
        return 0;
    int sidebar_x = SwRadarButtonAccess::button_x() - Map.RadHeight;
    int rx = screen_x - sidebar_x;
    int ry = screen_y;
    if (rx < rect.X) rx = rect.X;
    if (rx >= rect.X + rect.Width) rx = rect.X + rect.Width - 1;
    if (ry < rect.Y) ry = rect.Y;
    if (ry >= rect.Y + rect.Height) ry = rect.Y + rect.Height - 1;
    Cell cell(0, 0);
    ObjectClass *object = NULL;
    Map.Resolve_Radar_Point(Point2D(rx, ry), cell, object);
    if (cell == CELL_NONE || cell == Cell(0, 0))
        return 0;
    int side_edge = Map.PlayRect.Width - (TacticalRect.Width / 60 + 2) / 2 - 1;
    int half_view_height = TacticalRect.Height / 60;
    int top_edge = half_view_height + Map.PlayRect.Width + 1;
    int bottom_edge = 2 * Map.PlayRect.Height - half_view_height + Map.PlayRect.Width - 1;
    int adjust;
    if ((cell.Y - cell.X) > side_edge) {
        adjust = (cell.Y - cell.X) - side_edge;
        cell.Y -= adjust;
        cell.X += adjust;
    }
    if ((cell.X - cell.Y) > side_edge - 1) {
        adjust = (cell.X - cell.Y) - side_edge + 1;
        cell.Y += adjust;
        cell.X -= adjust;
    }
    if (cell.X + cell.Y < top_edge) {
        adjust = top_edge - cell.Y - cell.X;
        cell.X += adjust;
        cell.Y += adjust;
    }
    if (cell.X + cell.Y > bottom_edge) {
        adjust = (cell.X + cell.Y) - bottom_edge;
        cell.X -= adjust;
        cell.Y -= adjust;
    }
    Coord coord = Map[cell].Cell_Coord();
    TacticalMap->Set_Tactical_Position(coord);
    Map.Flag_To_Redraw();
    return 1;
}

#ifdef SWITCH_YR_SIDEBAR
void FUN_007B86B0(void); // Kill_Mouse_Thread
#else
void Kill_Mouse_Thread(void);
#endif

// Ends the thread that moves the cursor. The game does it in Prog_End, which it registers with
// atexit. newlib keeps 32 exit handlers here, the static constructors take them all, and
// Prog_End never runs. The thread then crashes when hbloader unmaps the program.
extern "C" void ra2_switch_stop_cursor_thread(void)
{
#ifdef SWITCH_YR_SIDEBAR
    FUN_007B86B0();
#else
    Kill_Mouse_Thread();
#endif
}
