#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the Linux binary release into dist/:
#
#   RA2-linux-x64.tar.gz     ra2yr-native with ra2-engine.so and yr-engine.so (both games in one program), libSDL3.so.0
#                            (the SDL3 shared library the three files link, found through RUNPATH $ORIGIN), an icon,
#                            install-desktop.sh (writes the menu entry for wherever this folder is unpacked), README.txt
#                            and licenses/ (Linux x86_64, glibc 2.35+)
#   SHA256SUMS-linux.txt     the SHA-256 of the tarball
#
#   packaging/make_release_linux.sh [--no-build] [--allow-dirty] [--game-exe <game.exe>] [--yr-exe <gamemd.exe>]
#
# A separate script from make_release.sh because that one packages the Mac, Windows and iOS artifacts and therefore
# runs on a Mac with ditto/otool/codesign, while this one builds and packages on Linux. Everything else it shares:
# packaging/notices.sh writes the same licence and source notices, and the game-data refusals are the same
# (tools/check_tree.py's extension and name lists; --game-exe/--yr-exe scan the shipped binaries for any sampled
# 64-byte piece of the player's own executables' code or resources).
#
# One program, as on the Mac and Windows: ra2yr-native, the thin host, loading ra2-engine.so or yr-engine.so from its
# own folder. The Linux launcher is wormeyman's (yr/combined/one_game.cpp, lane L8): each start copies the engine into
# an anonymous memory file (memfd_create) and dlopens /proc/self/fd/<n>, because glibc, like dyld, maps a file once per
# process, and an ended engine's handlers run through its DT_FINI_ARRAY. Yuri's Revenge still needs Red Alert 2's
# files in the same folder (docs/PLAYING.md, "Yuri's Revenge on Linux"), and the one binary is given that one path.
#
# The tarball bundles SDL3: libSDL3.so.0 sits beside the three binaries, which find it through RUNPATH $ORIGIN
# (Ubuntu 22.04 and Debian 12, the distributions that carry the glibc floor, do not package SDL3). libc++ and
# libc++abi are linked statically (RA2_LINUX_STATIC_LIBCXX=ON): most desktops do not install the distribution's libc++
# runtime. The glibc the binaries and the bundled SDL need is asserted below so the README's stated requirement cannot
# drift from the artifact.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

build=1 allow_dirty=0 game_exe="" yr_exe=""
while [[ $# -gt 0 ]]; do
  case "$1" in
    --no-build) build=0; shift ;;
    --allow-dirty) allow_dirty=1; shift ;;
    --game-exe) game_exe=$2; shift 2 ;;
    --yr-exe) yr_exe=$2; shift 2 ;;
    *) sed -n '3,25p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 64 ;;
  esac
done

say() { printf '%s\n' "$*" >&2; }
die() { printf 'make_release_linux: %s\n' "$*" >&2; exit 1; }
[[ "$(uname -s)" == Linux ]] || die "the Linux release is built on Linux"

# The glibc the artifact requires, as the README states it. The check below fails if any binary or the bundled SDL
# needs anything newer, because a reader installing on the stated version would otherwise get a loader error instead
# of a game. The pthread and sqrtf floors are gone: thread ids use syscall(SYS_gettid), and the units' sqrtf call
# (clang -frounding-math keeps it a call) is wrapped to the original sqrtf@GLIBC_2.2.5 (port/src/os_linux.cpp and the
# Linux links' --wrap=sqrtf). The release is built in an Ubuntu 22.04 container (glibc 2.35): its headers avoid
# the __isoc23_strtol/__isoc23_sscanf family that glibc 2.38+ headers redirect strtol to under _GNU_SOURCE, and
# platform/linux/dialect_linux.hpp reads <features.h> with __STDC__ for 2.35's <sys/cdefs.h>; the floor that remains
# is 2.35 (hypotf@GLIBC_2.35 in the engines). Compiled against glibc 2.38+ headers, a local trial asks for 2.38:
# pass RA2_LINUX_GLIBC=2.38 for that trial, not for the release artifact.
glibc_required="${RA2_LINUX_GLIBC:-2.35}"

if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
  [[ $allow_dirty == 1 ]] || die "the working tree has uncommitted changes: commit them first (or --allow-dirty for a trial)"
  say "WARNING: uncommitted changes; SOURCE.txt says so and this is not a release build"
fi
for exe in "$game_exe" "$yr_exe"; do
  [[ -z "$exe" || -f "$exe" ]] || die "no file at $exe"
done

rb="${RA2_RELEASE_BUILD:-build/release}"
# The documented Linux build (README "Building on Linux", docs/linux-port-notes.md): build.sh linux-one configures
# YR + COMBINED into the folder, picks clang and llvm-mingw the way the docs say, and builds ra2yr-native and both
# engines. An already-built folder is not rebuilt with --no-build.
if [[ $build == 1 ]]; then
  RA2_BUILD_DIR="$rb/linux-one" ./build.sh linux-one -DRA2_LINUX_STATIC_LIBCXX=ON
fi
host_bin="$rb/linux-one/ra2yr-native"
engines=("$rb/linux-one/ra2-engine.so" "$rb/linux-one/yr-engine.so")
[[ -x "$host_bin" ]] || die "$host_bin is missing: build it (without --no-build)"
for e in "${engines[@]}"; do [[ -f "$e" ]] || die "$e is missing: build it (without --no-build)"; done

# The SDL3 the build linked: the release ships it beside the binaries. RA2_SDL_LIB names it explicitly (a source
# build in a prefix); otherwise the path ldd resolves for the host names the library the link actually used.
sdl_lib="${RA2_SDL_LIB:-}"
if [[ -z "$sdl_lib" ]]; then
  sdl_lib=$(ldd "$host_bin" 2>/dev/null | awk '/libSDL3\.so\.0 =>/{print $3; exit}') || true
fi
[[ -n "$sdl_lib" && -f "$sdl_lib" ]] ||
  die "could not find the libSDL3.so.0 the build linked (set RA2_SDL_LIB to its path)"
sdl_lib=$(readlink -f "$sdl_lib")
say "SDL3: bundling $sdl_lib as libSDL3.so.0"

dist="$root/dist"
stage=$(mktemp -d "${TMPDIR:-/tmp}/ra2-release-linux.XXXXXX")
trap 'rm -rf "$stage"' EXIT
mkdir -p "$dist"

# ---- game data: refused in the artifact, as the other artifacts do ---------------------------------------------
read -r -a game_ext < <(python3 -I -c "
import ast, sys
src = open(sys.argv[1]).read()
for n in ast.parse(src).body:
    if isinstance(n, ast.Assign) and n.targets[0].id in ('GAME_EXTENSIONS', 'GAME_NAMES'):
        print(' '.join(sorted(ast.literal_eval(n.value))), end=' ')
print()
" tools/check_tree.py)
[[ ${#game_ext[@]} -gt 20 ]] || die "could not read the game file lists from tools/check_tree.py"
no_game_data() {   # <folder> [<allowed relative path>...]
  local dir="$1"; shift
  local bad
  bad=$(cd "$dir" && find . -type f | sed 's|^\./||' | while read -r f; do
    allowed=0
    for a in "$@"; do [[ "$f" == "$a" ]] && allowed=1; done
    [[ $allowed == 1 ]] && continue
    lower=$(printf '%s' "$(basename "$f")" | tr '[:upper:]' '[:lower:]')
    for g in "${game_ext[@]}"; do
      if [[ "$g" == .* && "$lower" == *"$g" ]] || [[ "$lower" == "$g" ]]; then echo "$f"; break; fi
    done
  done)
  [[ -z "$bad" ]] || die "game data or signing material in $dir: $bad"
}
scan_binaries() {   # <binary>...
  local exe
  for exe in "$game_exe" "$yr_exe"; do
    [[ -n "$exe" ]] || continue
    python3 -I tools/check_tree.py --game-exe "$exe" --scan "$@" >/dev/null ||
      { python3 -I tools/check_tree.py --game-exe "$exe" --scan "$@" | grep -v '^ok' >&2; die "the scan against $(basename "$exe") failed"; }
    say "scan: none of $(basename "$exe")'s sampled code/resource pieces in $(printf '%s ' "${@##*/}")"
  done
}
need_notices() {   # <licenses folder>
  local f
  for f in LICENSE ra2-rebuild-LICENSE.md ra2-decomp-COPYING.md ra2-decomp-LICENSE tibsun-LICENSE.md THIRD_PARTY.md \
           Oxanium-OFL.txt IBMPlex-OFL.txt libarchive-COPYING.txt SOURCE.txt README.txt SDL3-LICENSE.txt; do
    [[ -s "$1/$f" ]] || die "$1/$f is missing"
  done
}
# The newest glibc symbol version the binary asks for, e.g. 2.42.
glibc_needed() { objdump -T "$1" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sed 's/GLIBC_//' | sort -uV | tail -1; }
ver_le() { [[ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | tail -1)" == "$2" ]]; }

# ---- the artifact ---------------------------------------------------------------------------------------------
say "Linux: $host_bin, ${engines[*]}"
app="$stage/RA2"
mkdir -p "$app/licenses" "$app/share/icons/hicolor/256x256/apps"
install -m 0755 "$host_bin" "$app/ra2yr-native"
for e in "${engines[@]}"; do install -m 0644 "$e" "$app/$(basename "$e")"; done
install -m 0644 "$sdl_lib" "$app/libSDL3.so.0"
install -m 0644 packaging/icon/ra2-ico-256.png "$app/share/icons/hicolor/256x256/apps/ra2.png"
# The desktop entry is written by the tarball's own installer, which knows where the folder was unpacked: a fixed
# Exec=ra2yr-native in the archive does nothing from a menu (lane HOST-012).
install -m 0755 packaging/install-desktop.sh "$app/install-desktop.sh"

# SDL3's licence ships with the Linux build too: the bundled libSDL3.so.0 is the same notice obligation as the Mac's.
# RA2_SDL_LICENSE may name the SDL source's LICENSE.txt; otherwise the distribution's package copyright is used.
sdl_licence="${RA2_SDL_LICENSE:-}"
if [[ -z "$sdl_licence" ]]; then
  for f in /usr/share/doc/libsdl3-0/copyright /usr/share/doc/libsdl3-dev/copyright; do
    [[ -r "$f" ]] && { sdl_licence="$f"; break; }
  done
fi
if [[ -n "$sdl_licence" ]]; then
  packaging/notices.sh "$app/licenses" "$sdl_licence"
else
  say "WARNING: no SDL3 licence found (RA2_SDL_LICENSE, libsdl3-0 or libsdl3-dev not installed); packaging/notices.sh needs one"
  packaging/notices.sh "$app/licenses" "$root/THIRD_PARTY.md"
fi
need_notices "$app/licenses"
cp "$app/licenses/README.txt" "$app/README.txt"

# The program's glibc floor, asserted against what the README claims. The engines are checked too: a player loads
# them through ra2yr-native, so a newer requirement there fails just as hard. The bundled SDL is in the loop: its
# floor is the artifact's floor too.
for b in "$app/ra2yr-native" "$app/ra2-engine.so" "$app/yr-engine.so" "$app/libSDL3.so.0"; do
  need=$(glibc_needed "$b")
  [[ -n "$need" ]] || die "could not read a GLIBC_ symbol version out of $(basename "$b")"
  ver_le "$need" "$glibc_required" ||
    die "$(basename "$b") needs glibc $need but the release claims $glibc_required (raise RA2_LINUX_GLIBC and the README's, or fix the symbol)"
  say "glibc: $(basename "$b") needs $need (release claims $glibc_required)"
done
# The game files find the bundled libSDL3.so.0 through RUNPATH $ORIGIN and nothing else; no other run path is allowed.
for b in "$app/ra2yr-native" "$app/ra2-engine.so" "$app/yr-engine.so"; do
  rpath=$(readelf -d "$b" | sed -n 's/.*(RPATH).*\[\(.*\)\].*/\1/p' | paste -sd: -)
  [[ -z "$rpath" ]] || die "$(basename "$b") has an RPATH ($rpath): only RUNPATH \$ORIGIN is allowed"
  runpath=$(readelf -d "$b" | sed -n 's/.*(RUNPATH).*\[\(.*\)\].*/\1/p' | paste -sd: -)
  [[ "$runpath" == '$ORIGIN' ]] ||
    die "$(basename "$b") RUNPATH is '${runpath:-none}', expected \$ORIGIN"
  missing=$(ldd "$b" | awk '/not found/{print $1}')
  [[ -z "$missing" ]] || die "$(basename "$b") needs libraries this machine lacks: $missing"
  loaded_sdl=$(ldd "$b" | awk '/libSDL3\.so\.0 =>/{print $3; exit}')
  [[ "$loaded_sdl" == "$app/libSDL3.so.0" ]] ||
    die "$(basename "$b") does not load the bundled SDL3: ldd says '${loaded_sdl:-none}'"
  # libc++ and libc++abi must be inside the files (RA2_LINUX_STATIC_LIBCXX=ON), not a desktop package a player lacks.
  if readelf -d "$b" | grep -qE 'NEEDED.*libc\+\+(abi)?\.so'; then
    die "$(basename "$b") needs the shared libc++ runtime: build with -DRA2_LINUX_STATIC_LIBCXX=ON (make_release_linux.sh does)"
  fi
done
missing=$(ldd "$app/libSDL3.so.0" | awk '/not found/{print $1}')
[[ -z "$missing" ]] || die "libSDL3.so.0 needs libraries this machine lacks: $missing"

# The desktop installer is run once into a scratch XDG folder, so the entry it writes in the artifact is checked here:
# the Exec line is this copy's absolute path and, where desktop-file-validate is installed, the file is valid.
xdg_test="$stage/xdg-test"
XDG_DATA_HOME="$xdg_test" "$app/install-desktop.sh" >/dev/null
desktop_file="$xdg_test/applications/ra2.desktop"
[[ -s "$desktop_file" ]] || die "install-desktop.sh wrote no desktop entry"
grep -qxF "Exec=env RA2_NATIVE_LAUNCHER=1 \"$app/ra2yr-native\"" "$desktop_file" ||
  die "install-desktop.sh's Exec line is not this copy's absolute path: $(grep '^Exec=' "$desktop_file" || true)"
[[ -s "$xdg_test/icons/hicolor/256x256/apps/ra2.png" ]] || die "install-desktop.sh installed no icon"
if command -v desktop-file-validate >/dev/null 2>&1; then
  desktop-file-validate "$desktop_file" || die "install-desktop.sh wrote an invalid desktop entry"
fi
say "desktop: install-desktop.sh writes Exec=env RA2_NATIVE_LAUNCHER=1 \"$app/ra2yr-native\""

# The README the artifact carries states the same glibc the check above enforced and names the desktop installer;
# otherwise the tarball would tell a player a version the binaries do not actually run on, or a step that is not there.
grep -q "glibc $glibc_required or later" packaging/release/README.txt ||
  die "packaging/release/README.txt does not say \"glibc $glibc_required or later\": the artifact and its README must agree"
grep -q "install-desktop.sh" packaging/release/README.txt ||
  die "packaging/release/README.txt does not mention install-desktop.sh: the artifact and its README must agree"

no_game_data "$app"
scan_binaries "$app/ra2yr-native" "$app/ra2-engine.so" "$app/yr-engine.so"
(cd "$stage" && tar --owner=0 --group=0 --numeric-owner -czf "$dist/RA2-linux-x64.tar.gz" RA2)
say "Wrote $dist/RA2-linux-x64.tar.gz ($(du -h "$dist/RA2-linux-x64.tar.gz" | cut -f1))"
(cd "$dist" && sha256sum RA2-linux-x64.tar.gz > SHA256SUMS-linux.txt)
say "glibc requirement recorded: $glibc_required (README's Linux row must say the same)"
