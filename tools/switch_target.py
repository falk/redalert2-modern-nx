# SPDX-License-Identifier: GPL-3.0-or-later
"""Local caches for the two pinned engines' targeting loops."""
from pathlib import Path


def transform(unit, source):
    guard = '#if defined(__SWITCH__) || defined(RA2_SWITCH_VERIFY_PATHS)\n'
    if unit == 'techno.cpp':
        start = source.index('AbstractClass * TechnoClass::Greatest_Threat(')
        loop = source.index('\t\tfor (index = 0; index < Technos.Count();', start)
        test = 'Combat_Damage(-1) < 0'
        pos = source.index(test, loop)
        if pos > source.index('\n}', start):
            raise ValueError('unexpected Greatest_Threat scan')
        # Preserve short circuiting. No scans share a cached value.
        setup = guard + '''        int healing = -1;
        auto can_heal = [&]() {
            if (healing < 0) healing = Combat_Damage(-1) < 0;
            return healing != 0;
        };
#endif
'''
        return (source[:loop] + setup + source[loop:pos] + '\n' + guard +
                '                can_heal()\n#else\n                ' + test +
                '\n#endif\n                ' + source[pos + len(test):])

    if unit != 'foot.cpp':
        return source
    start = source.index('FootClass::Approach_Target(')
    end = source.index('\n}', start)
    yr = 'In_Weapon_Range(trycoord,' in source[start:end]
    query = ('In_Weapon_Range(trycoord' if yr else 'In_Range(&trycoord') + ', TarCom, Get_Class_Weapon_Data(primary)->Weapon)'
    marker = 'int range = maxrange; for(' if yr else 'double floating_radius;'
    pos = source.index(marker, start, end)
    sweep = source[pos:end]
    if sweep.count(query) != 2:
        raise ValueError('unexpected approach sweep')
    cache = Path(__file__).with_name('switch_range.inc').read_text()
    setup = '\n' + guard + cache.replace('@query@', query) + '#endif\n'
    return (source[:pos] + setup + guard + sweep.replace(query, 'cached_range()') +
            '\n#else\n' + sweep + '\n#endif' + source[end:])
