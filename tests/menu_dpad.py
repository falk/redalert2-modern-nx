#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The D-pad in the games' menus (port/src/user32.cpp ra2port_menu_jump), as the Switch uses it.

The input script's `jump` presses it, `jump back` finds the button that Plus presses (ra2port_menu_back), and `press`
clicks where they put the pointer, so no position is written here: the
main menu, the Options with their row of volume sliders, the Enhancements page, the campaign's sides and difficulty, and
Skirmish with a drop-down and the map list. The sound goes nowhere. The window pictures stay in --work.

  menu_dpad.py --game ra2|yr --binary <ra2-native|yr-native> --data-dir <game folder> [--game-exe <game.exe>] --work <dir>
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game_process  # noqa: E402

NOTHING = -1     # Plus finds no button
SINGLE, OPTIONS, CAMPAIGN, SKIRMISH, BACK = 1667, 1372, 1672, 1401, 1670
ALLIES, BOOT_CAMP, SOVIETS, DIFFICULTY = 1770, 1771, 1772, 1295
NAME, COUNTRY, COLOUR, START, MAP, SKIRMISH_BACK = 1696, 1697, 1698, 1559, 1450, 1472
TYPES, MAPS, USE_MAP, RANDOM_MAP = 1771, 1363, 1733, 1411
KEYBOARD, NETWORK, ENHANCEMENTS, HIDDEN_OBJECTS, MUSIC, SOUND, VOICE = 1486, 1485, 32640, 1540, 1327, 1330, 1334
OK, ORIGINAL, ENHANCED, CANCEL = 32514, 32512, 32513, 32515

D, U, L, R, PLUS = 'down', 'up', 'left', 'right', 'back'


def steps(game):
    """One list for each screen: (press, control it must reach[, what of it]) or a script action."""
    ra2 = game == 'ra2'
    campaign = [(D, ALLIES)]
    if ra2:
        campaign += [(D, BOOT_CAMP), (D, SOVIETS)]
    campaign += [(D, DIFFICULTY), (L, DIFFICULTY, 'value'), (R, DIFFICULTY, 'value')]
    if not ra2:
        campaign += [(D, SOVIETS)]
    column = [(D, KEYBOARD), (D, NETWORK), (D, ENHANCEMENTS)]
    page = [(D, OK), (D, ORIGINAL), (D, ENHANCED), (D, CANCEL), (U, ENHANCED), (PLUS, CANCEL)]
    return [
        # The two network games between Single Player and Options.
        ['move 1279 100', (PLUS, NOTHING), (D, SINGLE), (D, None), (D, None), (D, OPTIONS), 'press'],
        # Across the volumes with Up and Down, and past the last one's end back to the column.
        ['move 1279 100'] + column + [(D, BACK), (L, VOICE), (L, VOICE, 'value'), (U, SOUND), (U, MUSIC),
         (U, HIDDEN_OBJECTS), (D, MUSIC), (D, SOUND), (D, VOICE), (R, VOICE, 'value'), 'dump', 'move 1279 100'] + column + ['press'],
        ['move 1279 100'] + page + ['dump', 'press'],
        ['move 1279 100'] + column + [(PLUS, BACK), 'press'],
        ['move 1279 100', (D, SINGLE), 'press'],
        [(D, CAMPAIGN), 'press'],
        campaign + ['dump', (PLUS, BACK), 'press'],
        [(D, CAMPAIGN), (U, BACK), (U, SKIRMISH), 'press'],
        [(D, NAME), (R, COUNTRY), 'press', (D, COUNTRY, 'row 2'), (PLUS, COUNTRY), 'press', 'press', (D, COUNTRY, 'row 2'), (D, COUNTRY, 'row 3'), (U, COUNTRY, 'row 2'), 'dump',
         'press', (R, COLOUR), (L, COUNTRY), 'move 1279 100', (D, START), (D, MAP), 'press'],
        [(D, TYPES), (R, MAPS)] + [(D, MAPS, 'row %d' % n) for n in (1, 2, 3)] +
        [('down repeat', MAPS, 'row %d' % n) for n in range(4, 24)] +
        ['dump', (U, MAPS, 'row 22'), (R, None), 'move 1279 100', (D, USE_MAP), (D, RANDOM_MAP), (PLUS, SKIRMISH_BACK), 'press'],
        ['move 1279 100', (D, START), (D, MAP), (PLUS, SKIRMISH_BACK), 'press'],
    ]


def script(game):
    lines = []
    for k, screen in enumerate(steps(game), 1):
        t = 900
        lines.append('s%d+%d move 0 0' % (k, t - 100))
        for s in screen:
            action = s if isinstance(s, str) else 'jump ' + s[0]
            lines.append('s%d+%d %s' % (k, t, action))
            t += 100 if action.startswith('jump') else 300
    return '\n'.join(lines) + '\n'


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', choices=['ra2', 'yr'], default='ra2')
    ap.add_argument('--binary', required=True)
    ap.add_argument('--data-dir', default='')
    ap.add_argument('--game-exe', default='')
    ap.add_argument('--work', required=True)
    a = ap.parse_args()
    need = os.path.join(a.data_dir, 'gamemd.exe') if a.game == 'yr' else a.game_exe
    if not a.data_dir or not need or not os.path.exists(need):
        print('skipped: no installed game')
        return 77
    shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(os.path.join(a.work, 'write'))
    os.makedirs(os.path.join(a.work, 'home'))
    with open(os.path.join(a.work, 'write', 'RA2MD.INI' if a.game == 'yr' else 'RA2.INI'), 'w') as f:
        f.write('[Video]\r\nScreenWidth=1280\r\nScreenHeight=720\r\n')
    with open(os.path.join(a.work, 'input.script'), 'w') as f:
        f.write(script(a.game))
    env = dict(os.environ, RA2_NATIVE_MOVIE_SKIP='1', RA2_NATIVE_IGNORE_FOCUS='1', RA2_NATIVE_DIALOG_LOG='1',
               RA2_NATIVE_WINDOW_DUMP=os.path.join(a.work, 'win'), RA2_NATIVE_WINDOW_DUMP_MS='100000000',
               RA2_NATIVE_WINDOW_DUMP_LOG='1', RA2_NATIVE_WIDESCREEN='0', SDL_AUDIODRIVER='dummy',
               HOME=os.path.join(a.work, 'home'))
    for k in ('RA2_NATIVE_ENHANCEMENTS', 'RA2_NATIVE_WINDOW_SIZE', 'RA2_GAME_EXE'):
        env.pop(k, None)
    if a.game_exe:
        env['RA2_GAME_EXE'] = a.game_exe
    cmd = [a.binary, '--data-dir', a.data_dir, '--run-to=frames', '--frames=1000000', '--run-seconds=%d' % (54 if a.game == 'ra2' else 58),
           '--write-dir=' + os.path.join(a.work, 'write'), '--input-script=' + os.path.join(a.work, 'input.script')]
    path = os.path.join(a.work, 'run.log')
    with open(path, 'w') as log:
        game_process.run(cmd, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=90)

    # What each press did: its "menu jump" line comes before the script's own.
    done, at = [], None
    for line in open(path, errors='replace'):
        m = re.match(r'menu jump: \S+ (\d+) (\w+) (-?\d+) at', line)
        if m:
            at = (int(m.group(1)), '%s %s' % (m.group(2), m.group(3)))
        elif line.startswith('input-script: jump '):
            done.append(at)
            at = None
    failures = []
    n = 0
    for k, screen in enumerate(steps(a.game), 1):
        for s in screen:
            if isinstance(s, str):
                continue
            got = done[n] if n < len(done) else 'not played'
            n += 1
            what = s[2] if len(s) > 2 else ''
            if s[1] == NOTHING:
                if got is not None:
                    failures.append('screen %d: %s went to %s, want nothing' % (k, s[0], got))
            elif got == 'not played' or (s[1] and (not got or got[0] != s[1] or not got[1].startswith(what))):
                failures.append('screen %d: %s went to %s, want %s %s' % (k, s[0], got, s[1], what))
    for f in failures[:12]:
        print('FAIL: ' + f)
    print('menu-dpad (%s): %s' % (a.game, 'failed (%d of %d)' % (len(failures), n) if failures else 'passed, %d presses' % n))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
