#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""ctest one-game-launcher-update: the launcher's updates (platform/sdl/updater.cpp), on copies of this build made to look
like an installed release, with a folder standing in for GitHub and a key made here (RA2_NATIVE_UPDATE_SOURCE, _KEY,
_CURRENT). "The new version" is the same program with a NEW marker file beside it. The cases:

  none          the newest release is this version; and one with only older releases: no notice, Update refused
  off           check_updates=0: not even asked
  update        the new version downloaded, put in place and started; the old one ends once it is on the screen; the
                player's own file in the folder kept; nothing left behind
  no-manifest   a release without UPDATE.txt; unsigned, other-key, edited, other-version: the notice, but only the page
  damaged, short, long, gone     the package is not the signed one, or not there: refused, the old version untouched
  empty         a (signed) package without the program: refused
  crash         the new version ends at once: the old one goes back in place and says so
  read-only     the folder may not be written: only the page (not as root)

Needs openssl (77 without it), no game and no network.

  launcher_update.py --binary <ra2yr-native> --work <dir> [--only <case>]
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile
import time
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tests'))
import game_process  # noqa: E402

MAC, WINDOWS = sys.platform == 'darwin', os.name == 'nt'
SYSTEM, PACKAGE = (('mac-arm64', 'RA2-mac.zip') if MAC else ('windows-x64', 'RA2-windows-x64.zip') if WINDOWS
                   else ('linux-x64', 'RA2-linux-x64.tar.gz'))


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


class Install:
    """A copy of the program as a release installs it."""

    def __init__(self, folder, binary):
        self.folder = folder
        build = os.path.dirname(os.path.abspath(binary))
        if MAC:
            self.top = os.path.join(folder, 'RA2.app')
            self.files = os.path.join(self.top, 'Contents', 'MacOS')
            self.program = os.path.join(self.files, 'RA2')
            self.stage = os.path.join(folder, '.ra2-update-RA2')
            write(os.path.join(self.top, 'Contents', 'Info.plist'), (
                '<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict><key>CFBundleExecutable</key><string>RA2'
                '</string><key>CFBundleIdentifier</key><string>io.github.ra2native.updatetest</string><key>CFBundlePackageType'
                '</key><string>APPL</string></dict></plist>').encode())
        else:
            self.top = self.files = os.path.join(folder, 'RA2')
            self.program = os.path.join(self.files, 'RA2.exe' if WINDOWS else 'ra2yr-native')
            self.stage = os.path.join(self.top, '.ra2-update')
        os.makedirs(self.files, exist_ok=True)
        shutil.copy2(binary, self.program)
        for name in os.listdir(build):      # Windows: SDL3.dll beside it (elsewhere the build's run path finds SDL)
            if WINDOWS and name.lower() == 'sdl3.dll':
                shutil.copy2(os.path.join(build, name), self.files)
        if MAC:
            self.sign()
        else:
            write(os.path.join(self.files, 'licenses', 'SOURCE.txt'), b'source\n')     # (a release's folder has it)

    def sign(self):
        subprocess.run(['codesign', '--force', '--sign', '-', self.top], check=True, capture_output=True)

    def mark(self, name, data=b'x'):
        if MAC:
            write(os.path.join(self.top, 'Contents', 'Resources', name), data)
            self.sign()
        else:
            write(os.path.join(self.files, name), data)

    def has(self, name):
        return os.path.exists(os.path.join(self.top, 'Contents', 'Resources', name) if MAC else os.path.join(self.files, name))

    def pack(self, path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if MAC:
            subprocess.run(['ditto', '-c', '-k', '--keepParent', self.top, path], check=True)
        elif WINDOWS:
            with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
                for root, _, files in os.walk(self.top):
                    for f in files:
                        full = os.path.join(root, f)
                        z.write(full, os.path.relpath(full, self.folder))
        else:
            with tarfile.open(path, 'w:gz') as t:
                t.add(self.top, 'RA2')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--binary', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--only', default='')
    a = ap.parse_args()
    openssl = shutil.which('openssl')
    if not openssl:
        print('skipped: no openssl')
        return 77
    if a.only == '':
        shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(a.work, exist_ok=True)
    failures = []

    def check(case, ok, what):
        print('%-12s %s: %s' % (case, 'ok' if ok else 'FAILED', what), flush=True)
        if not ok:
            failures.append('%s: %s' % (case, what))

    def make_key(name):
        pem = os.path.join(a.work, name)
        subprocess.run([openssl, 'ecparam', '-name', 'prime256v1', '-genkey', '-noout', '-out', pem], check=True, capture_output=True)
        der = subprocess.run([openssl, 'pkey', '-in', pem, '-pubout', '-outform', 'DER'], check=True, capture_output=True).stdout
        return pem, der[-65:].hex()

    key, point = make_key('key.pem')
    other_key, _ = make_key('other-key.pem')

    # The new version's package.
    fresh = Install(os.path.join(a.work, 'fresh'), a.binary)
    fresh.mark('NEW')
    package = os.path.join(a.work, PACKAGE)
    fresh.pack(package)
    good = open(package, 'rb').read()

    def case(name, tag='v9.1.0-preview', data=good, shipped=None, manifest=True, sign_with=key, version=None, edit=None,
             input='until:available;click:update;until:note;quit', current='9.0.0', settings='', prepare=None, tags=None):
        """A copy at 9.0.0, a release, and a run of the launcher: (exit code, its output, the copy)."""
        if a.only and name != a.only:
            return None
        folder = os.path.join(a.work, name)
        source = os.path.join(folder, 'github')
        old = Install(os.path.join(folder, 'installed'), a.binary)
        old.mark('OLD')
        if not MAC:
            old.mark('my own file.txt')
        write(os.path.join(source, 'releases.json'), ('[' + ','.join(
            '{"tag_name": "%s", "body": "a \\"tag_name\\": \\"v99.0.0\\" in the text"}' % t for t in (tags or ['v8.9.9-preview', tag, 'v9.0.0-preview']))
            + ']').encode())
        shipped = data if shipped is None else shipped
        if shipped is not False:
            write(os.path.join(source, tag, PACKAGE), shipped)
        if manifest:
            text = 'RA2 update 1\nversion %s\nfile other-system %s 5 other.zip\nfile %s %s %d %s\n' % (
                version or tag[1:].split('-')[0], '0' * 64, SYSTEM, hashlib.sha256(data).hexdigest(), len(data), PACKAGE)
            if sign_with:
                write(os.path.join(folder, 'signed'), text.encode())
                sig = subprocess.run([openssl, 'dgst', '-sha256', '-sign', sign_with, os.path.join(folder, 'signed')], check=True,
                                     capture_output=True).stdout
                if edit:
                    text = edit(text)
                text += 'signature %s\n' % sig.hex()
            write(os.path.join(source, tag, 'UPDATE.txt'), text.encode())
        s = os.path.join(folder, 'settings')
        write(s, settings.encode())
        if prepare:
            prepare(old)
        env = game_process.game_env()
        for k in ('RA2_DATA_DIR', 'RA2_NATIVE_UPDATE_READY'):
            env.pop(k, None)
        env.update(RA2_NATIVE_SETTINGS=s, RA2_NATIVE_LAUNCHER='1', RA2_NATIVE_LAUNCHER_DRY='1', RA2_NATIVE_LAUNCHER_INPUT=input,
                   RA2_NATIVE_LAUNCHER_DUMP=os.path.join(folder, 'screen'), RA2_NATIVE_UPDATE_SOURCE=source,
                   RA2_NATIVE_UPDATE_KEY=point, RA2_NATIVE_UPDATE_CURRENT=current, SDL_AUDIO_DRIVER='dummy')
        log = os.path.join(folder, 'run.log')
        with open(log, 'wb') as f:
            code = game_process.run([old.program], env=env, stdout=f, stderr=subprocess.STDOUT, timeout=150).returncode
        return code, open(log, errors='replace').read(), old

    def untouched(name, r, said):
        code, text, old = r
        check(name, said in text, 'said: %s' % said)
        check(name, old.has('OLD') and not old.has('NEW') and os.path.exists(old.program), 'the old version is in place')
        check(name, 'launcher: quit' in text and code == 0, 'the old launcher goes on')
        check(name, not os.path.exists(old.stage), 'nothing left behind')

    r = case('none', tag='v9.0.0-preview', tags=['v9.0.0-preview', 'v8.9.9-preview', 'v10.0-preview', 'nightly'], input='wait;wait;wait;click:update;quit')
    if r:
        check('none', 'update: 9.0.0 is the newest version' in r[1] and 'no button update' in r[1], 'no notice, no button')
    r = case('off', settings='check_updates=0\n', input='wait;wait;wait;click:update;quit')
    if r:
        check('off', 'update: 9.' not in r[1] and 'no button update' in r[1], 'nothing asked, no button')

    # The new version's launcher runs a script of its own: quit (RA2_NATIVE_UPDATE_THEN).
    r = case('update', input='until:available;click:whatsnew;click:update;until:note;quit')
    if r:
        code, text, old = r
        deadline = time.time() + 30
        log = os.path.join(a.work, 'update', 'run.log')
        while time.time() < deadline and os.path.exists(old.stage):
            time.sleep(0.2)
        time.sleep(3)
        text = open(log, errors='replace').read()
        check('update', text.count('started after the update') == 1 and text.count('pressed update') == 1, 'one update, not a second')
        left = subprocess.run(['pgrep', '-f', old.program], capture_output=True).stdout.split() if os.name == 'posix' else []
        check('update', not left, 'no process left')
        check('update', 'releases/tag/v9.1.0-preview: opened' in text, "What's New opens the release's page")
        check('update', 'the new version is on the screen: this one ends' in text and code == 0, 'the old version ended')
        check('update', 'started after the update' in text, 'the new version started')
        check('update', old.has('NEW') and (not old.has('OLD') if MAC else old.has('my own file.txt')), 'the new files are in place')
        check('update', not os.path.exists(old.stage), 'nothing left behind')
        if MAC:
            v = subprocess.run(['codesign', '--verify', '--strict', '--deep', old.top], capture_output=True)
            check('update', v.returncode == 0, "the new app's signature holds")

    for name, options, why in (
            ('no-manifest', dict(manifest=False), 'no such file'),
            ('unsigned', dict(sign_with=None), 'it is not signed'),
            ('other-key', dict(sign_with=other_key), 'its signature does not verify'),
            ('edited', dict(edit=lambda t: t.replace(hashlib.sha256(good).hexdigest(), '1' * 64)), 'its signature does not verify'),
            ('other-version', dict(version='9.0.5'), "it is another version's")):
        r = case(name, input='until:available;click:update;click:whatsnew;quit', **options)
        if r:
            check(name, "UPDATE.txt cannot be used: " + why in r[1], why)
            check(name, 'no button update' in r[1] and 'releases/tag/v9.1.0-preview: opened' in r[1], 'only the page')
            check(name, r[2].has('OLD') and not r[2].has('NEW'), 'the old version is in place')

    flipped = bytearray(good)
    flipped[len(good) // 2] ^= 1
    for name, shipped, said in (('damaged', bytes(flipped), 'the download is damaged'), ('short', good[:-1000], 'the download is incomplete'),
                                ('long', good + b'x', 'not the file the release names'), ('gone', False, 'the download stopped')):
        r = case(name, shipped=shipped)
        if r:
            untouched(name, r, said)

    if not a.only or a.only == 'empty':
        empty = os.path.join(a.work, 'empty-' + PACKAGE)
        if PACKAGE.endswith('.zip'):
            with zipfile.ZipFile(empty, 'w') as z:
                z.writestr('RA2/readme.txt', 'nothing')
        else:
            os.makedirs(os.path.join(a.work, 'nothing'), exist_ok=True)
            with tarfile.open(empty, 'w:gz') as t:
                t.add(os.path.join(a.work, 'nothing'), 'RA2')
        r = case('empty', data=open(empty, 'rb').read())
        untouched('empty', r, 'the package has no ')

    if not a.only or a.only == 'crash':
        broken = Install(os.path.join(a.work, 'broken'), a.binary)
        broken.mark('NEW')
        if WINDOWS:
            write(broken.program, b'not a program')
        else:
            write(broken.program, b'#!/bin/sh\nexit 3\n')
        bad = os.path.join(a.work, 'broken-' + PACKAGE)
        broken.pack(bad)
        r = case('crash', data=open(bad, 'rb').read())
        untouched('crash', r, 'the new version did not start, so RA2 went back to 9.0.0')

    if os.name == 'posix' and os.geteuid() != 0:
        locked = []

        def lock(old):
            folder = old.folder if MAC else old.top
            os.chmod(folder, 0o555)
            locked.append(folder)
        try:
            r = case('read-only', input='until:available;click:update;click:whatsnew;quit', prepare=lock)
        finally:
            for f in locked:
                os.chmod(f, 0o755)
        if r:
            check('read-only', 'may not change the folder' in r[1] and 'no button update' in r[1], 'only the page')

    print('%s: the launcher\'s updates (%s)' % ('FAIL' if failures else 'OK', a.work))
    for f in failures:
        print('  ' + f)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
