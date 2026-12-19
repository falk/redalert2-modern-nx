# SPDX-License-Identifier: GPL-3.0-or-later
"""Invalidate the Switch A* corridor cache when either engine changes its graph."""
import re


# The hierarchical search reads SubzoneTracking, not individual cell occupancy.
# Both engines populate the tracking records (including passability and parent
# IDs) in Reset_Subzone and Update_Cell_Subzones. Bridges and tunnels can also
# modify the connection lists directly, even when the subzone IDs stay put.
_MUTATORS = {
    'map.cpp': (
        'MapClass::One_Time', 'MapClass::Fresh_Map', 'MapClass::Shutdown',
        'MapClass::Zone_Reset', 'MapClass::Reset_All_Subzones', 'MapClass::Reset_Subzone',
        'MapClass::Update_Cell_Subzones', 'MapClass::Recalc_Cells_In_List',
        'MapClass::Collapse_Cliff', 'MapClass::Register_Subzone_Connection',
        'MapClass::Unregister_Subzone_Connection',
    ),
    # Save loads rebuild the map in place and may reuse all the same IDs.
    'mouse.cpp': ('MouseClass::Load',),
}


def transform(unit, source):
    if unit not in _MUTATORS:
        return source
    guard = '#if defined(__SWITCH__) || defined(RA2_SWITCH_VERIFY_PATHS)\n'
    hook = '\n' + guard + '\tra2_invalidate_routes();\n#endif'
    for name in _MUTATORS[unit]:
        # Match definitions only, allowing each engine's parameter spellings.
        signature = r'^(?:void|int|HRESULT) ' + re.escape(name) + r'\([^\n]*\n\{'
        source, count = re.subn(signature, lambda m: m[0] + hook, source, flags=re.MULTILINE)
        if count != 1:
            raise ValueError(f'Expected one topology mutator {name} in {unit}, found {count}')
    return guard + 'extern "C" void ra2_invalidate_routes();\n#endif\n' + source
