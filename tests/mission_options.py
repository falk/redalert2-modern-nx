#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The Enhancements page during a mission: pause menu, Game Controls, Enhancements.

The Switch shows its button there (port/src/native_dialogs.cpp). RA2_NATIVE_MISSION_ENHANCEMENTS=1 shows it on a
desktop build, so this can check the way in and out without a console: a skirmish at 1280x720 is paused, the page is
opened twice (with the D-pad and Cancel, then with the pointer, a changed row and OK), and the game is resumed. The
window pictures stay in --work.

  mission_options.py --game ra2|yr --binary <ra2-native|yr-native> --data-dir <game folder> [--game-exe <game.exe>] --work <dir>
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game_process  # noqa: E402

W, H = 1280, 720
# The middle of the 800x600 layout's button column and its slots from the top. The main menu's pages have taller buttons than those in a mission.
COLUMN = 720
MENU = [220, 262, 304]
SLOTS = [240, 265, 290]
# The first visit is made with the D-pad (port/src/user32.cpp ra2port_menu_jump): the controls each Down must reach.
GAME_CONTROLS, SOUND, KEYBOARD, ENHANCEMENTS, OK, ORIGINAL, ENHANCED, CANCEL = 1313, 1325, 1324, 32640, 32514, 32512, 32513, 32515
BACK = 1670      # Back and Resume Mission
DOWN = [[GAME_CONTROLS], [SOUND, KEYBOARD, ENHANCEMENTS], [OK, ORIGINAL, ENHANCED, CANCEL]]


def dpad(screen, steps):
    lines = ['s%d+1500 move %d 100' % (screen, W - 1)]
    lines += ['s%d+%d jump down' % (screen, 1600 + 100 * k) for k in range(len(steps))]
    return lines + ['s%d+%d press' % (screen, 1700 + 100 * len(steps))]


def script(game):
    ox, oy = ((W - 800) // 2, (H - 600) // 2) if game == 'ra2' else (0, 0)
    lines = ['s1+2500 click %d %d' % (ox + COLUMN, oy + MENU[0]),      # Single Player
             's2+1500 click %d %d' % (ox + COLUMN, oy + MENU[2]),      # Skirmish
             's3+2500 click %d %d' % (ox + COLUMN, oy + MENU[1]),      # Start
             '120 key Escape',
             's4+1200 dump',
             *dpad(4, DOWN[0]),
             's5+1200 dump',
             *dpad(5, DOWN[1]),
             's6+1200 dump',
             *dpad(6, DOWN[2]),
             's7+1200 dump',                                            # the options again
             's7+1500 click %d %d' % (COLUMN, SLOTS[2]),                # Enhancements again
             's8+1500 click %d %d' % (COLUMN, SLOTS[2]),                # Enhanced
             's8+2200 dump',
             's8+2500 click %d %d' % (COLUMN, SLOTS[0]),                # OK
             's9+1500 jump back',                                       # Plus: Back
             's9+1600 press',
             's10+1200 dump',
             's10+1500 jump back',                                      # Plus: Resume Mission
             's10+1600 press',
             '260 dump']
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
        f.write('[Video]\r\nScreenWidth=%d\r\nScreenHeight=%d\r\n' % (W, H))
    with open(os.path.join(a.work, 'input.script'), 'w') as f:
        f.write(script(a.game))
    env = dict(os.environ, RA2_NATIVE_MISSION_ENHANCEMENTS='1', RA2_NATIVE_MOVIE_SKIP='1', RA2_NATIVE_IGNORE_FOCUS='1',
               RA2_NATIVE_DIALOG_LOG='1', RA2_NATIVE_WINDOW_DUMP=os.path.join(a.work, 'win'),
               RA2_NATIVE_WINDOW_DUMP_MS='100000000', RA2_NATIVE_WINDOW_DUMP_LOG='1', RA2_NATIVE_WIDESCREEN='0',
               SDL_AUDIODRIVER='dummy', HOME=os.path.join(a.work, 'home'))
    for k in ('RA2_NATIVE_ENHANCEMENTS', 'RA2_NATIVE_WINDOW_SIZE', 'RA2_GAME_EXE'):
        env.pop(k, None)
    if a.game_exe:
        env['RA2_GAME_EXE'] = a.game_exe
    cmd = [a.binary, '--data-dir', a.data_dir, '--run-to=frames', '--frames=280', '--run-seconds=75',
           '--write-dir=' + os.path.join(a.work, 'write'), '--input-script=' + os.path.join(a.work, 'input.script')]
    path = os.path.join(a.work, 'run.log')
    with open(path, 'w') as log:
        game_process.run(cmd, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=100)
    text = open(path, errors='replace').read()

    failures = []
    # The menus' three, the pause menu, its options, the page and the options again twice, and the pause menu.
    shown = len(re.findall(r'^dialog shown #\d+ ', text, re.M))
    if shown != 10:
        failures.append('%d dialogs were shown, want 10' % shown)
    closed = re.findall(r'^enhancements: page closed \((\w+)\)$', text, re.M)
    if closed != ['cancel', 'accept']:
        failures.append('the page was closed by %s, want cancel then accept' % closed)
    reached = [int(n) for n in re.findall(r'^menu jump: \S+ (\d+) ', text, re.M)]
    want = sum(DOWN, []) + [BACK, BACK]
    if reached != want:
        failures.append('the D-pad and Plus went to %s, want %s' % (reached, want))
    frames = re.search(r'^run-to:   frames run (\d+)$', text, re.M)
    if not frames or int(frames.group(1)) < 280:
        failures.append('the game did not go on after Resume Mission')
    for f in failures:
        print('FAIL: ' + f)
    print('mission-options (%s): %s' % (a.game, 'failed' if failures else 'passed'))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
