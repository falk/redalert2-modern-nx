// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef __SWITCH__
#include "_warhead.h"
#include "warhead.h"
#include "animtype.h"
#include "builtype.h"
#include "building.h"
#include "globals.h"
static void RB_Preload_Art()
{
    // Scenario and theatre are now final, including any map-specific rules.
    // Keep the original loader's ownership and release on theatre change.
    SwitchShroud::pending.full = true;
    for (int i = 0; i < BuildingTypes.Count(); ++i) {
        BuildingTypeClass *type = BuildingTypes[i];
        if (type && type->IsDemandLoadBuildup && !type->BuildupData)
            type->Get_Buildup_Data();
    }
    auto warm = [](auto const &effects) {
        for (int j = 0; j < effects.Count(); ++j) {
            auto effect = effects[j];
            if (effect && effect->IsDemandLoad && !effect->IsFreeAfterPlaying)
                effect->Get_Image_Data();
        }
    };
    for (int w = 0; w < Warheads.Count(); ++w) {
        if (Warheads[w]) warm(Warheads[w]->ExplosionSet);
    }
    // Landmark destruction art is large and specific to individual maps.
    for (int b = 0; b < Buildings.Count(); ++b) {
        if (Buildings[b] && Buildings[b]->Class) warm(Buildings[b]->Class->DestroyAnim);
    }
}
#endif
