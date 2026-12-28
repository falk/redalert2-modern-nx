#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""ctest yr-native-mod-keys (lane C16): a small synthetic mod, made here at test time (no game data: a mod.ini and two
tiny INIs), run in a Yuri's Revenge skirmish started through the menus (--mod, scripted input), checked through the log:

  - mod.ini [Renames] KEYBOARDMD.INI=TMKEYS.INI: the game's keyboard file is opened by the mod's name
    ("mod: KEYBOARDMD.INI opened as TMKEYS.INI"; the mod ships TMKEYS.INI);
  - mod.ini [Sources] THEMEMD.INI=<archive>: the game looks there first ("mod: THEMEMD.INI looked up first in");
  - mod.ini [Game Modes] (Client=no, Code=tm_code.ini) with RA2_NATIVE_GAME_MODE=TestMode: the skirmish map is
    merged with the mode's code ("game mode: ... mode \"TestMode\": merged tm_code.ini; N keys set");
  - RA2_NATIVE_MAP_PACKS: an empty map pack folder is read as a layer ("map pack: ...");
  - the skirmish runs its frames with no fault.

  yr_mod_keys.py --binary <yr-native> --data-dir <game folder> --work <dir>

Skipped (77) without the installed game (gamemd.exe in --data-dir).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tests'))
import game_process  # noqa: E402  (tests: the game's process group, lane C19)

BAD = re.compile(r'unrecovered|\btrap\b|signal \d+|SIG(SEGV|BUS|ILL|ABRT|FPE)|crash:', re.I)

MOD_INI = """\
[Mod]
Name=Synthetic test mod
Description=Made by yr_mod_keys.py

[Renames]
KEYBOARDMD.INI=TMKEYS.INI

[Sources]
THEMEMD.INI=langmd.mix

[Game Modes]
Client=no
Code=tm_code.ini
"""
# The menus at 800x600 (as yr_skirmish_smoke.py): Single Player, Skirmish, Start Game (the setup's defaults).
SCRIPT = """\
s1+1000 click 720 220
s2+1000 click 720 304
s3+2000 click 720 262
"""
KEYS_INI = "; a keyboard file of no keys (the game's defaults)\n"
CODE_INI = """\
; the synthetic game mode's map code
[Basic]
TestModeMerged=yes

[TestModeSection]
Key1=1
Key2=2
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--binary', required=True)
    ap.add_argument('--data-dir', default='')
    ap.add_argument('--work', required=True)
    ap.add_argument('--frames', type=int, default=300)
    a = ap.parse_args()
    if not a.data_dir or not os.path.exists(os.path.join(a.data_dir, 'gamemd.exe')):
        print('skipped: no Yuri\'s Revenge install (gamemd.exe) in --data-dir')
        return 77
    shutil.rmtree(a.work, ignore_errors=True)
    mod = os.path.join(a.work, 'TestMod')
    pack = os.path.join(a.work, 'TestPack')
    os.makedirs(mod)
    os.makedirs(pack)
    os.makedirs(os.path.join(a.work, 'w'))
    for name, text in (('mod.ini', MOD_INI), ('TMKEYS.INI', KEYS_INI), ('tm_code.ini', CODE_INI)):
        with open(os.path.join(mod, name), 'w') as f:
            f.write(text)
    env = dict(os.environ, RA2_NATIVE_MOVIE_SKIP='1', RA2_NATIVE_IGNORE_FOCUS='1', RA2_NATIVE_GAME_MODE='TestMode',
               RA2_NATIVE_MAP_PACKS=pack)
    env.pop('RA2_NATIVE_GAME_OPTIONS', None)
    script = os.path.join(a.work, 'input.script')
    with open(script, 'w') as f:
        f.write(SCRIPT)
    cmd = [a.binary, '--data-dir', a.data_dir, '--mod=' + mod, '--write-dir=' + os.path.join(a.work, 'w'),
           '--game-args=-noaudio -CD.', '--input-script=' + script, '--run-to=frames', '--frames=%d' % a.frames,
           '--run-seconds=300']
    with open(os.path.join(a.work, 'run.log'), 'w') as log:
        code = game_process.run(cmd, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=420).returncode
    text = open(os.path.join(a.work, 'run.log'), errors='replace').read()
    failures = []
    checks = [
        (r'mod: \S*TestMod from ', 'the mod was not used'),
        (r'mod: file KEYBOARDMD\.INI read as TMKEYS\.INI', 'the [Renames] row was not read'),
        (r'mod: KEYBOARDMD\.INI opened as TMKEYS\.INI', 'the game did not open KEYBOARDMD.INI by the mod\'s name'),
        (r'mod: THEMEMD\.INI looked up first in langmd\.mix', 'the [Sources] row was not used'),
        (r'game mode: .*\(skirmish.*mode "TestMode": merged tm_code\.ini; [1-9]\d* keys set', 'the game mode was not merged'),
        (r'map pack: .*TestPack', 'the map pack folder was not read'),
    ]
    for pattern, message in checks:
        if not re.search(pattern, text):
            failures.append(message)
    bad = [l for l in text.splitlines() if BAD.search(l)]
    if bad:
        failures.append('a fault: %s' % bad[0])
    if not re.search(r'frames run %d\b' % a.frames, text) and code != 0:
        failures.append('the skirmish did not run its %d frames (exit %s)' % (a.frames, code))
    for f in failures:
        print('FAIL: ' + f)
    print('%s (%s)' % ('FAIL' if failures else 'OK: renames, sources, game mode and map pack seen in the log', a.work))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
